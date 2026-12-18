// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "vfs_macfileprovider.h"

#include "libsync/common/syncjournaldb.h"
#include "libsync/filesystem.h"
#include "libsync/syncengine.h"

#include <QDir>
#include <QLoggingCategory>

#include <sys/stat.h>

using namespace Qt::Literals::StringLiterals;

namespace OCC {

Q_LOGGING_CATEGORY(lcMacFileProvider, "sync.vfs.macfileprovider", QtInfoMsg)

VfsMacFileProvider::VfsMacFileProvider(QObject *parent)
    : Vfs(parent)
{
}

VfsMacFileProvider::~VfsMacFileProvider() = default;

Vfs::Mode VfsMacFileProvider::mode() const
{
    return Mode::MacFileProvider;
}

void VfsMacFileProvider::stop() { }

void VfsMacFileProvider::unregisterFolder() { }

bool VfsMacFileProvider::socketApiPinStateActionsShown() const
{
    return false;
}

bool VfsMacFileProvider::appliesLocalChangesExternally() const
{
    return true;
}

bool VfsMacFileProvider::isLocalItemRemoved(const QString &relativePath) const
{
    if (_removed.contains(relativePath)) {
        return true;
    }
    for (QString parent = relativePath.section('/'_L1, 0, -2); !parent.isEmpty(); parent = parent.section('/'_L1, 0, -2)) {
        if (_removedFolders.contains(parent)) {
            return true;
        }
    }
    return false;
}

bool VfsMacFileProvider::isLocalItemReported(const QString &relativePath) const
{
    return _reported.contains(relativePath) || _modified.contains(relativePath);
}

bool VfsMacFileProvider::isLocalItemMovedAway(const QString &relativePath) const
{
    return _movedAway.contains(relativePath);
}

bool VfsMacFileProvider::isDataless(const QString &absolutePath, bool directory) const
{
    if (_datalessCheck) {
        return _datalessCheck(absolutePath);
    }
    struct stat info;
    if (lstat(FileSystem::toFilesystemPath(absolutePath).c_str(), &info) != 0) {
        return false;
    }
    return (directory ? S_ISDIR(info.st_mode) : S_ISREG(info.st_mode)) && (info.st_flags & SF_DATALESS);
}

bool VfsMacFileProvider::isDatalessDirectory(const QString &absolutePath) const
{
    return isDataless(absolutePath, true);
}

void VfsMacFileProvider::localChangeReported(LocalChangeKind kind, const QString &relativePath, const QString &oldRelativePath)
{
    if (kind == LocalChangeKind::Moved && !oldRelativePath.isEmpty()) {
        _movedAway.insert(oldRelativePath, relativePath);
    }
    if (kind == LocalChangeKind::Created || kind == LocalChangeKind::Moved) {
        _reported.insert(relativePath);
        _movedAway.remove(relativePath);
        _removed.remove(relativePath);
        _removedFolders.remove(relativePath);
        return;
    }
    if (kind == LocalChangeKind::Modified) {
        _modified.insert(relativePath);
        return;
    }
    if (kind != LocalChangeKind::Removed) {
        return;
    }
    _movedAway.remove(relativePath);
    _removed.insert(relativePath);
    if (params().journal && params().journal->getFileRecord(relativePath).isDirectory()) {
        _removedFolders.insert(relativePath);
    }
}

void VfsMacFileProvider::localChangeAbandoned(LocalChangeKind kind, const QString &relativePath)
{
    if (kind == LocalChangeKind::Created || kind == LocalChangeKind::Moved) {
        _reported.remove(relativePath);
        _movedAway.removeIf([&relativePath](const auto &entry) { return entry.value() == relativePath; });
    } else if (kind == LocalChangeKind::Modified) {
        _modified.remove(relativePath);
    }
}

void VfsMacFileProvider::slotItemCompleted(const SyncFileItemPtr &item)
{
    _movedAway.removeIf([&item](const auto &entry) { return entry.value() == item->destination(); });
    if (item->_status != SyncFileItem::Success) {
        return;
    }
    _reported.remove(item->destination());
    if (item->instruction() == CSYNC_INSTRUCTION_RENAME) {
        if (_modified.remove(item->localName())) {
            _modified.insert(item->destination());
        }
    } else if (item->_direction == SyncFileItem::Up) {
        _modified.remove(item->destination());
    }
    if (item->instruction() != CSYNC_INSTRUCTION_REMOVE) {
        return;
    }
    _removed.remove(item->localName());
    _removedFolders.remove(item->localName());
}

Result<void, QString> VfsMacFileProvider::createPlaceholder(const SyncFileItem &)
{
    return {};
}

bool VfsMacFileProvider::needsMetadataUpdate(const SyncFileItem &)
{
    return false;
}

bool VfsMacFileProvider::isDehydratedPlaceholder(const QString &filePath)
{
    return isDataless(filePath, false);
}

bool VfsMacFileProvider::setPinState(const QString &, PinState)
{
    return true;
}

Optional<PinState> VfsMacFileProvider::pinState(const QString &)
{
    return PinState::OnlineOnly;
}

Vfs::AvailabilityResult VfsMacFileProvider::availability(const QString &)
{
    return VfsItemAvailability::OnlineOnly;
}

LocalInfo VfsMacFileProvider::statTypeVirtualFile(LocalInfo &&fileInfo)
{
    if (fileInfo.type() == ItemTypeFile && isDataless(FileSystem::fromFilesystemPath(fileInfo.path()), false)) {
        fileInfo.setType(ItemTypeVirtualFile);
    }
    return std::move(fileInfo);
}

void VfsMacFileProvider::setDatalessCheck(const DatalessCheck &check)
{
    _datalessCheck = check;
}

void VfsMacFileProvider::fileStatusChanged(const QString &, SyncFileStatus) { }

Result<Vfs::ConvertToPlaceholderResult, QString> VfsMacFileProvider::updateMetadata(const SyncFileItem &, const QString &, const QString &)
{
    return {ConvertToPlaceholderResult::Ok};
}

void VfsMacFileProvider::startImpl(const VfsSetupParams &params)
{
    if (auto *engine = params.syncEngine()) {
        connect(engine, &SyncEngine::itemCompleted, this, &VfsMacFileProvider::slotItemCompleted);
    }
    Q_EMIT started();
}

Result<void, QString> MacFileProviderVfsPluginFactory::prepare(const QString &path, const QUuid &) const
{
    const QString cloudStorage = QDir::homePath() + "/Library/CloudStorage/"_L1;
    if (!QDir::cleanPath(path).startsWith(cloudStorage)) {
        return tr("Files on demand on macOS require a folder below %1, but the folder is %2").arg(cloudStorage, path);
    }
    return {};
}

}
