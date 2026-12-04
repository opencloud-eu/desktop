// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "platform.h"

namespace OCC {

class WinPlatform : public Platform
{
public:
    ~WinPlatform() override;

    void setApplication(QCoreApplication *application) override;

    void startServices() override;

private:
    WinPlatform(Type type);

    /// Utility thread that takes care of proper Windows logout handling.
    void startShutdownWatcher();

    friend class Platform;
};

} // namespace OCC
