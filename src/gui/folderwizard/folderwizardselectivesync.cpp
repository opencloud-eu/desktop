// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>
// SPDX-FileCopyrightText: Duncan Mac-Vicar P. <duncan@kde.org>

#include "folderwizardselectivesync.h"

#include "folderwizard.h"
#include "folderwizard_p.h"

#include "gui/application.h"
#include "gui/selectivesyncwidget.h"

#include "libsync/theme.h"

#include "gui/settingsdialog.h"
#include "libsync/vfs/vfs.h"

#include <QCheckBox>
#include <QVBoxLayout>


using namespace OCC;

FolderWizardSelectiveSync::FolderWizardSelectiveSync(FolderWizardPrivate *parent)
    : FolderWizardPage(parent)
{
    QVBoxLayout *layout = new QVBoxLayout(this);
    _selectiveSync = new SelectiveSyncWidget(folderWizardPrivate()->accountState()->account(), this);
    layout->addWidget(_selectiveSync);
}

FolderWizardSelectiveSync::~FolderWizardSelectiveSync()
{
}


void FolderWizardSelectiveSync::initializePage()
{
    const auto *wizardPrivate = dynamic_cast<FolderWizard *>(wizard())->d_func();
    _selectiveSync->setDavUrl(wizardPrivate->davUrl());
    _selectiveSync->setFolderInfo(wizardPrivate->displayName());
    QWizardPage::initializePage();
}

bool FolderWizardSelectiveSync::validatePage()
{
    _selectiveSyncBlackList = _selectiveSync->createBlackList();
    return true;
}

const QSet<QString> &FolderWizardSelectiveSync::selectiveSyncBlackList() const
{
    return _selectiveSyncBlackList;
}
