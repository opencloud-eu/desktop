// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "libsync/vfs/vfsspace.h"
#include "libsync/account.h"
#include "libsync/capabilities.h"
#include "libsync/common/utility.h"

#include "libsync/common/syncjournaldb.h"
#include "libsync/filesystem.h"
#include "libsync/graphapi/space.h"
#include "libsync/localinfo.h"
#include "libsync/syncengine.h"
#include "libsync/vfs/hydrationjob.h"
#include "libsync/vfs/vfsaccount.h"

#include <QFileInfo>
#include <QLoggingCategory>

using namespace Qt::Literals::StringLiterals;

namespace OCC {

Q_LOGGING_CATEGORY(lcVfsSpace, "sync.vfs.space", QtInfoMsg)

namespace {
    QString parentPath(const QString &path)
    {
        const auto index = path.lastIndexOf('/'_L1);
        return index == -1 ? QString() : path.left(index);
    }

    QString joinPath(const QString &parent, const QString &name)
    {
        return parent.isEmpty() ? name : parent + '/'_L1 + name;
    }

    bool isValidName(const QString &name)
    {
        return !name.isEmpty() && !name.contains('/'_L1) && name != "."_L1 && name != ".."_L1;
    }

    uint64_t inodeOf(const QString &path)
    {
        const LocalInfo info(FileSystem::toFilesystemPath(path));
        return info.isValid() ? info.inode() : 0;
    }

    QJsonObject itemReply(const QJsonObject &item, bool refetch = false)
    {
        return {{u"item"_s, item}, {u"refetch"_s, refetch}};
    }
}

QString VfsError::codeName(VfsErrorCode code)
{
    switch (code) {
    case VfsErrorCode::NotFound:
        return u"notFound"_s;
    case VfsErrorCode::AnchorExpired:
        return u"anchorExpired"_s;
    case VfsErrorCode::Unavailable:
        return u"unavailable"_s;
    case VfsErrorCode::Conflict:
        return u"conflict"_s;
    case VfsErrorCode::Excluded:
        return u"excluded"_s;
    case VfsErrorCode::Rejected:
        return u"rejected"_s;
    case VfsErrorCode::NotEmpty:
        return u"notEmpty"_s;
    case VfsErrorCode::Quota:
        return u"quota"_s;
    case VfsErrorCode::Auth:
        return u"auth"_s;
    case VfsErrorCode::CannotSync:
        return u"cannotSync"_s;
    }
    Q_UNREACHABLE();
}

VfsSpaceHost::~VfsSpaceHost() = default;

VfsSpace::VfsSpace(const QString &spaceId, const QString &folderName, SyncEngine *engine, SyncJournalDb *journal, VfsSpaceHost *host, QObject *parent)
    : QObject(parent)
    , _spaceId(spaceId)
    , _folderName(folderName)
    , _engine(engine)
    , _journal(journal)
    , _host(host)
{
    connect(engine, &SyncEngine::syncStarting, this, &VfsSpace::slotSyncStarting);
    connect(engine, &SyncEngine::itemCompleted, this, &VfsSpace::slotItemCompleted);
    connect(engine, &SyncEngine::finished, this, &VfsSpace::slotSyncFinished);
}

VfsSpace::VfsSpace(const QString &spaceId, const QString &folderName, std::unique_ptr<SyncJournalDb> &&ownedJournal)
    : _spaceId(spaceId)
    , _folderName(folderName)
    , _journal(ownedJournal.get())
    , _ownedJournal(std::move(ownedJournal))
{
}

std::unique_ptr<VfsSpace> VfsSpace::createLeftover(const QString &spaceId, const QString &folderName, const QString &journalPath)
{
    return std::unique_ptr<VfsSpace>(new VfsSpace(spaceId, folderName, std::make_unique<SyncJournalDb>(journalPath)));
}

VfsSpace::~VfsSpace()
{
    auto pending = std::move(_pending);
    for (const auto &change : pending) {
        change->callback(VfsError{VfsErrorCode::Unavailable, tr("The folder was unloaded")});
    }
}

void VfsSpace::setAccount(VfsAccount *account)
{
    _account = account;
}

QString VfsSpace::localPath(const QString &relativePath) const
{
    if (!_engine) {
        return {};
    }
    QString base = _engine->localPath();
    if (!base.endsWith('/'_L1)) {
        base.append('/'_L1);
    }
    return base + relativePath;
}

QJsonObject VfsSpace::rootItemJson(const QString &spaceId, const QString &folderName, const QString &permissions)
{
    return {
        {u"space"_s, spaceId},
        {u"fileId"_s, spaceId},
        {u"parentId"_s, QString()},
        {u"name"_s, folderName},
        {u"path"_s, folderName},
        {u"type"_s, u"dir"_s},
        {u"size"_s, 0},
        {u"mtime"_s, 0},
        {u"etag"_s, QString()},
        {u"permissions"_s, permissions},
        {u"isShared"_s, false},
        {u"actions"_s, QJsonArray()},
    };
}

QJsonObject VfsSpace::rootItem() const
{
    return rootItemJson(_spaceId, _folderName, isLeftover() ? u"D"_s : u"CK"_s);
}

void VfsSpace::setBlockedReason(const QString &reason)
{
    _blockedReason = reason;
}

QString VfsSpace::permissionsFor(const SyncJournalFileRecord &record) const
{
    if (isLeftover()) {
        return u"D"_s;
    }
    return record.remotePerm().isNull() ? QString() : record.remotePerm().toString();
}

QJsonObject VfsSpace::itemJson(const SyncJournalFileRecord &record, const QByteArray &parentId) const
{
    QByteArray parent = parentId;
    if (parent.isEmpty()) {
        const QString parentRelativePath = parentPath(record.path());
        parent = parentRelativePath.isEmpty() ? _spaceId.toUtf8() : _journal->getFileRecord(parentRelativePath).fileId();
    }
    return {
        {u"space"_s, _spaceId},
        {u"fileId"_s, QString::fromUtf8(record.fileId())},
        {u"parentId"_s, QString::fromUtf8(parent)},
        {u"name"_s, record.name()},
        {u"path"_s, joinPath(_folderName, record.path())},
        {u"type"_s, record.isDirectory() ? u"dir"_s : u"file"_s},
        {u"size"_s, static_cast<qint64>(record.size())},
        {u"mtime"_s, static_cast<qint64>(record.modtime())},
        {u"etag"_s, record.etag()},
        {u"permissions"_s, permissionsFor(record)},
        {u"isShared"_s, record.isShared()},
        {u"sharedWithMe"_s, GraphApi::Space::isShareJail(_spaceId)},
        {u"actions"_s, _host ? QJsonArray::fromStringList(_host->itemActions(record)) : QJsonArray()},
    };
}

SyncJournalFileRecord VfsSpace::recordForFileId(const QByteArray &fileId) const
{
    SyncJournalFileRecord out;
    if (fileId.isEmpty()) {
        return out;
    }
    _journal->getFileRecordsByFileId(fileId, [&out](const SyncJournalFileRecord &record) {
        if (!out.isValid()) {
            out = record;
        }
    });
    return out;
}

VfsError VfsSpace::missingItemError(const QByteArray &fileId) const
{
    if (_account && !_account->isLoaded()) {
        return {VfsErrorCode::Unavailable, tr("The account is still loading")};
    }
    return {VfsErrorCode::NotFound, tr("Unknown item %1").arg(QString::fromUtf8(fileId))};
}

Result<QString, VfsError> VfsSpace::relativePathForFileId(const QByteArray &fileId) const
{
    if (fileId == _spaceId.toUtf8()) {
        return QString();
    }
    const auto record = recordForFileId(fileId);
    if (!record.isValid()) {
        return missingItemError(fileId);
    }
    return record.path();
}

VfsReply VfsSpace::item(const QByteArray &fileId) const
{
    if (fileId == _spaceId.toUtf8()) {
        return rootItem();
    }
    const auto record = recordForFileId(fileId);
    if (!record.isValid()) {
        return missingItemError(fileId);
    }
    return itemJson(record);
}

Result<QJsonArray, VfsError> VfsSpace::children(const QByteArray &parentId) const
{
    const auto path = relativePathForFileId(parentId);
    if (!path) {
        return path.error();
    }
    QJsonArray out;
    _journal->listFilesInPath(*path, [&](const SyncJournalFileRecord &record) { out.append(itemJson(record, parentId)); });
    return out;
}

void VfsSpace::appendAllItems(QJsonArray &out) const
{
    out.append(rootItem());
    QHash<QString, QByteArray> idForPath{{QString(), _spaceId.toUtf8()}};
    _journal->getFilesBelowPath(QString(), [&](const SyncJournalFileRecord &record) {
        if (record.isDirectory()) {
            idForPath.insert(record.path(), record.fileId());
        }
        const QByteArray parentId = idForPath.value(parentPath(record.path()));
        out.append(itemJson(record, parentId));
    });
}

bool VfsSpace::isExcluded(const QString &relativePath, ItemType type) const
{
    if (!_engine) {
        return false;
    }
    const QString path = localPath(relativePath);
    const bool excluded = QFileInfo::exists(path) ? _engine->isExcluded(path) : _engine->isExcludedRemote(path, type);
    if (excluded && Utility::isConflictFile(relativePath) && _engine->account()->capabilities().uploadConflictFiles()) {
        return false;
    }
    return excluded;
}

QString VfsSpace::withPendingMoves(const QString &relativePath) const
{
    QString path = relativePath;
    for (const auto &change : _pending) {
        if (change->kind != Vfs::LocalChangeKind::Moved || change->oldPath.isEmpty()) {
            continue;
        }
        if (path == change->oldPath) {
            path = change->path;
        } else if (path.startsWith(change->oldPath + u'/')) {
            path = change->path + path.mid(change->oldPath.size());
        }
    }
    return path;
}

void VfsSpace::refreshInode(const QString &relativePath, uint64_t inode)
{
    if (inode == 0) {
        return;
    }
    _inodeRefreshes.insert(relativePath, inode);
    auto record = _journal->getFileRecord(relativePath);
    if (record.isValid() && record.inode() != inode) {
        record.setInode(inode);
        if (const auto result = _journal->setFileRecord(record); !result) {
            qCWarning(lcVfsSpace) << u"Failed to update the inode of" << relativePath << result.error();
        }
    }
}

void VfsSpace::localChangeInLeftover(Vfs::LocalChangeKind kind, const VfsReplyCallback &callback)
{
    if (kind == Vfs::LocalChangeKind::Removed) {
        callback(QJsonObject());
        return;
    }
    callback(VfsError{VfsErrorCode::CannotSync, tr("The space %1 is no longer synchronized").arg(_folderName)});
}

void VfsSpace::localChange(Vfs::LocalChangeKind kind, const QJsonObject &arguments, const VfsReplyCallback &callback)
{
    if (isLeftover()) {
        localChangeInLeftover(kind, callback);
        return;
    }
    if (!_engine || !_host) {
        callback(VfsError{VfsErrorCode::Unavailable, tr("The folder is not ready")});
        return;
    }
    if (!_blockedReason.isEmpty()) {
        callback(VfsError{VfsErrorCode::CannotSync, _blockedReason});
        return;
    }

    const QString name = arguments.value("name"_L1).toString();
    const QByteArray fileId = arguments.value("fileId"_L1).toString().toUtf8();
    const QByteArray parentId = arguments.value("parentId"_L1).toString().toUtf8();

    if (kind != Vfs::LocalChangeKind::Created && fileId == _spaceId.toUtf8()) {
        if (kind == Vfs::LocalChangeKind::Removed) {
            callback(VfsError{VfsErrorCode::Rejected, tr("Spaces can only be removed in the app")});
        } else {
            callback(itemReply(rootItem()));
        }
        return;
    }

    auto change = std::make_unique<PendingChange>();
    change->kind = kind;
    change->fileId = fileId;
    change->callback = callback;
    QSet<QString> touched;
    QString reportedPath;

    if (kind == Vfs::LocalChangeKind::Created) {
        const auto parent = relativePathForFileId(parentId);
        if (!parent) {
            callback(parent.error());
            return;
        }
        if (!isValidName(name)) {
            callback(VfsError{VfsErrorCode::Rejected, tr("Invalid name %1").arg(name)});
            return;
        }
        const QString path = joinPath(withPendingMoves(*parent), name);
        if (isExcluded(path, arguments.value("type"_L1).toString() == "dir"_L1 ? ItemTypeDirectory : ItemTypeFile)) {
            callback(VfsError{VfsErrorCode::Excluded, tr("%1 is excluded from synchronization").arg(path)});
            return;
        }
        const uint64_t inode = inodeOf(localPath(path));
        const auto existing = _journal->getFileRecord(path);
        const bool replacing = std::any_of(_pending.cbegin(), _pending.cend(),
            [&path](const auto &pending) { return pending->kind == Vfs::LocalChangeKind::Removed && pending->path == path; });
        if (existing.isValid() && !replacing) {
            if (existing.inode() == inode || arguments.value("mayAlreadyExist"_L1).toBool()) {
                refreshInode(path, inode);
                callback(itemReply(itemJson(existing)));
            } else {
                callback(VfsError{VfsErrorCode::Conflict, tr("%1 already exists").arg(path)});
            }
            return;
        }
        change->path = path;
        change->inode = inode;
        touched.insert(path);
        reportedPath = path;
    } else {
        const auto record = recordForFileId(fileId);
        if (!record.isValid()) {
            if (kind == Vfs::LocalChangeKind::Removed) {
                callback(QJsonObject());
            } else {
                callback(missingItemError(fileId));
            }
            return;
        }
        reportedPath = record.path();
        change->path = record.path();

        if (kind == Vfs::LocalChangeKind::Modified) {
            if (!arguments.value("content"_L1).toBool(true)) {
                callback(itemReply(itemJson(record)));
                return;
            }
            change->inode = inodeOf(localPath(record.path()));
            refreshInode(record.path(), change->inode);
            const QString baseEtag = arguments.value("baseEtag"_L1).toString();
            if (!baseEtag.isEmpty() && baseEtag != record.etag() && _uploadedEtags.value(record.fileId()) != record.etag()) {
                auto rewound = record;
                rewound.setEtag(baseEtag);
                if (const auto result = _journal->setFileRecord(rewound); !result) {
                    qCWarning(lcVfsSpace) << u"Failed to rewind the etag of" << record.path() << result.error();
                }
                _journal->schedulePathForRemoteDiscovery(record.path());
            }
            touched.insert(record.path());
        } else if (kind == Vfs::LocalChangeKind::Moved) {
            const auto parent = parentId.isEmpty() ? Result<QString, VfsError>(parentPath(record.path())) : relativePathForFileId(parentId);
            if (!parent) {
                callback(parent.error());
                return;
            }
            const QString newName = name.isEmpty() ? record.name() : name;
            if (!isValidName(newName)) {
                callback(VfsError{VfsErrorCode::Rejected, tr("Invalid name %1").arg(newName)});
                return;
            }
            const QString newPath = joinPath(withPendingMoves(*parent), newName);
            if (isExcluded(newPath)) {
                if (auto *vfs = _host->spaceVfs()) {
                    vfs->localChangeReported(Vfs::LocalChangeKind::Removed, record.path(), {});
                }
                _host->requestSync({record.path()});
                callback(VfsError{VfsErrorCode::Excluded, tr("%1 is excluded from synchronization").arg(newPath)});
                return;
            }
            change->oldPath = record.path();
            change->path = newPath;
            reportedPath = newPath;
            change->inode = inodeOf(localPath(newPath));
            refreshInode(record.path(), change->inode);
            touched.insert(record.path());
            touched.insert(newPath);
        } else {
            touched.insert(record.path());
        }
    }

    change->minGeneration = _generation + 1;
    change->timeout = std::make_unique<QTimer>();
    change->timeout->setSingleShot(true);
    change->timeout->setInterval(replyTimeout);
    PendingChange *raw = change.get();
    connect(change->timeout.get(), &QTimer::timeout, this, [this, raw] {
        const auto it = std::find_if(_pending.begin(), _pending.end(), [raw](const auto &p) { return p.get() == raw; });
        if (it == _pending.end()) {
            return;
        }
        auto expired = std::move(*it);
        _pending.erase(it);
        abandon(*expired);
        expired->callback(VfsError{VfsErrorCode::Unavailable, tr("The change was not synchronized in time")});
    });
    change->timeout->start();
    const QString oldPath = change->oldPath;
    _pending.push_back(std::move(change));

    if (auto *vfs = _host->spaceVfs()) {
        vfs->localChangeReported(kind, reportedPath, oldPath);
    }
    _host->requestSync(touched);
}

void VfsSpace::slotSyncStarting()
{
    ++_generation;
    for (const auto &change : _pending) {
        if (change->minGeneration <= _generation) {
            change->timeout->stop();
        }
    }
    const auto refreshes = std::exchange(_inodeRefreshes, {});
    for (auto it = refreshes.cbegin(); it != refreshes.cend(); ++it) {
        refreshInode(it.key(), it.value());
    }
    _inodeRefreshes.clear();
}

void VfsSpace::slotItemCompleted(const SyncFileItemPtr &item)
{
    const bool applied = item->_status == SyncFileItem::Success || item->_status == SyncFileItem::Conflict || item->_status == SyncFileItem::Restoration;
    if (_account && applied && !item->_fileId.isEmpty()) {
        switch (item->instruction()) {
        case CSYNC_INSTRUCTION_REMOVE:
            _account->changeLog()->addRemoved({_spaceId, item->_fileId});
            break;
        case CSYNC_INSTRUCTION_NEW:
        case CSYNC_INSTRUCTION_SYNC:
        case CSYNC_INSTRUCTION_CONFLICT:
        case CSYNC_INSTRUCTION_RENAME:
        case CSYNC_INSTRUCTION_TYPE_CHANGE:
        case CSYNC_INSTRUCTION_UPDATE_METADATA:
            _account->changeLog()->addChanged({_spaceId, item->_fileId});
            break;
        default:
            break;
        }
    }
    if (item->_status == SyncFileItem::Success && !item->_fileId.isEmpty()) {
        const bool content = item->instruction() == CSYNC_INSTRUCTION_NEW || item->instruction() == CSYNC_INSTRUCTION_SYNC
            || item->instruction() == CSYNC_INSTRUCTION_TYPE_CHANGE;
        if (content && item->_direction == SyncFileItem::Up) {
            if (_uploadedEtags.size() >= maxUploadedEtags) {
                _uploadedEtags.clear();
            }
            _uploadedEtags.insert(item->_fileId, item->_etag);
        } else if (item->_direction == SyncFileItem::Down) {
            _uploadedEtags.remove(item->_fileId);
        }
    }

    for (const auto &change : _pending) {
        if (change->minGeneration > _generation) {
            continue;
        }
        const bool matches = item->localName() == change->path || item->destination() == change->path
            || (!change->oldPath.isEmpty() && item->localName() == change->oldPath) || (!change->fileId.isEmpty() && item->_fileId == change->fileId);
        if (!matches) {
            continue;
        }
        const bool content = item->instruction() == CSYNC_INSTRUCTION_NEW || item->instruction() == CSYNC_INSTRUCTION_SYNC
            || item->instruction() == CSYNC_INSTRUCTION_TYPE_CHANGE;
        if ((item->_direction == SyncFileItem::Down && content) || item->instruction() == CSYNC_INSTRUCTION_CONFLICT) {
            change->downloaded = true;
        }
    }
}

bool VfsSpace::createNotUploadedYet(const PendingChange &change) const
{
    if (change.kind != Vfs::LocalChangeKind::Created || change.followUps >= maxFollowUpSyncs || _journal->getFileRecord(change.path).isValid()
        || (change.inode != 0 && _journal->getFileRecordByInode(change.inode).isValid())) {
        return false;
    }
    const QFileInfo info(localPath(change.path));
    return info.exists() && !isExcluded(change.path, info.isDir() ? ItemTypeDirectory : ItemTypeFile) && !_journal->errorBlacklistEntry(change.path).isValid();
}

void VfsSpace::abandon(const PendingChange &change)
{
    if (auto *vfs = _host->spaceVfs()) {
        vfs->localChangeAbandoned(change.kind, change.path);
    }
}

bool VfsSpace::contentNotUploadedYet(const PendingChange &change) const
{
    if (change.kind != Vfs::LocalChangeKind::Modified || change.downloaded || change.followUps >= maxFollowUpSyncs) {
        return false;
    }
    const auto record = recordForFileId(change.fileId);
    if (!record.isValid() || record.isDirectory() || _journal->errorBlacklistEntry(record.path()).isValid()) {
        return false;
    }
    const QFileInfo info(localPath(record.path()));
    return info.isFile() && (info.size() != record.size() || FileSystem::getModTime(info.absoluteFilePath()) != record.modtime());
}

void VfsSpace::slotSyncFinished()
{
    std::vector<std::unique_ptr<PendingChange>> ready;
    QSet<QString> followUp;
    for (auto it = _pending.begin(); it != _pending.end();) {
        if ((*it)->minGeneration > _generation) {
            ++it;
        } else if (contentNotUploadedYet(**it)) {
            ++(*it)->followUps;
            (*it)->minGeneration = _generation + 1;
            followUp.insert(recordForFileId((*it)->fileId).path());
            ++it;
        } else if (createNotUploadedYet(**it)) {
            const QString parent = QFileInfo((*it)->path).path();
            if (parent == "."_L1 || _journal->getFileRecord(parent).isValid()) {
                ++(*it)->followUps;
            }
            (*it)->minGeneration = _generation + 1;
            followUp.insert((*it)->path);
            ++it;
        } else {
            ready.push_back(std::move(*it));
            it = _pending.erase(it);
        }
    }
    for (const auto &change : ready) {
        resolve(*change);
    }
    if (followUp.isEmpty()) {
        return;
    }
    if (SyncEngine::minimumFileAgeForUpload == std::chrono::seconds::zero()) {
        _host->requestSync(followUp);
    } else {
        QTimer::singleShot(SyncEngine::minimumFileAgeForUpload, this, [this, followUp] { _host->requestSync(followUp); });
    }
}

void VfsSpace::resolve(PendingChange &change)
{
    const auto failure = [this, &change] {
        const auto entry = _journal->errorBlacklistEntry(change.path);
        if (entry.isValid()) {
            return VfsError{VfsErrorCode::CannotSync, entry._errorString};
        }
        if (isExcluded(change.path)) {
            return VfsError{VfsErrorCode::Excluded, tr("%1 is excluded from synchronization").arg(change.path)};
        }
        return VfsError{VfsErrorCode::Unavailable, tr("%1 was not synchronized yet").arg(change.path)};
    };

    switch (change.kind) {
    case Vfs::LocalChangeKind::Removed:
        if (recordForFileId(change.fileId).isValid()) {
            change.callback(VfsError{VfsErrorCode::Rejected, tr("%1 can't be deleted on the server").arg(change.path)});
        } else {
            change.callback(QJsonObject());
        }
        return;
    case Vfs::LocalChangeKind::Created: {
        auto record = _journal->getFileRecord(change.path);
        if (!record.isValid() && change.inode != 0) {
            record = _journal->getFileRecordByInode(change.inode);
        }
        if (record.isValid()) {
            change.callback(itemReply(itemJson(record), change.downloaded));
        } else {
            const auto error = failure();
            if (error.code == VfsErrorCode::Unavailable) {
                abandon(change);
            }
            change.callback(error);
        }
        return;
    }
    case Vfs::LocalChangeKind::Modified:
    case Vfs::LocalChangeKind::Moved: {
        const auto record = recordForFileId(change.fileId);
        if (!record.isValid()) {
            change.callback(missingItemError(change.fileId));
            return;
        }
        if (change.kind == Vfs::LocalChangeKind::Modified && !change.downloaded && _journal->errorBlacklistEntry(change.path).isValid()) {
            change.callback(failure());
            return;
        }
        change.callback(itemReply(itemJson(record), change.downloaded));
        return;
    }
    }
}

Result<HydrationJob *, VfsError> VfsSpace::hydrate(const QByteArray &fileId, std::unique_ptr<QIODevice> &&device, QObject *parent)
{
    if (isLeftover()) {
        return VfsError{VfsErrorCode::CannotSync, tr("The space %1 is no longer synchronized").arg(_folderName)};
    }
    if (!_blockedReason.isEmpty()) {
        return VfsError{VfsErrorCode::CannotSync, _blockedReason};
    }
    const auto record = recordForFileId(fileId);
    if (!record.isValid()) {
        return missingItemError(fileId);
    }
    if (record.isDirectory()) {
        return VfsError{VfsErrorCode::Rejected, tr("%1 is a folder").arg(record.path())};
    }
    auto *vfs = _host ? _host->spaceVfs() : nullptr;
    if (!vfs) {
        return VfsError{VfsErrorCode::Unavailable, tr("The folder is not ready")};
    }
    return new HydrationJob(vfs, fileId, std::move(device), parent);
}

}
