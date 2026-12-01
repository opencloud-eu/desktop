// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Daniel Molkentin <danimo@owncloud.com>
// SPDX-FileCopyrightText: Erik Verbruggen <erik@verbruggen.consulting>

#include "application.h"
#include "guiutility.h"

#include "libsync/theme.h"
#include "resources/jsontheme.h"

#include <QProcess>

#import <Foundation/NSBundle.h>

namespace OCC {

void Utility::startShellIntegration()
{
    QString bundlePath = QUrl::fromNSURL([NSBundle mainBundle].bundleURL).path();

    auto _system = [](const QString &cmd, const QStringList &args) {
        QProcess process;
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(cmd, args);
        if (!process.waitForFinished()) {
            qCWarning(lcGuiUtility) << "Failed to load shell extension:" << cmd
                                    << args.join(QLatin1Char(' ')) << process.errorString();
        } else {
            qCInfo(lcGuiUtility) << (process.exitCode() != 0 ? "Failed to load" : "Loaded")
                                 << "shell extension:" << cmd << args.join(QLatin1Char(' '))
                                 << process.readAll();
        }
    };

    // Add it again. This was needed for Mojave to trigger a load.
    _system(QStringLiteral("pluginkit"), { QStringLiteral("-a"), QStringLiteral("%1Contents/PlugIns/FinderSyncExt.appex/").arg(bundlePath) });

    // Tell Finder to use the Extension (checking it from System Preferences -> Extensions)
    _system(QStringLiteral("pluginkit"),
        {QStringLiteral("-e"), QStringLiteral("use"), QStringLiteral("-i"),
            Resources::JsonTheme::instance().organizationDomain() + QStringLiteral(".FinderSyncExt")});
}

QString Utility::socketApiSocketPath()
{
    // TODO: the extension does not know about the theme...
    // This must match the code signing Team setting of the extension
    // Example for developer builds (with ad-hoc signing identity): "" "eu.opencloud.desktop" ".socketApi"
    // Example for official signed packages: "9B5WD74GWJ." "eu.opencloud.desktop" ".socketApi"
    return QStringLiteral("%1.socketApi").arg(Resources::JsonTheme::instance().organizationDomain());
}

bool Utility::isInstalledByStore()
{
    return false;
}

} // namespace OCC
