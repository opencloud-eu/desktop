// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once
#include "resources/opencloudresourceslib.h"

#include "resources/fonticon.h"

#include <QIcon>
#include <QtQml/QtQml>

namespace OCC {
namespace Resources {
    struct Icon
    {
        QString theme;
        QString iconName;
        FontIcon::Size size;
        bool enabled;
        QColor color;
    };

    Icon OPENCLOUD_RESOURCES_EXPORT parseIcon(const QString &id);

    QPixmap OPENCLOUD_RESOURCES_EXPORT pixmap(const QSize &requestedSize, const QIcon &icon, QIcon::Mode mode, QSize *outSize);
} // Resources
} // OCC
