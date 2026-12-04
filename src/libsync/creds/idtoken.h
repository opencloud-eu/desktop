// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hvonreth@opencloud.eu>

#pragma once

#include <QJsonObject>

// https://openid.net/specs/openid-connect-core-1_0.html#IDToken
namespace OCC {
class IdToken
{
public:
    IdToken();
    explicit IdToken(const QJsonObject &paylod);

    QVariantList aud() const;

    QString sub() const;

    QString preferred_username() const;
    QString name() const;

    bool isValid() const;

    QJsonObject toJson() const;

private:
    QJsonObject _payload;
};
}
