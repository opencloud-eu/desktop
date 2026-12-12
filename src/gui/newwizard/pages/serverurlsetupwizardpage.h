// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "abstractsetupwizardpage.h"

#include <QList>
#include <QSslCertificate>
#include <QSslKey>

namespace Ui {
class ServerUrlSetupWizardPage;
}

namespace OCC::Wizard {
class ServerUrlSetupWizardPage : public AbstractSetupWizardPage
{
    Q_OBJECT

public:
    ServerUrlSetupWizardPage(const QUrl &serverUrl);

    QUrl userProvidedUrl() const;

    bool validateInput() const override;

    void keyPressEvent(QKeyEvent *event) override;

    // Optional client certificate for mTLS, selected on this page before the account exists.
    // Null/empty when the user has not configured one.
    QSslCertificate clientCertificate() const;
    QSslKey clientPrivateKey() const;
    QList<QSslCertificate> clientCaCertificates() const;

private:
    void slotConfigureClientCertificate();
    void updateClientCertStatus();

    ::Ui::ServerUrlSetupWizardPage *_ui;

    QSslCertificate _clientCertificate;
    QSslKey _clientPrivateKey;
    QList<QSslCertificate> _clientCaCertificates;

public:
    ~ServerUrlSetupWizardPage() noexcept override;
};
}
