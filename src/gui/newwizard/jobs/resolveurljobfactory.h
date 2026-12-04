// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "abstractcorejob.h"

namespace OCC::Wizard::Jobs {

class ResolveUrlJobFactory : public AbstractCoreJobFactory
{
public:
    explicit ResolveUrlJobFactory(QNetworkAccessManager *nam);

    CoreJob *startJob(const QUrl &url, QObject *parent) override;
};
}
