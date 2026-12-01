// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hvonreth@opencloud.eu>

#pragma once
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include "opencloudsynclib.h"

namespace OCC {
class OPENCLOUD_SYNC_EXPORT JWT
{
public:
    /*
     * Basic helper class for JWT
     * As always require https, we are not requireed to verify the signature
     */
    explicit JWT(const QByteArray &jwt);

    QByteArray serialize() const;

    bool isValid() const;

    QJsonObject header() const;

    QJsonObject payload() const;

protected:
    QJsonObject _header;
    QJsonObject _payload;
    QByteArray _signauture;
};
}
