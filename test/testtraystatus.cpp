/*
   This software is in the public domain, furnished "as is", without technical
   support, and with no warranty, express or implied, as to its usefulness for
   any purpose.
*/

#include "testutils/testutils.h"

#include "gui/accountstate.h"
#include "gui/connectionvalidator.h"
#include "gui/folderman.h"
#include "gui/traystatus.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace OCC;

namespace {
void setConnected(AccountState *accountState)
{
    QVERIFY(QMetaObject::invokeMethod(
        accountState, "slotConnectionValidatorResult", Q_ARG(ConnectionValidator::Status, ConnectionValidator::Connected), Q_ARG(QStringList, QStringList{})));
    QVERIFY(accountState->isConnected());
}
}

// https://github.com/opencloud-eu/desktop/issues/651
class TestTrayStatus : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { TestUtils::folderMan(); }

    // Accounts are restored before the tray is created. A change of their state must still update the tray.
    void testAccountRestoredBeforeTray()
    {
        auto accountState = TestUtils::createDummyAccount();
        QVERIFY(!accountState->isConnected());

        TrayStatus status;
        QCOMPARE(status.syncResult().status(), SyncResult::Offline);

        setConnected(accountState.get());
        // no folders, so nothing is syncing
        QCOMPARE(status.syncResult().status(), SyncResult::Paused);
    }

    void testAllFoldersPausedAfterRestart()
    {
        auto accountState = TestUtils::createDummyAccount();
        auto *folderMan = FolderMan::instance();
        const QTemporaryDir dir1 = TestUtils::createTempDir();
        const QTemporaryDir dir2 = TestUtils::createTempDir();
        auto *folder1 = folderMan->addFolder(accountState.get(), TestUtils::createDummyFolderDefinition(accountState->account(), dir1.path()));
        auto *folder2 = folderMan->addFolder(accountState.get(), TestUtils::createDummyFolderDefinition(accountState->account(), dir2.path()));
        QVERIFY(folder1 && folder2);
        folder1->setSyncPaused(true);
        folder2->setSyncPaused(true);

        TrayStatus status;
        QCOMPARE(status.syncResult().status(), SyncResult::Offline);

        // the account connects, no sync runs because all folders are paused
        setConnected(accountState.get());
        QCOMPARE(status.syncResult().status(), SyncResult::Paused);

        folderMan->removeFolder(folder1);
        folderMan->removeFolder(folder2);
    }

    // A removed folder must not contribute to the tray status
    void testRemovedFolder()
    {
        auto accountState = TestUtils::createDummyAccount();
        setConnected(accountState.get());
        auto *folderMan = FolderMan::instance();
        const QTemporaryDir keepDir = TestUtils::createTempDir();
        const QTemporaryDir removeDir = TestUtils::createTempDir();
        auto *keep = folderMan->addFolder(accountState.get(), TestUtils::createDummyFolderDefinition(accountState->account(), keepDir.path()));
        auto *remove = folderMan->addFolder(accountState.get(), TestUtils::createDummyFolderDefinition(accountState->account(), removeDir.path()));
        QVERIFY(keep && remove);
        const QString removedName = remove->shortGuiLocalPath();

        TrayStatus status;
        QVERIFY(status.toolTip().contains(removedName));

        folderMan->removeFolder(remove);
        QVERIFY2(!status.toolTip().contains(removedName), qPrintable(status.toolTip()));
        QVERIFY(status.toolTip().contains(keep->shortGuiLocalPath()));
        QVERIFY(status.syncResult().status() != SyncResult::Paused);

        // removing the last folder
        folderMan->removeFolder(keep);
        QCOMPARE(status.syncResult().status(), SyncResult::Paused);
    }
};

QTEST_GUILESS_MAIN(TestTrayStatus)
#include "testtraystatus.moc"
