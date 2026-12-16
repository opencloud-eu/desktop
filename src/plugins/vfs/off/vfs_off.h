// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Christian Kamm <mail@ckamm.de>

#pragma once

#include <QObject>
#include <QScopedPointer>

#include "common/plugin.h"
#include "libsync/vfs/vfs.h"

namespace OCC {

class VfsOff : public Vfs
{
    Q_OBJECT

public:
    VfsOff(QObject *parent = nullptr);
    ~VfsOff() override;

    Mode mode() const override;

    void stop() override;
    void unregisterFolder() override;

    bool socketApiPinStateActionsShown() const override;

    Result<void, QString> createPlaceholder(const SyncFileItem &) override;

    bool needsMetadataUpdate(const SyncFileItem &) override;
    bool isDehydratedPlaceholder(const QString &) override;

    bool setPinState(const QString &, PinState) override;
    Optional<PinState> pinState(const QString &) override;
    AvailabilityResult availability(const QString &) override;

    LocalInfo statTypeVirtualFile(LocalInfo &&fileInfo) override;

public Q_SLOTS:
    void fileStatusChanged(const QString &, OCC::SyncFileStatus) override;

protected:
    Result<ConvertToPlaceholderResult, QString> updateMetadata(const SyncFileItem &, const QString &, const QString &) override;
    void startImpl(const VfsSetupParams &) override;
};


class OffVfsPluginFactory : public QObject, public DefaultPluginFactory<VfsOff>
{
    Q_OBJECT
    Q_PLUGIN_METADATA(IID "eu.opencloud.PluginFactory" FILE "libsync/vfs/vfspluginmetadata.json")
    Q_INTERFACES(OCC::PluginFactory)
public:
    Result<void, QString> prepare(const QString &path, const QUuid &accountUuid) const override;
};

} // namespace OCC
