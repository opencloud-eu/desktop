// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Kaloyan Chehlarski <k.chehlarski@opencloud.eu>

#pragma once

#include "gui/notifications/notification.h"
#include "libsync/accountfwd.h"

#include <QHash>
#include <QSet>
#include <QUuid>

namespace OCC {
class SystemNotificationManager;

class NotificationManager : public QObject
{
    Q_OBJECT
public:
    explicit NotificationManager(QObject *parent = nullptr);

    void pushNotification(Notification *notification);
    void fetchServerNotifications(const AccountPtr &account);

    void dismissNotifications(const AccountPtr &account, const QStringList &ids);

private:
    SystemNotificationManager *_systemNotificationManager;
    QHash<QUuid, QSet<QString>> _knownServerNotificationIds;
};

}
