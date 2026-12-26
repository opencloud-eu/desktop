// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include "common/plugin.h"
#include "fileproviderseam.h"
#include "libsync/syncfileitem.h"
#include "libsync/vfs/vfs.h"

#include <QSet>

namespace OCC {

class VfsMacFileProvider : public Vfs, public FileProviderSeam
{
    Q_OBJECT
    Q_INTERFACES(OCC::FileProviderSeam)

public:
    explicit VfsMacFileProvider(QObject *parent = nullptr);
    ~VfsMacFileProvider() override;

    Mode mode() const override;

    void stop() override;
    void unregisterFolder() override;

    bool socketApiPinStateActionsShown() const override;
    bool appliesLocalChangesExternally() const override;
    bool isLocalItemRemoved(const QString &relativePath) const override;
    bool isLocalItemReported(const QString &relativePath) const override;
    bool isLocalItemMovedAway(const QString &relativePath) const override;
    bool isDatalessDirectory(const QString &absolutePath) const override;
    void localChangeReported(LocalChangeKind kind, const QString &relativePath, const QString &oldRelativePath) override;
    void localChangeAbandoned(LocalChangeKind kind, const QString &relativePath) override;

    Result<void, QString> createPlaceholder(const SyncFileItem &item) override;

    bool needsMetadataUpdate(const SyncFileItem &item) override;
    bool isDehydratedPlaceholder(const QString &filePath) override;

    bool setPinState(const QString &folderPath, PinState state) override;
    Optional<PinState> pinState(const QString &folderPath) override;
    AvailabilityResult availability(const QString &folderPath) override;

    LocalInfo statTypeVirtualFile(LocalInfo &&fileInfo) override;

    void setDatalessCheck(const DatalessCheck &check) override;

public Q_SLOTS:
    void fileStatusChanged(const QString &systemFileName, OCC::SyncFileStatus fileStatus) override;

protected:
    Result<ConvertToPlaceholderResult, QString> updateMetadata(const SyncFileItem &item, const QString &filePath, const QString &replacesFile) override;
    void startImpl(const VfsSetupParams &params) override;

private:
    bool isDataless(const QString &absolutePath, bool directory) const;
    void slotItemCompleted(const SyncFileItemPtr &item);

    QSet<QString> _reported;
    QSet<QString> _modified;
    QHash<QString, QString> _movedAway;
    QSet<QString> _removed;
    QSet<QString> _removedFolders;
    DatalessCheck _datalessCheck;
};

class MacFileProviderVfsPluginFactory : public QObject, public DefaultPluginFactory<VfsMacFileProvider>
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "eu.opencloud.PluginFactory" FILE "libsync/vfs/vfspluginmetadata.json")
    Q_INTERFACES(OCC::PluginFactory)
public:
    Result<void, QString> prepare(const QString &path, const QUuid &accountUuid) const override;
};

}
