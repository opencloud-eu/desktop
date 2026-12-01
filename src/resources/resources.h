// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once
#include "resources/opencloudresourceslib.h"

#include <QIcon>
#include <QUrl>
#include <QtQuick/QQuickImageProvider>

namespace OCC::Resources {
Q_NAMESPACE_EXPORT(OPENCLOUD_RESOURCES_EXPORT)

/**
 * Whether use the dark icon theme
 * The function also ensures the theme supports the dark theme
 */
bool OPENCLOUD_RESOURCES_EXPORT isUsingDarkTheme();

QIcon OPENCLOUD_RESOURCES_EXPORT loadIcon(const QString &flavor, const QString &name);

class OPENCLOUD_RESOURCES_EXPORT CoreImageProvider : public QQuickImageProvider
{
    Q_OBJECT
public:
    CoreImageProvider();

    QPixmap requestPixmap(const QString &id, QSize *size, const QSize &requestedSize) override;
};


QUrl OPENCLOUD_RESOURCES_EXPORT iconToFileSystemUrl(const QIcon &icon, QAnyStringView type = QStringLiteral("png"));
}
