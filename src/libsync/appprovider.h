// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "accountfwd.h"
#include "capabilities.h"
#include "opencloudsynclib.h"

#include <QJsonObject>
#include <QMimeType>
#include <QObject>
#include <QUrl>
#include <QVariantMap>

namespace OCC {
class OPENCLOUD_SYNC_EXPORT AppProvider
{
public:
    struct OPENCLOUD_SYNC_EXPORT Provider
    {
        // the server might provide multiple apps but no default
        // for now we only support default apps
        Provider() = default;
        explicit Provider(const QJsonObject &provider);
        QString mimeType;
        QString extension;
        QString name;
        QString description;
        QUrl icon;
        QString defaultApplication;
        bool allowCreation = false;

        bool isValid() const;
    };

    explicit AppProvider(const QJsonObject &apps = {});

    const Provider &app(const QMimeType &mimeType) const;
    const Provider &app(const QString &localPath) const;

    bool open(const AccountPtr &account, const QString &localPath, const QByteArray &fileId) const;


private:
    QHash<QString, Provider> _providers;
};

}
