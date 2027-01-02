/*
 * Fedora Media Writer
 * Copyright (C) 2017 Martin Bříza <mbriza@redhat.com>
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

#include "downloadmanager.h"

#include <QDir>
#include <QFileInfo>
#include <QNetworkProxyFactory>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>

DownloadManager *DownloadManager::_self = nullptr;

DownloadManager *DownloadManager::instance()
{
    if (!_self)
        _self = new DownloadManager();
    return _self;
}

QString DownloadManager::dir()
{
    QString d = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);

    return d;
}

QString DownloadManager::userAgent()
{
    QString ret = QString("MCOS-MediaWriter/%1 (").arg(MEDIAWRITER_VERSION);
    ret.append(QString("%1").arg(QSysInfo::prettyProductName().replace(QRegularExpression("[()]"), "")));
    ret.append(QString("; %1").arg(QSysInfo::buildAbi()));
    ret.append(QString("; %1").arg(QLocale(QLocale().language()).name()));
#ifdef MEDIAWRITER_PLATFORM_DETAILS
    ret.append(QString("; %1").arg(MEDIAWRITER_PLATFORM_DETAILS));
#endif
    ret.append(")");

    return ret;
}

/*
 * Downloads the parts one after the other into FILE.part. The caller renames it once it's checked.
 */
QString DownloadManager::downloadFile(DownloadReceiver *receiver, const QList<DownloadPart> &parts, const QString &fileName, Progress *progress)
{
    const QString path = QString("%1/%2").arg(dir(), QFileInfo(fileName).fileName());
    mDebug() << this->metaObject()->className() << "Going to download" << path << "in" << parts.count() << "parts";

    QDir().mkpath(dir());

    qint64 size = 0;
    for (const auto &part : parts)
        size += part.size;
    if (isDownloaded(fileName, size)) {
        mDebug() << this->metaObject()->className() << "The file already exists on" << path;
        return path;
    }

    cancel();
    m_current = new Download(this, receiver, path + ".part", parts, progress);
    return path + ".part";
}

QNetworkReply *DownloadManager::get(const QUrl &url, qint64 from)
{
    QNetworkRequest request(url);
    if (from > 0)
        request.setRawHeader("Range", QString("bytes=%1-").arg(from).toLatin1());
    if (!options.noUserAgent)
        request.setHeader(QNetworkRequest::UserAgentHeader, userAgent());
    return m_manager.get(request);
}

void DownloadManager::cancel()
{
    if (m_current) {
        mDebug() << this->metaObject()->className() << "Cancelling";
        delete m_current;
    }
}

bool DownloadManager::isDownloaded(const QString &fileName, qint64 size) const
{
    const QFileInfo info(QString("%1/%2").arg(dir(), QFileInfo(fileName).fileName()));
    return !fileName.isEmpty() && info.isFile() && info.size() == size;
}

DownloadManager::DownloadManager()
{
    mDebug() << this->metaObject()->className() << "User-Agent:" << userAgent();
    QNetworkProxyFactory::setUseSystemConfiguration(true);
}

Download::Download(DownloadManager *parent, DownloadReceiver *receiver, const QString &path, const QList<DownloadPart> &parts, Progress *progress)
    : QObject(parent)
    , m_manager(parent)
    , m_receiver(receiver)
    , m_parts(parts)
    , m_progress(progress)
    , m_file(path)
{
    for (const auto &part : m_parts)
        m_size += part.size;

    m_timeout.setSingleShot(true);
    m_timeout.setInterval(30000);
    connect(&m_timeout, &QTimer::timeout, this, [this]() {
        failed(tr("Connection timed out"));
    });
    m_retry.setSingleShot(true);
    connect(&m_retry, &QTimer::timeout, this, &Download::requestNext);

    // created right away: the helper that waits for the download watches this file
    if (!m_file.open(QIODevice::ReadWrite)) {
        QTimer::singleShot(0, this, [this]() {
            giveUp(tr("The download file is not writable."));
        });
        return;
    }
    if (m_file.size() > m_size)
        m_file.resize(0);
    if (QStorageInfo(m_file.fileName()).bytesAvailable() < m_size - m_file.size()) {
        QTimer::singleShot(0, this, [this]() {
            giveUp(tr("There isn't enough free space in your Downloads folder. %1 GB are needed.").arg(m_size / 1e9, 0, 'f', 1));
        });
        return;
    }
    QTimer::singleShot(0, this, &Download::catchUp);
}

Download::~Download()
{
    dropReply();
}

// Goes through what an earlier, interrupted download left, for the checksum
void Download::catchUp()
{
    const QByteArray buffer = m_file.read(4 * 1024 * 1024);
    if (!buffer.isEmpty()) {
        m_hash.addData(buffer);
        m_done += buffer.size();
        if (m_progress)
            m_progress->setValue(m_done);
        QTimer::singleShot(0, this, &Download::catchUp);
        return;
    }
    requestNext();
}

void Download::requestNext()
{
    dropReply();

    qint64 start = 0;
    for (const auto &part : m_parts) {
        if (m_done < start + part.size) {
            m_partEnd = start + part.size;
            m_from = m_done - start;
            m_reply = m_manager->get(part.url, m_from);
            // at most 64 MB waiting in memory, in case the network is faster than the drive
            m_reply->setReadBufferSize(64 * 1024 * 1024);
            connect(m_reply, &QNetworkReply::readyRead, this, &Download::onReadyRead);
            connect(m_reply, &QNetworkReply::finished, this, &Download::onFinished);
            m_timeout.start();
            mDebug() << this->metaObject()->className() << "Downloading" << part.url << "from" << m_from;
            return;
        }
        start += part.size;
    }

    m_file.close();
    mDebug() << this->metaObject()->className() << "Finished";
    deleteLater();
    m_receiver->onFileDownloaded(m_file.fileName(), m_hash.result().toHex());
}

void Download::onReadyRead()
{
    const int status = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (status >= 300) // an error page, onFinished() deals with it
        return;
    if (m_from > 0 && status != 206) {
        giveUp(tr("The download can't be continued. Delete %1 and try again.").arg(m_file.fileName()));
        return;
    }

    const QByteArray data = m_reply->readAll();
    if (data.isEmpty())
        return;
    if (m_done + data.size() > m_partEnd) {
        giveUp(tr("The download is not the expected file. Please try again later."));
        return;
    }
    if (m_file.write(data) != data.size()) {
        if (QStorageInfo(m_file.fileName()).bytesAvailable() < 5L * 1024L * 1024L)
            giveUp(tr("You ran out of space in your Downloads folder."));
        else
            giveUp(tr("The download file is not writable."));
        return;
    }
    m_hash.addData(data);
    m_done += data.size();
    m_failures = 0;
    m_timeout.start();
    if (m_progress)
        m_progress->setValue(m_done);
}

void Download::onFinished()
{
    if (m_reply->error() == QNetworkReply::NoError)
        onReadyRead();
    if (!m_reply) // gave up
        return;
    if (m_reply->error() == QNetworkReply::NoError && m_done == m_partEnd)
        requestNext();
    else
        failed(m_reply->error() == QNetworkReply::NoError ? tr("The connection was lost.") : m_reply->errorString());
}

// A connection that breaks is continued where it stopped
void Download::failed(const QString &message)
{
    const int status = m_reply ? m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() : 0;
    mWarning() << "Download problem at" << m_done << ":" << status << message;
    dropReply();
    if (status == 404 || status == 410)
        giveUp(tr("This download has been replaced by a newer one. Go back and try again."));
    else if (++m_failures > 5)
        giveUp(message);
    else
        m_retry.start(1000 * m_failures);
}

void Download::giveUp(const QString &message)
{
    mWarning() << "Download failed:" << message;
    dropReply();
    m_retry.stop();
    const bool empty = m_file.isOpen() && m_file.size() == 0;
    m_file.close();
    if (empty)
        m_file.remove();
    deleteLater();
    m_receiver->onDownloadError(message);
}

void Download::dropReply()
{
    m_timeout.stop();
    if (!m_reply)
        return;
    m_reply->disconnect(this);
    m_reply->abort();
    m_reply->deleteLater();
    m_reply = nullptr;
}
