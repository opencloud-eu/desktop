// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "gui/newwizard/states/abstractsetupwizardstate.h"

namespace OCC::Wizard {

class OAuthCredentialsSetupWizardState : public AbstractSetupWizardState
{
    Q_OBJECT

public:
    OAuthCredentialsSetupWizardState(SetupWizardContext *context, bool failed);

    SetupWizardState state() const override;

    void evaluatePage() override;
};

} // OCC::Wizard
