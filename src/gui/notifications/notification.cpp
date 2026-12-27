// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2025 Hannah von Reth <h.vonreth@opencloud.eu>

#include "gui/notifications/notification.h"

using namespace OCC;

Notification::Notification(const QString &title, const QString &message, const QIcon &icon, NotificationChannel channel, QObject *parent)
    : QObject(parent)
    , _title(title)
    , _message(message)
    , _icon(icon)
    , _channel(channel)
{
    Q_ASSERT(!icon.isNull());
}

QString Notification::title() const
{
    return _title;
}

QString Notification::message() const
{
    return _message;
}

QIcon Notification::icon() const
{
    return _icon;
}

NotificationChannel Notification::channel() const
{
    return _channel;
}

QString Notification::buttonText() const
{
    return _buttonText;
}

void Notification::setButtonText(const QString &buttonText)
{
    _buttonText = buttonText;
}
