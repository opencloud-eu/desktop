// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include <QDialog>
#include <QNetworkReply>

namespace OCC {

namespace Ui {
    class TlsErrorDialog;
}

class TlsErrorDialog : public QDialog
{
    Q_OBJECT

public:
    explicit TlsErrorDialog(const QList<QSslError> &sslErrors, const QString &host, QWidget *parent);
    ~TlsErrorDialog() override;

private:
    static QString describeCertificateHtml(const QSslCertificate &certificate);

    Ui::TlsErrorDialog *_ui;
};

}
