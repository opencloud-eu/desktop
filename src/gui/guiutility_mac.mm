// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Daniel Molkentin <danimo@owncloud.com>
// SPDX-FileCopyrightText: Erik Verbruggen <erik@verbruggen.consulting>

#include "guiutility.h"

#include "resources/jsontheme.h"

#include <QDir>
#include <QFileInfo>

#import <Foundation/Foundation.h>
#import <Security/Security.h>

namespace OCC {

namespace {
    QString appGroup()
    {
        const QString domain = Resources::JsonTheme::instance().organizationDomain();
        const QString team = QStringLiteral(OC_CODESIGN_TEAM);
        return team.isEmpty() ? domain : team + QLatin1Char('.') + domain;
    }

    bool hasAppGroupEntitlement(const QString &group)
    {
        SecTaskRef task = SecTaskCreateFromSelf(kCFAllocatorDefault);
        if (!task) {
            return false;
        }
        CFTypeRef groups = SecTaskCopyValueForEntitlement(task, CFSTR("com.apple.security.application-groups"), nullptr);
        CFRelease(task);
        if (!groups) {
            return false;
        }
        bool entitled = false;
        if (CFGetTypeID(groups) == CFArrayGetTypeID()) {
            @autoreleasepool {
                entitled = [static_cast<NSArray *>(groups) containsObject:group.toNSString()];
            }
        }
        CFRelease(groups);
        return entitled;
    }
}

bool Utility::prepareSocketApiDirectory(const QString &socketPath)
{
    if (socketPath == socketApiSocketPath()) {
        const QString group = appGroup();
        if (!hasAppGroupEntitlement(group)) {
            qCWarning(lcGuiUtility) << u"The app is not entitled to use the app group" << group;
            return false;
        }
        @autoreleasepool {
            [[NSFileManager defaultManager] containerURLForSecurityApplicationGroupIdentifier:group.toNSString()];
        }
    }
    const QString directory = QFileInfo(socketPath).path();
    return QDir().mkpath(directory) && QFileInfo(directory).isWritable();
}

QString Utility::socketApiSocketPath()
{
    return QStringLiteral("%1/Library/Group Containers/%2/s").arg(QDir::homePath(), appGroup());
}

bool Utility::isInstalledByStore()
{
    return false;
}

} // namespace OCC
