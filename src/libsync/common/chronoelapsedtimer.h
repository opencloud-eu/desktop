// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once
#include "libsync/opencloudsynclib.h"

#include <QDebug>

#include <chrono>

namespace OCC::Utility {

/**
 * Meassure time using std::chrono::steady_clock
 */
class OPENCLOUD_SYNC_EXPORT ChronoElapsedTimer
{
public:
    ChronoElapsedTimer(bool start = true);

    bool isStarted() const;
    /**
     * Resets and start the timer
     */
    void reset();
    /**
     * Stops the timer
     */
    void stop();
    /**
     * Returns the elapsed time.
     * If the timer is stopped it is the time between start and stop of the timer.
     */
    std::chrono::nanoseconds duration() const;

private:
    std::chrono::steady_clock::time_point _start = {};
    std::chrono::steady_clock::time_point _end = {};
    bool _started = false;
};

}

OPENCLOUD_SYNC_EXPORT QDebug operator<<(QDebug debug, const OCC::Utility::ChronoElapsedTimer &in);
