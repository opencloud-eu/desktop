// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "libsync/opencloudsynclib.h"

#include <QStringList>

#include <functional>

namespace OCC {
class OPENCLOUD_SYNC_EXPORT RestartManager
{
public:
    RestartManager(std::function<int(int, char **)> &&main);

    ~RestartManager();

    int exec(int argc, char **argv) const;

    static void requestRestart();

private:
    static RestartManager *_instance;

    std::function<int(int, char **)> _main;

    QString _applicationToRestart;
    QStringList _args;
};

}
