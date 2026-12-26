// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include "libsync/common/result.h"
#include "libsync/common/syncjournalfilerecord.h"
#include "libsync/opencloudsynclib.h"
#include "libsync/syncfileitem.h"
#include "libsync/vfs/vfs.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>

#include <memory>

namespace OCC {

class HydrationJob;
class SyncEngine;
class SyncJournalDb;
class VfsAccount;

enum class VfsErrorCode : uint8_t { NotFound, AnchorExpired, Unavailable, Conflict, Excluded, Rejected, NotEmpty, Quota, Auth, CannotSync };

struct OPENCLOUD_SYNC_EXPORT VfsError
{
    VfsErrorCode code;
    QString message;

    static QString codeName(VfsErrorCode code);
};

using VfsReply = Result<QJsonObject, VfsError>;

class OPENCLOUD_SYNC_EXPORT VfsSpaceHost
{
public:
    virtual ~VfsSpaceHost();

    virtual QStringList itemActions(const SyncJournalFileRecord &record) const = 0;
    virtual Vfs *spaceVfs() const = 0;
};

class OPENCLOUD_SYNC_EXPORT VfsSpace : public QObject
{
    Q_OBJECT
public:
    VfsSpace(const QString &spaceId, const QString &folderName, SyncEngine *engine, SyncJournalDb *journal, VfsSpaceHost *host, QObject *parent = nullptr);
    static std::unique_ptr<VfsSpace> createLeftover(const QString &spaceId, const QString &folderName, const QString &journalPath);
    ~VfsSpace() override;

    QString spaceId() const { return _spaceId; }
    QString folderName() const { return _folderName; }
    bool isLeftover() const { return !_engine; }
    SyncJournalDb *journal() const { return _journal; }

    void setAccount(VfsAccount *account);

    QString localPath(const QString &relativePath) const;

    QJsonObject rootItem() const;
    QJsonObject itemJson(const SyncJournalFileRecord &record, const QByteArray &parentId = {}) const;

    SyncJournalFileRecord recordForFileId(const QByteArray &fileId) const;
    Result<QString, VfsError> relativePathForFileId(const QByteArray &fileId) const;

    VfsReply item(const QByteArray &fileId) const;
    Result<QJsonArray, VfsError> children(const QByteArray &parentId) const;
    void appendAllItems(QJsonArray &out) const;

    Result<HydrationJob *, VfsError> hydrate(const QByteArray &fileId, std::unique_ptr<QIODevice> &&device, QObject *parent);

private:
    VfsSpace(const QString &spaceId, const QString &folderName, std::unique_ptr<SyncJournalDb> &&ownedJournal);

    VfsError missingItemError(const QByteArray &fileId) const;
    QString permissionsFor(const SyncJournalFileRecord &record) const;
    void slotItemCompleted(const SyncFileItemPtr &item);

    QString _spaceId;
    QString _folderName;
    QPointer<SyncEngine> _engine;
    SyncJournalDb *_journal;
    std::unique_ptr<SyncJournalDb> _ownedJournal;
    VfsSpaceHost *_host = nullptr;
    QPointer<VfsAccount> _account;
};

}
