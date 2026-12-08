// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "platform.h"

#include <QProcess>
#include <qglobal.h>

namespace OCC {

class MacPlatformPrivate;

class MacPlatform : public Platform
{
public:
    ~MacPlatform() override;

    void startServices() override;

private:
    MacPlatform(Type t);

    Q_DECLARE_PRIVATE(MacPlatform)

    QScopedPointer<MacPlatformPrivate> d_ptr;
    friend class Platform;
};

} // namespace OCC
