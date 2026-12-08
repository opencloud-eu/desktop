// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <h.vonreth@opencloud.eu>

#pragma once

#include "libsync/creds/abstractcredentials.h"

namespace OCC {
class TokensAccessManager;

class TokenCredentials : public AbstractCredentials
{
private:
    Q_OBJECT
public:
    TokenCredentials(QByteArray &&username, QByteArray &&token);

    AccessManager *createAM() const override;
    bool ready() const override;
    void fetchFromKeychain() override;
    void restartOauth() override;
    void persist() override;
    void invalidateToken() override;
    void forgetSensitiveData() override;

private:
    TokensAccessManager *_accessManager;
};
}
