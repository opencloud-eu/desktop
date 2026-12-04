// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#include "themewatcher.h"

#include <QCoreApplication>
#include <QEvent>

namespace OCC {
namespace Resources {
    ThemeWatcher::ThemeWatcher(QObject *parent)
        : QObject(parent)
    {
        qApp->installEventFilter(this);
    }

    bool ThemeWatcher::eventFilter(QObject *watched, QEvent *event)
    {
        if (event->type() == QEvent::ThemeChange) {
            Q_EMIT themeChanged();
        }
        return QObject::eventFilter(watched, event);
    }
} // Resources
} // OCC
