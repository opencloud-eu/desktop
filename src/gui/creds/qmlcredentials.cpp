// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#include "qmlcredentials.h"

#include "libsync/theme.h"

#include <QClipboard>
#include <QGuiApplication>

using namespace OCC;


QmlCredentials::QmlCredentials(const QUrl &host, const QString &displayName, QObject *parent)
    : QObject(parent)
    , _host(host)
    , _displayName(displayName)
{
}

bool QmlCredentials::isRefresh() const
{
    return _isRefresh;
}

void QmlCredentials::setIsRefresh(bool newIsRefresh)
{
    if (_isRefresh != newIsRefresh) {
        _isRefresh = newIsRefresh;
        Q_EMIT isRefreshChanged();
    }
}

QmlOAuthCredentials::QmlOAuthCredentials(OAuth *oauth, const QUrl &host, const QString &displayName, QObject *parent)
    : QmlCredentials(host, displayName, parent)
    , _oauth(oauth)
{
    if (_oauth) {
        connect(_oauth, &OAuth::authorisationLinkChanged, this, [this] {
            _ready = true;
            Q_EMIT readyChanged();
        });
        connect(_oauth, &QObject::destroyed, this, &QmlOAuthCredentials::readyChanged);
    }
}

void QmlOAuthCredentials::copyAuthenticationUrlToClipboard()
{
    qApp->clipboard()->setText(_oauth->authorisationLink().toString(QUrl::FullyEncoded));
}

void QmlOAuthCredentials::openAuthenticationUrlInBrowser()
{
    _oauth->openBrowser();
}

bool QmlOAuthCredentials::isReady() const
{
    return isValid() && _ready;
}

bool QmlOAuthCredentials::isValid() const
{
    return _oauth;
}
