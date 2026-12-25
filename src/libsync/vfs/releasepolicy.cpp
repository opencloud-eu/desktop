// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 OpenCloud contributors

#include "releasepolicy.h"

#include <algorithm>

using namespace OCC;

bool ReleasePolicy::isEnabled() const
{
    return maxAge.count() > 0 && enabledSince.isValid();
}

std::chrono::days ReleasePolicy::maxAgeFor(qint64 size) const
{
    if (largeFileSize > 0 && maxAgeLarge.count() > 0 && size >= largeFileSize) {
        return std::min(maxAge, maxAgeLarge);
    }
    return maxAge;
}

bool ReleasePolicy::shouldRelease(qint64 size, const QDateTime &unchangedSince, const QDateTime &now) const
{
    if (!isEnabled() || !unchangedSince.isValid()) {
        return false;
    }
    return std::max(unchangedSince, enabledSince) + maxAgeFor(size) <= now;
}
