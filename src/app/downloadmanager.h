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

#ifndef DOWNLOADMANAGER_H
#define DOWNLOADMANAGER_H

#include <QCryptographicHash>
#include <QFile>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include "utilities.h"

class DownloadReceiver;
class Download;
class DownloadManager;

/**
 * @brief The DownloadReceiver class
 *
 * A virtual class for getting the results of a download
 */
class DownloadReceiver
{
public:
    virtual void onFileDownloaded(const QString &path, const QString &shaHash)
    {
        Q_UNUSED(path);
        Q_UNUSED(shaHash)
    }
    virtual void onDownloadError(const QString &message) = 0;
};

/**
 * @brief One of the files that an image is cut into (GitHub allows 2 GB per file)
 */
struct DownloadPart {
    QUrl url;
    qint64 size;
};

/**
 * @brief The Download class
 *
 * Downloads all parts of an image into one file, computes its checksum, continues where an earlier
 * download stopped, and tries again when the connection breaks.
 */
class Download : public QObject
{
    Q_OBJECT

public:
    Download(DownloadManager *parent, DownloadReceiver *receiver, const QString &path, const QList<DownloadPart> &parts, Progress *progress);
    ~Download() override;

private:
    void catchUp();
    void requestNext();
    void onReadyRead();
    void onFinished();
    void failed(const QString &message);
    void giveUp(const QString &message);
    void dropReply();

    DownloadManager *m_manager;
    DownloadReceiver *m_receiver;
    QList<DownloadPart> m_parts;
    QPointer<Progress> m_progress;
    QFile m_file;
    QNetworkReply *m_reply{nullptr};
    QTimer m_timeout;
    QTimer m_retry;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
    qint64 m_size{0};
    qint64 m_done{0};
    qint64 m_from{0}; // where in the current part the current request starts
    qint64 m_partEnd{0}; // where the current part ends in the whole file
    int m_failures{0};
};

/**
 * @brief The DownloadManager class
 *
 * The class to use as an entry point to downloading some data
 */
class DownloadManager : public QObject
{
    Q_OBJECT
public:
    static DownloadManager *instance();
    static QString dir();
    static QString userAgent();

    // returns the finished file if it's already there, otherwise the .part file it downloads to
    QString downloadFile(DownloadReceiver *receiver, const QList<DownloadPart> &parts, const QString &fileName, Progress *progress);
    QNetworkReply *get(const QUrl &url, qint64 from = 0);
    bool isDownloaded(const QString &fileName, qint64 size) const;

    Q_INVOKABLE void cancel();

private:
    DownloadManager();
    static DownloadManager *_self;

    QPointer<Download> m_current;
    QNetworkAccessManager m_manager;
};

#endif // DOWNLOADMANAGER_H
