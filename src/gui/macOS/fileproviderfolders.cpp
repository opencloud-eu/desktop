// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "gui/macOS/fileproviderfolders.h"

#include "gui/accountmanager.h"
#include "gui/folder.h"
#include "gui/folderman.h"
#include "libsync/configfile.h"
#include "libsync/vfs/vfsaccount.h"
#include "resources/jsontheme.h"

#include <QDir>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMessageBox>
#include <QPointer>
#include <QScopedValueRollback>

using namespace Qt::Literals::StringLiterals;

namespace OCC {

namespace {
    AccountStatePtr findAccount(const QUuid &uuid)
    {
        for (const auto &accountState : AccountManager::instance()->accounts()) {
            if (accountState->account()->uuid() == uuid) {
                return accountState;
            }
        }
        return {};
    }
}

Q_LOGGING_CATEGORY(lcFileProviderFolders, "gui.fileprovider.folders", QtInfoMsg)

FileProviderFolders::FileProviderFolders(FolderMan *folderMan)
    : QObject(folderMan)
    , _folderMan(folderMan)
{
    connect(&_domains, &FileProviderDomainManager::domainsChanged, this, &FileProviderFolders::reconcile);
    connect(&_domains, &FileProviderDomainManager::providerEnabledChanged, this, [this] {
        updateBlocked();
        Q_EMIT warningChanged();
    });
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
        if (state == Qt::ApplicationActive) {
            reconcile();
        }
    });
}

FileProviderFolders::~FileProviderFolders() = default;

QString FileProviderFolders::settingsGroup(const QUuid &uuid)
{
    return u"FileProvider/%1"_s.arg(uuid.toString(QUuid::WithoutBraces));
}

bool FileProviderFolders::domainCreated(const QUuid &uuid)
{
    return ConfigFile::makeSettings().value(settingsGroup(uuid) + u"/domainCreated"_s, false).toBool();
}

QString FileProviderFolders::domainDisplayName(const QUuid &uuid)
{
    return ConfigFile::makeSettings().value(settingsGroup(uuid) + u"/displayName"_s).toString();
}

void FileProviderFolders::setDomain(const QUuid &uuid, const QString &displayName)
{
    auto settings = ConfigFile::makeSettings();
    settings.setValue(settingsGroup(uuid) + u"/domainCreated"_s, true);
    settings.setValue(settingsGroup(uuid) + u"/displayName"_s, displayName);
}

QList<FileProviderFolders::Leftover> FileProviderFolders::leftovers(const QUuid &uuid)
{
    auto settings = ConfigFile::makeSettings();
    settings.beginGroup(settingsGroup(uuid));
    QList<Leftover> out;
    const auto size = settings.beginReadArray("leftovers");
    for (int i = 0; i < size; ++i) {
        settings.setArrayIndex(i);
        out.append({settings.value("spaceId").toString(), settings.value("folderName").toString(), settings.value("journalPath").toString()});
    }
    settings.endArray();
    return out;
}

void FileProviderFolders::setLeftovers(const QUuid &uuid, const QList<Leftover> &leftovers)
{
    auto settings = ConfigFile::makeSettings();
    settings.beginGroup(settingsGroup(uuid));
    settings.remove("leftovers");
    settings.beginWriteArray("leftovers", leftovers.size());
    for (int i = 0; i < leftovers.size(); ++i) {
        settings.setArrayIndex(i);
        settings.setValue("spaceId", leftovers[i].spaceId);
        settings.setValue("folderName", leftovers[i].folderName);
        settings.setValue("journalPath", leftovers[i].journalPath);
    }
    settings.endArray();
}

void FileProviderFolders::deferDefinition(FolderDefinition &&definition)
{
    _folderMan->vfsAccount(definition.accountUUID())->setLoaded(false);
    _deferred.append(std::move(definition));
}

void FileProviderFolders::start()
{
    _started = true;
    reconcile();
}

void FileProviderFolders::reconcile()
{
    if (!_started) {
        return;
    }
    if (_reconciling) {
        _reconcileAgain = true;
        return;
    }
    _reconciling = true;
    QList<FileProviderDomainManager::KnownAccount> accounts;
    for (const auto &accountState : AccountManager::instance()->accounts()) {
        const QUuid uuid = accountState->account()->uuid();
        accounts.append({uuid, domainDisplayName(uuid), domainCreated(uuid)});
    }
    QPointer<FileProviderFolders> self(this);
    _domains.reconcile(accounts, [self](const FileProviderDomainManager::ReconcileResult &result) {
        if (self) {
            self->onReconciled(result);
        }
    });
}

void FileProviderFolders::onReconciled(const FileProviderDomainManager::ReconcileResult &result)
{
    _reconciling = false;
    for (const auto &[uuid, name] : result.renamed.asKeyValueRange()) {
        setDomain(uuid, name);
    }
    if (_domains.isProviderEnabled()) {
        loadDeferred(result.readded);
        for (const auto &[uuid, request] : std::exchange(_failedSpaces, {})) {
            if (const auto accountState = findAccount(uuid)) {
                qCInfo(lcFileProviderFolders) << u"Retrying to set up the Space" << request.displayName;
                addSpaceFolder(accountState, request, [](Folder *) { });
            }
        }
    }
    updateBlocked();
    if (std::exchange(_reconcileAgain, false)) {
        reconcile();
    }
}

void FileProviderFolders::loadDeferred(const QSet<QUuid> &readded)
{
    QList<std::pair<AccountStatePtr, SpaceRequest>> toReadd;
    for (const auto &uuid : readded) {
        const auto accountState = findAccount(uuid);
        if (!accountState) {
            continue;
        }
        setLeftovers(uuid, {});
        _leftoversLoaded.remove(uuid);
        for (auto *folder : _folderMan->folders()) {
            if (folder->accountState() == accountState && folder->appliesLocalChangesExternally()) {
                toReadd.append({accountState, {folder->webDavUrl(), folder->spaceId(), folder->displayName(), folder->priority()}});
            }
        }
    }
    {
        const QScopedValueRollback keep(_keepLeftovers, false);
        for (const auto &[accountState, request] : toReadd) {
            for (auto *folder : _folderMan->folders()) {
                if (folder->accountState() == accountState && folder->spaceId() == request.spaceId) {
                    _folderMan->removeFolder(folder);
                    break;
                }
            }
        }
    }

    QList<FolderDefinition> toLoad;
    for (auto it = _deferred.begin(); it != _deferred.end();) {
        const auto accountState = findAccount(it->accountUUID());
        if (accountState && readded.contains(it->accountUUID())) {
            toReadd.append({accountState, {it->webDavUrl(), it->spaceId(), it->displayName(), it->priority()}});
            ++it;
        } else if (accountState && !_loading.contains({it->accountUUID(), it->spaceId()})) {
            _loading.insert({it->accountUUID(), it->spaceId()});
            toLoad.append(*it);
            ++it;
        } else {
            ++it;
        }
    }

    QSet<QUuid> accounts;
    for (const auto &definition : std::as_const(toLoad)) {
        accounts.insert(definition.accountUUID());
    }
    for (const auto &accountState : AccountManager::instance()->accounts()) {
        if (domainCreated(accountState->account()->uuid())) {
            accounts.insert(accountState->account()->uuid());
        }
    }

    QStringList paths;
    for (const auto &definition : std::as_const(toLoad)) {
        paths.append(definition.localPath());
    }
    QPointer<FileProviderFolders> self(this);
    auto load = [self, toLoad, accounts](const Result<void, QString> &materialized) {
        if (!self) {
            return;
        }
        if (!materialized) {
            qCWarning(lcFileProviderFolders) << u"Failed to access the files on demand folders:" << materialized.error();
        }
        for (const auto &definition : toLoad) {
            self->_loading.remove({definition.accountUUID(), definition.spaceId()});
            const auto accountState = findAccount(definition.accountUUID());
            const auto isDefinition = [&definition](const FolderDefinition &d) {
                return d.accountUUID() == definition.accountUUID() && d.spaceId() == definition.spaceId();
            };
            if (!accountState || self->_deferred.removeIf(isDefinition) == 0) {
                continue;
            }
            auto vfs = VfsPluginManager::instance().createVfsFromPlugin(definition.virtualFilesMode);
            if (!vfs) {
                qCWarning(lcFileProviderFolders) << u"Failed to load the files on demand plugin";
                continue;
            }
            auto *folder = self->_folderMan->addFolderInternal(definition, accountState, std::move(vfs));
            Q_EMIT self->_folderMan->folderSyncStateChange(folder);
        }
        for (const auto &uuid : accounts) {
            self->loadLeftovers(uuid);
            if (!std::any_of(self->_deferred.cbegin(), self->_deferred.cend(), [&uuid](const auto &d) { return d.accountUUID() == uuid; })) {
                self->_folderMan->vfsAccount(uuid)->setLoaded(true);
            }
        }
        if (!toLoad.isEmpty()) {
            Q_EMIT self->_folderMan->folderListChanged();
            self->updateBlocked();
            self->_folderMan->scheduleAllFolders();
        }
    };
    if (paths.isEmpty()) {
        load({});
    } else {
        _domains.materialize(paths, load);
    }

    for (const auto &[accountState, request] : toReadd) {
        qCInfo(lcFileProviderFolders) << u"Setting up the Space" << request.displayName << u"again";
        addSpaceFolder(accountState, request, [](Folder *) { });
    }
}

void FileProviderFolders::loadLeftovers(const QUuid &uuid)
{
    if (_leftoversLoaded.contains(uuid)) {
        return;
    }
    _leftoversLoaded.insert(uuid);
    auto *account = _folderMan->vfsAccount(uuid);
    QList<Leftover> kept;
    for (const auto &leftover : leftovers(uuid)) {
        if (account->space(leftover.spaceId) || !QFileInfo::exists(leftover.journalPath)) {
            continue;
        }
        if (auto space = VfsSpace::createLeftover(leftover.spaceId, leftover.folderName, leftover.journalPath)) {
            account->addLeftover(std::move(space));
            kept.append(leftover);
        }
    }
    setLeftovers(uuid, kept);
}

void FileProviderFolders::updateBlocked()
{
    const QString reason = _domains.isProviderEnabled() ? QString() : warning();
    for (auto *folder : _folderMan->folders()) {
        if (folder->appliesLocalChangesExternally()) {
            folder->setProviderBlockedReason(reason);
        }
    }
}

QString FileProviderFolders::warning() const
{
    if (_domains.isProviderEnabled()) {
        return {};
    }
    return tr("Files on demand is turned off in System Settings. Turn on %1 in Login Items & Extensions under File Providers to continue syncing.")
        .arg(QGuiApplication::applicationDisplayName());
}

void FileProviderFolders::ensureDomain(const AccountStatePtr &accountState, const DomainCallback &callback)
{
    const QUuid uuid = accountState->account()->uuid();
    if (domainCreated(uuid)) {
        _domains.rootPath(uuid, callback);
        return;
    }
    auto &pending = _pendingDomains[uuid];
    pending.append(callback);
    if (pending.size() > 1) {
        return;
    }
    const QString displayName = accountState->account()->davDisplayName();
    QPointer<FileProviderFolders> self(this);
    _domains.addDomain(uuid, displayName, [self, uuid](const QString &rootPath, const QString &name, const QString &error) {
        if (!self) {
            return;
        }
        if (error.isEmpty()) {
            setDomain(uuid, name);
            self->_leftoversLoaded.insert(uuid);
            qCInfo(lcFileProviderFolders) << u"Created the file provider domain" << uuid << rootPath;
        } else {
            qCWarning(lcFileProviderFolders) << u"Failed to create the file provider domain" << uuid << error;
        }
        for (const auto &cb : self->_pendingDomains.take(uuid)) {
            cb(rootPath, error);
        }
    });
}

QString FileProviderFolders::uniqueFolderName(VfsAccount *account, const QString &name) const
{
    QString base = name.trimmed();
    base.replace(u'/', u'_');
    base.replace(u':', u'_');
    if (base.isEmpty() || base.startsWith(u'.')) {
        base.prepend(u'_');
    }
    QSet<QString> taken;
    for (const auto &existing : account->folderNames()) {
        taken.insert(existing.toCaseFolded());
    }
    for (const auto &leftover : leftovers(account->uuid())) {
        taken.insert(leftover.folderName.toCaseFolded());
    }
    QString candidate = base;
    for (int i = 2; taken.contains(candidate.toCaseFolded()); ++i) {
        candidate = u"%1 (%2)"_s.arg(base, QString::number(i));
    }
    return candidate;
}

void FileProviderFolders::addSpaceFolder(const AccountStatePtr &accountState, const SpaceRequest &request, const FolderCallback &callback)
{
    QPointer<FileProviderFolders> self(this);
    ensureDomain(accountState, [self, accountState, request, callback](const QString &rootPath, const QString &error) {
        if (!self) {
            return;
        }
        if (!error.isEmpty()) {
            qCWarning(lcFileProviderFolders) << u"Can't add the Space" << request.displayName << error;
            callback(nullptr);
            return;
        }
        const QUuid uuid = accountState->account()->uuid();
        auto *account = self->_folderMan->vfsAccount(uuid);
        const QString folderName = self->uniqueFolderName(account, request.displayName);
        const QString localPath = rootPath + u'/' + folderName;
        account->addPendingSpace(request.spaceId, folderName);
        self->_domains.signalChanges(uuid);
        self->_domains.materialize({rootPath, localPath}, [self, accountState, request, callback, localPath, uuid](const Result<void, QString> &result) {
            if (!self) {
                return;
            }
            auto *account = self->_folderMan->vfsAccount(uuid);
            account->removePendingSpace(request.spaceId);
            if (!result || !findAccount(uuid)) {
                qCWarning(lcFileProviderFolders) << u"Failed to set up the Space" << request.displayName << (result ? QString() : result.error());
                account->changeLog()->addRemoved({request.spaceId, request.spaceId.toUtf8()});
                if (!result) {
                    self->_failedSpaces.removeIf([&](const auto &failed) { return failed.first == uuid && failed.second.spaceId == request.spaceId; });
                    self->_failedSpaces.append({uuid, request});
                }
                self->_domains.signalChanges(uuid);
                callback(nullptr);
                return;
            }
            self->_deferred.removeIf([&](const FolderDefinition &d) { return d.accountUUID() == uuid && d.spaceId() == request.spaceId; });
            if (std::none_of(self->_deferred.cbegin(), self->_deferred.cend(), [&](const FolderDefinition &d) { return d.accountUUID() == uuid; })) {
                account->setLoaded(true);
            }
            FolderDefinition definition(uuid, request.davUrl, request.spaceId, request.displayName);
            definition.setLocalPath(localPath);
            definition.virtualFilesMode = Vfs::Mode::MacFileProvider;
            definition.ignoreHiddenFiles = self->_folderMan->ignoreHiddenFiles();
            definition.setPriority(request.priority);
            auto *folder = self->_folderMan->addFolder(accountState, definition);
            if (folder) {
                folder->setProviderBlockedReason(self->_domains.isProviderEnabled() ? QString() : self->warning());
            }
            self->_domains.signalChanges(uuid);
            callback(folder);
        });
    });
}

void FileProviderFolders::setUpAccount(const AccountStatePtr &accountState, const QList<SpaceRequest> &spaces, const std::function<void()> &done)
{
    QPointer<FileProviderFolders> self(this);
    ensureDomain(accountState, [self, accountState, spaces, done](const QString &, const QString &error) {
        if (!self || !error.isEmpty() || spaces.isEmpty()) {
            done();
            return;
        }
        auto pending = std::make_shared<qsizetype>(spaces.size());
        for (const auto &space : spaces) {
            self->addSpaceFolder(accountState, space, [pending, done](Folder *) {
                if (--*pending == 0) {
                    done();
                }
            });
        }
    });
}

void FileProviderFolders::vfsAccountCreated(VfsAccount *account)
{
    const QUuid uuid = account->uuid();
    connect(account->changeLog(), &VfsChangeLog::changesAvailable, this, [this, uuid] { _domains.signalChanges(uuid); });
    connect(account, &VfsAccount::leftoverRemoved, this, [uuid](const QString &spaceId) {
        auto list = leftovers(uuid);
        list.removeIf([&](const Leftover &l) { return l.spaceId == spaceId; });
        setLeftovers(uuid, list);
    });
}

void FileProviderFolders::folderAboutToBeRemoved(Folder *folder)
{
    if (!_keepLeftovers || !folder->appliesLocalChangesExternally() || folder->hasSetupError()) {
        return;
    }
    const QUuid uuid = folder->accountState()->account()->uuid();
    if (!findAccount(uuid)) {
        return;
    }
    const QString folderName = QDir(folder->path()).dirName();
    const QString journalPath = folder->journalDb()->databaseFilePath();
    auto list = leftovers(uuid);
    list.removeIf([&](const Leftover &l) { return l.spaceId == folder->spaceId(); });
    list.append({folder->spaceId(), folderName, journalPath});
    setLeftovers(uuid, list);
    QPointer<FileProviderFolders> self(this);
    const QString spaceId = folder->spaceId();
    QMetaObject::invokeMethod(
        this,
        [self, uuid, spaceId, folderName, journalPath] {
            if (!self || !findAccount(uuid)) {
                return;
            }
            auto *account = self->_folderMan->vfsAccount(uuid);
            if (auto space = VfsSpace::createLeftover(spaceId, folderName, journalPath)) {
                account->addLeftover(std::move(space));
            }
            self->_domains.signalChanges(uuid);
        },
        Qt::QueuedConnection);
}

void FileProviderFolders::accountDeleted(const QUuid &uuid)
{
    _deferred.removeIf([&](const FolderDefinition &d) { return d.accountUUID() == uuid; });
    _failedSpaces.removeIf([&](const auto &failed) { return failed.first == uuid; });
    _leftoversLoaded.remove(uuid);
    const bool created = domainCreated(uuid);
    ConfigFile::makeSettings().remove(settingsGroup(uuid));
    if (!created) {
        return;
    }
    _domains.removeDomain(uuid, [](const QString &path, const QString &error) {
        if (!error.isEmpty() || path.isEmpty()) {
            return;
        }
        auto *box = new QMessageBox(QMessageBox::Information, QGuiApplication::applicationDisplayName(),
            tr("The account was removed. The files you downloaded were kept in:\n%1").arg(path), QMessageBox::Ok);
        box->setAttribute(Qt::WA_DeleteOnClose);
        box->show();
    });
}

void FileProviderFolders::reimport(Folder *folder)
{
    _domains.reimport(folder->accountState()->account()->uuid(), folder->spaceId());
}

void FileProviderFolders::disconnectDomains()
{
    QList<QUuid> accounts;
    for (const auto &accountState : AccountManager::instance()->accounts()) {
        const QUuid uuid = accountState->account()->uuid();
        if (domainCreated(uuid)) {
            accounts.append(uuid);
        }
    }
    _domains.disconnectDomains(accounts, tr("%1 is not running").arg(Resources::JsonTheme::instance().applicationDisplayName()));
}
}
