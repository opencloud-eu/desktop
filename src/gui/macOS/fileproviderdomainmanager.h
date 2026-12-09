// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include "gui/opencloudguilib.h"
#include "libsync/common/result.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QTimer>
#include <QUuid>

#include <functional>
#include <memory>

namespace OCC {

class MaterializingThread;

class OPENCLOUD_GUI_EXPORT FileProviderDomainManager : public QObject
{
    Q_OBJECT
public:
    struct KnownAccount
    {
        QUuid uuid;
        QString displayName;
        bool domainCreated = false;
    };

    struct ReconcileResult
    {
        QSet<QUuid> readded;
        QStringList preservedPaths;
        QHash<QUuid, QString> renamed;
    };

    using PathCallback = std::function<void(const QString &path, const QString &error)>;
    using AddedCallback = std::function<void(const QString &path, const QString &displayName, const QString &error)>;

    explicit FileProviderDomainManager(QObject *parent = nullptr);
    ~FileProviderDomainManager() override;

    static void disableProcessMaterialization();
    static QString systemSettingsUrl();

    bool isProviderEnabled() const { return _providerEnabled; }

    void reconcile(const QList<KnownAccount> &accounts, const std::function<void(const ReconcileResult &)> &done);
    void addDomain(const QUuid &account, const QString &displayName, const AddedCallback &callback);
    void removeDomain(const QUuid &account, const PathCallback &callback);
    void disconnectDomains(const QList<QUuid> &accounts, const QString &reason);
    void rootPath(const QUuid &account, const PathCallback &callback);
    void signalChanges(const QUuid &account);
    void reimport(const QUuid &account, const QString &spaceId);
    void materialize(const QStringList &paths, const std::function<void(const Result<void, QString> &)> &callback);

    static void removeJournalsBelow(const QString &path);

Q_SIGNALS:
    void providerEnabledChanged(bool enabled);
    void domainsChanged();

private:
    void setProviderEnabled(bool enabled);
    void flushSignals();
    void addDomainNamed(const QUuid &account, const QString &baseName, int attempt, const AddedCallback &callback);
    void removeDomainIdentifier(const QString &identifier, const PathCallback &callback);
    void signalReachable(const QString &identifier);
    void reconnect(const QString &identifier, const QString &displayName);

    bool _providerEnabled = true;
    QSet<QUuid> _pendingSignals;
    QSet<QString> _removedIdentifiers;
    QSet<QString> _signaledReachable;
    QTimer _signalTimer;
    QTimer _domainChangeTimer;
    std::unique_ptr<MaterializingThread> _materializer;
    void *_observer = nullptr;
};

}
