// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hvonreth@opencloud.eu>

#include "idtoken.h"

#include <QJsonArray>

using namespace Qt::Literals::StringLiterals;

using namespace OCC;

IdToken::IdToken() { }

IdToken::IdToken(const QJsonObject &payload)
    : _payload(payload)
{
}

QVariantList IdToken::aud() const
{
    const auto aud = _payload.value("aud"_L1);
    if (aud.isArray()) {
        return aud.toArray().toVariantList();
    }
    return {aud.toString()};
}

QString IdToken::sub() const
{
    return _payload.value("sub"_L1).toString();
}

QString IdToken::preferred_username() const
{
    return _payload.value("preferred_username"_L1).toString();
}

QString IdToken::name() const
{
    return _payload.value("name"_L1).toString();
}

bool IdToken::isValid() const
{
    return !_payload.isEmpty();
}

QJsonObject IdToken::toJson() const
{
    return _payload;
}
