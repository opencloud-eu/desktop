// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#include "abstractsetupwizardstate.h"

namespace OCC::Wizard {

AbstractSetupWizardState::AbstractSetupWizardState(SetupWizardContext *context)
    : _context(context)
{
}

AbstractSetupWizardState::~AbstractSetupWizardState()
{
    delete _page;
}

AbstractSetupWizardPage *AbstractSetupWizardState::page() const
{
    return _page;
}

} // OCC::Wizard
