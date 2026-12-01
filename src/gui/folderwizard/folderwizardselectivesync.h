// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>
// SPDX-FileCopyrightText: Duncan Mac-Vicar P. <duncan@kde.org>

#pragma once

#include "gui/folderwizard/folderwizard_p.h"
#include "libsync/accountfwd.h"

namespace OCC {

class SelectiveSyncWidget;

/**
 * @brief The FolderWizardSelectiveSync class
 * @ingroup gui
 */
class FolderWizardSelectiveSync : public FolderWizardPage
{
    Q_OBJECT
public:
    explicit FolderWizardSelectiveSync(FolderWizardPrivate *parent);
    ~FolderWizardSelectiveSync() override;

    bool validatePage() override;

    void initializePage() override;

    const QSet<QString> &selectiveSyncBlackList() const;

private:
    SelectiveSyncWidget *_selectiveSync;
    QSet<QString> _selectiveSyncBlackList;
};

}
