// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include "libsync/common/result.h"
#include "libsync/common/syncjournalfilerecord.h"
#include "libsync/opencloudsynclib.h"
#include "libsync/syncfileitem.h"
#include "libsync/vfs/vfs.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QTimer>

#include <functional>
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
using VfsReplyCallback = std::function<void(const VfsReply &)>;

class OPENCLOUD_SYNC_EXPORT VfsSpaceHost
{
public:
    virtual ~VfsSpaceHost();

    virtual void requestSync(const QSet<QString> &relativePaths) = 0;
    virtual QStringList itemActions(const SyncJournalFileRecord &record) const = 0;
    virtual Vfs *spaceVfs() const = 0;
};

class OPENCLOUD_SYNC_EXPORT VfsSpace : public QObject
{
    Q_OBJECT
public:
    static constexpr auto replyTimeout = std::chrono::seconds(60);
    static constexpr int maxFollowUpSyncs = 3;
    static constexpr qsizetype maxUploadedEtags = 10000;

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
    static QJsonObject rootItemJson(const QString &spaceId, const QString &folderName, const QString &permissions);

    void setBlockedReason(const QString &reason);
    QString blockedReason() const { return _blockedReason; }
    QJsonObject itemJson(const SyncJournalFileRecord &record, const QByteArray &parentId = {}) const;

    SyncJournalFileRecord recordForFileId(const QByteArray &fileId) const;
    Result<QString, VfsError> relativePathForFileId(const QByteArray &fileId) const;

    VfsReply item(const QByteArray &fileId) const;
    Result<QJsonArray, VfsError> children(const QByteArray &parentId) const;
    void appendAllItems(QJsonArray &out) const;

    void localChange(Vfs::LocalChangeKind kind, const QJsonObject &arguments, const VfsReplyCallback &callback);

    Result<HydrationJob *, VfsError> hydrate(const QByteArray &fileId, std::unique_ptr<QIODevice> &&device, QObject *parent);

private:
    struct PendingChange
    {
        Vfs::LocalChangeKind kind;
        QByteArray fileId;
        QString path;
        QString oldPath;
        uint64_t inode = 0;
        quint64 minGeneration = 0;
        bool downloaded = false;
        int followUps = 0;
        std::unique_ptr<QTimer> timeout;
        VfsReplyCallback callback;
    };

    VfsSpace(const QString &spaceId, const QString &folderName, std::unique_ptr<SyncJournalDb> &&ownedJournal);

    VfsError missingItemError(const QByteArray &fileId) const;
    QString permissionsFor(const SyncJournalFileRecord &record) const;
    bool isExcluded(const QString &relativePath, ItemType type = ItemTypeFile) const;
    QString withPendingMoves(const QString &relativePath) const;
    void refreshInode(const QString &relativePath, uint64_t inode);
    bool contentNotUploadedYet(const PendingChange &change) const;
    bool createNotUploadedYet(const PendingChange &change) const;
    void abandon(const PendingChange &change);
    void slotSyncStarting();
    void slotItemCompleted(const SyncFileItemPtr &item);
    void slotSyncFinished();
    void resolve(PendingChange &change);
    void localChangeInLeftover(Vfs::LocalChangeKind kind, const VfsReplyCallback &callback);

    QString _spaceId;
    QString _folderName;
    QPointer<SyncEngine> _engine;
    SyncJournalDb *_journal;
    std::unique_ptr<SyncJournalDb> _ownedJournal;
    VfsSpaceHost *_host = nullptr;
    QPointer<VfsAccount> _account;

    QString _blockedReason;
    quint64 _generation = 0;
    std::vector<std::unique_ptr<PendingChange>> _pending;
    QMap<QString, uint64_t> _inodeRefreshes;
    QHash<QByteArray, QString> _uploadedEtags;
};

}
