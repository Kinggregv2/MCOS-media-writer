/*
 * MC OS Media Writer
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 */

#include "hardware.h"

#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <QSysInfo>

#ifdef _WIN32
// clang-format off
#include <windows.h>
#include <setupapi.h>
#include <devguid.h>
// clang-format on
#if defined(_M_X64) || defined(_M_IX86)
#include <intrin.h>
#endif
#endif

using namespace Qt::Literals::StringLiterals;

namespace
{
constexpr uint NVIDIA = 0x10de;
constexpr uint AMD = 0x1002;
constexpr uint INTEL = 0x8086;

// The same limits as mcos-nvidia-setup in MC OS: from the GTX 16 and RTX 20 on there's the current driver,
// the GTX 900 and 10 need the older 580 one, and there's none for anything before those.
constexpr uint NVIDIA_CURRENT = 0x1e00;
constexpr uint NVIDIA_580 = 0x1340;

// Secure MCOS runs every program in a virtual machine
constexpr qint64 SECURE_MEMORY = 7'000'000'000; // what's left of 8 GB for the system to use
}

const Hardware &Hardware::instance()
{
    static const Hardware hardware;
    return hardware;
}

Hardware::Hardware()
{
    m_architecture = QSysInfo::currentCpuArchitecture() == "arm64"_L1 ? u"aarch64"_s : u"x86_64"_s;
    detect();
}

#if defined(__linux__)
static QByteArray readFile(const QString &path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().trimmed() : QByteArray();
}

// "GB207 [GeForce RTX 5050]" in the list of names that most systems have
static QString pciName(const QString &root, uint vendor, uint device)
{
    for (const QString &path : {u"/usr/share/hwdata/pci.ids"_s, u"/usr/share/misc/pci.ids"_s}) {
        QFile file(root + path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QByteArray vendorLine = QByteArray::number(vendor, 16).rightJustified(4, '0') + "  ";
        const QByteArray deviceLine = "\t" + QByteArray::number(device, 16).rightJustified(4, '0') + "  ";
        bool inVendor = false;
        while (!file.atEnd()) {
            const QByteArray line = file.readLine();
            if (line.startsWith(vendorLine)) {
                inVendor = true;
            } else if (inVendor && line.startsWith(deviceLine)) {
                static const QRegularExpression brackets(u"\\[([^\\]]+)\\]"_s);
                return brackets.match(QString::fromUtf8(line)).captured(1);
            } else if (inVendor && !line.startsWith('\t') && !line.startsWith('#')) {
                break;
            }
        }
    }
    return QString();
}

void Hardware::detect()
{
    // (for trying out other computers)
    const QString root = qEnvironmentVariable("MCOS_HARDWARE_ROOT");
    const QByteArray arch = readFile(root + u"/architecture"_s);
    if (!root.isEmpty() && !arch.isEmpty())
        m_architecture = QString::fromLatin1(arch);

    const QDir pci(root + u"/sys/bus/pci/devices"_s);
    for (const QString &name : pci.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QString path = pci.filePath(name);
        if (!readFile(path + u"/class"_s).startsWith("0x03"))
            continue;
        Graphics g;
        g.vendor = readFile(path + u"/vendor"_s).toUInt(nullptr, 16);
        g.device = readFile(path + u"/device"_s).toUInt(nullptr, 16);
        g.name = pciName(root, g.vendor, g.device);
        m_graphics.append(g);
    }

    // a Flatpak doesn't get to see /sys/firmware
    if (QFile::exists(root + u"/sys/firmware/efi"_s))
        m_uefi = Yes;
    else if (QFile::exists(root + u"/sys/firmware"_s))
        m_uefi = No;

    static const QRegularExpression virtualization(u"^flags\\s*:.*\\b(vmx|svm)\\b"_s, QRegularExpression::MultilineOption);
    const QString cpu = QString::fromLatin1(readFile(root + u"/proc/cpuinfo"_s));
    if (m_architecture == "x86_64"_L1 && cpu.contains("flags"_L1))
        m_virtualization = virtualization.match(cpu).hasMatch() ? Yes : No;

    static const QRegularExpression memory(u"^MemTotal:\\s*(\\d+)"_s, QRegularExpression::MultilineOption);
    m_memory = memory.match(QString::fromLatin1(readFile(root + u"/proc/meminfo"_s))).captured(1).toLongLong() * 1024;
}
#elif defined(_WIN32)
static QString deviceProperty(HDEVINFO devices, SP_DEVINFO_DATA *device, DWORD property)
{
    wchar_t buffer[1024] = {}; // (the last character stays 0)
    if (!SetupDiGetDeviceRegistryPropertyW(devices, device, property, nullptr, reinterpret_cast<BYTE *>(buffer), sizeof(buffer) - sizeof(wchar_t), nullptr))
        return QString();
    return QString::fromWCharArray(buffer); // the first one, if it's a list
}

void Hardware::detect()
{
    // what the computer really is, also when this is the Intel/AMD version on Windows for ARM
    USHORT process = 0, machine = 0;
    if (IsWow64Process2(GetCurrentProcess(), &process, &machine))
        m_architecture = machine == IMAGE_FILE_MACHINE_ARM64 ? u"aarch64"_s : u"x86_64"_s;

    HDEVINFO devices = SetupDiGetClassDevsW(&GUID_DEVCLASS_DISPLAY, nullptr, nullptr, DIGCF_PRESENT);
    if (devices != INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA device = {};
        device.cbSize = sizeof(device);
        static const QRegularExpression id(u"^PCI\\\\VEN_([0-9A-F]{4})&DEV_([0-9A-F]{4})"_s, QRegularExpression::CaseInsensitiveOption);
        for (DWORD i = 0; SetupDiEnumDeviceInfo(devices, i, &device); i++) {
            const auto match = id.match(deviceProperty(devices, &device, SPDRP_HARDWAREID));
            if (!match.hasMatch())
                continue;
            Graphics g;
            g.vendor = match.captured(1).toUInt(nullptr, 16);
            g.device = match.captured(2).toUInt(nullptr, 16);
            g.name = deviceProperty(devices, &device, SPDRP_DEVICEDESC);
            if (g.name.startsWith("Microsoft"_L1)) // without a driver it's only a "Basic Display Adapter"
                g.name.clear();
            m_graphics.append(g);
        }
        SetupDiDestroyDeviceInfoList(devices);
    }

    FIRMWARE_TYPE firmware = FirmwareTypeUnknown;
    if (GetFirmwareType(&firmware) && firmware != FirmwareTypeUnknown)
        m_uefi = firmware == FirmwareTypeUefi ? Yes : No;

#if defined(_M_X64) || defined(_M_IX86)
    // Windows says no while its own virtual machines use it, but then it does work
    int cpu[4] = {};
    __cpuid(cpu, 1);
    const bool inUse = cpu[2] & (1 << 31);
    m_virtualization = inUse || IsProcessorFeaturePresent(PF_VIRT_FIRMWARE_ENABLED) ? Yes : No;
#endif

    MEMORYSTATUSEX memory = {};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory))
        m_memory = memory.ullTotalPhys;
}
#else
void Hardware::detect()
{
}
#endif

bool Hardware::supported() const
{
#ifdef __APPLE__
    return false;
#else
    return true;
#endif
}

QString Hardware::architecture() const
{
    return m_architecture;
}

const Hardware::Graphics *Hardware::graphics(uint vendor) const
{
    for (const Graphics &g : m_graphics) {
        if (g.vendor == vendor)
            return &g;
    }
    return nullptr;
}

QString Hardware::graphicsName(const Graphics &g)
{
    const QString vendor = g.vendor == NVIDIA ? u"NVIDIA"_s : g.vendor == AMD ? u"AMD"_s : u"Intel"_s;
    if (g.name.isEmpty())
        return tr("%1 graphics card").arg(vendor);
    return g.name.startsWith(vendor, Qt::CaseInsensitive) ? g.name : vendor + u' ' + g.name;
}

QString Hardware::edition() const
{
    if (m_architecture == "aarch64"_L1)
        return u"fedora"_s;
    const Graphics *nvidia = graphics(NVIDIA);
    if (nvidia && nvidia->device >= NVIDIA_580 && nvidia->device < NVIDIA_CURRENT)
        return u"fedora"_s;
    return u"debian"_s;
}

QString Hardware::reason() const
{
    if (m_architecture == "aarch64"_L1)
        return tr("It's the one for ARM processors.");
    if (const Graphics *nvidia = graphics(NVIDIA)) {
        const QString name = graphicsName(*nvidia);
        if (nvidia->device >= NVIDIA_CURRENT)
            return tr("It's the steadiest one and has the driver for your %1.").arg(name);
        if (nvidia->device >= NVIDIA_580)
            return tr("Your %1 needs an older driver, which fits Fedora better.").arg(name);
        return tr("It's the steadiest one. NVIDIA has no driver for your %1 anymore, so games will be slow on every edition.").arg(name);
    }
    for (uint vendor : {AMD, INTEL}) {
        if (const Graphics *g = graphics(vendor))
            return tr("It's the steadiest one and your %1 works without an extra driver.").arg(graphicsName(*g));
    }
    return tr("It's the steadiest one.");
}

QString Hardware::startProblem() const
{
    if (m_uefi != No)
        return QString();
    return tr("This computer starts in the old BIOS way, MC OS needs UEFI. Turn that on in the computer's BIOS settings first. Computers from before about 2012 may not have it.");
}

QString Hardware::secureProblem() const
{
    if (m_virtualization == No)
        return tr("Won't work on this computer yet: virtualization (VT-x or AMD-V) is off or missing. Look for it in the computer's BIOS settings.");
    if (m_memory > 0 && m_memory < SECURE_MEMORY)
        return tr("Will be slow on this computer: it has %1 GB of memory, 8 GB or more is better.").arg(qRound(m_memory / 1073741824.0));
    return QString();
}

QString Hardware::report() const
{
    const QStringList answers = {u"unknown"_s, u"no"_s, u"yes"_s};
    QStringList lines = {u"Processor: "_s + m_architecture};
    for (const Graphics &g : m_graphics)
        lines << u"Graphics: %1:%2 %3"_s.arg(g.vendor, 4, 16, '0'_L1).arg(g.device, 4, 16, '0'_L1).arg(g.name);
    lines << u"UEFI: "_s + answers[m_uefi];
    lines << u"Virtualization: "_s + answers[m_virtualization];
    lines << u"Memory: %1 MB"_s.arg(m_memory / 1048576);
    lines << u"Best edition: %1. %2"_s.arg(edition(), reason());
    for (const QString &problem : {startProblem(), secureProblem()}) {
        if (!problem.isEmpty())
            lines << problem;
    }
    return lines.join(u'\n');
}
