// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#include "commonstrings.h"

#include <QCoreApplication>

using namespace OCC;

QString CommonStrings::fileBrowser()
{
#ifdef Q_OS_WIN
    return QStringLiteral("Explorer");
#elif defined(Q_OS_MAC)
    return QStringLiteral("Finder");
#else
    return tr("file manager");
#endif
}

QString CommonStrings::copyFilePathToClipBoard()
{
    return tr("Copy path to clipboard");
}

QString CommonStrings::showInFileBrowser(const QString &path)
{
    if (path.isEmpty()) {
        return tr("Show in %1").arg(fileBrowser());
    }
    return tr("Show »%1« in %2").arg(path, fileBrowser());
}

QString CommonStrings::showInWebBrowser()
{
    return tr("Show in web browser");
}

QString CommonStrings::copyUrlToClipBoard()
{
    return tr("Copy URL to clipboard");
}

QString CommonStrings::copyToClipBoard()
{
    return tr("Copy");
}

QString CommonStrings::filterButtonText(int filterCount)
{
    return tr("%n Filter(s)", nullptr, filterCount);
}
