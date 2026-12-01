// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hvonreth@opencloud.eu>

#include "jwt.h"

#include <QLoggingCategory>

Q_LOGGING_CATEGORY(lcJwt, "sync.credentials.jwt", QtInfoMsg)

OCC::JWT::JWT(const QByteArray &jwt)
{
    auto parts = jwt.split('.');
    if (parts.size() != 3) {
        return;
    }
    // JWT segments are Base64url encoded (RFC 7515 section 2), not standard Base64
    auto parse = [](const QByteArray &part) {
        const auto decoded = QByteArray::fromBase64Encoding(part, QByteArray::Base64UrlEncoding | QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded) {
            qCWarning(lcJwt) << "Failed to Base64url-decode JWT segment, status:" << static_cast<int>(decoded.decodingStatus);
            return QJsonObject{};
        }
        return QJsonDocument::fromJson(*decoded).object();
    };
    _header = parse(parts[0]);
    _payload = parse(parts[1]);
    _signauture = parts[2];
}

QByteArray OCC::JWT::serialize() const
{
    if (!isValid()) {
        return {};
    }
    auto encode = [](const QJsonObject &part) {
        return QJsonDocument(part).toJson(QJsonDocument::Compact).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    };
    return encode(_header) + '.' + encode(_payload) + '.' + _signauture;
}

bool OCC::JWT::isValid() const
{
    return !_header.isEmpty() && !_payload.isEmpty() && !_signauture.isEmpty();
}

QJsonObject OCC::JWT::header() const
{
    return _header;
}

QJsonObject OCC::JWT::payload() const
{
    return _payload;
}
