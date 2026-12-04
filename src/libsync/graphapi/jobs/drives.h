// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "networkjobs/jsonjob.h"

#include "opencloudsynclib.h"
#include <OAIDrive.h>

namespace OCC {
namespace GraphApi {


    class OPENCLOUD_SYNC_EXPORT Drives : public JsonJob
    {
        Q_OBJECT
    public:
        Drives(const AccountPtr &account, QObject *parent = nullptr);
        ~Drives();
        const QList<OpenAPI::OAIDrive> &drives() const;

    private:
        mutable QList<OpenAPI::OAIDrive> _drives;
    };
}
}
