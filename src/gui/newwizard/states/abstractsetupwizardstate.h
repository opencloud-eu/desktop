// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "gui/newwizard/enums.h"
#include "gui/newwizard/pages/abstractsetupwizardpage.h"
#include "gui/newwizard/setupwizardcontext.h"

namespace OCC::Wizard {

/**
 * To improve the code structure and increase the readability, we use the state pattern to organize the different wizard states.
 * Like pages, states are "disposable": every transition between pages resp. states (even back to the current state/page) requires
 * creating a new state object. The state object initializes itself from the data available in the account builder.
 *
 * This base class further implements a variant of the abstract factory pattern (pages are created by the constructors and can be
 * fetched through a generic getter).
 */
class AbstractSetupWizardState : public QObject
{
    Q_OBJECT

public:
    ~AbstractSetupWizardState() override;

    /**
     * Used to display page within content widget.
     * @return page associated to this state
     */
    [[nodiscard]] AbstractSetupWizardPage *page() const;

    /**
     * Allows the identification of the underlying state object.
     * @return current state
     */
    [[nodiscard]] virtual SetupWizardState state() const = 0;

    /**
     * Start asynchronous evaluation of the current page. Typically, one or more HTTP requests are sent to the server, and the results are validated.
     * This method is usually called when the user clicks on the "Next" button.
     */
    virtual void evaluatePage() = 0;

Q_SIGNALS:
    /**
     * Emitted when evaluatePage() has completed successfully.
     */
    void evaluationSuccessful();

    /**
     * Emitted when evaluatePage() has found an error.
     */
    void evaluationFailed(QString errorMessage);

    /**
     * Retry evaluation of the current page.
     * Some pages might execute more complex operations and require a retry after an error was resolved.
     */
    void evaluationRetry() const;

protected:
    explicit AbstractSetupWizardState(SetupWizardContext *context);

    SetupWizardContext *_context;

    AbstractSetupWizardPage *_page = nullptr;
};

} // OCC::Wizard
