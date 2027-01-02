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

#ifndef HARDWARE_H
#define HARDWARE_H

#include <QCoreApplication>
#include <QList>
#include <QString>

/**
 * @brief What this computer has, and which edition of MC OS fits it best
 *
 * Only looked at here, nothing of it leaves the computer.
 */
class Hardware
{
    Q_DECLARE_TR_FUNCTIONS(Hardware)
public:
    enum Answer { Unknown, No, Yes };
    struct Graphics {
        uint vendor{0};
        uint device{0};
        QString name{}; // as people know it, "GeForce RTX 5050"; can be empty
    };

    static const Hardware &instance();

    // false on a Mac: MC OS is for another computer then
    bool supported() const;
    // as in the names of the images: x86_64 or aarch64
    QString architecture() const;

    // the edition that fits best ("debian" or "fedora") and why
    QString edition() const;
    QString reason() const;
    // what has to be changed before any edition starts here; empty if nothing
    QString startProblem() const;
    // why Secure MCOS won't work well here; empty if it should
    QString secureProblem() const;

    QString report() const;

private:
    Hardware();
    void detect();
    const Graphics *graphics(uint vendor) const;
    static QString graphicsName(const Graphics &g);

    QString m_architecture{};
    QList<Graphics> m_graphics{};
    Answer m_uefi{Unknown};
    Answer m_virtualization{Unknown};
    qint64 m_memory{0};
};

#endif // HARDWARE_H
