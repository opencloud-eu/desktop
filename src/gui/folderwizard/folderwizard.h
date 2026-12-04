// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Duncan Mac-Vicar P. <duncan@kde.org>

#pragma once

#include <QUrl>
#include <QWizard>

#include "accountfwd.h"
#include "gui/folderman.h"

class QCheckBox;
class QTreeWidgetItem;

class Ui_FolderWizardTargetPage;

namespace OCC {

class FolderWizardPrivate;

/**
 * @brief The FolderWizard class
 * @ingroup gui
 */
class FolderWizard : public QWizard
{
    Q_OBJECT
public:
    enum PageType { Page_Source, Page_Space, Page_SelectiveSync };
    Q_ENUM(PageType)

    explicit FolderWizard(const AccountStatePtr &account, QWidget *parent = nullptr);
    ~FolderWizard() override;

    FolderMan::SyncConnectionDescription result();

    Q_DECLARE_PRIVATE(FolderWizard)

private:
    QScopedPointer<FolderWizardPrivate> d_ptr;
};

} // namespace OCC
