// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include <QObject>
#include <QtQml/QQmlEngine>

namespace OCC {

class CommonStrings : public QObject
{
    Q_OBJECT
    QML_SINGLETON
    QML_ELEMENT
public:
    Q_INVOKABLE static QString fileBrowser();
    Q_INVOKABLE static QString copyFilePathToClipBoard();
    Q_INVOKABLE static QString showInFileBrowser(const QString &path = {});
    Q_INVOKABLE static QString showInWebBrowser();
    Q_INVOKABLE static QString copyUrlToClipBoard();
    Q_INVOKABLE static QString copyToClipBoard();
    Q_INVOKABLE static QString filterButtonText(int filterCount);
};
}
