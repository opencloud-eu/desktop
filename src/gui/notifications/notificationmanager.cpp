// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Kaloyan Chehlarski <k.chehlarski@opencloud.eu>

#include "gui/notifications/notificationmanager.h"

#include "gui/accountmanager.h"
#include "gui/application.h"
#include "gui/notifications/systemnotification.h"
#include "gui/notifications/systemnotificationmanager.h"
#include "libsync/account.h"
#include "libsync/configfile.h"
#include "libsync/networkjobs/jsonjob.h"
#include "resources/fonticon.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QLoggingCategory>

using namespace Qt::Literals::StringLiterals;

Q_LOGGING_CATEGORY(lcNotificationManager, "gui.notifications.manager", QtInfoMsg)

namespace {
const auto notificationsPathC = u"ocs/v2.php/apps/notifications/api/v1/notifications"_s;
}

namespace OCC {

NotificationManager::NotificationManager(QObject *parent)
    : QObject(parent)
    , _systemNotificationManager(new SystemNotificationManager(this))
{
    // a click on a notification we no longer track
    connect(_systemNotificationManager, &SystemNotificationManager::unknownNotificationClicked, this, [] { ocApp()->showSettings(); });
    connect(AccountManager::instance(), &AccountManager::accountRemoved, this,
        [this](const AccountStatePtr &accountState) { _knownServerNotificationIds.remove(accountState->account()->uuid()); });
}

void NotificationManager::pushNotification(Notification *notification)
{
    Q_ASSERT(notification);
    notification->setParent(this);

    if (!ConfigFile().notificationChannelEnabled(notification->channel())) {
        qCDebug(lcNotificationManager) << "Dropping notification" << notification->title() << "of disabled channel" << notification->channel();
        notification->deleteLater();
        return;
    }

    SystemNotificationRequest request(notification->title(), notification->message(), notification->icon());
    if (!notification->buttonText().isEmpty()) {
        request.setButtons({notification->buttonText()});
    }

    auto *systemNotification = _systemNotificationManager->notify(std::move(request));
    if (!systemNotification) {
        // shown through the tray icon fallback, which we can't track
        notification->deleteLater();
        return;
    }

    // we only have one button, so we don't need to check which was clicked
    connect(systemNotification, &SystemNotification::buttonClicked, notification, &Notification::clicked);
    connect(systemNotification, &SystemNotification::finished, notification, [notification](SystemNotification::Result result) {
        if (result == SystemNotification::Result::Clicked) {
            ocApp()->showSettings();
        }

        notification->deleteLater();
    });
}

void NotificationManager::fetchServerNotifications(const AccountPtr &account)
{
    auto *job = new JsonApiJob(account, notificationsPathC, {}, {}, this);
    connect(job, &JsonApiJob::finishedSignal, this, [job, this] {
        if (!job->ocsSuccess()) {
            return;
        }

        auto *account = job->account().data();
        auto &knownIds = _knownServerNotificationIds[account->uuid()];
        QSet<QString> ids;
        for (const auto &entry : job->data()["ocs"_L1]["data"_L1].toArray()) {
            const auto serverNotification = entry.toObject();
            const QString id = serverNotification["notification_id"_L1].toString();
            ids.insert(id);
            if (knownIds.contains(id)) {
                continue;
            }

            auto *notification = new Notification(serverNotification["subject"_L1].toString(), serverNotification["message"_L1].toString(),
                Resources::FontIcon(u''), NotificationChannel::Other);
            notification->setButtonText(QCoreApplication::translate("OCC::AccountSettings", "Mark as read"));
            connect(notification, &Notification::clicked, account, [account, id, this] { dismissNotifications(account->sharedFromThis(), {id}); });
            pushNotification(notification);
        }
        knownIds = std::move(ids);
    });
    job->start();
}

void NotificationManager::dismissNotifications(const AccountPtr &account, const QStringList &ids)
{
    if (ids.isEmpty()) {
        return;
    }

    auto *job = new JsonApiJob(account, account->url(), notificationsPathC, "DELETE", QJsonObject{{u"ids"_s, QJsonArray::fromStringList(ids)}}, {}, this);

    connect(job, &JsonApiJob::finishedSignal, this, [job, ids, this] {
        const auto account = job->account();
        if (!job->ocsSuccess()) {
            qCWarning(lcNotificationManager) << u"Failed to dismiss server notifications" << ids << job->ocsStatus() << job->ocsMessage();
            // forget them, so the fetch below shows them again
            auto &knownIds = _knownServerNotificationIds[account->uuid()];
            for (const auto &id : ids) {
                knownIds.remove(id);
            }
        }

        fetchServerNotifications(account);
    });
    job->start();
}
}
