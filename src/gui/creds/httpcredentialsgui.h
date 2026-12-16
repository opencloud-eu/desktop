// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Klaas Freitag <freitag@kde.org>
// SPDX-FileCopyrightText: Olivier Goffart <ogoffart@woboq.com>

#pragma once
#include "creds/httpcredentials.h"
#include "creds/oauth.h"

#include <QPointer>

namespace OCC {

class AccountModalWidget;

/**
 * @brief The HttpCredentialsGui class
 * @ingroup gui
 */
class HttpCredentialsGui : public HttpCredentials
{
    Q_OBJECT
public:
    HttpCredentialsGui() = default;

    HttpCredentialsGui(const QString &accessToken, const QString &refreshToken);

    void restartOauth() override;


private Q_SLOTS:
    void asyncAuthResult(OCC::OAuth::Result, const QString &accessToken, const QString &refreshToken);

Q_SIGNALS:
    void oAuthLoginAccepted();
    void oAuthErrorOccurred();

private:
    QScopedPointer<AccountBasedOAuth, QScopedPointerObjectDeleteLater<AccountBasedOAuth>> _asyncAuth;
    QPointer<AccountModalWidget> _modalWidget;
};

} // namespace OCC
