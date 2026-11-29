/*
   This software is in the public domain, furnished "as is", without technical
   support, and with no warranty, express or implied, as to its usefulness for
   any purpose.
*/

#include "testutils/testutils.h"

#include "libsync/progressdispatcher.h"
#include "libsync/syncfileitem.h"

#include <QtTest>

using namespace OCC;

class TestProgressDispatcher : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testAsActionString_data()
    {
        QTest::addColumn<SyncInstruction>("instruction");
        QTest::addColumn<ItemType>("type");
        QTest::addColumn<SyncFileItem::Direction>("direction");
        QTest::addColumn<QString>("expected");

        QTest::newRow("new file down") << CSYNC_INSTRUCTION_NEW << ItemTypeFile << SyncFileItem::Down << QStringLiteral("downloading");
        QTest::newRow("changed file down") << CSYNC_INSTRUCTION_SYNC << ItemTypeFile << SyncFileItem::Down << QStringLiteral("downloading");
        QTest::newRow("new file up") << CSYNC_INSTRUCTION_NEW << ItemTypeFile << SyncFileItem::Up << QStringLiteral("uploading");
        QTest::newRow("hydration") << CSYNC_INSTRUCTION_SYNC << ItemTypeVirtualFileDownload << SyncFileItem::Down << QStringLiteral("downloading");

        // https://github.com/opencloud-eu/desktop/issues/1150
        QTest::newRow("new virtual file") << CSYNC_INSTRUCTION_NEW << ItemTypeVirtualFile << SyncFileItem::Down << QStringLiteral("creating virtual file");
        QTest::newRow("changed virtual file") << CSYNC_INSTRUCTION_SYNC << ItemTypeVirtualFile << SyncFileItem::Down << QStringLiteral("creating virtual file");
        QTest::newRow("dehydration") << CSYNC_INSTRUCTION_SYNC << ItemTypeVirtualFileDehydration << SyncFileItem::Down
                                     << QStringLiteral("replacing by virtual file");
    }

    void testAsActionString()
    {
        QFETCH(SyncInstruction, instruction);
        QFETCH(ItemType, type);
        QFETCH(SyncFileItem::Direction, direction);
        QFETCH(QString, expected);

        SyncFileItem item(QStringLiteral("foo/bar.txt"));
        item.setInstruction(instruction);
        item._type = type;
        item._direction = direction;

        QCOMPARE(Progress::asActionString(item), expected);
    }
};

QTEST_GUILESS_MAIN(TestProgressDispatcher)
#include "testprogressdispatcher.moc"
