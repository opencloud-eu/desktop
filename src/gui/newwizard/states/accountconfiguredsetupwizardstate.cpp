// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#include "gui/newwizard/states/accountconfiguredsetupwizardstate.h"
#include "gui/folderman.h"
#include "gui/newwizard/pages/accountconfiguredwizardpage.h"
#include "libsync/filesystem.h"

#include <QDir>

namespace OCC::Wizard {

AccountConfiguredSetupWizardState::AccountConfiguredSetupWizardState(SetupWizardContext *context)
    : AbstractSetupWizardState(context)
{
    // We need some sync root for spaces. It's never a Space folder.
    // We pass an invalid UUID, because we don't "own" a syncroot yet, and all checks against UUIDs should fail.
    const QString defaultSyncTargetDir = FolderMan::suggestSyncFolder(FolderMan::NewFolderType::SpacesSyncRoot, {});
    QString syncTargetDir = _context->accountBuilder().syncTargetDir();

    if (syncTargetDir.isEmpty()) {
        syncTargetDir = defaultSyncTargetDir;
    }

    _page = new AccountConfiguredWizardPage(defaultSyncTargetDir, syncTargetDir);
}

SetupWizardState AccountConfiguredSetupWizardState::state() const
{
    return SetupWizardState::AccountConfiguredState;
}

void AccountConfiguredSetupWizardState::evaluatePage()
{
    auto accountConfiguredSetupWizardPage = qobject_cast<AccountConfiguredWizardPage *>(_page);
    Q_ASSERT(accountConfiguredSetupWizardPage != nullptr);

    if (FolderMan::usesFileProvider()) {
        _context->accountBuilder().setSyncTargetDir({});
    } else if (accountConfiguredSetupWizardPage->syncMode() != Wizard::SyncMode::ConfigureUsingFolderWizard) {
        QString syncTargetDir = QDir::fromNativeSeparators(accountConfiguredSetupWizardPage->syncTargetDir());

        // make sure we remember it now so we can show it to the user again upon failures
        _context->accountBuilder().setSyncTargetDir(syncTargetDir);

        auto emitEvaluationFailedError = [this](const QString &errorMessage) {
            Q_EMIT evaluationFailed(tr("Invalid local download directory: %1").arg(errorMessage));
        };
        if (!QDir::isAbsolutePath(syncTargetDir)) {
            emitEvaluationFailedError(tr("path must be absolute"));
            return;
        }

        if (auto result = VfsPluginManager::instance().prepare(syncTargetDir, {}, VfsPluginManager::instance().bestAvailableVfsMode()); !result) {
            emitEvaluationFailedError(result.error());
            return;
        }

        // Doesn't matter whether it's a space sync root
        QString invalidPathErrorMessage = FolderMan::checkPathValidityRecursive(syncTargetDir, FolderMan::NewFolderType::SpacesSyncRoot, {});
        if (!invalidPathErrorMessage.isEmpty()) {
            emitEvaluationFailedError(invalidPathErrorMessage);
            return;
        }
    }

    Q_EMIT evaluationSuccessful();
}

} // OCC::Wizard
