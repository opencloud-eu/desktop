// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "common/utility.h"

#include <QObject>

namespace OCC::Wizard {
Q_NAMESPACE

enum class SetupWizardState {
    ServerUrlState,
    FirstState = ServerUrlState,

    CredentialsState,

    AccountConfiguredState,
    FinalState = AccountConfiguredState,
};
Q_ENUM_NS(SetupWizardState)

enum class SyncMode {
    Invalid = 0,
    SyncEverything,
    ConfigureUsingFolderWizard,
    UseVfs,
};
Q_ENUM_NS(SyncMode)

}

namespace OCC {
template <>
QString Utility::enumToDisplayName(Wizard::SetupWizardState state);
}
