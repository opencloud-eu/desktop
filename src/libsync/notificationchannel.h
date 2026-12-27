// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Kaloyan Chehlarski <k.chehlarski@opencloud.eu>

#pragma once

#include "libsync/opencloudsynclib.h"

#include <QObject>
#include <QtQmlIntegration/QtQmlIntegration>

namespace OCC {

namespace NotificationChannelsEnum {
    OPENCLOUD_SYNC_EXPORT Q_NAMESPACE;
    QML_NAMED_ELEMENT(NotificationChannel)

    enum class NotificationChannel : uint32_t {
        SyncActivity = 0,
        AppUpdates = 1,
        Server = 2, // Issues connecting with the server
        Other = 3,

        ChannelsCount
    };
    Q_ENUM_NS(NotificationChannel)
}

using NotificationChannel = NotificationChannelsEnum::NotificationChannel;
}
