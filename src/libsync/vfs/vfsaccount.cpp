// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "libsync/vfs/vfsaccount.h"

#include <QJsonArray>

#include <map>

using namespace Qt::Literals::StringLiterals;
using namespace std::chrono_literals;

namespace OCC {

namespace {
    constexpr auto snapshotLifetime = 5min;
    constexpr qsizetype maxSnapshots = 16;

    QString idKey(const VfsItemId &id)
    {
        return id.space + '|'_L1 + QString::fromUtf8(id.fileId);
    }

    QJsonObject idJson(const VfsItemId &id)
    {
        return {{u"space"_s, id.space}, {u"fileId"_s, QString::fromUtf8(id.fileId)}};
    }

    Optional<Vfs::LocalChangeKind> kindFromString(const QString &kind)
    {
        if (kind == "created"_L1) {
            return Vfs::LocalChangeKind::Created;
        } else if (kind == "modified"_L1) {
            return Vfs::LocalChangeKind::Modified;
        } else if (kind == "moved"_L1) {
            return Vfs::LocalChangeKind::Moved;
        } else if (kind == "removed"_L1) {
            return Vfs::LocalChangeKind::Removed;
        }
        return {};
    }
}

VfsChangeLog::VfsChangeLog(qsizetype capacity, QObject *parent)
    : QObject(parent)
    , _run(QUuid::createUuid().toString(QUuid::WithoutBraces))
    , _capacity(capacity)
{
    _debounce.setSingleShot(true);
    _debounce.setInterval(500ms);
    connect(&_debounce, &QTimer::timeout, this, &VfsChangeLog::changesAvailable);
}

void VfsChangeLog::addChanged(const VfsItemId &id)
{
    add(id, false);
}

void VfsChangeLog::addRemoved(const VfsItemId &id)
{
    add(id, true);
}

void VfsChangeLog::add(const VfsItemId &id, bool removed)
{
    _entries.push_back({++_seq, id, removed});
    while (std::ssize(_entries) > _capacity) {
        _entries.pop_front();
    }
    if (!_debounce.isActive()) {
        _debounce.start();
    }
}

QString VfsChangeLog::currentAnchor() const
{
    return _run + ':'_L1 + QString::number(_seq);
}

Result<VfsChangeLog::Changes, VfsError> VfsChangeLog::changesSince(const QString &anchor, qsizetype limit) const
{
    const VfsError expired{VfsErrorCode::AnchorExpired, tr("The change anchor %1 is no longer known").arg(anchor)};
    const auto separator = anchor.lastIndexOf(':'_L1);
    if (separator == -1 || QStringView(anchor).left(separator) != _run) {
        return expired;
    }
    bool ok = false;
    const quint64 since = QStringView(anchor).mid(separator + 1).toULongLong(&ok);
    if (!ok || since > _seq || (!_entries.empty() && since + 1 < _entries.front().seq)) {
        return expired;
    }

    std::map<QString, std::pair<VfsItemId, bool>> latest;
    QStringList order;
    quint64 last = since;
    qsizetype count = 0;
    for (const auto &entry : _entries) {
        if (entry.seq <= since) {
            continue;
        }
        if (count == limit) {
            break;
        }
        const QString key = idKey(entry.id);
        if (latest.find(key) == latest.end()) {
            order.append(key);
        }
        latest[key] = {entry.id, entry.removed};
        last = entry.seq;
        ++count;
    }

    Changes out;
    for (const auto &key : std::as_const(order)) {
        const auto &[id, removed] = latest.at(key);
        (removed ? out.removed : out.changed).append(id);
    }
    out.anchor = _run + ':'_L1 + QString::number(last);
    out.more = last < _seq;
    return out;
}

VfsAccount::VfsAccount(const QUuid &uuid, QObject *parent)
    : QObject(parent)
    , _uuid(uuid)
{
}

VfsAccount::~VfsAccount() = default;

void VfsAccount::addSpace(VfsSpace *space)
{
    space->setAccount(this);
    _spaces.insert(space->spaceId(), space);
    _leftovers.erase(space->spaceId());
}

void VfsAccount::addLeftover(std::unique_ptr<VfsSpace> &&space)
{
    space->setAccount(this);
    const QString spaceId = space->spaceId();
    _leftovers[spaceId] = std::move(space);
}

void VfsAccount::addPendingSpace(const QString &spaceId, const QString &folderName)
{
    _pendingSpaces.insert(spaceId, folderName);
    _changeLog.addChanged({spaceId, spaceId.toUtf8()});
}

void VfsAccount::removePendingSpace(const QString &spaceId)
{
    _pendingSpaces.remove(spaceId);
}

QString VfsAccount::spaceIdForFolderName(const QString &folderName) const
{
    const QString name = folderName.toCaseFolded();
    for (auto *s : spaces()) {
        if (s->folderName().toCaseFolded() == name) {
            return s->spaceId();
        }
    }
    for (auto it = _pendingSpaces.cbegin(); it != _pendingSpaces.cend(); ++it) {
        if (it.value().toCaseFolded() == name) {
            return it.key();
        }
    }
    return {};
}

QStringList VfsAccount::folderNames() const
{
    QStringList out = _pendingSpaces.values();
    for (auto *s : spaces()) {
        out.append(s->folderName());
    }
    return out;
}

VfsSpace *VfsAccount::space(const QString &spaceId) const
{
    if (const auto active = _spaces.value(spaceId)) {
        return active;
    }
    const auto it = _leftovers.find(spaceId);
    return it == _leftovers.end() ? nullptr : it->second.get();
}

QList<VfsSpace *> VfsAccount::spaces() const
{
    QList<VfsSpace *> out;
    for (const auto &space : _spaces) {
        if (space) {
            out.append(space);
        }
    }
    for (const auto &[id, space] : _leftovers) {
        if (!_spaces.value(id)) {
            out.append(space.get());
        }
    }
    return out;
}

void VfsAccount::setLoaded(bool loaded)
{
    _loaded = loaded;
}

QJsonObject VfsAccount::accountRootItem()
{
    return {
        {u"space"_s, QString()},
        {u"fileId"_s, QString()},
        {u"parentId"_s, QString()},
        {u"name"_s, QString()},
        {u"path"_s, QString()},
        {u"type"_s, u"dir"_s},
        {u"size"_s, 0},
        {u"mtime"_s, 0},
        {u"etag"_s, QString()},
        {u"permissions"_s, QString()},
        {u"isShared"_s, false},
        {u"actions"_s, QJsonArray()},
    };
}

VfsReply VfsAccount::item(const QString &spaceId, const QByteArray &fileId) const
{
    if (spaceId.isEmpty()) {
        if (!fileId.isEmpty()) {
            return VfsError{VfsErrorCode::NotFound, tr("Unknown item %1").arg(QString::fromUtf8(fileId))};
        }
        return QJsonObject{{u"item"_s, accountRootItem()}};
    }
    auto *s = space(spaceId);
    if (!s && _pendingSpaces.contains(spaceId)) {
        if (fileId == spaceId.toUtf8()) {
            return QJsonObject{{u"item"_s, VfsSpace::rootItemJson(spaceId, _pendingSpaces.value(spaceId), u"CK"_s)}};
        }
        return VfsError{VfsErrorCode::Unavailable, tr("The space %1 is being set up").arg(_pendingSpaces.value(spaceId))};
    }
    if (!s) {
        if (!_loaded) {
            return VfsError{VfsErrorCode::Unavailable, tr("The account is still loading")};
        }
        return VfsError{VfsErrorCode::NotFound, tr("Unknown space %1").arg(spaceId)};
    }
    const auto result = s->item(fileId);
    if (!result) {
        return result.error();
    }
    return QJsonObject{{u"item"_s, *result}};
}

VfsReply VfsAccount::page(const QJsonArray &items, qsizetype offset, const QString &token)
{
    QString nextCursor;
    if (items.size() - offset > pageSize) {
        QString snapshotToken = token;
        if (snapshotToken.isEmpty()) {
            for (auto it = _snapshots.begin(); it != _snapshots.end();) {
                it = it->expiry.hasExpired() ? _snapshots.erase(it) : std::next(it);
            }
            while (_snapshots.size() >= maxSnapshots) {
                _snapshots.erase(_snapshots.begin());
            }
            snapshotToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
            _snapshots.insert(snapshotToken, {items, QDeadlineTimer(snapshotLifetime)});
        }
        nextCursor = snapshotToken + ':'_L1 + QString::number(offset + pageSize);
    } else if (!token.isEmpty()) {
        _snapshots.remove(token);
    }
    QJsonArray slice;
    for (qsizetype i = offset; i < std::min(items.size(), offset + pageSize); ++i) {
        slice.append(items.at(i));
    }
    return QJsonObject{{u"items"_s, slice}, {u"nextCursor"_s, nextCursor}};
}

VfsReply VfsAccount::listItems(const QString &spaceId, const QByteArray &parentId, const QString &cursor)
{
    if (!cursor.isEmpty()) {
        const auto separator = cursor.lastIndexOf(':'_L1);
        const QString token = cursor.left(separator);
        bool ok = false;
        const qsizetype offset = separator == -1 ? 0 : cursor.mid(separator + 1).toLongLong(&ok);
        const auto it = _snapshots.constFind(token);
        if (!ok || it == _snapshots.cend() || it->expiry.hasExpired()) {
            return VfsError{VfsErrorCode::AnchorExpired, tr("The listing cursor %1 is no longer valid").arg(cursor)};
        }
        const QJsonArray items = it->items;
        return page(items, offset, token);
    }

    QJsonArray items;
    if (parentId == "*") {
        if (!_loaded) {
            return VfsError{VfsErrorCode::Unavailable, tr("The account is still loading")};
        }
        items.append(accountRootItem());
        for (auto *s : spaces()) {
            s->appendAllItems(items);
        }
        for (auto it = _pendingSpaces.cbegin(); it != _pendingSpaces.cend(); ++it) {
            if (!space(it.key())) {
                items.append(VfsSpace::rootItemJson(it.key(), it.value(), u"CK"_s));
            }
        }
    } else if (spaceId.isEmpty()) {
        if (!_loaded) {
            return VfsError{VfsErrorCode::Unavailable, tr("The account is still loading")};
        }
        for (auto *s : spaces()) {
            items.append(s->rootItem());
        }
        for (auto it = _pendingSpaces.cbegin(); it != _pendingSpaces.cend(); ++it) {
            if (!space(it.key())) {
                items.append(VfsSpace::rootItemJson(it.key(), it.value(), u"CK"_s));
            }
        }
    } else {
        auto *s = space(spaceId);
        if (!s && _pendingSpaces.contains(spaceId) && (parentId.isEmpty() || parentId == spaceId.toUtf8())) {
            return page(items, 0, {});
        }
        if (!s) {
            if (!_loaded || _pendingSpaces.contains(spaceId)) {
                return VfsError{VfsErrorCode::Unavailable, tr("The account is still loading")};
            }
            return VfsError{VfsErrorCode::NotFound, tr("Unknown space %1").arg(spaceId)};
        }
        auto children = s->children(parentId.isEmpty() ? spaceId.toUtf8() : parentId);
        if (!children) {
            return children.error();
        }
        items = *children;
    }
    return page(items, 0, {});
}

VfsReply VfsAccount::changes(const QString &since) const
{
    if (since.isEmpty()) {
        return QJsonObject{{u"changed"_s, QJsonArray()}, {u"removed"_s, QJsonArray()}, {u"anchor"_s, _changeLog.currentAnchor()}, {u"more"_s, false}};
    }
    const auto changes = _changeLog.changesSince(since, pageSize);
    if (!changes) {
        return changes.error();
    }
    QJsonArray changed;
    QJsonArray removed;
    for (const auto &id : changes->changed) {
        const auto result = item(id.space, id.fileId);
        if (result) {
            changed.append(result->value("item"_L1));
        } else if (result.error().code == VfsErrorCode::NotFound) {
            removed.append(idJson(id));
        } else {
            return result.error();
        }
    }
    for (const auto &id : changes->removed) {
        if (const auto result = item(id.space, id.fileId)) {
            changed.append(result->value("item"_L1));
        } else {
            removed.append(idJson(id));
        }
    }
    return QJsonObject{{u"changed"_s, changed}, {u"removed"_s, removed}, {u"anchor"_s, changes->anchor}, {u"more"_s, changes->more}};
}

void VfsAccount::removeLeftover(const QString &spaceId)
{
    if (_leftovers.erase(spaceId) > 0) {
        Q_EMIT leftoverRemoved(spaceId);
    }
}

void VfsAccount::localChange(const QJsonObject &arguments, const VfsReplyCallback &callback)
{
    const auto kind = kindFromString(arguments.value("kind"_L1).toString());
    if (!kind) {
        callback(VfsError{VfsErrorCode::Rejected, tr("Unknown change kind %1").arg(arguments.value("kind"_L1).toString())});
        return;
    }
    const QString spaceId = arguments.value("space"_L1).toString();
    if (spaceId.isEmpty()) {
        if (*kind == Vfs::LocalChangeKind::Created) {
            const QString existing =
                arguments.value("type"_L1).toString() == "dir"_L1 ? spaceIdForFolderName(arguments.value("name"_L1).toString()) : QString();
            if (!existing.isEmpty()) {
                callback(item(existing, existing.toUtf8()));
                return;
            }
            callback(VfsError{VfsErrorCode::Excluded, tr("Items can't be created outside of a space")});
        } else {
            callback(VfsError{VfsErrorCode::Rejected, tr("The account folder can't be changed")});
        }
        return;
    }
    auto *s = space(spaceId);
    if (!s && _pendingSpaces.contains(spaceId)) {
        if (*kind == Vfs::LocalChangeKind::Removed && arguments.value("fileId"_L1).toString() == spaceId) {
            callback(VfsError{VfsErrorCode::Rejected, tr("Spaces can only be removed in the app")});
        } else {
            callback(VfsError{VfsErrorCode::Unavailable, tr("The space %1 is being set up").arg(_pendingSpaces.value(spaceId))});
        }
        return;
    }
    if (!s) {
        if (!_loaded) {
            callback(VfsError{VfsErrorCode::Unavailable, tr("The account is still loading")});
        } else if (*kind == Vfs::LocalChangeKind::Removed) {
            callback(QJsonObject());
        } else {
            callback(VfsError{VfsErrorCode::NotFound, tr("Unknown space %1").arg(spaceId)});
        }
        return;
    }
    if (s->isLeftover() && *kind == Vfs::LocalChangeKind::Removed && arguments.value("fileId"_L1).toString() == spaceId) {
        callback(QJsonObject());
        removeLeftover(spaceId);
        return;
    }
    s->localChange(*kind, arguments, callback);
}
}
