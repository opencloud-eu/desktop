// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#include "spacespage.h"
#include "ui_spacespage.h"

using namespace OCC;

SpacesPage::SpacesPage(AccountPtr acc, QWidget *parent)
    : QWizardPage(parent)
    , ui(new Ui::SpacesPage)
{
    ui->setupUi(this);

    ui->widget->setAccount(acc);

    connect(ui->widget, &Spaces::SpacesBrowser::currentSpaceChanged, this, &QWizardPage::completeChanged);
}

SpacesPage::~SpacesPage()
{
    delete ui;
}

bool OCC::SpacesPage::isComplete() const
{
    return ui->widget->currentSpace();
}

GraphApi::Space *OCC::SpacesPage::currentSpace() const
{
    return ui->widget->currentSpace();
}
