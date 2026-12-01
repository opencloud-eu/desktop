// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "gui/spaces/spacesmodel.h"

#include "accountfwd.h"

#include <QWizardPage>


namespace Ui {
class SpacesPage;
}

namespace OCC {
class SpacesPage : public QWizardPage
{
    Q_OBJECT

public:
    explicit SpacesPage(AccountPtr acc, QWidget *parent = nullptr);
    ~SpacesPage();

    bool isComplete() const override;


    GraphApi::Space *currentSpace() const;

private:
    ::Ui::SpacesPage *ui;
};

}
