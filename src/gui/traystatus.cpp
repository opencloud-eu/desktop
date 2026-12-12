// SPDX-License-Identifier: GPL-2.0-or-later

#include "traystatus.h"

#include "gui/accountmanager.h"
#include "gui/accountstate.h"
#include "gui/folderman.h"

using namespace OCC;

TrayStatus::TrayStatus(QObject *parent)
    : QObject(parent)
{
    auto watchAccount = [this](
                            const AccountStatePtr &accountState) { connect(accountState.data(), &AccountState::stateChanged, this, &TrayStatus::recompute); };
    // the accounts are usually restored before the tray is created
    for (const auto &accountState : AccountManager::instance()->accounts()) {
        watchAccount(accountState);
    }
    connect(AccountManager::instance(), &AccountManager::accountAdded, this, [this, watchAccount](const AccountStatePtr &accountState) {
        watchAccount(accountState);
        recompute();
    });
    connect(AccountManager::instance(), &AccountManager::accountRemoved, this, &TrayStatus::recompute);
    connect(FolderMan::instance(), &FolderMan::folderSyncStateChange, this, &TrayStatus::recompute);
    // a removed folder is paused before it is unloaded, recompute once it is gone
    connect(FolderMan::instance(), &FolderMan::folderListChanged, this, &TrayStatus::recompute);
    recompute();
}

const SyncResult &TrayStatus::syncResult() const
{
    return _syncResult;
}

QString TrayStatus::toolTip() const
{
    return _toolTip;
}

void TrayStatus::update(const SyncResult &result, const QString &toolTip)
{
    _syncResult = result;
    _toolTip = toolTip;
    Q_EMIT changed();
}

void TrayStatus::recompute()
{
    bool allSignedOut = true;
    bool allPaused = true;
    QVector<AccountStatePtr> problemAccounts;

    for (const auto &a : AccountManager::instance()->accounts()) {
        if (!a->isSignedOut()) {
            allSignedOut = false;
        }
        if (!a->isConnected()) {
            problemAccounts.append(a);
        }
    }

    const auto &map = FolderMan::instance()->folders();
    for (auto *f : map) {
        if (!f->isSyncPaused()) {
            allPaused = false;
        }
    }

    if (!problemAccounts.empty()) {
#ifdef Q_OS_WIN
        // Windows has a 128-char tray tooltip length limit.
        QStringList accountNames;
        for (const auto &a : std::as_const(problemAccounts)) {
            accountNames.append(a->account()->displayNameWithHost());
        }
        update(SyncResult{SyncResult::Offline}, tr("Disconnected from %1").arg(accountNames.join(QLatin1String(", "))));
#else
        QStringList messages;
        messages.append(tr("Disconnected from accounts:"));
        for (const auto &a : std::as_const(problemAccounts)) {
            QString message = tr("Account %1").arg(a->account()->displayNameWithHost());
            if (!a->connectionErrors().empty()) {
                message += QLatin1String("\n") + a->connectionErrors().join(QLatin1String("\n"));
            }
            messages.append(message);
        }
        update(SyncResult{SyncResult::Offline}, messages.join(QLatin1String("\n\n")));
#endif
        return;
    }

    if (allSignedOut) {
        update(SyncResult{SyncResult::Offline}, tr("Please sign in"));
        return;
    } else if (allPaused) {
        update(SyncResult{SyncResult::Paused}, tr("Account synchronization is disabled"));
        return;
    }

    // display the info of the least successful sync (eg. do not just display the result of the latest sync)
    const auto trayOverallStatusResult = FolderMan::trayOverallStatus(map);

    // create the tray blob message, check if we have an defined state
#ifdef Q_OS_WIN
    // Windows has a 128-char tray tooltip length limit.
    const QString trayMessage = FolderMan::instance()->trayTooltipStatusString(trayOverallStatusResult.overallStatus(), false);
#else
    QStringList allStatusStrings;
    for (auto *folder : map) {
        QString folderMessage = FolderMan::trayTooltipStatusString(folder->syncResult(), folder->isSyncPaused());
        allStatusStrings += tr("Space »%1«: %2").arg(folder->shortGuiLocalPath(), folderMessage);
    }
    const QString trayMessage = allStatusStrings.join(QLatin1String("\n"));
#endif
    update(trayOverallStatusResult.overallStatus(), trayMessage);
}
