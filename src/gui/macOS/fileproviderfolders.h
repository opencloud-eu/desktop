// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include "gui/accountstate.h"
#include "gui/folderdefinition.h"
#include "gui/macOS/fileproviderdomainmanager.h"

#include <QObject>
#include <QUrl>

#include <functional>

namespace OCC {

class Folder;
class FolderMan;
class VfsAccount;

class FileProviderFolders : public QObject
{
    Q_OBJECT
public:
    struct SpaceRequest
    {
        QUrl davUrl;
        QString spaceId;
        QString displayName;
        uint32_t priority = 0;
    };

    using FolderCallback = std::function<void(Folder *folder)>;
    using DomainCallback = std::function<void(const QString &rootPath, const QString &error)>;

    explicit FileProviderFolders(FolderMan *folderMan);
    ~FileProviderFolders() override;

    FileProviderDomainManager *domains() { return &_domains; }

    void deferDefinition(FolderDefinition &&definition);
    const QList<FolderDefinition> &deferredDefinitions() const { return _deferred; }

    void start();
    void ensureDomain(const AccountStatePtr &accountState, const DomainCallback &callback);
    void addSpaceFolder(const AccountStatePtr &accountState, const SpaceRequest &request, const FolderCallback &callback);
    void setUpAccount(const AccountStatePtr &accountState, const QList<SpaceRequest> &spaces, const std::function<void()> &done);

    void vfsAccountCreated(VfsAccount *account);
    void folderAboutToBeRemoved(Folder *folder);
    void accountDeleted(const QUuid &uuid);
    void reimport(Folder *folder);
    void disconnectDomains();

    QString warning() const;

Q_SIGNALS:
    void warningChanged();

private:
    struct Leftover
    {
        QString spaceId;
        QString folderName;
        QString journalPath;
    };

    void reconcile();
    void onReconciled(const FileProviderDomainManager::ReconcileResult &result);
    void loadDeferred(const QSet<QUuid> &readded);
    void loadLeftovers(const QUuid &uuid);
    void updateBlocked();
    QString uniqueFolderName(VfsAccount *account, const QString &name) const;

    static QString settingsGroup(const QUuid &uuid);
    static bool domainCreated(const QUuid &uuid);
    static QString domainDisplayName(const QUuid &uuid);
    static void setDomain(const QUuid &uuid, const QString &displayName);
    static QList<Leftover> leftovers(const QUuid &uuid);
    static void setLeftovers(const QUuid &uuid, const QList<Leftover> &leftovers);

    FolderMan *_folderMan;
    FileProviderDomainManager _domains;
    QList<FolderDefinition> _deferred;
    QSet<std::pair<QUuid, QString>> _loading;
    QHash<QUuid, QList<DomainCallback>> _pendingDomains;
    QSet<QUuid> _leftoversLoaded;
    QList<QPair<QUuid, SpaceRequest>> _failedSpaces;
    bool _started = false;
    bool _reconciling = false;
    bool _reconcileAgain = false;
    bool _keepLeftovers = true;
};

}
