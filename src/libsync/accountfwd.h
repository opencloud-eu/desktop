// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Daniel Molkentin <danimo@owncloud.com>

#ifndef SERVERFWD_H
#define SERVERFWD_H

#include <QPointer>
#include <QSharedPointer>

namespace OCC {

class Account;
class AccountState;

using AccountPtr = QSharedPointer<Account>;
using AccountStatePtr = QPointer<AccountState>;


} // namespace OCC

#endif //SERVERFWD
