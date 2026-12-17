// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "libsync/accountfwd.h"
#include "opencloudsynclib.h"

#include <QObject>
#include <QStringList>
#include <QUrl>

namespace OCC {

/**
 * @brief Makes sure that a folder exists on the server, creating it and its missing parents if needed.
 * @ingroup libsync
 *
 * The folder is checked with a PROPFIND first. If it does not exist, every path segment is created
 * with a MKCOL, starting at the root of @p baseUrl. A segment that already exists (405) is skipped.
 *
 * The job deletes itself after finished() was emitted.
 */
class OPENCLOUD_SYNC_EXPORT CreateRemoteFolderJob : public QObject
{
    Q_OBJECT
public:
    explicit CreateRemoteFolderJob(AccountPtr account, const QUrl &baseUrl, const QString &path, QObject *parent = nullptr);

    void start();

    /** The folders that were created, relative to the base url */
    const QStringList &createdFolders() const;

    QString errorString() const;

Q_SIGNALS:
    void finished(bool success);

private:
    void createSegment(qsizetype depth);
    void done(bool success, const QString &errorString = {});

    AccountPtr _account;
    QUrl _baseUrl;
    QString _path;
    QStringList _segments;
    QStringList _createdFolders;
    QString _errorString;
};

}
