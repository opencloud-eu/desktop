// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "testutils/fakefileproviderd.h"

#include "testutils/syncenginetestutils.h"

#include "libsync/filesystem.h"
#include "libsync/syncengine.h"
#include "libsync/vfs/hydrationjob.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSignalSpy>

#include <sys/stat.h>

using namespace OCC;
using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace {

struct StatResult
{
    uint64_t inode = 0;
    bool isDir = false;
    qint64 size = 0;
    qint64 mtime = 0;
};

std::optional<StatResult> statPath(const QString &absolutePath)
{
    struct stat info;
    if (lstat(QFile::encodeName(absolutePath).constData(), &info) != 0) {
        return {};
    }
    return StatResult{static_cast<uint64_t>(info.st_ino), S_ISDIR(info.st_mode), static_cast<qint64>(info.st_size), static_cast<qint64>(info.st_mtime)};
}

QString parentOf(const QString &path)
{
    const auto index = path.lastIndexOf(u'/');
    return index < 0 ? QString() : path.left(index);
}

QString nameOf(const QString &path)
{
    return path.mid(path.lastIndexOf(u'/') + 1);
}

bool isSystemFile(const QString &name)
{
    return name.startsWith(".sync_"_L1) || name.contains(".~"_L1);
}

QString remap(const QString &path, const QList<QPair<QString, QString>> &moves)
{
    const QPair<QString, QString> *best = nullptr;
    for (const auto &move : moves) {
        if (path.startsWith(move.first + u'/') && (!best || move.first.size() > best->first.size())) {
            best = &move;
        }
    }
    return best ? best->second + path.mid(best->first.size()) : path;
}

}

FakeFileProviderD::FakeFileProviderD(FakeFolder &folder, bool hydrated)
    : _folder(folder)
    , _hydrated(hydrated)
    , _account(QUuid::createUuid())
{
}

FakeFileProviderD::~FakeFileProviderD()
{
    _space.reset();
}

void FakeFileProviderD::attach()
{
    connect(&_folder.syncEngine(), &SyncEngine::syncStarting, this, &FakeFileProviderD::preSync);
    _space = std::make_unique<VfsSpace>(spaceId, folderName, &_folder.syncEngine(), &_folder.syncJournal(), this);
    _account.addSpace(_space.get());
    _anchor = _account.changes({})->value("anchor"_L1).toString();
}

void FakeFileProviderD::requestSync(const QSet<QString> &relativePaths)
{
    _requestedPaths.unite(relativePaths);
    _folder.syncEngine().setLocalDiscoveryOptions(LocalDiscoveryStyle::DatabaseAndFilesystem, {_requestedPaths.cbegin(), _requestedPaths.cend()});
}

QStringList FakeFileProviderD::itemActions(const SyncJournalFileRecord &) const
{
    return {};
}

Vfs *FakeFileProviderD::spaceVfs() const
{
    return _folder.vfs().data();
}

QString FakeFileProviderD::absolutePath(const QString &relativePath) const
{
    return relativePath.isEmpty() ? _folder.localPath() : _folder.localPath() + relativePath;
}

QString FakeFileProviderD::relativePathOf(const QJsonObject &item) const
{
    const QString path = item.value("path"_L1).toString();
    if (path == folderName) {
        return {};
    }
    return path.mid(folderName.size() + 1);
}

QString FakeFileProviderD::localPathOf(const QJsonObject &item) const
{
    const QString parentId = item.value("parentId"_L1).toString();
    const QString name = item.value("name"_L1).toString();
    if (parentId == spaceId) {
        return name;
    }
    const auto parent = _items.constFind(parentId.toUtf8());
    return parent == _items.cend() ? relativePathOf(item) : parent->path + u'/' + name;
}

bool FakeFileProviderD::isDataless(const QString &absolutePath) const
{
    const auto info = statPath(absolutePath);
    return info && _dataless.contains(info->inode);
}

void FakeFileProviderD::setDataless(const QString &relativePath, bool dataless)
{
    if (const auto info = statPath(absolutePath(relativePath))) {
        if (dataless) {
            _dataless.insert(info->inode);
        } else {
            _dataless.remove(info->inode);
        }
    }
}

QByteArray FakeFileProviderD::identifier(const QString &relativePath) const
{
    if (relativePath.isEmpty()) {
        return spaceId.toUtf8();
    }
    for (const auto &item : _items) {
        if (item.path == relativePath) {
            return item.fileId;
        }
    }
    return {};
}

FakeFileProviderD::Item *FakeFileProviderD::itemByInode(uint64_t inode)
{
    for (auto &item : _items) {
        if (item.inode == inode) {
            return &item;
        }
    }
    return nullptr;
}

FakeFileProviderD::Item *FakeFileProviderD::itemByPath(const QString &relativePath)
{
    for (auto &item : _items) {
        if (item.path == relativePath) {
            return &item;
        }
    }
    return nullptr;
}

void FakeFileProviderD::refreshStat(Item &item)
{
    if (const auto info = statPath(absolutePath(item.path))) {
        item.inode = info->inode;
        item.isDir = info->isDir;
        item.size = info->size;
        item.mtime = info->mtime;
    }
}

void FakeFileProviderD::scanDir(const QString &relativeDir, uint64_t parentInode, QMap<uint64_t, DiskEntry> &out) const
{
    const auto names = QDir(absolutePath(relativeDir)).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDir::Name);
    for (const auto &name : names) {
        if (isSystemFile(name)) {
            continue;
        }
        const QString path = relativeDir.isEmpty() ? name : relativeDir + u'/' + name;
        const auto info = statPath(absolutePath(path));
        if (!info) {
            continue;
        }
        out.insert(info->inode, {path, info->inode, info->isDir, info->size, info->mtime, parentInode});
        if (info->isDir && !_dataless.contains(info->inode)) {
            scanDir(path, info->inode, out);
        }
    }
}

QMap<uint64_t, FakeFileProviderD::DiskEntry> FakeFileProviderD::scanDisk() const
{
    QMap<uint64_t, DiskEntry> out;
    scanDir({}, statPath(absolutePath({}))->inode, out);
    return out;
}

void FakeFileProviderD::send(const QString &label, const QJsonObject &arguments, const std::function<void(const VfsReply &)> &handler)
{
    QJsonObject args = arguments;
    args.insert(u"space"_s, spaceId);
    ++_outstanding;
    _account.localChange(args, [this, label, handler](const VfsReply &reply) {
        --_outstanding;
        _pendingReplies.append([this, label, handler, reply] {
            qInfo() << u"fileproviderd:" << label << (reply ? QString::fromUtf8(QJsonDocument(*reply).toJson(QJsonDocument::Compact)) : reply.error().message);
            _replyLog.append({label, reply});
            handler(reply);
        });
    });
}

void FakeFileProviderD::preSync()
{
    _needsAnotherSync = false;
    _deferredRemovals.clear();
    if (!_requestedPaths.isEmpty()) {
        requestSync({});
    }
    const auto disk = scanDisk();
    const uint64_t rootInode = statPath(absolutePath({}))->inode;
    auto parentIdFor = [&](uint64_t parentInode) -> QByteArray {
        if (parentInode == rootInode) {
            return spaceId.toUtf8();
        }
        const auto *parent = itemByInode(parentInode);
        return parent ? parent->fileId : QByteArray();
    };

    QList<Item *> items;
    for (auto &item : _items) {
        items.append(&item);
    }
    std::sort(items.begin(), items.end(), [](const Item *a, const Item *b) { return a->path < b->path; });

    QList<QPair<QString, QString>> movedDirs;
    QList<QPair<int, std::function<void()>>> moves;
    QList<std::function<void()>> modifications;
    QStringList removedDirs;
    QSet<uint64_t> seen;
    for (auto *item : std::as_const(items)) {
        if (std::any_of(removedDirs.cbegin(), removedDirs.cend(), [item](const QString &dir) { return item->path.startsWith(dir + u'/'); })) {
            continue;
        }
        const auto it = disk.constFind(item->inode);
        if (it == disk.cend() || it->isDir != item->isDir) {
            const QByteArray fileId = item->fileId;
            if (item->isDir) {
                const QString prefix = item->path + u'/';
                const bool childMovedOut =
                    std::any_of(_items.cbegin(), _items.cend(), [&](const Item &child) { return child.path.startsWith(prefix) && disk.contains(child.inode); });
                if (childMovedOut) {
                    _deferredRemovals.insert(fileId);
                    _needsAnotherSync = true;
                    continue;
                }
                removedDirs.append(item->path);
            }
            send(u"removed "_s + item->path, {{u"kind"_s, u"removed"_s}, {u"fileId"_s, QString::fromUtf8(fileId)}}, [this, fileId](const VfsReply &reply) {
                if (reply) {
                    _items.remove(fileId);
                } else if (reply.error().code == VfsErrorCode::Rejected) {
                    if (const auto restored = _account.item(spaceId, fileId)) {
                        applyItem(restored->value("item"_L1).toObject());
                    }
                }
            });
            continue;
        }
        seen.insert(item->inode);
        const QString expected = remap(item->path, movedDirs);
        if (it->path != expected) {
            const QByteArray parentId = parentIdFor(it->parentInode);
            if (parentId.isEmpty()) {
                _needsAnotherSync = true;
                continue;
            }
            if (item->isDir) {
                movedDirs.append({item->path, it->path});
            }
            const QByteArray fileId = item->fileId;
            const uint64_t inode = item->inode;
            const QString diskPath = it->path;
            const QString label = u"moved "_s + item->path + u" -> "_s + it->path;
            moves.append({diskPath.count(u'/'), [this, label, fileId, parentId, inode, diskPath] {
                              send(label,
                                  {{u"kind"_s, u"moved"_s}, {u"fileId"_s, QString::fromUtf8(fileId)}, {u"parentId"_s, QString::fromUtf8(parentId)},
                                      {u"name"_s, nameOf(diskPath)}},
                                  [this, fileId, inode, diskPath](const VfsReply &reply) {
                                      auto found = _items.find(fileId);
                                      if (found == _items.end()) {
                                          return;
                                      }
                                      if (reply) {
                                          applyReplyItem(fileId, diskPath, reply->value("item"_L1).toObject(), reply->value("refetch"_L1).toBool());
                                      } else if (reply.error().code == VfsErrorCode::Excluded) {
                                          _items.erase(found);
                                          _ignoredInodes.insert(inode);
                                      }
                                  });
                          }});
        }
        if (!item->isDir && !_dataless.contains(item->inode) && (it->size != item->size || it->mtime != item->mtime) && !_unreported.contains(it->path)) {
            const QByteArray fileId = item->fileId;
            const QString label = u"modified "_s + it->path;
            const QString baseEtag = item->etag;
            modifications.append([this, label, fileId, baseEtag] {
                send(label, {{u"kind"_s, u"modified"_s}, {u"fileId"_s, QString::fromUtf8(fileId)}, {u"content"_s, true}, {u"baseEtag"_s, baseEtag}},
                    [this, fileId](const VfsReply &reply) {
                        auto found = _items.find(fileId);
                        if (found == _items.end() || !reply) {
                            return;
                        }
                        applyReplyItem(fileId, found->path, reply->value("item"_L1).toObject(), reply->value("refetch"_L1).toBool());
                    });
            });
        }
    }
    std::stable_sort(moves.begin(), moves.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    for (const auto &move : std::as_const(moves)) {
        move.second();
    }
    for (const auto &modification : std::as_const(modifications)) {
        modification();
    }

    QList<DiskEntry> created;
    for (const auto &entry : disk) {
        if (!seen.contains(entry.inode) && !_pendingInodes.contains(entry.inode) && !_ignoredInodes.contains(entry.inode)) {
            created.append(entry);
        }
    }
    std::sort(created.begin(), created.end(), [](const DiskEntry &a, const DiskEntry &b) { return a.path < b.path; });
    const bool mayAlreadyExist = _items.isEmpty();
    for (const auto &entry : std::as_const(created)) {
        const QByteArray parentId = parentIdFor(entry.parentInode);
        if (parentId.isEmpty()) {
            _needsAnotherSync = true;
            continue;
        }
        _pendingInodes.insert(entry.inode);
        send(u"created "_s + entry.path,
            {{u"kind"_s, u"created"_s}, {u"parentId"_s, QString::fromUtf8(parentId)}, {u"name"_s, nameOf(entry.path)},
                {u"type"_s, entry.isDir ? u"dir"_s : u"file"_s}, {u"mayAlreadyExist"_s, mayAlreadyExist}},
            [this, entry](const VfsReply &reply) {
                _pendingInodes.remove(entry.inode);
                if (reply) {
                    const auto json = reply->value("item"_L1).toObject();
                    Item item{json.value("fileId"_L1).toString().toUtf8(), relativePathOf(json), entry.inode, entry.isDir, json.value("etag"_L1).toString()};
                    if (!entry.isDir && reply->value("refetch"_L1).toBool()) {
                        hydrate(item.fileId, item.path);
                    }
                    refreshStat(item);
                    item.inode = entry.inode;
                    _items.insert(item.fileId, item);
                } else if (reply.error().code == VfsErrorCode::Excluded || reply.error().code == VfsErrorCode::Conflict
                    || reply.error().code == VfsErrorCode::Rejected) {
                    _ignoredInodes.insert(entry.inode);
                }
            });
    }
    _requestedPaths.clear();
}

void FakeFileProviderD::applyReplies()
{
    while (!_pendingReplies.isEmpty()) {
        _pendingReplies.takeFirst()();
    }
}

void FakeFileProviderD::afterSync()
{
    applyReplies();
    applyChanges();
    applyReplies();
}

void FakeFileProviderD::applyChanges()
{
    QList<QJsonObject> changed;
    QList<QByteArray> removed;
    while (true) {
        const auto reply = _account.changes(_anchor);
        if (!reply) {
            qWarning() << u"GET_CHANGES failed" << reply.error().message;
            return;
        }
        for (const auto &value : reply->value("changed"_L1).toArray()) {
            changed.append(value.toObject());
        }
        for (const auto &value : reply->value("removed"_L1).toArray()) {
            removed.append(value.toObject().value("fileId"_L1).toString().toUtf8());
        }
        _anchor = reply->value("anchor"_L1).toString();
        if (!reply->value("more"_L1).toBool()) {
            break;
        }
    }
    std::sort(changed.begin(), changed.end(),
        [](const QJsonObject &a, const QJsonObject &b) { return a.value("path"_L1).toString().count(u'/') < b.value("path"_L1).toString().count(u'/'); });
    for (const auto &item : std::as_const(changed)) {
        const QString path = relativePathOf(item);
        if (auto *occupant = itemByPath(path);
            occupant && occupant->fileId != item.value("fileId"_L1).toString().toUtf8() && removed.contains(occupant->fileId)) {
            removeLocal(occupant->fileId);
        }
    }
    QList<QJsonObject> pending = changed;
    for (bool progress = true; progress && !pending.isEmpty();) {
        progress = false;
        QSet<QByteArray> pendingIds;
        for (const auto &json : std::as_const(pending)) {
            pendingIds.insert(json.value("fileId"_L1).toString().toUtf8());
        }
        for (auto it = pending.begin(); it != pending.end();) {
            const QByteArray fileId = it->value("fileId"_L1).toString().toUtf8();
            const auto *occupant = itemByPath(localPathOf(*it));
            if (occupant && occupant->fileId != fileId && pendingIds.contains(occupant->fileId)) {
                ++it;
                continue;
            }
            applyItem(*it);
            it = pending.erase(it);
            progress = true;
        }
    }
    for (const auto &item : std::as_const(pending)) {
        applyItem(item);
    }
    for (const auto &fileId : std::as_const(removed)) {
        removeLocal(fileId);
    }
    for (auto it = changed.crbegin(); it != changed.crend(); ++it) {
        if (it->value("type"_L1).toString() == "dir"_L1) {
            const auto item = _items.find(it->value("fileId"_L1).toString().toUtf8());
            if (item != _items.end() && statPath(absolutePath(item->path))) {
                FileSystem::setModTime(absolutePath(item->path), it->value("mtime"_L1).toInteger());
                refreshStat(*item);
            }
        }
    }
}

void FakeFileProviderD::removeLocal(const QByteArray &fileId)
{
    const auto it = _items.find(fileId);
    if (it == _items.end()) {
        return;
    }
    const QString path = it->path;
    const auto info = statPath(absolutePath(path));
    if (info && info->inode == it->inode) {
        if (info->isDir) {
            QDir(absolutePath(path)).removeRecursively();
        } else {
            QFile::remove(absolutePath(path));
        }
    }
    for (auto child = _items.begin(); child != _items.end();) {
        if (child->path.startsWith(path + u'/') || child.key() == fileId) {
            child = _items.erase(child);
        } else {
            ++child;
        }
    }
}

void FakeFileProviderD::applyItem(const QJsonObject &json)
{
    const QByteArray fileId = json.value("fileId"_L1).toString().toUtf8();
    if (fileId == spaceId.toUtf8()) {
        return;
    }
    const QString path = localPathOf(json);
    const QString etag = json.value("etag"_L1).toString();
    const bool isDir = json.value("type"_L1).toString() == "dir"_L1;
    if (auto *occupant = itemByPath(path); occupant && occupant->isDir != isDir) {
        removeLocal(occupant->fileId);
    }
    const auto found = _items.find(fileId);
    if (found != _items.end()) {
        if (found->path != path) {
            const auto source = statPath(absolutePath(found->path));
            const auto target = statPath(absolutePath(path));
            if (source && source->inode == found->inode) {
                if (target && target->inode != source->inode) {
                    return;
                }
                QDir().mkpath(absolutePath(parentOf(path)));
                QFile::rename(absolutePath(found->path), absolutePath(path));
            }
            const QString oldPath = found->path;
            for (auto &child : _items) {
                if (child.path.startsWith(oldPath + u'/')) {
                    child.path = path + child.path.mid(oldPath.size());
                }
            }
            found->path = path;
        }
        const auto current = statPath(absolutePath(path));
        if (!current || current->inode != found->inode) {
            if (!current && !_deferredRemovals.contains(fileId)) {
                materialize(*found, json);
            }
            return;
        }
        if (!found->isDir && etag != found->etag) {
            if (_dataless.contains(found->inode)) {
                writePlaceholder(path, json.value("size"_L1).toInteger(), json.value("mtime"_L1).toInteger());
            } else if (current->size == found->size && current->mtime == found->mtime) {
                hydrate(fileId, path);
            }
        }
        found->etag = etag;
        refreshStat(*found);
        return;
    }

    if (const auto parent = statPath(absolutePath(parentOf(path))); parent && _dataless.contains(parent->inode)) {
        return;
    }
    if (const auto existing = statPath(absolutePath(path))) {
        if (_pendingInodes.contains(existing->inode) || itemByInode(existing->inode)) {
            return;
        }
        adopt(json, path);
        return;
    }
    Item item{fileId, path, 0, isDir, etag};
    materialize(item, json);
    if (item.inode != 0) {
        _items.insert(fileId, item);
    }
}

void FakeFileProviderD::applyReplyItem(const QByteArray &fileId, const QString &diskPath, const QJsonObject &json, bool refetch)
{
    auto found = _items.find(fileId);
    const QString oldPath = found->path;
    const QString path = localPathOf(json);
    const auto target = statPath(absolutePath(path));
    if (diskPath != path && (!target || target->inode == found->inode)) {
        QDir().mkpath(absolutePath(parentOf(path)));
        QFile::rename(absolutePath(diskPath), absolutePath(path));
    }
    for (auto &child : _items) {
        if (child.path.startsWith(oldPath + u'/')) {
            child.path = path + child.path.mid(oldPath.size());
        }
    }
    found->path = path;
    found->etag = json.value("etag"_L1).toString();
    if (refetch && !found->isDir && hydrate(fileId, path)) {
        FileSystem::setModTime(absolutePath(path), json.value("mtime"_L1).toInteger());
    }
    refreshStat(*found);
}

void FakeFileProviderD::adopt(const QJsonObject &json, const QString &relativePath)
{
    const auto existing = statPath(absolutePath(relativePath));
    const auto parentId = json.value("parentId"_L1).toString();
    _pendingInodes.insert(existing->inode);
    const uint64_t inode = existing->inode;
    send(u"created "_s + relativePath,
        {{u"kind"_s, u"created"_s}, {u"parentId"_s, parentId}, {u"name"_s, nameOf(relativePath)}, {u"type"_s, existing->isDir ? u"dir"_s : u"file"_s},
            {u"mayAlreadyExist"_s, true}},
        [this, inode, relativePath](const VfsReply &reply) {
            _pendingInodes.remove(inode);
            if (!reply) {
                return;
            }
            const auto json = reply->value("item"_L1).toObject();
            Item item{json.value("fileId"_L1).toString().toUtf8(), relativePath, inode, false, json.value("etag"_L1).toString()};
            refreshStat(item);
            _items.insert(item.fileId, item);
        });
}

void FakeFileProviderD::materialize(Item &item, const QJsonObject &json)
{
    if (item.isDir) {
        QDir().mkpath(absolutePath(item.path));
        FileSystem::setModTime(absolutePath(item.path), json.value("mtime"_L1).toInteger());
        refreshStat(item);
        if (_datalessDirectories) {
            _dataless.insert(item.inode);
        }
        return;
    }
    QDir().mkpath(absolutePath(parentOf(item.path)));
    if (_hydrated) {
        QFile file(absolutePath(item.path));
        if (file.open(QFile::WriteOnly)) {
            file.close();
        }
        hydrate(item.fileId, item.path);
    } else {
        writePlaceholder(item.path, json.value("size"_L1).toInteger(), json.value("mtime"_L1).toInteger());
    }
    refreshStat(item);
}

void FakeFileProviderD::writePlaceholder(const QString &relativePath, qint64 size, qint64 mtime)
{
    QFile file(absolutePath(relativePath));
    if (!file.open(QFile::ReadWrite) || !file.resize(size)) {
        qWarning() << u"Failed to write the placeholder" << relativePath;
        return;
    }
    file.close();
    FileSystem::setModTime(absolutePath(relativePath), mtime);
    setDataless(relativePath, true);
}

bool FakeFileProviderD::hydrate(const QByteArray &fileId, const QString &relativePath)
{
    if (const auto info = statPath(absolutePath(relativePath)); info && info->isDir) {
        return false;
    }
    if (QFile probe(absolutePath(relativePath)); !probe.open(QIODevice::WriteOnly | QIODevice::Append)) {
        return false;
    }
    auto file = std::make_unique<QFile>(absolutePath(relativePath));
    auto job = _space->hydrate(fileId, std::move(file), nullptr);
    if (!job) {
        qWarning() << u"Failed to hydrate" << relativePath << job.error().message;
        return false;
    }
    std::unique_ptr<HydrationJob> owned(*job);
    QSignalSpy finished(owned.get(), &HydrationJob::finished);
    QSignalSpy error(owned.get(), &HydrationJob::error);
    owned->start();
    if (!QTest::qWaitFor([&] { return !finished.isEmpty() || !error.isEmpty(); }, 30s) || !error.isEmpty()) {
        qWarning() << u"Hydration of" << relativePath << u"failed";
        return false;
    }
    owned.reset();
    if (const auto record = _folder.syncJournal().getFileRecord(relativePath); record.isValid()) {
        FileSystem::setModTime(absolutePath(relativePath), record.modtime());
    }
    setDataless(relativePath, false);
    return true;
}

bool FakeFileProviderD::prepareWrite(const QString &relativePath)
{
    if (_failWrites) {
        return false;
    }
    if (isDataless(absolutePath(relativePath))) {
        const QByteArray fileId = identifier(relativePath);
        if (fileId.isEmpty() || !hydrate(fileId, relativePath)) {
            return false;
        }
        if (auto *item = itemByPath(relativePath)) {
            refreshStat(*item);
        }
    }
    return true;
}

void FakeFileProviderD::reimport()
{
    _ignoredInodes.clear();
}

void FakeFileProviderD::evict(const QString &relativePath)
{
    const auto info = statPath(absolutePath(relativePath));
    if (!info || !info->isDir) {
        return;
    }
    for (auto it = _items.begin(); it != _items.end();) {
        if (it->path.startsWith(relativePath + u'/')) {
            it = _items.erase(it);
        } else {
            ++it;
        }
    }
    const auto names = QDir(absolutePath(relativePath)).entryList(QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
    for (const auto &name : names) {
        const QString child = absolutePath(relativePath + u'/' + name);
        if (QFileInfo(child).isDir()) {
            QDir(child).removeRecursively();
        } else {
            QFile::remove(child);
        }
    }
    _dataless.insert(info->inode);
}

void FakeFileProviderD::enumerate(const QString &relativePath)
{
    setDataless(relativePath, false);
    const auto children = _space->children(identifier(relativePath));
    if (!children) {
        return;
    }
    for (const auto &child : *children) {
        applyItem(child.toObject());
    }
}
