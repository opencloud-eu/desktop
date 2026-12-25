// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 OpenCloud contributors

#pragma once

#include "libsync/opencloudsynclib.h"

#include <QDateTime>

#include <chrono>

namespace OCC {

/** Decides when the local content of a file is released, based on its last change or download.
 *
 * Only the local copy is affected: the file stays visible as an online-only placeholder.
 */
struct OPENCLOUD_SYNC_EXPORT ReleasePolicy
{
    /// Release files that were not changed or downloaded for this long, 0 disables the feature
    std::chrono::days maxAge{0};

    /// Files of at least this size use maxAgeLarge, 0 disables the distinction
    qint64 largeFileSize = 0;
    std::chrono::days maxAgeLarge{0};

    /// Files are kept at least as if they were downloaded on this date, the date the feature was enabled
    QDateTime enabledSince;

    bool isEnabled() const;

    /// The time a file of the given size is kept, large files are never kept longer than small ones
    std::chrono::days maxAgeFor(qint64 size) const;

    bool shouldRelease(qint64 size, const QDateTime &unchangedSince, const QDateTime &now) const;
};

}
