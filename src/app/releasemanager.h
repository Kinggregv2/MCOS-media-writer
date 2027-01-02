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

#ifndef RELEASEMANAGER_H
#define RELEASEMANAGER_H

#include <QAbstractListModel>
#include <QQmlListProperty>
#include <QSortFilterProxyModel>

#include <QDateTime>

#include "downloadmanager.h"

class ReleaseManager;
class ReleaseListModel;
class Release;
class ReleaseVersion;
class ReleaseVariant;
class ReleaseArchitecture;

/*
 * Architecture - singleton (x86, x86_64, etc)
 *
 * Release -> Version -> Variant
 *
 * Variant can be downloaded.
 * Variant can be written to a drive - that's handled by the target drive object itself.
 *
 * There should be no platform-dependent code in this file nor in potential child classes.
 */

/**
 * @brief The ReleaseManager class
 *
 * The main entry point to the editions of MC OS that can be downloaded, and to the picked image file.
 *
 * As a model it lists the editions only, see @ref ReleaseListModel for everything.
 *
 * @property beingUpdated is true while it's checking which images there are
 * @property selected the currently selected release
 * @property selectedIndex the index of the currently selected release
 * @property forThisComputer whether MC OS is meant for the computer this runs on, whose hardware then decides
 * @property advice which edition fits best and why
 */
class ReleaseManager : public QSortFilterProxyModel
{
    Q_OBJECT
    Q_PROPERTY(bool beingUpdated READ beingUpdated NOTIFY beingUpdatedChanged)

    Q_PROPERTY(Release *selected READ selected NOTIFY selectedChanged)
    Q_PROPERTY(int selectedIndex READ selectedIndex WRITE setSelectedIndex NOTIFY selectedChanged)

    Q_PROPERTY(bool canBeThisComputer READ canBeThisComputer CONSTANT)
    Q_PROPERTY(bool forThisComputer READ forThisComputer WRITE setForThisComputer NOTIFY pickChanged)
    Q_PROPERTY(QString advice READ advice NOTIFY pickChanged)

    Q_PROPERTY(ReleaseVariant *variant READ variant NOTIFY variantChanged)
    Q_PROPERTY(ReleaseVariant *localFile READ localFile NOTIFY localFileChanged)
public:
    explicit ReleaseManager(QObject *parent = 0);
    bool filterAcceptsRow(int source_row, const QModelIndex &source_parent) const override;

    Q_INVOKABLE Release *get(int index) const;

    bool beingUpdated() const;

    Q_INVOKABLE void selectLocalFile(const QString &path = QString());
    ReleaseVariant *localFile() const;

    Release *selected() const;
    int selectedIndex() const;
    void setSelectedIndex(int o);

    ReleaseVariant *variant();

    bool canBeThisComputer() const;
    bool forThisComputer() const;
    void setForThisComputer(bool o);
    QString advice() const;
    // why this edition won't work well on the computer it's for; empty if it should
    Q_INVOKABLE QString problemWith(Release *release) const;

    // the user's own choice, which is left alone from then on
    Q_INVOKABLE void choose(int index);
    Q_INVOKABLE void pickAgain();

public Q_SLOTS:
    void fetchReleases();
    void variantChangedFilter();

Q_SIGNALS:
    void beingUpdatedChanged();
    void selectedChanged();
    void variantChanged();
    void localFileChanged();
    void pickChanged();

private:
    void pick();
    Release *bestEdition() const;
    QString wantedArchitecture() const;

    ReleaseListModel *m_sourceModel{nullptr};
    int m_selectedIndex{0};
    int m_pending{0}; // answers still to come
    bool m_forThisComputer{true};
    bool m_userChose{false};
};

/**
 * @brief The ReleaseListModel class
 *
 * The list model containing all available releases without filtering.
 */
class ReleaseListModel : public QAbstractListModel
{
    Q_OBJECT
public:
    enum ItemRole { ReleaseRole = Qt::UserRole + 1, SourceIndexRole };
    Q_ENUMS(ItemRole)

    explicit ReleaseListModel(ReleaseManager *parent = 0);
    ReleaseManager *manager();

    Q_INVOKABLE Release *get(int index);

    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;

private:
    QList<Release *> m_releases{};
};

/**
 * @brief The Release class
 *
 * The class representing a fedora flavor, like for example Workstation or KDE Plasma Desktop spin.
 *
 * It can have multiple versions.
 *
 * @property index the index in the list
 * @property name the name of the release, like "Fedora Workstation"
 * @property summary the summary describing the release - displayed on the main screen
 * @property description the extensive description of the release - displayed on the detail screen
 * @property source one of the sources listed in the @ref Source enum
 * @property isLocal true if @ref source is @ref Source::LOCAL
 * @property state whether there is an image of it to download
 * @property icon path of the icon of this release
 * @property screenshots a list of paths to screenshots (typically HTTP URLs)
 * @property prerelease true if the release contains a prerelease version of a future version
 * @property versions a list of available versions of the @ref ReleaseVersion class
 * @property versionNames a list of the names of the available versions
 * @property version the currently selected @ref ReleaseVersion
 * @property versionIndex the index of the currently selected @ref ReleaseVersion
 */
class Release : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int index READ index CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)
    Q_PROPERTY(QString summary READ summary CONSTANT)
    Q_PROPERTY(QString description READ description CONSTANT)

    Q_PROPERTY(Source source READ source CONSTANT)
    Q_PROPERTY(bool isLocal READ isLocal CONSTANT)
    Q_PROPERTY(State state READ state NOTIFY stateChanged)

    Q_PROPERTY(QString icon READ icon CONSTANT)
    Q_PROPERTY(QStringList screenshots READ screenshots CONSTANT)

    Q_PROPERTY(QString prerelease READ prerelease NOTIFY prereleaseChanged)

    Q_PROPERTY(QQmlListProperty<ReleaseVersion> versions READ versions NOTIFY versionsChanged)
    Q_PROPERTY(QStringList versionNames READ versionNames NOTIFY versionsChanged)
    Q_PROPERTY(ReleaseVersion *version READ selectedVersion NOTIFY selectedVersionChanged)
    Q_PROPERTY(int versionIndex READ selectedVersionIndex WRITE setSelectedVersionIndex NOTIFY selectedVersionChanged)
public:
    enum Source { PRODUCT, LOCAL, OTHER };
    Q_ENUMS(Source)
    enum State { CHECKING, AVAILABLE, NOT_OUT, UNREACHABLE };
    Q_ENUMS(State)

    Release(ReleaseManager *parent, int index, const QString &name, const QString &summary, const QStringList &description, const QString &subvariant, Release::Source source, const QString &icon, const QStringList &screenshots);
    void setLocalFile(const QString &path);
    bool updateImage(const QString &architecture, const QJsonObject &image);
    bool hasArchitecture(const QString &architecture) const;
    void selectArchitecture(const QString &architecture);
    State state() const;
    void startCheck();
    void checkFailed();
    void checkAnswered();
    ReleaseManager *manager();

    int index() const;
    QString name() const;
    QString summary() const;
    QString description() const;
    QString subvariant() const;
    Release::Source source() const;
    bool isLocal() const;
    QString icon() const;
    QStringList screenshots() const;
    QString prerelease() const;

    void addVersion(ReleaseVersion *version);
    void removeVersion(ReleaseVersion *version);
    QQmlListProperty<ReleaseVersion> versions();
    QList<ReleaseVersion *> versionList() const;
    QStringList versionNames() const;
    ReleaseVersion *selectedVersion() const;
    int selectedVersionIndex() const;
    void setSelectedVersionIndex(int o);

Q_SIGNALS:
    void versionsChanged();
    void selectedVersionChanged();
    void prereleaseChanged();
    void stateChanged();

private:
    int m_checksLeft{2};
    bool m_checkFailed{false};
    int m_index{0};
    QString m_name{};
    QString m_summary{};
    QStringList m_description{};
    QString m_subvariant{};
    Release::Source m_source{LOCAL};
    QString m_icon{};
    QStringList m_screenshots{};
    QList<ReleaseVersion *> m_versions{};
    int m_selectedVersion{0};
};

/**
 * @brief The ReleaseVersion class
 *
 * Represents the version of the release. It can have multiple variants (like a different architecture or netinst/live)
 *
 * @property number the version number (probably should change to string)
 * @property name the name of the release (version + alpha/beta/etc)
 * @property status the release status of the version (alpha - beta - release candidate - final)
 * @property releaseDate the release date
 * @property variants list of the version's variants, like architectures
 * @property variant the currently selected variant
 * @property variantIndex the index of the currently selected variant
 */
class ReleaseVersion : public QObject
{
    Q_OBJECT
    Q_PROPERTY(int number READ number CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)

    Q_PROPERTY(ReleaseVersion::Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QDateTime releaseDate READ releaseDate NOTIFY releaseDateChanged)

    Q_PROPERTY(QQmlListProperty<ReleaseVariant> variants READ variants NOTIFY variantsChanged)
    Q_PROPERTY(ReleaseVariant *variant READ selectedVariant NOTIFY selectedVariantChanged)
    Q_PROPERTY(int variantIndex READ selectedVariantIndex WRITE setSelectedVariantIndex NOTIFY selectedVariantChanged)

public:
    enum Status { FINAL, RELEASE_CANDIDATE, BETA, ALPHA };

    Q_ENUMS(Status)

    ReleaseVersion(Release *parent, int number, ReleaseVersion::Status status = FINAL, QDateTime releaseDate = QDateTime());
    ReleaseVersion(Release *parent, const QString &file, int64_t size);
    Release *release();
    const Release *release() const;

    int number() const;
    QString name() const;
    ReleaseVersion::Status status() const;
    QDateTime releaseDate() const;

    void addVariant(ReleaseVariant *v);
    QQmlListProperty<ReleaseVariant> variants();
    QList<ReleaseVariant *> variantList() const;
    ReleaseVariant *selectedVariant() const;
    int selectedVariantIndex() const;
    void setSelectedVariantIndex(int o);

Q_SIGNALS:
    void variantsChanged();
    void selectedVariantChanged();
    void statusChanged();
    void releaseDateChanged();

private:
    int m_number{0};
    ReleaseVersion::Status m_status{FINAL};
    QDateTime m_releaseDate{};
    QList<ReleaseVariant *> m_variants{};
    int m_selectedVariant{0};
};

/**
 * @brief The ReleaseVariant class
 *
 * The variant of the release version. Usually it represents different architectures. It's possible to differentiate netinst and dvd images here too.
 *
 * @property arch architecture of the variant
 * @property name the name of the release, generated from @ref arch and @ref type
 * @property build the version of the image, like 20261230.1623
 * @property shaHash SHA256 hash of the image
 * @property iso the path to the image on the drive
 * @property size the size of the image in bytes
 * @property progress the progress object of the image - reports the progress of download
 * @property status status of the variant - if it's downloading, being written, etc.
 * @property statusString string representation of the @ref status
 * @property errorString a string better describing the current error @ref status of the variant
 */
class ReleaseVariant : public QObject, public DownloadReceiver
{
    Q_OBJECT
    Q_PROPERTY(ReleaseArchitecture *arch READ arch CONSTANT)
    Q_PROPERTY(QString name READ name CONSTANT)

    Q_PROPERTY(QString build READ build NOTIFY imageChanged)
    Q_PROPERTY(QString shaHash READ shaHash NOTIFY imageChanged)
    Q_PROPERTY(QString iso READ iso NOTIFY isoChanged)
    Q_PROPERTY(qreal size READ size NOTIFY sizeChanged) // stored as a 64b int, UI doesn't need the precision and QML doesn't support long ints
    Q_PROPERTY(qreal realSize READ realSize NOTIFY realSizeChanged) // size after decompression
    Q_PROPERTY(Progress *progress READ progress CONSTANT)

    Q_PROPERTY(Status status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString statusString READ statusString NOTIFY statusChanged)
    Q_PROPERTY(QString errorString READ errorString WRITE setErrorString NOTIFY errorStringChanged)
public:
    enum Status { PREPARING = 0, DOWNLOADING, DOWNLOAD_VERIFYING, READY, WRITING_NOT_POSSIBLE, WRITING, WRITE_VERIFYING, FINISHED, FAILED_VERIFICATION, FAILED_DOWNLOAD, FAILED };
    Q_ENUMS(Status)
    const QStringList m_statusStrings{tr("Preparing"),
                                      tr("Downloading"),
                                      tr("Checking the download"),
                                      tr("Ready to write"),
                                      tr("Image file was saved to your downloads folder. Writing is not possible"),
                                      tr("Writing"),
                                      tr("Checking the written data"),
                                      tr("Finished!"),
                                      tr("The written data is corrupted"),
                                      tr("Download failed"),
                                      tr("Error")};

    ReleaseVariant(ReleaseVersion *parent, ReleaseArchitecture *arch);
    ReleaseVariant(ReleaseVersion *parent, const QString &file, int64_t size);

    void updateImage(const QString &version, const QString &file, const QString &sha256, qint64 size, const QList<DownloadPart> &parts);

    ReleaseVersion *releaseVersion();
    const ReleaseVersion *releaseVersion() const;
    Release *release();
    const Release *release() const;

    ReleaseArchitecture *arch() const;
    QString name() const;
    QString fullName();

    QString build() const;
    Q_INVOKABLE bool isDownloaded() const;
    QString shaHash() const;
    QString iso() const;
    QString temporaryPath() const;
    qreal size() const;
    qreal realSize() const;
    Progress *progress();

    void setRealSize(qint64 o);

    Status status() const;
    QString statusString() const;
    void setStatus(Status s);
    QString errorString() const;
    void setErrorString(const QString &o);

    // DownloadReceiver interface
    void onFileDownloaded(const QString &path, const QString &shaHash) override;
    virtual void onDownloadError(const QString &message) override;

    static int staticOnMediaCheckAdvanced(void *data, long long offset, long long total);
    int onMediaCheckAdvanced(long long offset, long long total);

    Q_INVOKABLE bool erase();

Q_SIGNALS:
    void isoChanged();
    void statusChanged();
    void errorStringChanged();
    void imageChanged();
    void sizeChanged();
    void realSizeChanged();

public Q_SLOTS:
    void download();
    void resetStatus();

private:
    QString m_temporaryIso{};
    QString m_iso{};
    ReleaseArchitecture *m_arch{nullptr};
    QString m_build{};
    QString m_file{};
    QList<DownloadPart> m_parts{};
    QString m_shaHash{};
    int64_t m_size{0};
    int64_t m_realSize{0};
    Status m_status{PREPARING};
    QString m_error{};

    Progress *m_progress{nullptr};
};

/**
 * @brief The ReleaseArchitecture class
 *
 * Class representing the possible architectures of the releases
 *
 * @property abbreviation short names for the architecture, like x86_64
 * @property description a better description what the short stands for, like Intel 64bit
 * @property details an even longer description of the architecture
 */
class ReleaseArchitecture : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QStringList abbreviation READ abbreviation CONSTANT)
    Q_PROPERTY(QString description READ description CONSTANT)
    Q_PROPERTY(QString details READ details CONSTANT)
    Q_PROPERTY(Id id READ id CONSTANT)
public:
    enum Id {
        X86_64 = 0,
        X86,
        ARM,
        AARCH64,
        _ARCHCOUNT,
    };
    Q_ENUMS(Id);
    static ReleaseArchitecture *fromId(Id id);
    static ReleaseArchitecture *fromAbbreviation(const QString &abbr);
    static bool isKnown(const QString &abbr);
    static QList<ReleaseArchitecture *> listAll();
    static QStringList listAllDescriptions();

    QStringList abbreviation() const;
    QString description() const;
    QString details() const;
    int index() const;
    Id id() const;

private:
    ReleaseArchitecture(const QStringList &abbreviation, const char *description, const char *details);

    static ReleaseArchitecture m_all[];

    const QStringList m_abbreviation{};
    const char *m_description{};
    const char *m_details{};
};

#endif // RELEASEMANAGER_H
