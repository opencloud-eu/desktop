// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Klaas Freitag <freitag@owncloud.com>

#include "gui/folderman.h"

#ifdef Q_OS_MACOS
#include "gui/macOS/fileproviderfolders.h"
#endif

#include "gui/accountmanager.h"
#include "gui/accountstate.h"
#include "gui/folder.h"
#include "gui/folderdefinition.h"
#include "gui/guiutility.h"
#include "gui/lockwatcher.h"
#include "gui/networkinformation.h"
#include "gui/scheduling/syncscheduler.h"
#include "gui/socketapi/socketapi.h"
#include "libsync/account.h"
#include "libsync/common/asserts.h"
#include "libsync/configfile.h"
#include "libsync/syncengine.h"
#include "libsync/syncresult.h"
#include "libsync/theme.h"
#include "libsync/vfs/vfsaccount.h"
#include "resources/jsontheme.h"

#ifdef Q_OS_WIN
#include "libsync/common/utility_win.h"
#endif

#include <QDir>
#include <QMessageBox>

using namespace Qt::Literals::StringLiterals;
using namespace std::chrono;
using namespace std::chrono_literals;

namespace {

QAnyStringView foldersC()
{
    return QAnyStringView("Folders");
}

qsizetype numberOfSyncJournals(const QString &path)
{
    return QDir(path).entryList({ QStringLiteral(".sync_*.db"), QStringLiteral("._sync_*.db") }, QDir::Hidden | QDir::Files).size();
}
}

namespace OCC {
Q_LOGGING_CATEGORY(lcFolderMan, "gui.folder.manager", QtInfoMsg)

void TrayOverallStatusResult::addResult(Folder *f)
{
    _overallStatus._numNewConflictItems += f->syncResult()._numNewConflictItems;
    _overallStatus._numErrorItems += f->syncResult()._numErrorItems;
    _overallStatus._numBlacklistErrors += f->syncResult()._numBlacklistErrors;

    auto time = f->lastSyncTime();
    if (time > lastSyncDone) {
        lastSyncDone = time;
    }

    auto status = f->isSyncPaused() || NetworkInformation::instance()->isBehindCaptivePortal() || NetworkInformation::instance()->isMetered()
        ? SyncResult::Paused
        : f->syncResult().status();
    if (status == SyncResult::Undefined) {
        status = SyncResult::Problem;
    }
    if (status > _overallStatus.status()) {
        _overallStatus.setStatus(status);
    }
}

const SyncResult &TrayOverallStatusResult::overallStatus() const
{
    return _overallStatus;
}

FolderMan *FolderMan::_instance = nullptr;

FolderMan::FolderMan()
    : _lockWatcher(new LockWatcher)
    , _scheduler(new SyncScheduler(this))
    , _socketApi(new SocketApi)
{
    auto updateSyncRoots = [] {
        // set the metadata for a sync root, depending on the number of accounts
        for (const auto &accountStatePtr : AccountManager::instance()->accounts()) {
            if (accountStatePtr->account()->hasDefaultSyncRoot()) {
                Utility::setupFavLink(accountStatePtr->account()->defaultSyncRoot(),
                    AccountManager::instance()->accounts().size() == 1
                        ? Resources::JsonTheme::instance().applicationName()
                        : u"%1 - %2"_s.arg(Resources::JsonTheme::instance().applicationName(), accountStatePtr->account()->davDisplayName()),
                    accountStatePtr->account()->davDisplayName(), true);
            }
        }
    };
    updateSyncRoots();
    connect(AccountManager::instance(), &AccountManager::accountAdded, this, updateSyncRoots);

    connect(AccountManager::instance(), &AccountManager::accountRemoved,
        this, &FolderMan::slotRemoveFoldersForAccount);
    connect(AccountManager::instance(), &AccountManager::accountRemoved, this, [this](const AccountStatePtr &accountState) {
        if (auto *account = _vfsAccounts.take(accountState->account()->uuid())) {
            account->deleteLater();
        }
    });
#ifdef Q_OS_MACOS
    connect(AccountManager::instance(), &AccountManager::accountDeleted, this, [this](const QUuid &uuid) {
        if (usesFileProvider()) {
            fileProvider()->accountDeleted(uuid);
        }
    });
#endif

    connect(_lockWatcher.data(), &LockWatcher::fileUnlocked, this, [this](const QString &path, FileSystem::LockMode) {
        if (Folder *f = folderForPath(path)) {
            // Treat this equivalently to the file being reported by the file watcher
            f->slotWatchedPathsChanged({path}, Folder::ChangeReason::UnLock);
        }
    });
}

FolderMan *FolderMan::instance()
{
    Q_ASSERT(_instance);
    return _instance;
}

FolderMan::~FolderMan()
{
    unloadAndDeleteAllFolders();
    qDeleteAll(_folders);
    _instance = nullptr;
}

const QVector<Folder *> &FolderMan::folders() const
{
    return _folders;
}

void FolderMan::unloadFolder(Folder *f)
{
    Q_ASSERT(f);

    bool hiddenFiles = ignoreHiddenFiles();

    _folders.removeAll(f);
    _socketApi->slotUnregisterPath(f);


    if (!f->hasSetupError()) {
        disconnect(f, nullptr, _socketApi.get(), nullptr);
        disconnect(f, nullptr, this, nullptr);
        disconnect(f, nullptr, &f->syncEngine().syncFileStatusTracker(), nullptr);
        disconnect(&f->syncEngine(), nullptr, f, nullptr);
        disconnect(
            &f->syncEngine().syncFileStatusTracker(), &SyncFileStatusTracker::fileStatusChanged, _socketApi.get(), &SocketApi::broadcastStatusPushMessage);
    }

    if (_folders.isEmpty() && hiddenFiles == false) {
        // Folders list empty, setting reverts to true
        Q_EMIT ignoreHiddenFilesChanged(true);
    }
}

void FolderMan::unloadAndDeleteAllFolders()
{
    if (!_folders.isEmpty()) {
        // clear the list of existing folders.
        saveFolders();
        const auto folders = std::move(_folders);
        for (auto *folder : folders) {
            // unload and disconnect all signals
            unloadFolder(folder);
            folder->deleteLater();
        }
    }
}

void FolderMan::registerFolderWithSocketApi(Folder *folder)
{
    if (!folder)
        return;
    if (!QDir(folder->path()).exists())
        return;

    // register the folder with the socket API
    if (folder->canSync())
        _socketApi->slotRegisterPath(folder);
}

std::optional<qsizetype> FolderMan::loadFolders()
{
    qCInfo(lcFolderMan) << u"Setup folders from settings file";

    auto settings = ConfigFile::makeSettings();
    const auto size = settings.beginReadArray(foldersC());

    for (auto i = 0; i < size; ++i) {
        settings.setArrayIndex(i);
        FolderDefinition folderDefinition = FolderDefinition::load(settings);

#ifdef Q_OS_MACOS
        if (folderDefinition.virtualFilesMode == Vfs::Mode::MacFileProvider) {
            fileProvider()->deferDefinition(std::move(folderDefinition));
            continue;
        }
#endif
        if (SyncJournalDb::dbIsTooNewForClient(folderDefinition.absoluteJournalPath())) {
            continue;
        }

        auto vfs = VfsPluginManager::instance().createVfsFromPlugin(folderDefinition.virtualFilesMode);
        if (!vfs) {
            // TODO: Must do better error handling
            qFatal("Could not load plugin");
        }
        auto account = AccountManager::instance()->account(folderDefinition.accountUUID());
        if (account.isNull()) {
            qFatal("Could not load account");
        }
        addFolderInternal(std::move(folderDefinition), account, std::move(vfs));
    }
    settings.endArray();

    Q_EMIT folderListChanged();

    return _folders.size();
}

void FolderMan::saveFolders()
{
    auto settings = ConfigFile::makeSettings();
    settings.remove(foldersC());
    settings.beginWriteArray(foldersC());
    int i = 0;
    for (const auto folder : std::as_const(_folders)) {
        settings.setArrayIndex(i++);
        auto definitionToSave = folder->_definition;
        // with spaces we rely on the space id
        // we save the dav URL nevertheless to have it available during startup
        definitionToSave.setWebDavUrl(folder->webDavUrl());
        definitionToSave.setDisplayName(folder->displayName());
        FolderDefinition::save(settings, definitionToSave);
    }
#ifdef Q_OS_MACOS
    if (_fileProvider) {
        for (const auto &definition : _fileProvider->deferredDefinitions()) {
            settings.setArrayIndex(i++);
            FolderDefinition::save(settings, definition);
        }
    }
#endif
    settings.endArray();
}

bool FolderMan::ensureJournalGone(const QString &journalDbFile)
{
    // remove the old journal file
    while (QFile::exists(journalDbFile) && !QFile::remove(journalDbFile)) {
        qCWarning(lcFolderMan) << u"Could not remove old db file at" << journalDbFile;
        int ret = QMessageBox::warning(nullptr, tr("Could not reset folder state"),
            tr("An old sync journal %1 was found, "
               "but could not be removed. Please make sure "
               "that no application is currently using it.")
                .arg(QDir::fromNativeSeparators(QDir::cleanPath(journalDbFile))),
            QMessageBox::Retry | QMessageBox::Abort);
        if (ret == QMessageBox::Abort) {
            return false;
        }
    }
    return true;
}

SocketApi *FolderMan::socketApi()
{
    return _socketApi.get();
}

VfsAccount *FolderMan::vfsAccount(const QUuid &accountUuid)
{
    auto &account = _vfsAccounts[accountUuid];
    if (!account) {
        account = new VfsAccount(accountUuid, this);
#ifdef Q_OS_MACOS
        if (_fileProvider) {
            _fileProvider->vfsAccountCreated(account);
        }
#endif
    }
    return account;
}

bool FolderMan::usesFileProvider()
{
    return VfsPluginManager::instance().bestAvailableVfsMode() == Vfs::Mode::MacFileProvider;
}

#ifdef Q_OS_MACOS
FileProviderFolders *FolderMan::fileProvider()
{
    if (!_fileProvider) {
        _fileProvider = new FileProviderFolders(this);
        connect(_fileProvider, &FileProviderFolders::warningChanged, this, &FolderMan::fileProviderWarningChanged);
        for (auto *account : std::as_const(_vfsAccounts)) {
            _fileProvider->vfsAccountCreated(account);
        }
    }
    return _fileProvider;
}
#endif

void FolderMan::startFileProvider()
{
#ifdef Q_OS_MACOS
    if (usesFileProvider() || _fileProvider) {
        fileProvider()->start();
    }
#endif
}

void FolderMan::reimportFileProviderSpace([[maybe_unused]] Folder *folder)
{
#ifdef Q_OS_MACOS
    fileProvider()->reimport(folder);
#endif
}

QString FolderMan::fileProviderWarning() const
{
#ifdef Q_OS_MACOS
    if (_fileProvider) {
        return _fileProvider->warning();
    }
#endif
    return {};
}

void FolderMan::slotFolderCanSyncChanged()
{
    Folder *f = qobject_cast<Folder *>(sender());
    OC_ASSERT(f);
    if (f->canSync()) {
        _socketApi->slotRegisterPath(f);
    } else {
        _socketApi->slotUnregisterPath(f);
    }
}

void FolderMan::scheduleAllFolders()
{
    for (auto *f : std::as_const(_folders)) {
        if (f && f->canSync()) {
            scheduler()->enqueueFolder(f);
        }
    }
}

void FolderMan::slotSyncOnceFileUnlocks(const QString &path, FileSystem::LockMode mode)
{
    _lockWatcher->addFile(path, mode);
}

void FolderMan::slotIsConnectedChanged()
{
    AccountStatePtr accountState(qobject_cast<AccountState *>(sender()));
    if (!accountState) {
        return;
    }
    QString accountName = accountState->account()->displayNameWithHost();

    if (accountState->isConnected()) {
        qCInfo(lcFolderMan) << u"Account" << accountName << u"connected, scheduling its folders";

        for (auto *f : std::as_const(_folders)) {
            if (f->accountState() == accountState && f->canSync()) {
                scheduler()->enqueueFolder(f);
            }
        }
    } else if (accountState->state() == AccountState::State::Disconnected || accountState->state() == AccountState::State::SignedOut) {
        qCInfo(lcFolderMan) << u"Account" << accountName << u"disconnected or paused, terminating or descheduling sync folders";

        if (scheduler()->currentSync() && scheduler()->currentSync()->accountState() == accountState) {
            scheduler()->terminateCurrentSync(tr("Account disconnected or paused"));
        }
    }
}

// only enable or disable foldermans will schedule and do syncs.
// this is not the same as Pause and Resume of folders.
void FolderMan::setSyncEnabled(bool enabled)
{
    if (enabled) {
        // We have things in our queue that were waiting for the connection to come back on.
        scheduler()->start();
    } else {
        scheduler()->stop();
    }
    qCInfo(lcFolderMan) << Q_FUNC_INFO << enabled;
    // force a redraw in case the network connect status changed
    Q_EMIT folderSyncStateChange(nullptr);
}

void FolderMan::slotRemoveFoldersForAccount(const AccountStatePtr &accountState)
{
    QList<Folder *> foldersToRemove;
    // reserve a magic number
    foldersToRemove.reserve(16);
    for (auto *folder : std::as_const(_folders)) {
        if (folder->accountState() == accountState) {
            foldersToRemove.append(folder);
        }
    }
    for (const auto &f : foldersToRemove) {
        removeFolder(f);
    }
}

void FolderMan::slotServerVersionChanged(Account *account)
{
    // Pause folders if the server version is unsupported
    if (account->serverSupportLevel() == Account::ServerSupportLevel::Unsupported) {
        qCWarning(lcFolderMan) << u"The server version is unsupported:" << account->capabilities().status().versionString()
                               << u"pausing all folders on the account";

        for (auto &f : std::as_const(_folders)) {
            if (f->accountState()->account().data() == account) {
                f->setSyncPaused(true);
            }
        }
    }
}

bool FolderMan::isAnySyncRunning() const
{
    if (_scheduler->hasCurrentRunningSyncRunning()) {
        return true;
    }

    for (auto f : _folders) {
        if (f->isSyncRunning())
            return true;
    }
    return false;
}

Folder *FolderMan::addFolder(const AccountStatePtr &accountState, const FolderDefinition &folderDefinition)
{
    // Choose a db filename
    auto definition = folderDefinition;
    definition.journalPath = SyncJournalDb::makeDbName(folderDefinition.localPath());

    if (!ensureJournalGone(definition.absoluteJournalPath())) {
        return nullptr;
    }

    auto vfs = VfsPluginManager::instance().createVfsFromPlugin(folderDefinition.virtualFilesMode);
    if (!vfs) {
        qCWarning(lcFolderMan) << u"Could not load plugin for mode" << folderDefinition.virtualFilesMode;
        return nullptr;
    }

    auto folder = addFolderInternal(definition, accountState, std::move(vfs));

    if (folder) {
        Q_EMIT folderSyncStateChange(folder);
        Q_EMIT folderListChanged();
    }
    saveFolders();

    return folder;
}

Folder *FolderMan::addFolderInternal(
    FolderDefinition folderDefinition,
    const AccountStatePtr &accountState,
    std::unique_ptr<Vfs> vfs)
{
    auto folder = new Folder(folderDefinition, accountState, std::move(vfs), this);

    qCInfo(lcFolderMan) << u"Adding folder to Folder Map " << folder << folder->path();
    _folders.push_back(folder);

    // See matching disconnects in unloadFolder().
    if (!folder->hasSetupError()) {
        connect(folder, &Folder::syncStateChange, _socketApi.get(), [folder, this] { _socketApi->slotUpdateFolderView(folder); });
        connect(folder, &Folder::syncStateChange, this, [folder, this] { Q_EMIT folderSyncStateChange(folder); });
        connect(folder, &Folder::canSyncChanged, this, &FolderMan::slotFolderCanSyncChanged);
        connect(
            &folder->syncEngine().syncFileStatusTracker(), &SyncFileStatusTracker::fileStatusChanged, _socketApi.get(), &SocketApi::broadcastStatusPushMessage);
        connect(folder, &Folder::watchedFileChangedExternally, &folder->syncEngine().syncFileStatusTracker(), &SyncFileStatusTracker::slotPathTouched);
        registerFolderWithSocketApi(folder);
    }
    return folder;
}

Folder *FolderMan::folderForPath(const QString &path, QString *relativePath)
{
    QString absolutePath = QDir::cleanPath(path) + QLatin1Char('/');

    for (auto *folder : std::as_const(_folders)) {
        const QString folderPath = folder->cleanPath() + QLatin1Char('/');

        if (FileSystem::isChildPathOf2(absolutePath, folderPath).testAnyFlag(FileSystem::ChildResult::IsChild)) {
            if (relativePath) {
                *relativePath = absolutePath.mid(folderPath.length());
                relativePath->chop(1); // we added a '/' above
            }
            return folder;
        }
    }

    if (relativePath)
        relativePath->clear();
    return nullptr;
}

void FolderMan::removeFolder(Folder *f)
{
    if (!OC_ENSURE(f)) {
        return;
    }

    qCInfo(lcFolderMan) << u"Removing " << f->path();

    if (scheduler()->currentSync() == f) {
        // abort the sync now
        scheduler()->terminateCurrentSync(tr("Folder is about to be removed"));
    }

    f->setSyncPaused(true);
#ifdef Q_OS_MACOS
    if (_fileProvider) {
        _fileProvider->folderAboutToBeRemoved(f);
    }
#endif
    f->wipeForRemoval();

    unloadFolder(f);

    Q_EMIT folderRemoved(f);
    Q_EMIT folderListChanged();

    f->deleteLater();
    saveFolders();
}

QString FolderMan::getBackupName(QString fullPathName) const
{
    if (fullPathName.endsWith(QLatin1String("/")))
        fullPathName.chop(1);

    if (fullPathName.isEmpty())
        return QString();

    QString newName = fullPathName + tr(" (backup)");
    QFileInfo fi(newName);
    int cnt = 2;
    do {
        if (fi.exists()) {
            newName = fullPathName + tr(" (backup %1)").arg(cnt++);
            fi.setFile(newName);
        }
    } while (fi.exists());

    return newName;
}


void FolderMan::setDirtyNetworkLimits()
{
    for (auto *f : std::as_const(_folders)) {
        // set only in busy folders. Otherwise they read the config anyway.
        if (f && f->isSyncRunning()) {
            f->setDirtyNetworkLimits();
        }
    }
}

TrayOverallStatusResult FolderMan::trayOverallStatus(const QVector<Folder *> &folders)
{
    TrayOverallStatusResult result;

    // if one of them has an error -> show error
    // if one is paused, but others ok, show ok
    //
    for (auto *folder : folders) {
        result.addResult(folder);
    }
    return result;
}

QString FolderMan::trayTooltipStatusString(
    const SyncResult &result, bool paused)
{
    QString folderMessage;
    switch (result.status()) {
    case SyncResult::Success:
        [[fallthrough]];
    case SyncResult::Problem:
        if (result.hasUnresolvedConflicts()) {
            folderMessage = tr("Sync was successful, unresolved conflicts.");
            break;
        }
        [[fallthrough]];
    default:
        return Utility::enumToDisplayName(result.status());
    }
    if (paused) {
        // sync is disabled.
        folderMessage = tr("%1 (Sync is paused)").arg(folderMessage);
    }
    return folderMessage;
}

static QString checkPathForSyncRootMarkingRecursive(const QString &path, FolderMan::NewFolderType folderType, const QUuid &accountUuid)
{
    std::pair<QString, QUuid> existingTags = Utility::getDirectorySyncRootMarkings(path);
    if (!existingTags.first.isEmpty()) {
        if (existingTags.first != Resources::JsonTheme::instance().organizationDomain()) {
            // another application uses this as spaces root folder
            return FolderMan::tr("The folder »%1« is already in use by application %2!").arg(path, existingTags.first);
        }

        // Looks good, it's our app, let's check the account tag:
        switch (folderType) {
        case FolderMan::NewFolderType::SpacesFolder:
            if (existingTags.second == accountUuid) {
                // Nice, that's what we like, the sync root for our account in our app. No error.
                return {};
            }
            [[fallthrough]];
        case FolderMan::NewFolderType::SpacesSyncRoot:
            // It's our application but we don't want to create a spaces folder, so it must be another space root
            return FolderMan::tr("The folder »%1« is already in use by another account.").arg(path);
        }
    }

    QString parent = QFileInfo(path).path();
    if (parent == path) { // root dir, stop recursing
        return {};
    }

    return checkPathForSyncRootMarkingRecursive(parent, folderType, accountUuid);
}

QString FolderMan::checkPathValidityRecursive(const QString &path, FolderMan::NewFolderType folderType, const QUuid &accountUuid)
{
    if (path.isEmpty()) {
        return FolderMan::tr("No valid folder selected!");
    }

#ifdef Q_OS_WIN
    QNtfsPermissionCheckGuard ntfs_perm;
#endif

    auto pathLenghtCheck = Folder::checkPathLength(path);
    if (!pathLenghtCheck) {
        return pathLenghtCheck.error();
    }

    const QFileInfo selectedPathInfo(path);
    if (!selectedPathInfo.exists()) {
        const QString parentPath = selectedPathInfo.path();
        if (parentPath != path) {
            return checkPathValidityRecursive(parentPath, folderType, accountUuid);
        }
        return FolderMan::tr("The selected path does not exist!");
    }

    if (numberOfSyncJournals(selectedPathInfo.filePath()) != 0) {
        return FolderMan::tr("The folder »%1« is used in a folder sync connection!").arg(QDir::toNativeSeparators(selectedPathInfo.filePath()));
    }

    // At this point we know there is no syncdb in the parent hyrarchy, check for spaces sync root.

    if (!selectedPathInfo.isDir()) {
        return FolderMan::tr("The selected path is not a folder!");
    }

    if (!selectedPathInfo.isWritable()) {
        return FolderMan::tr("You have no permission to write to the selected folder!");
    }

    return checkPathForSyncRootMarkingRecursive(path, folderType, accountUuid);
}

/*
 *  - spaces sync root not in syncdb folder
 *  - spaces sync root not in another spaces sync root
 *
 *  - space not in syncdb folder
 *  - space *can* be in sync root
 *  - space not in spaces sync root of other account (check with account uuid)
 */
QString FolderMan::checkPathValidityForNewFolder(const QString &path, NewFolderType folderType, const QUuid &accountUuid) const
{
    // check if the local directory isn't used yet in another sync
    if (path.isEmpty()) {
        return u"Passingg an empty path is not supported"_s;
    }
    const QString userDir = FileSystem::canonicalPath(path) + QLatin1Char('/');
    for (auto f : _folders) {
        const QString folderDir = FileSystem::canonicalPath(f->path()) + QLatin1Char('/');

        const auto isChild = FileSystem::isChildPathOf2(folderDir, userDir);
        if (isChild.testFlag(FileSystem::ChildResult::IsEqual)) {
            return tr("There is already a sync from the server to this local folder. "
                      "Please pick another local folder!");
        } else if (isChild.testFlag(FileSystem::ChildResult::IsChild)) {
            return tr("The local folder »%1« already contains a folder used in a folder sync connection. "
                      "Please pick another local folder!")
                .arg(QDir::toNativeSeparators(path));
        }

        if (FileSystem::isChildPathOf(userDir, folderDir)) {
            return tr("The local folder »%1« is already contained in a folder used in a folder sync connection. "
                      "Please pick another local folder!")
                .arg(QDir::toNativeSeparators(path));
        }
    }

    const auto result = checkPathValidityRecursive(path, folderType, accountUuid);
    if (!result.isEmpty()) {
        return tr("Please pick another local folder for »%1«.").arg(result);
    }
    return {};
}

QString FolderMan::findGoodPathForNewSyncFolder(
    const QString &basePath, const QString &newFolder, FolderMan::NewFolderType folderType, const QUuid &accountUuid)
{
    OC_ASSERT(!accountUuid.isNull() || folderType == FolderMan::NewFolderType::SpacesSyncRoot);

    // reserve extra characters to allow appending of a number
    const QString normalisedPath = FileSystem::createPortableFileName(basePath, newFolder, std::string_view(" (100)").size());

    // If the parent folder is a sync folder or contained in one, we can't
    // possibly find a valid sync folder inside it.
    // Example: Someone syncs their home directory. Then ~/foobar is not
    // going to be an acceptable sync folder path for any value of foobar.
    // If relativePath is empty, the path is equal to newFolder, and we will find a name in the following loop
    QString relativePath;
    if (FolderMan::instance()->folderForPath(FileSystem::canonicalPath(normalisedPath), &relativePath) && !relativePath.isEmpty()) {
        // Any path with that parent is going to be unacceptable,
        // so just keep it as-is.
        return FileSystem::canonicalPath(normalisedPath);
    }
    // Count attempts and give up eventually
    {
        QString folder = normalisedPath;
        for (int attempt = 2; attempt <= 100; ++attempt) {
            if (!QFileInfo::exists(folder) && FolderMan::instance()->checkPathValidityForNewFolder(folder, folderType, accountUuid).isEmpty()) {
                return FileSystem::canonicalPath(folder);
            }
            folder = normalisedPath + QStringLiteral(" (%1)").arg(attempt);
        }
    }
    // we failed to find a non existing path
    Q_ASSERT(false);
    return FileSystem::canonicalPath(normalisedPath);
}

bool FolderMan::ignoreHiddenFiles() const
{
    if (_folders.empty()) {
        return true;
    }
    return _folders.first()->ignoreHiddenFiles();
}

void FolderMan::setIgnoreHiddenFiles(bool ignore)
{
    bool changed = false;
    // Note that the setting will revert to 'true' if all folders
    // are deleted...
    for (auto *folder : std::as_const(_folders)) {
        if (folder->ignoreHiddenFiles() == ignore) {
            continue;
        }
        changed = true;
        folder->setIgnoreHiddenFiles(ignore);
        if (!ignore && folder->canSync()) {
            // sync the items that were hidden so far instead of waiting for the next scheduled run
            _scheduler->enqueueFolder(folder);
        }
    }
    saveFolders();

    if (changed) {
        Q_EMIT ignoreHiddenFilesChanged(ignore);
    }
}

bool FolderMan::isSpaceSynced(GraphApi::Space *space) const
{
    auto it = std::find_if(_folders.cbegin(), _folders.cend(), [space](auto f) { return f->space() == space; });
    return it != _folders.cend();
}

void FolderMan::slotReloadSyncOptions()
{
    for (auto *f : std::as_const(_folders)) {
        if (f) {
            f->reloadSyncOptions();
        }
    }
}

Folder *FolderMan::addFolderFromWizard(const AccountStatePtr &accountStatePtr, FolderDefinition &&folderDefinition, bool useVfs)
{
    if (!FolderMan::prepareFolder(folderDefinition.localPath())) {
        return {};
    }

    folderDefinition.ignoreHiddenFiles = ignoreHiddenFiles();

    if (useVfs) {
        folderDefinition.virtualFilesMode = VfsPluginManager::instance().bestAvailableVfsMode();
    }

    auto newFolder = addFolder(accountStatePtr, folderDefinition);

    if (newFolder) {
        qCDebug(lcFolderMan) << u"Local sync folder" << folderDefinition.localPath() << u"successfully created!";
    } else {
        qCWarning(lcFolderMan) << u"Failed to create local sync folder!";
    }
    return newFolder;
}

Folder *FolderMan::addFolderFromFolderWizardResult(const AccountStatePtr &accountStatePtr, const SyncConnectionDescription &description)
{
#ifdef Q_OS_MACOS
    if (usesFileProvider()) {
        fileProvider()->addSpaceFolder(
            accountStatePtr, {description.davUrl, description.spaceId, description.displayName, description.priority}, [this](Folder *folder) {
                if (folder) {
                    setSyncEnabled(true);
                    scheduleAllFolders();
                }
            });
        return nullptr;
    }
#endif
    FolderDefinition definition{accountStatePtr->account()->uuid(), description.davUrl, description.spaceId, description.displayName};
    definition.setLocalPath(description.localPath);
    auto f = addFolderFromWizard(accountStatePtr, std::move(definition), description.useVirtualFiles);
    if (f) {
        f->journalDb()->setSelectiveSyncList(SyncJournalDb::SelectiveSyncBlackList, description.selectiveSyncBlackList);
        f->setPriority(description.priority);
    }
    return f;
}

QString FolderMan::suggestSyncFolder(NewFolderType folderType, const QUuid &accountUuid)
{
    return FolderMan::instance()->findGoodPathForNewSyncFolder(QDir::homePath(), Resources::JsonTheme::instance().applicationName(), folderType, accountUuid);
}

bool FolderMan::prepareFolder(const QString &folder)
{
    if (!QFileInfo::exists(folder)) {
        if (!OC_ENSURE(QDir().mkpath(folder))) {
            return false;
        }
        FileSystem::setFolderMinimumPermissions(folder);
#ifdef Q_OS_WIN
        Utility::setupDesktopIni(folder, {}, {}, false);
#endif
    }
    return true;
}

std::unique_ptr<FolderMan> FolderMan::createInstance()
{
    OC_ASSERT(!_instance);
    _instance = new FolderMan();
    return std::unique_ptr<FolderMan>(_instance);
}

FolderMan *FolderMan::create(QQmlEngine *qmlEngine, QJSEngine *)
{
    Q_ASSERT(qmlEngine->thread() == FolderMan::instance()->thread());
    QJSEngine::setObjectOwnership(FolderMan::instance(), QJSEngine::CppOwnership);
    return instance();
}

} // namespace OCC
