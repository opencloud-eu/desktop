// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "abstractsetupwizardstate.h"

namespace OCC::Wizard {

class AccountConfiguredSetupWizardState : public AbstractSetupWizardState
{
    Q_OBJECT

public:
    AccountConfiguredSetupWizardState(SetupWizardContext *context);

    [[nodiscard]] SetupWizardState state() const override;

    void evaluatePage() override;
};

} // OCC::Wizard
