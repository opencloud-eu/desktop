// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "opencloudsynclib.h"

#include "libsync/accountfwd.h"
#include "libsync/graphapi/space.h"

#include <OAIDrive.h>

#include <algorithm>

#include <QFuture>
#include <QPointer>

class QTimer;

namespace OCC {
namespace GraphApi {
    class Drives;

    class OPENCLOUD_SYNC_EXPORT SpacesManager : public QObject
    {
        Q_OBJECT

    public:
        SpacesManager(Account *parent);

        Space *space(const QString &id) const;

        QVector<Space *> spaces() const;

        Account *account() const;

        /**
         * Only relevant during bootstraping or when disconnected
         */
        void checkReady();

    Q_SIGNALS:
        void spaceChanged(OCC::GraphApi::Space *space) const;
        void spaceRemoved(const QString &spaceId) const;
        void updated();
        void ready() const;

    private:
        void refresh();

        Account *_account;
        QTimer *_refreshTimer;
        QPointer<Drives> _drivesJob;
        QMap<QString, Space *> _spacesMap;
        bool _ready = false;
    };

}
}
