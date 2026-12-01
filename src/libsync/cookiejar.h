// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Daniel Molkentin <danimo@owncloud.com>

#pragma once
#include "opencloudsynclib.h"

#include <QNetworkCookieJar>

namespace OCC {

class OPENCLOUD_SYNC_EXPORT CookieJar : public QNetworkCookieJar
{
    Q_OBJECT
public:
    using QNetworkCookieJar::QNetworkCookieJar;

    // expose protected functions
    using QNetworkCookieJar::setAllCookies;
    using QNetworkCookieJar::allCookies;
};

} // namespace OCC
