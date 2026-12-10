// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2025 Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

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
    QML_ELEMENT
    QML_UNCREATABLE("")

public:
    Notification(const QString &title, const QString &message, const QIcon &icon, QObject *parent = nullptr);

    QString title() const;
    QString message() const;
    QIcon icon() const;

    QString buttonText() const;
    void setButtonText(const QString &buttonText);

Q_SIGNALS:
    void clicked();

private:
    QString _title;
    QString _message;
    QIcon _icon;
    QString _buttonText;
};
}
