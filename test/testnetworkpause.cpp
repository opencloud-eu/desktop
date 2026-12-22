/*
   This software is in the public domain, furnished "as is", without technical
   support, and with no warranty, express or implied, as to its usefulness for
   any purpose.
*/

#include "testutils/testutils.h"

#include "gui/folderman.h"
#include "gui/networkinformation.h"
#include "libsync/configfile.h"

#include <QTemporaryDir>
#include <QtTest>

using namespace OCC;

// https://github.com/opencloud-eu/desktop/issues/703
class TestNetworkPause : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase() { TestUtils::folderMan(); }

    void cleanup()
    {
        NetworkInformation::instance()->setForcedMetered(false);
        NetworkInformation::instance()->setForcedCaptivePortal(false);
        ConfigFile().setPauseSyncWhenMetered(false);
    }

    void testPausedByNetwork_data()
    {
        QTest::addColumn<bool>("metered");
        QTest::addColumn<bool>("pauseWhenMetered");
        QTest::addColumn<bool>("captivePortal");
        QTest::addColumn<bool>("expectPaused");

        QTest::newRow("normal network") << false << false << false << false;
        QTest::newRow("normal network, pause when metered") << false << true << false << false;
        // syncing continues on a metered connection unless the user chose to pause it, so don't show it as paused
        QTest::newRow("metered") << true << false << false << false;
        QTest::newRow("metered, pause when metered") << true << true << false << true;
        QTest::newRow("captive portal") << false << false << true << true;
    }

    void testPausedByNetwork()
    {
        QFETCH(bool, metered);
        QFETCH(bool, pauseWhenMetered);
        QFETCH(bool, captivePortal);
        QFETCH(bool, expectPaused);

        auto accountState = TestUtils::createDummyAccount();
        const QTemporaryDir dir = TestUtils::createTempDir();
        auto *folder = FolderMan::instance()->addFolder(accountState.get(), TestUtils::createDummyFolderDefinition(accountState->account(), dir.path()));
        QVERIFY(folder);
        QVERIFY(!folder->isSyncPaused());

        ConfigFile().setPauseSyncWhenMetered(pauseWhenMetered);
        NetworkInformation::instance()->setForcedMetered(metered);
        NetworkInformation::instance()->setForcedCaptivePortal(captivePortal);
        QCOMPARE(NetworkInformation::instance()->isMetered(), metered);

        QCOMPARE(NetworkInformation::instance()->isSyncPausedByNetwork(), expectPaused);
        QCOMPARE(FolderMan::trayOverallStatus({folder}).overallStatus().status() == SyncResult::Paused, expectPaused);

        FolderMan::instance()->removeFolder(folder);
    }

    void testForcedMeteredSignal()
    {
        QSignalSpy spy(NetworkInformation::instance(), &NetworkInformation::isMeteredChanged);
        const bool systemMetered = NetworkInformation::instance()->isMetered();
        NetworkInformation::instance()->setForcedMetered(true);
        QVERIFY(NetworkInformation::instance()->isMetered());
        NetworkInformation::instance()->setForcedMetered(false);
        QCOMPARE(NetworkInformation::instance()->isMetered(), systemMetered);
        // only emitted if the effective value changed
        QCOMPARE(spy.count(), systemMetered ? 0 : 2);
    }
};

QTEST_GUILESS_MAIN(TestNetworkPause)
#include "testnetworkpause.moc"
