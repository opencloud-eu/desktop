// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include "libsync/vfs/vfsaccount.h"
#include "libsync/vfs/vfsspace.h"

#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QSet>

#include <functional>
#include <memory>

class FakeFolder;

class FakeFileProviderD : public QObject, public OCC::VfsSpaceHost
{
    Q_OBJECT
public:
    static inline const QString spaceId = QStringLiteral("space");
    static inline const QString folderName = QStringLiteral("Space");

    FakeFileProviderD(FakeFolder &folder, bool hydrated);
    ~FakeFileProviderD() override;

    void attach();
    void afterSync();
    bool needsAnotherSync() const { return _needsAnotherSync || _outstanding > 0; }
    bool prepareWrite(const QString &relativePath);

    bool isDataless(const QString &absolutePath) const;
    void setDataless(const QString &relativePath, bool dataless);
    void setFailWrites(bool fail) { _failWrites = fail; }
    void setUnreported(const QSet<QString> &relativePaths) { _unreported = relativePaths; }
    void setDatalessDirectories(bool dataless) { _datalessDirectories = dataless; }
    void enumerate(const QString &relativePath);
    void evict(const QString &relativePath);
    void reimport();

    QByteArray identifier(const QString &relativePath) const;
    QList<QPair<QString, OCC::VfsReply>> replies() const { return _replyLog; }
    void clearReplies() { _replyLog.clear(); }

    OCC::VfsAccount &account() { return _account; }
    OCC::VfsSpace &space() { return *_space; }

    void requestSync(const QSet<QString> &relativePaths) override;
    QStringList itemActions(const OCC::SyncJournalFileRecord &record) const override;
    OCC::Vfs *spaceVfs() const override;

private:
    struct Item
    {
        QByteArray fileId;
        QString path;
        uint64_t inode = 0;
        bool isDir = false;
        QString etag;
        qint64 size = 0;
        qint64 mtime = 0;
    };

    struct DiskEntry
    {
        QString path;
        uint64_t inode = 0;
        bool isDir = false;
        qint64 size = 0;
        qint64 mtime = 0;
        uint64_t parentInode = 0;
    };

    void preSync();
    QMap<uint64_t, DiskEntry> scanDisk() const;
    void scanDir(const QString &relativeDir, uint64_t parentInode, QMap<uint64_t, DiskEntry> &out) const;
    void send(const QString &label, const QJsonObject &arguments, const std::function<void(const OCC::VfsReply &)> &handler);
    void applyReplies();
    void applyChanges();
    void applyItem(const QJsonObject &item);
    void applyReplyItem(const QByteArray &fileId, const QString &diskPath, const QJsonObject &json, bool refetch);
    void removeLocal(const QByteArray &fileId);
    void materialize(Item &item, const QJsonObject &json);
    bool hydrate(const QByteArray &fileId, const QString &relativePath);
    void writePlaceholder(const QString &relativePath, qint64 size, qint64 mtime);
    void adopt(const QJsonObject &json, const QString &relativePath);
    void refreshStat(Item &item);
    Item *itemByInode(uint64_t inode);
    Item *itemByPath(const QString &relativePath);
    QString relativePathOf(const QJsonObject &item) const;
    QString localPathOf(const QJsonObject &item) const;
    QString absolutePath(const QString &relativePath) const;

    FakeFolder &_folder;
    bool _hydrated;
    OCC::VfsAccount _account;
    std::unique_ptr<OCC::VfsSpace> _space;
    QString _anchor;
    QMap<QByteArray, Item> _items;
    QSet<uint64_t> _dataless;
    QSet<uint64_t> _pendingInodes;
    QSet<uint64_t> _ignoredInodes;
    QList<std::function<void()>> _pendingReplies;
    QList<QPair<QString, OCC::VfsReply>> _replyLog;
    QSet<QString> _requestedPaths;
    bool _needsAnotherSync = false;
    int _outstanding = 0;
    QSet<QByteArray> _deferredRemovals;
    bool _failWrites = false;
    QSet<QString> _unreported;
    bool _datalessDirectories = false;
};
