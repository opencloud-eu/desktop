// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>
// SPDX-FileCopyrightText: Duncan Mac-Vicar P. <duncan@kde.org>

#pragma once

#include "gui/folder.h"
#include "gui/folderwizard/folderwizard_p.h"

class Ui_FolderWizardSourcePage;
namespace OCC {


/**
 * @brief Page to ask for the local source folder
 * @ingroup gui
 */
class FolderWizardLocalPath : public FolderWizardPage
{
    Q_OBJECT
public:
    explicit FolderWizardLocalPath(FolderWizardPrivate *parent);
    ~FolderWizardLocalPath() override;

    bool isComplete() const override;
    void initializePage() override;

    QString localPath() const;
protected Q_SLOTS:
    void slotChooseLocalFolder();

private:
    Ui_FolderWizardSourcePage *_ui;
    QMap<QString, Folder *> _folderMap;
};

}
