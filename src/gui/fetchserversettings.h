// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "gui/connectionvalidator.h"
#include "libsync/accountfwd.h"

#include <QObject>

namespace OCC {
class Capabilities;

class FetchServerSettingsJob : public QObject
{
    Q_OBJECT
public:
    FetchServerSettingsJob(const AccountPtr &account, QObject *parent);

    void start();

Q_SIGNALS:
    void finishedSignal();

private:
    void runAsyncUpdates();

    const AccountPtr _account;
};

}
