// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2025 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include "libsync/notificationchannel.h"

#include <QIcon>
#include <QObject>
#include <QQmlEngine>

namespace OCC {

class Notification : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString title READ title CONSTANT)
    Q_PROPERTY(QString message READ message CONSTANT)
    Q_PROPERTY(QString buttonText READ buttonText CONSTANT)
    Q_PROPERTY(OCC::NotificationChannelsEnum::NotificationChannel channel READ channel CONSTANT)
    QML_ELEMENT
    QML_UNCREATABLE("")

public:
    Notification(const QString &title, const QString &message, const QIcon &icon, NotificationChannel channel, QObject *parent = nullptr);

    QString title() const;
    QString message() const;
    QIcon icon() const;
    NotificationChannel channel() const;

    QString buttonText() const;
    void setButtonText(const QString &buttonText);

Q_SIGNALS:
    void clicked();

private:
    QString _title;
    QString _message;
    QIcon _icon;
    NotificationChannel _channel;
    QString _buttonText;
};
}
