// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "abstractcorejob.h"
namespace OCC::Wizard::Jobs {

class WebFingerInstanceLookupJobFactory : public AbstractCoreJobFactory
{
public:
    WebFingerInstanceLookupJobFactory(QNetworkAccessManager *nam, const QString &bearerToken);

    CoreJob *startJob(const QUrl &url, QObject *parent) override;

private:
    QString _authorizationHeader;
};

} // OCC::Wizard::Jobs
