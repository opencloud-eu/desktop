// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "libsync/opencloudsynclib.h"

#include <QString>
#include <QVersionNumber>

namespace OCC::Version {
OPENCLOUD_SYNC_EXPORT const QVersionNumber &version();

OPENCLOUD_SYNC_EXPORT const QVersionNumber &versionWithBuildNumber();

OPENCLOUD_SYNC_EXPORT int buildNumber();

/**
 * The commit id
 */
OPENCLOUD_SYNC_EXPORT QString gitSha();

OPENCLOUD_SYNC_EXPORT QString displayString();

OPENCLOUD_SYNC_EXPORT bool isBeta();

OPENCLOUD_SYNC_EXPORT bool withUpdateNotification();
}
