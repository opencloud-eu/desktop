// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "platform.h"

#include <csignal>

namespace OCC {

class UnixPlatform : public Platform
{
public:
    ~UnixPlatform() override;

private:
    UnixPlatform(Type t);
    void setLimitsForCoreDumps();

    friend class Platform;
};

} // namespace OCC
