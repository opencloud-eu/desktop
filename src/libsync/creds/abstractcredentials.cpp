// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Daniel Molkentin <danimo@owncloud.com>

#include <QLoggingCategory>

#include "account.h"
#include "common/asserts.h"
#include "creds/abstractcredentials.h"

namespace OCC {

Q_LOGGING_CATEGORY(lcCredentials, "sync.credentials", QtInfoMsg)

AbstractCredentials::AbstractCredentials()
    : _account(nullptr)
    , _wasFetched(false)
{
}

void AbstractCredentials::setAccount(Account *account)
{
    OC_ENFORCE_X(!_account, "should only setAccount once");
    _account = account;
}
void AbstractCredentials::checkCredentials(QNetworkReply *) { }

} // namespace OCC
