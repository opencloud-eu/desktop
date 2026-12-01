// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "abstractsetupwizardpage.h"
#include "gui/qmlutils.h"

namespace OCC {
class OAuth;
namespace Wizard {

    class OAuthCredentialsSetupWizardPage : public AbstractSetupWizardPage
    {
        Q_OBJECT
        OC_DECLARE_WIDGET_FOCUS

    public:
        explicit OAuthCredentialsSetupWizardPage(OAuth *oauth, const QUrl &serverUrl, QWidget *parent = nullptr);

        bool validateInput() const override;

    Q_SIGNALS:
        void openBrowserButtonPushed(const QUrl &url);
        void requestAuthRestart();
    };

}
}
