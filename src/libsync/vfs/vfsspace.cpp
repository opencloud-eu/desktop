// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "libsync/vfs/vfsspace.h"

#include "libsync/common/syncjournaldb.h"
#include "libsync/syncengine.h"
#include "libsync/vfs/hydrationjob.h"
#include "libsync/vfs/vfsaccount.h"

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
    connect(engine, &SyncEngine::itemCompleted, this, &VfsSpace::slotItemCompleted);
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

VfsSpace::~VfsSpace() = default;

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

QJsonObject VfsSpace::rootItem() const
{
    return {
        {u"space"_s, _spaceId},
        {u"fileId"_s, _spaceId},
        {u"parentId"_s, QString()},
        {u"name"_s, _folderName},
        {u"path"_s, _folderName},
        {u"type"_s, u"dir"_s},
        {u"size"_s, 0},
        {u"mtime"_s, 0},
        {u"etag"_s, QString()},
        {u"permissions"_s, isLeftover() ? u"D"_s : u"CK"_s},
        {u"isShared"_s, false},
        {u"actions"_s, QJsonArray()},
    };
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
}

Result<HydrationJob *, VfsError> VfsSpace::hydrate(const QByteArray &fileId, std::unique_ptr<QIODevice> &&device, QObject *parent)
{
    if (isLeftover()) {
        return VfsError{VfsErrorCode::CannotSync, tr("The space %1 is no longer synchronized").arg(_folderName)};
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
