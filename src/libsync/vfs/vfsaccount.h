// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include "libsync/vfs/vfsspace.h"

#include <QDeadlineTimer>
#include <QMap>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUuid>

#include <deque>

namespace OCC {

struct OPENCLOUD_SYNC_EXPORT VfsItemId
{
    QString space;
    QByteArray fileId;

    bool operator==(const VfsItemId &other) const = default;
};

class OPENCLOUD_SYNC_EXPORT VfsChangeLog : public QObject
{
    Q_OBJECT
public:
    struct Changes
    {
        QList<VfsItemId> changed;
        QList<VfsItemId> removed;
        QString anchor;
        bool more = false;
    };

    explicit VfsChangeLog(qsizetype capacity = 10000, QObject *parent = nullptr);

    void addChanged(const VfsItemId &id);
    void addRemoved(const VfsItemId &id);

    QString currentAnchor() const;
    Result<Changes, VfsError> changesSince(const QString &anchor, qsizetype limit) const;

Q_SIGNALS:
    void changesAvailable();

private:
    struct Entry
    {
        quint64 seq;
        VfsItemId id;
        bool removed;
    };

    void add(const VfsItemId &id, bool removed);

    QString _run;
    quint64 _seq = 0;
    qsizetype _capacity;
    std::deque<Entry> _entries;
    QTimer _debounce;
};

class OPENCLOUD_SYNC_EXPORT VfsAccount : public QObject
{
    Q_OBJECT
public:
    static constexpr qsizetype pageSize = 500;
    static constexpr int protocolVersion = 1;

    explicit VfsAccount(const QUuid &uuid, QObject *parent = nullptr);
    ~VfsAccount() override;

    QUuid uuid() const { return _uuid; }
    VfsChangeLog *changeLog() { return &_changeLog; }

    void addSpace(VfsSpace *space);
    void addLeftover(std::unique_ptr<VfsSpace> &&space);
    void addPendingSpace(const QString &spaceId, const QString &folderName);
    void removePendingSpace(const QString &spaceId);
    QStringList folderNames() const;
    VfsSpace *space(const QString &spaceId) const;
    QList<VfsSpace *> spaces() const;

    bool isLoaded() const { return _loaded; }
    void setLoaded(bool loaded);

    VfsReply item(const QString &space, const QByteArray &fileId) const;
    VfsReply listItems(const QString &space, const QByteArray &parentId, const QString &cursor);
    VfsReply changes(const QString &since) const;
    void localChange(const QJsonObject &arguments, const VfsReplyCallback &callback);

    static QJsonObject accountRootItem();
    QString spaceIdForFolderName(const QString &folderName) const;

Q_SIGNALS:
    void leftoverRemoved(const QString &spaceId);

private:
    struct Snapshot
    {
        QJsonArray items;
        QDeadlineTimer expiry;
    };

    VfsReply page(const QJsonArray &items, qsizetype offset, const QString &token);
    void removeLeftover(const QString &spaceId);

    QUuid _uuid;
    VfsChangeLog _changeLog;
    QMap<QString, QPointer<VfsSpace>> _spaces;
    std::map<QString, std::unique_ptr<VfsSpace>> _leftovers;
    QMap<QString, Snapshot> _snapshots;
    QMap<QString, QString> _pendingSpaces;
    bool _loaded = true;
};

}
