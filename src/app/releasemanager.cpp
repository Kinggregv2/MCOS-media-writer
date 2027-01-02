/*
 * Fedora Media Writer
 * Copyright (C) 2016 Martin Bříza <mbriza@redhat.com>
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

#include "releasemanager.h"
#include "drivemanager.h"
#include "hardware.h"

#include "isomd5/libcheckisomd5.h"

#include <QAbstractEventDispatcher>
#include <QApplication>
#include <QtQml>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using namespace Qt::Literals::StringLiterals;

ReleaseManager::ReleaseManager(QObject *parent)
    : QSortFilterProxyModel(parent)
    , m_sourceModel(new ReleaseListModel(this))
{
    mDebug() << this->metaObject()->className() << "construction";
    setSourceModel(m_sourceModel);
    m_forThisComputer = canBeThisComputer();
    mDebug() << "This computer:" << Hardware::instance().report();
    pick();

    qmlRegisterUncreatableType<Release>("MediaWriter", 1, 0, "Release", "");
    qmlRegisterUncreatableType<ReleaseVersion>("MediaWriter", 1, 0, "Version", "");
    qmlRegisterUncreatableType<ReleaseVariant>("MediaWriter", 1, 0, "Variant", "");
    qmlRegisterUncreatableType<ReleaseArchitecture>("MediaWriter", 1, 0, "Architecture", "");
    qmlRegisterUncreatableType<Progress>("MediaWriter", 1, 0, "Progress", "");

    connect(this, SIGNAL(selectedChanged()), this, SLOT(variantChangedFilter()));
    QTimer::singleShot(0, this, SLOT(fetchReleases()));
}

bool ReleaseManager::filterAcceptsRow(int source_row, const QModelIndex &source_parent) const
{
    Q_UNUSED(source_parent)
    return !get(source_row)->isLocal();
}

Release *ReleaseManager::get(int index) const
{
    return m_sourceModel->get(index);
}

/*
 * MC OS's builds publish EDITION-ARCH.json next to the images. An edition that isn't out yet has none,
 * so it shows up here by itself once there is one.
 */
void ReleaseManager::fetchReleases()
{
    if (m_pending > 0)
        return;

    for (int i = 0; i < m_sourceModel->rowCount(); i++) {
        Release *r = get(i);
        if (r->isLocal())
            continue;
        r->startCheck();
        for (const QString &arch : {u"x86_64"_s, u"aarch64"_s}) {
            m_pending++;
            auto reply = DownloadManager::instance()->get(QUrl(QString("%1/%2-%3.json").arg(options.releasesUrl, r->subvariant(), arch)));
            // (no answer at all also has to end, otherwise it would say "Checking" forever)
            QTimer::singleShot(20000, reply, &QNetworkReply::abort);
            connect(reply, &QNetworkReply::finished, this, [this, r, arch, reply]() {
                reply->deleteLater();
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (reply->error() == QNetworkReply::NoError) {
                    if (!r->updateImage(arch, QJsonDocument::fromJson(reply->readAll()).object()))
                        r->checkFailed();
                } else if (status != 404) {
                    mWarning() << "Couldn't check" << reply->url() << ":" << reply->errorString();
                    r->checkFailed();
                }
                r->checkAnswered();
                pick();
                if (--m_pending == 0) {
                    Q_EMIT beingUpdatedChanged();
                    for (int j = 0; j < m_sourceModel->rowCount(); j++) {
                        if (get(j)->state() == Release::UNREACHABLE) {
                            QTimer::singleShot(10000, this, &ReleaseManager::fetchReleases);
                            break;
                        }
                    }
                }
            });
        }
    }
    Q_EMIT beingUpdatedChanged();
}

void ReleaseManager::variantChangedFilter()
{
    // TODO here we could add some filters to help signal/slot performance
    // TODO otherwise this can just go away and connections can be directly to the signal
    Q_EMIT variantChanged();
}

bool ReleaseManager::beingUpdated() const
{
    return m_pending > 0;
}

void ReleaseManager::selectLocalFile(const QString &path)
{
    mDebug() << this->metaObject()->className() << "Setting local file to" << path;
    for (int i = 0; i < m_sourceModel->rowCount(); i++) {
        Release *r = m_sourceModel->get(i);
        if (r->source() == Release::LOCAL) {
            r->setLocalFile(path);
            setSelectedIndex(i);
            Q_EMIT localFileChanged();
        }
    }
}

ReleaseVariant *ReleaseManager::localFile() const
{
    for (int i = 0; i < m_sourceModel->rowCount(); i++) {
        Release *r = m_sourceModel->get(i);
        if (r->source() == Release::LOCAL) {
            return r->selectedVersion()->selectedVariant();
        }
    }

    return nullptr;
}

Release *ReleaseManager::selected() const
{
    if (m_selectedIndex >= 0 && m_selectedIndex < m_sourceModel->rowCount())
        return m_sourceModel->get(m_selectedIndex);
    return nullptr;
}

int ReleaseManager::selectedIndex() const
{
    return m_selectedIndex;
}

void ReleaseManager::setSelectedIndex(int o)
{
    if (m_selectedIndex != o) {
        m_selectedIndex = o;
        Q_EMIT selectedChanged();
    }
}

ReleaseVariant *ReleaseManager::variant()
{
    if (selected()) {
        if (selected()->selectedVersion()) {
            if (selected()->selectedVersion()->selectedVariant()) {
                return selected()->selectedVersion()->selectedVariant();
            }
        }
    }
    return nullptr;
}

bool ReleaseManager::canBeThisComputer() const
{
    return Hardware::instance().supported();
}

bool ReleaseManager::forThisComputer() const
{
    return m_forThisComputer;
}

void ReleaseManager::setForThisComputer(bool o)
{
    if (m_forThisComputer != o) {
        m_forThisComputer = o;
        pickAgain();
    }
}

QString ReleaseManager::wantedArchitecture() const
{
    return m_forThisComputer ? Hardware::instance().architecture() : u"x86_64"_s;
}

Release *ReleaseManager::bestEdition() const
{
    const QString edition = m_forThisComputer ? Hardware::instance().edition() : u"debian"_s;
    for (int i = 0; i < m_sourceModel->rowCount(); i++) {
        if (get(i)->subvariant() == edition)
            return get(i);
    }
    return get(0);
}

QString ReleaseManager::advice() const
{
    if (!m_forThisComputer)
        return tr("Debian MCOS fits most computers. Take Fedora MCOS if the other one has an NVIDIA GTX 900 or GTX 10 graphics card, or an ARM processor. They all need UEFI, which computers have since about 2012.");

    const Hardware &hardware = Hardware::instance();
    const Release *best = bestEdition();
    QString ret = tr("Best for this computer: %1. %2").arg(best->name(), hardware.reason());
    if (best->state() == Release::NOT_OUT && selected() != best && selected()->state() == Release::AVAILABLE)
        ret += u' ' + tr("It isn't out yet, %1 works too.").arg(selected()->name());
    if (!hardware.startProblem().isEmpty())
        ret += "\n\n"_L1 + hardware.startProblem();
    return ret;
}

QString ReleaseManager::problemWith(Release *release) const
{
    if (!m_forThisComputer || !release)
        return QString();
    if (release->state() == Release::AVAILABLE && !release->hasArchitecture(wantedArchitecture()))
        return tr("Won't work on this computer: it's for a different kind of processor.");
    if (release->subvariant() == "secure"_L1)
        return Hardware::instance().secureProblem();
    return QString();
}

void ReleaseManager::choose(int index)
{
    m_userChose = true;
    setSelectedIndex(index);
    Q_EMIT pickChanged();
}

void ReleaseManager::pickAgain()
{
    m_userChose = false;
    setSelectedIndex(bestEdition()->index());
    pick();
}

// Selects the edition that fits best, or while that one isn't out the other one if it works too.
// (Secure MCOS is never picked by itself: it's slower and for people who know they want it.)
void ReleaseManager::pick()
{
    if (!m_userChose && !selected()->isLocal()) {
        const QString architecture = wantedArchitecture();
        Release *best = bestEdition();
        if (best->state() != Release::CHECKING && !best->hasArchitecture(architecture)) {
            for (int i = 0; i < m_sourceModel->rowCount(); i++) {
                Release *r = get(i);
                if (!r->isLocal() && r->subvariant() != "secure"_L1 && r->hasArchitecture(architecture)) {
                    best = r;
                    break;
                }
            }
        }
        setSelectedIndex(best->index());
        for (int i = 0; i < m_sourceModel->rowCount(); i++) {
            if (!get(i)->isLocal())
                get(i)->selectArchitecture(architecture);
        }
    }
    Q_EMIT pickChanged();
}

QVariant ReleaseListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    Q_UNUSED(section);
    Q_UNUSED(orientation);

    if (role == ReleaseRole)
        return "release";
    if (role == SourceIndexRole)
        return "sourceIndex";
    if (role == Qt::DisplayRole)
        return "name";

    return QVariant();
}

QHash<int, QByteArray> ReleaseListModel::roleNames() const
{
    QHash<int, QByteArray> ret;
    ret.insert(ReleaseRole, "release");
    ret.insert(SourceIndexRole, "sourceIndex");
    ret.insert(Qt::DisplayRole, "name");
    return ret;
}

int ReleaseListModel::rowCount(const QModelIndex &parent) const
{
    Q_UNUSED(parent)
    return m_releases.count();
}

QVariant ReleaseListModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid())
        return QVariant();

    if (role == ReleaseRole)
        return QVariant::fromValue(m_releases[index.row()]);
    else if (role == SourceIndexRole)
        return QVariant::fromValue(QString::number(index.row()));
    else if (role == Qt::DisplayRole)
        return m_releases[index.row()]->name();

    return QVariant();
}

ReleaseListModel::ReleaseListModel(ReleaseManager *parent)
    : QAbstractListModel(parent)
{
    QFile metadata(":/metadata.json");
    if (!metadata.open(QIODevice::ReadOnly)) {
        return;
    }

    Release *custom = nullptr;

    auto doc = QJsonDocument::fromJson(metadata.readAll());
    for (auto i : doc.array()) {
        QJsonObject obj = i.toObject();
        QString subvariant = obj["subvariant"].toString();
        QString sourceString = obj["category"].toString();
        Release::Source source = sourceString == "product" ? Release::PRODUCT : Release::OTHER;
        QString name = obj["name"].toString();
        QString summary = obj["summary"].toString();
        QStringList description;
        for (auto j : obj["description"].toArray()) {
            description.append(j.toString());
        }
        QStringList screenshots;
        for (auto j : obj["screenshots"].toArray()) {
            screenshots.append(j.toString());
        }
        QString icon = "qrc:/logos/placeholder";
        if (obj.contains("icon"))
            icon = obj["icon"].toString();

        m_releases.append(new Release(manager(), m_releases.count(), name, summary, description, subvariant, source, icon, screenshots));
    }

    custom = new Release(manager(),
                         m_releases.count(),
                         tr("Custom image"),
                         QT_TRANSLATE_NOOP("Release", "Pick a file from your drive(s)"),
                         {QT_TRANSLATE_NOOP("Release", "<p>Here you can choose a OS image from your hard drive to be written to your flash disk</p><p>Currently it is only supported to write raw disk images (.iso or .bin)</p>")},
                         "Other"_L1,
                         Release::LOCAL,
                         "qrc:/logos/folder",
                         {});
    m_releases.append(custom);

    ReleaseVersion *customVersion = new ReleaseVersion(custom, 0);
    custom->addVersion(customVersion);
    customVersion->addVariant(new ReleaseVariant(customVersion, ReleaseArchitecture::fromId(ReleaseArchitecture::X86_64)));
}

ReleaseManager *ReleaseListModel::manager()
{
    return qobject_cast<ReleaseManager *>(parent());
}

Release *ReleaseListModel::get(int index)
{
    if (index >= 0 && index < m_releases.count())
        return m_releases[index];
    return nullptr;
}

int Release::index() const
{
    return m_index;
}

Release::Release(ReleaseManager *parent, int index, const QString &name, const QString &summary, const QStringList &description, const QString &subvariant, Release::Source source, const QString &icon, const QStringList &screenshots)
    : QObject(parent)
    , m_index(index)
    , m_name(name)
    , m_summary(summary)
    , m_description(description)
    , m_subvariant(subvariant)
    , m_source(source)
    , m_icon(icon)
    , m_screenshots(screenshots)
{
    connect(this, SIGNAL(selectedVersionChanged()), parent, SLOT(variantChangedFilter()));
}

void Release::setLocalFile(const QString &path)
{
    if (m_source != LOCAL)
        return;
    QFileInfo info(QUrl(path).toLocalFile());

    // We might use an empty path to just reset local file
    if (!info.exists() && !path.isEmpty()) {
        mCritical() << path << "doesn't exist";
        return;
    }

    if (m_versions.count() == 1) {
        m_versions.first()->deleteLater();
        m_versions.removeFirst();
    }

    m_versions.append(new ReleaseVersion(this, QUrl(path).toLocalFile(), info.size()));
    Q_EMIT versionsChanged();
    Q_EMIT selectedVersionChanged();
}

// Takes over what EDITION-ARCH.json says; false if it makes no sense
bool Release::updateImage(const QString &architecture, const QJsonObject &image)
{
    const QString file = QFileInfo(image["file"].toString()).fileName();
    const QString sha256 = image["sha256"].toString().trimmed().toLower();
    const qint64 size = image["size"].toInteger();
    QList<DownloadPart> parts;
    qint64 total = 0;
    for (const auto &i : image["parts"].toArray()) {
        const QJsonObject part = i.toObject();
        parts.append({QUrl(part["url"].toString()), part["size"].toInteger()});
        total += parts.last().size;
        if (!parts.last().url.isValid() || parts.last().size <= 0)
            return false;
    }
    if (file.isEmpty() || sha256.length() != 64 || parts.isEmpty() || total != size) {
        mWarning() << "Unusable description of" << name() << architecture;
        return false;
    }

    if (m_versions.isEmpty())
        addVersion(new ReleaseVersion(this, 0));
    ReleaseVersion *version = m_versions.first();
    ReleaseArchitecture *arch = ReleaseArchitecture::fromAbbreviation(architecture);
    ReleaseVariant *variant = nullptr;
    for (auto i : version->variantList()) {
        if (i->arch() == arch)
            variant = i;
    }
    if (!variant) {
        variant = new ReleaseVariant(version, arch);
        version->addVariant(variant);
    }
    variant->updateImage(image["version"].toString(), file, sha256, size, parts);
    return true;
}

bool Release::hasArchitecture(const QString &architecture) const
{
    if (!m_versions.isEmpty()) {
        for (auto i : m_versions.first()->variantList()) {
            if (i->arch() == ReleaseArchitecture::fromAbbreviation(architecture))
                return true;
        }
    }
    return false;
}

void Release::selectArchitecture(const QString &architecture)
{
    if (m_versions.isEmpty())
        return;
    const auto variants = m_versions.first()->variantList();
    for (int i = 0; i < variants.count(); i++) {
        if (variants[i]->arch() == ReleaseArchitecture::fromAbbreviation(architecture))
            m_versions.first()->setSelectedVariantIndex(i);
    }
}

Release::State Release::state() const
{
    if (!m_versions.isEmpty())
        return AVAILABLE;
    if (m_checksLeft > 0)
        return CHECKING;
    return m_checkFailed ? UNREACHABLE : NOT_OUT;
}

void Release::startCheck()
{
    m_checksLeft = 2;
    m_checkFailed = false;
    Q_EMIT stateChanged();
}

void Release::checkFailed()
{
    m_checkFailed = true;
}

void Release::checkAnswered()
{
    m_checksLeft--;
    Q_EMIT stateChanged();
}

ReleaseManager *Release::manager()
{
    return qobject_cast<ReleaseManager *>(parent());
}

QString Release::name() const
{
    return m_name;
}

QString Release::summary() const
{
    return tr(m_summary.toUtf8());
}

QString Release::description() const
{
    QString result;
    for (auto i : m_description) {
        // there is a %(rel)s formatting string in the translation texts, get rid of that
        // get rid of in-translation break tags too
        result.append(tr(i.toUtf8()).replace("\%(rel)s ", "").replace("<br />", ""));
    }
    return result;
}

QString Release::subvariant() const
{
    return m_subvariant;
}

Release::Source Release::source() const
{
    return m_source;
}

bool Release::isLocal() const
{
    return m_source == Release::LOCAL;
}

QString Release::icon() const
{
    return m_icon;
}

QStringList Release::screenshots() const
{
    return m_screenshots;
}

QString Release::prerelease() const
{
    if (m_versions.empty() || m_versions.first()->status() == ReleaseVersion::FINAL)
        return "";
    return m_versions.first()->name();
}

QQmlListProperty<ReleaseVersion> Release::versions()
{
    return QQmlListProperty<ReleaseVersion>(this, &m_versions);
}

QList<ReleaseVersion *> Release::versionList() const
{
    return m_versions;
}

QStringList Release::versionNames() const
{
    QStringList ret;
    for (auto i : m_versions) {
        ret.append(i->name());
    }
    return ret;
}

void Release::addVersion(ReleaseVersion *version)
{
    for (int i = 0; i < m_versions.count(); i++) {
        if (m_versions[i]->number() < version->number()) {
            m_versions.insert(i, version);
            Q_EMIT versionsChanged();
            if (version->status() != ReleaseVersion::FINAL && m_selectedVersion >= i) {
                m_selectedVersion++;
            }
            Q_EMIT selectedVersionChanged();
            return;
        }
    }
    m_versions.append(version);
    Q_EMIT versionsChanged();
    Q_EMIT selectedVersionChanged();
}

void Release::removeVersion(ReleaseVersion *version)
{
    int idx = m_versions.indexOf(version);
    if (!version || idx < 0)
        return;

    if (m_selectedVersion == idx) {
        m_selectedVersion = 0;
        Q_EMIT selectedVersionChanged();
    }
    m_versions.removeAt(idx);
    version->deleteLater();
    Q_EMIT versionsChanged();
}

ReleaseVersion *Release::selectedVersion() const
{
    if (m_selectedVersion >= 0 && m_selectedVersion < m_versions.count())
        return m_versions[m_selectedVersion];
    return nullptr;
}

int Release::selectedVersionIndex() const
{
    return m_selectedVersion;
}

void Release::setSelectedVersionIndex(int o)
{
    if (m_selectedVersion != o && m_selectedVersion >= 0 && m_selectedVersion < m_versions.count()) {
        m_selectedVersion = o;
        Q_EMIT selectedVersionChanged();
    }
}

ReleaseVersion::ReleaseVersion(Release *parent, int number, ReleaseVersion::Status status, QDateTime releaseDate)
    : QObject(parent)
    , m_number(number)
    , m_status(status)
    , m_releaseDate(releaseDate)
{
    if (status != FINAL)
        Q_EMIT parent->prereleaseChanged();
    connect(this, SIGNAL(selectedVariantChanged()), parent->manager(), SLOT(variantChangedFilter()));
}

ReleaseVersion::ReleaseVersion(Release *parent, const QString &file, int64_t size)
    : QObject(parent)
    , m_variants({new ReleaseVariant(this, file, size)})
{
    connect(this, SIGNAL(selectedVariantChanged()), parent->manager(), SLOT(variantChangedFilter()));
}

Release *ReleaseVersion::release()
{
    return qobject_cast<Release *>(parent());
}

const Release *ReleaseVersion::release() const
{
    return qobject_cast<const Release *>(parent());
}

int ReleaseVersion::number() const
{
    return m_number;
}

QString ReleaseVersion::name() const
{
    switch (m_status) {
    case ALPHA:
        return tr("%1 Alpha").arg(m_number);
    case BETA:
        return tr("%1 Beta").arg(m_number);
    case RELEASE_CANDIDATE:
        return tr("%1 Release Candidate").arg(m_number);
    default:
        return QString("%1").arg(m_number);
    }
}

ReleaseVariant *ReleaseVersion::selectedVariant() const
{
    if (m_selectedVariant >= 0 && m_selectedVariant < m_variants.count())
        return m_variants[m_selectedVariant];
    return nullptr;
}

int ReleaseVersion::selectedVariantIndex() const
{
    return m_selectedVariant;
}

void ReleaseVersion::setSelectedVariantIndex(int o)
{
    if (m_selectedVariant != o && m_selectedVariant >= 0 && m_selectedVariant < m_variants.count()) {
        m_selectedVariant = o;
        Q_EMIT selectedVariantChanged();
    }
}

ReleaseVersion::Status ReleaseVersion::status() const
{
    return m_status;
}

QDateTime ReleaseVersion::releaseDate() const
{
    return m_releaseDate;
}

void ReleaseVersion::addVariant(ReleaseVariant *v)
{
    // in the order of ReleaseArchitecture::Id, whichever answer came first
    int i = 0;
    while (i < m_variants.count() && m_variants[i]->arch() < v->arch())
        i++;
    m_variants.insert(i, v);
    Q_EMIT variantsChanged();
    Q_EMIT selectedVariantChanged();
}

QQmlListProperty<ReleaseVariant> ReleaseVersion::variants()
{
#if (QT_VERSION >= QT_VERSION_CHECK(5, 15, 0))
    return QQmlListProperty<ReleaseVariant>(this, &m_variants);
#else
    return QQmlListProperty<ReleaseVariant>(this, m_variants);
#endif
}

QList<ReleaseVariant *> ReleaseVersion::variantList() const
{
    return m_variants;
}

ReleaseVariant::ReleaseVariant(ReleaseVersion *parent, ReleaseArchitecture *arch)
    : QObject(parent)
    , m_arch(arch)
{
    connect(this, &ReleaseVariant::sizeChanged, this, &ReleaseVariant::realSizeChanged);
}

ReleaseVariant::ReleaseVariant(ReleaseVersion *parent, const QString &file, int64_t size)
    : QObject(parent)
    , m_iso(file)
    , m_arch(ReleaseArchitecture::fromId(ReleaseArchitecture::X86_64))
    , m_size(size)
{
    connect(this, &ReleaseVariant::sizeChanged, this, &ReleaseVariant::realSizeChanged);
    m_status = READY;
}

void ReleaseVariant::updateImage(const QString &version, const QString &file, const QString &sha256, qint64 size, const QList<DownloadPart> &parts)
{
    // not under the feet of a download or a drive that's being written
    if (m_status == DOWNLOADING || m_status == DOWNLOAD_VERIFYING || m_status == WRITING || m_status == WRITE_VERIFYING)
        return;
    if (m_shaHash != sha256) {
        m_iso = QString();
        m_status = PREPARING;
        Q_EMIT isoChanged();
        Q_EMIT statusChanged();
    }
    m_build = version;
    m_file = file;
    m_shaHash = sha256;
    m_size = size;
    m_parts = parts;
    Q_EMIT imageChanged();
    Q_EMIT sizeChanged();
}

ReleaseVersion *ReleaseVariant::releaseVersion()
{
    return qobject_cast<ReleaseVersion *>(parent());
}

const ReleaseVersion *ReleaseVariant::releaseVersion() const
{
    return qobject_cast<const ReleaseVersion *>(parent());
}

Release *ReleaseVariant::release()
{
    return releaseVersion()->release();
}

const Release *ReleaseVariant::release() const
{
    return releaseVersion()->release();
}

ReleaseArchitecture *ReleaseVariant::arch() const
{
    return m_arch;
}

QString ReleaseVariant::name() const
{
    return m_arch->description();
}

QString ReleaseVariant::fullName()
{
    if (release()->isLocal())
        return QFileInfo(iso()).fileName();
    else
        return release()->name();
}

QString ReleaseVariant::build() const
{
    return m_build;
}

bool ReleaseVariant::isDownloaded() const
{
    return DownloadManager::instance()->isDownloaded(m_file, m_size);
}

QString ReleaseVariant::shaHash() const
{
    return m_shaHash;
}

QString ReleaseVariant::iso() const
{
    return m_iso;
}

QString ReleaseVariant::temporaryPath() const
{
    return m_temporaryIso;
}

qreal ReleaseVariant::size() const
{
    return m_size;
}

qreal ReleaseVariant::realSize() const
{
    if (m_realSize <= 0)
        return m_size;
    return m_realSize;
}

Progress *ReleaseVariant::progress()
{
    if (!m_progress)
        m_progress = new Progress(this, 0.0, size());

    return m_progress;
}

void ReleaseVariant::setRealSize(qint64 o)
{
    if (m_realSize != o) {
        m_realSize = o;
        Q_EMIT realSizeChanged();
    }
}

ReleaseVariant::Status ReleaseVariant::status() const
{
    if (m_status == READY && DriveManager::instance()->isBackendBroken())
        return WRITING_NOT_POSSIBLE;
    return m_status;
}

QString ReleaseVariant::statusString() const
{
    return m_statusStrings[status()];
}

void ReleaseVariant::onFileDownloaded(const QString &path, const QString &hash)
{
    m_temporaryIso = QString();

    if (m_progress)
        m_progress->setValue(size());
    setStatus(DOWNLOAD_VERIFYING);
    m_progress->setValue(0.0, 1.0);

    if (shaHash() != hash) {
        mWarning() << "Computed SHA256 hash of" << path << " - " << hash << "does not match expected" << shaHash();
        QFile::remove(path); // otherwise the next try would continue from it
        setErrorString(tr("The downloaded image is corrupted. Please try again."));
        setStatus(FAILED_DOWNLOAD);
        return;
    }
    mDebug() << this->metaObject()->className() << "SHA256 check passed";

    qApp->eventDispatcher()->processEvents(QEventLoop::AllEvents);

    int checkResult = mediaCheckFile(QDir::toNativeSeparators(path).toLocal8Bit(), &ReleaseVariant::staticOnMediaCheckAdvanced, this);
    if (checkResult == ISOMD5SUM_CHECK_FAILED) {
        mWarning() << "Internal MD5 media check of" << path << "failed with status" << checkResult;
        QFile::remove(path);
        setErrorString(tr("The downloaded image is corrupted"));
        setStatus(FAILED_DOWNLOAD);
        return;
    } else if (checkResult == ISOMD5SUM_FILE_NOT_FOUND) {
        setErrorString(tr("The downloaded file is not readable."));
        setStatus(FAILED_DOWNLOAD);
        return;
    } else {
        mDebug() << this->metaObject()->className() << "MD5 check passed";
        QString finalFilename(path);
        finalFilename = finalFilename.replace(QRegularExpression("[.]part$"), "");

        if (finalFilename != path) {
            mDebug() << this->metaObject()->className() << "Renaming from" << path << "to" << finalFilename;
            QFile::remove(finalFilename); // (an incomplete one)
            if (!QFile::rename(path, finalFilename)) {
                setErrorString(tr("Unable to rename the temporary file."));
                setStatus(FAILED_DOWNLOAD);
                return;
            }
        }

        m_iso = finalFilename;
        Q_EMIT isoChanged();

        mDebug() << this->metaObject()->className() << "Image is ready";
        setStatus(READY);

        if (QFile(m_iso).size() != m_size) {
            m_size = QFile(m_iso).size();
            Q_EMIT sizeChanged();
        }
    }
}

void ReleaseVariant::onDownloadError(const QString &message)
{
    setErrorString(message);
    setStatus(FAILED_DOWNLOAD);
}

int ReleaseVariant::staticOnMediaCheckAdvanced(void *data, long long offset, long long total)
{
    ReleaseVariant *v = static_cast<ReleaseVariant *>(data);
    return v->onMediaCheckAdvanced(offset, total);
}

int ReleaseVariant::onMediaCheckAdvanced(long long offset, long long total)
{
    qApp->eventDispatcher()->processEvents(QEventLoop::AllEvents);
    m_progress->setValue(offset, total);
    return 0;
}

void ReleaseVariant::download()
{
    if (m_parts.isEmpty() && !iso().isEmpty()) {
        setStatus(READY);
    } else {
        resetStatus();
        setStatus(DOWNLOADING);
        if (m_size)
            progress()->setTo(m_size);
        QString ret = DownloadManager::instance()->downloadFile(this, m_parts, m_file, progress());
        if (!ret.endsWith(".part")) {
            m_temporaryIso = QString();
            m_iso = ret;
            Q_EMIT isoChanged();

            mDebug() << this->metaObject()->className() << m_iso << "is already downloaded";
            setStatus(READY);

            if (QFile(m_iso).size() != m_size) {
                m_size = QFile(m_iso).size();
                Q_EMIT sizeChanged();
            }
        } else {
            m_temporaryIso = ret;
        }
    }
}

void ReleaseVariant::resetStatus()
{
    if (!m_iso.isEmpty()) {
        setStatus(READY);
    } else {
        setStatus(PREPARING);
        if (m_progress)
            m_progress->setValue(0.0);
    }
    setErrorString(QString());
    Q_EMIT statusChanged();
}

bool ReleaseVariant::erase()
{
    if (QFile(m_iso).remove()) {
        mDebug() << this->metaObject()->className() << "Deleted" << m_iso;
        m_iso = QString();
        Q_EMIT isoChanged();
        return true;
    } else {
        mWarning() << this->metaObject()->className() << "An attempt to delete" << m_iso << "failed!";
        return false;
    }
}

void ReleaseVariant::setStatus(Status s)
{
    if (m_status != s) {
        m_status = s;
        Q_EMIT statusChanged();
    }
}

QString ReleaseVariant::errorString() const
{
    return m_error;
}

void ReleaseVariant::setErrorString(const QString &o)
{
    if (m_error != o) {
        m_error = o;
        Q_EMIT errorStringChanged();
    }
}

ReleaseArchitecture ReleaseArchitecture::m_all[] = {
    {{"x86_64"}, QT_TR_NOOP("Intel or AMD (almost every PC)"), QT_TR_NOOP("ISO format image for Intel, AMD and other compatible PCs (64-bit)")},
    {{"x86", "i386", "i686"}, QT_TR_NOOP("Intel/AMD 32bit"), QT_TR_NOOP("ISO format image for Intel, AMD and other compatible PCs (32-bit)")},
    {{"armv7hl", "armhfp"}, QT_TR_NOOP("ARM v7"), QT_TR_NOOP("LZMA-compressed raw image for ARM v7-A machines like the Raspberry Pi 2 and 3")},
    {{"aarch64"}, QT_TR_NOOP("ARM (64-bit)"), QT_TR_NOOP("ISO format image for 64-bit ARM computers")},
};

ReleaseArchitecture::ReleaseArchitecture(const QStringList &abbreviation, const char *description, const char *details)
    : m_abbreviation(abbreviation)
    , m_description(description)
    , m_details(details)
{
}

ReleaseArchitecture *ReleaseArchitecture::fromId(ReleaseArchitecture::Id id)
{
    if (id >= 0 && id < _ARCHCOUNT)
        return &m_all[id];
    return nullptr;
}

ReleaseArchitecture *ReleaseArchitecture::fromAbbreviation(const QString &abbr)
{
    for (int i = 0; i < _ARCHCOUNT; i++) {
        if (m_all[i].abbreviation().contains(abbr, Qt::CaseInsensitive))
            return &m_all[i];
    }
    return nullptr;
}

bool ReleaseArchitecture::isKnown(const QString &abbr)
{
    for (int i = 0; i < _ARCHCOUNT; i++) {
        if (m_all[i].abbreviation().contains(abbr, Qt::CaseInsensitive))
            return true;
    }
    return false;
}

QList<ReleaseArchitecture *> ReleaseArchitecture::listAll()
{
    QList<ReleaseArchitecture *> ret;
    for (int i = 0; i < _ARCHCOUNT; i++) {
        ret.append(&m_all[i]);
    }
    return ret;
}

QStringList ReleaseArchitecture::listAllDescriptions()
{
    QStringList ret;
    for (int i = 0; i < _ARCHCOUNT; i++) {
        ret.append(m_all[i].description());
    }
    return ret;
}

QStringList ReleaseArchitecture::abbreviation() const
{
    return m_abbreviation;
}

QString ReleaseArchitecture::description() const
{
    return tr(m_description);
}

QString ReleaseArchitecture::details() const
{
    return tr(m_details);
}

int ReleaseArchitecture::index() const
{
    return this - m_all;
}

ReleaseArchitecture::Id ReleaseArchitecture::id() const
{
    return (Id)index();
}
