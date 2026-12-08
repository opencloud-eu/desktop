// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2022 Fabian Müller <fmueller@owncloud.com>

#pragma once

namespace OCC {
static const QString updateAvailableC = QStringLiteral("Updater/updateAvailable");
static const QString updateTargetVersionC = QStringLiteral("Updater/updateTargetVersion");
static const QString updateTargetVersionStringC = QStringLiteral("Updater/updateTargetVersionString");
// the config file key's name is preserved for legacy reasons
static const QString previouslySkippedVersionC = QStringLiteral("Updater/seenVersion");
static const QString autoUpdateAttemptedC = QStringLiteral("Updater/autoUpdateAttempted");
}
