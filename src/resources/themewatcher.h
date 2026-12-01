// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "resources/opencloudresourceslib.h"

#include <QtWidgets/QWidget>

namespace OCC {
namespace Resources {

    class OPENCLOUD_RESOURCES_EXPORT ThemeWatcher : public QObject
    {
        Q_OBJECT
    public:
        ThemeWatcher(QObject *parent = nullptr);

    Q_SIGNALS:
        void themeChanged();

    protected:
        bool eventFilter(QObject *watched, QEvent *event) override;
    };

} // Resources
} // OCC
