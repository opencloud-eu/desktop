// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "testutils/fakefileproviderd.h"
#include "testutils/syncenginetestutils.h"
#include "testutils/testutils.h"

#include "libsync/syncengine.h"
#include "libsync/vfs/vfs.h"

#include <QTest>

using namespace OCC;
using namespace Qt::StringLiterals;

namespace {

std::optional<VfsReply> replyFor(FakeFileProviderD &daemon, const QString &label)
{
    const auto replies = daemon.replies();
    for (auto it = replies.crbegin(); it != replies.crend(); ++it) {
        if (it->first == label) {
            return it->second;
        }
    }
    return {};
}

QStringList conflictNames(const FileInfo &dir)
{
    QStringList names;
    for (const auto &item : dir.children) {
        if (item.name.contains("(conflicted copy"_L1)) {
            names.append(item.name);
        }
    }
    return names;
}

VfsReply localChange(FakeFileProviderD &daemon, const QJsonObject &arguments)
{
    std::optional<VfsReply> result;
    daemon.account().localChange(arguments, [&result](const VfsReply &reply) { result = reply; });
    OC_ENFORCE(result.has_value());
    return *result;
}

}

class TestMacFileProvider : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        if (!VfsPluginManager::instance().isVfsPluginAvailable(Vfs::Mode::MacFileProvider)) {
            QSKIP("The macfileprovider plugin is not available");
        }
    }

    void testMovedFolderWithUnlistedChildrenDeletesNothing()
    {
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), Vfs::Mode::MacFileProvider, true);
        fakeFolder.fileProvider()->evict(u"A"_s);
        QVERIFY(!QFileInfo::exists(fakeFolder.localPath() + u"A/a1"_s));
        OperationCounter counter(fakeFolder);

        fakeFolder.localModifier().rename(u"A"_s, u"B/A"_s);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());

        QCOMPARE(counter.nMOVE, 1);
        QCOMPARE(counter.nDELETE, 0);
        QCOMPARE(counter.nPUT, 0);
        QVERIFY(fakeFolder.currentRemoteState().find(u"B/A/a1"_s));
        QVERIFY(fakeFolder.currentRemoteState().find(u"B/A/a2"_s));
    }

    void testDatalessFolderIsNeverListed()
    {
        FakeFolder fakeFolder(FileInfo{}, Vfs::Mode::MacFileProvider, true);
        fakeFolder.fileProvider()->setDatalessDirectories(true);
        fakeFolder.remoteModifier().mkdir(u"D"_s);
        fakeFolder.remoteModifier().insert(u"D/d1"_s);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QVERIFY(QFileInfo(fakeFolder.localPath() + u"D"_s).isDir());
        QVERIFY(!QFileInfo::exists(fakeFolder.localPath() + u"D/d1"_s));

        OperationCounter counter(fakeFolder);
        fakeFolder.remoteModifier().insert(u"D/d2"_s);
        fakeFolder.syncEngine().setLocalDiscoveryOptions(LocalDiscoveryStyle::FilesystemOnly);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(counter.nDELETE, 0);
        QCOMPARE(counter.nPUT, 0);
        QVERIFY(fakeFolder.currentRemoteState().find(u"D/d1"_s));
        QVERIFY(fakeFolder.syncJournal().getFileRecord(u"D/d2"_s).isValid());

        fakeFolder.fileProvider()->enumerate(u"D"_s);
        QVERIFY(QFileInfo::exists(fakeFolder.localPath() + u"D/d1"_s));
        QVERIFY(QFileInfo::exists(fakeFolder.localPath() + u"D/d2"_s));
    }

    void testUnreportedEditIsNotUploaded()
    {
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), Vfs::Mode::MacFileProvider, false);
        fakeFolder.fileProvider()->setUnreported({u"A/a2"_s});
        const qint64 a2Size = fakeFolder.currentRemoteState().find(u"A/a2"_s)->contentSize;
        OperationCounter counter(fakeFolder);

        fakeFolder.localModifier().setContents(u"A/a1"_s, quint64{7}, 'X');
        fakeFolder.localModifier().setContents(u"A/a2"_s, quint64{9}, 'Y');
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(counter.nPUT, 1);
        QCOMPARE(fakeFolder.currentRemoteState().find(u"A/a1"_s)->contentChar, 'X');
        QCOMPARE(fakeFolder.currentRemoteState().find(u"A/a2"_s)->contentSize, a2Size);

        fakeFolder.fileProvider()->setUnreported({});
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(counter.nPUT, 2);
        QCOMPARE(fakeFolder.currentRemoteState().find(u"A/a2"_s)->contentChar, 'Y');
        QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
    }

    void testForbiddenMoveIsReverted()
    {
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), Vfs::Mode::MacFileProvider, false);
        fakeFolder.remoteModifier().find(u"A/a1"_s)->permissions = RemotePermissions::fromServerString(u"WD"_s);
        fakeFolder.remoteModifier().appendByte(u"A/a1"_s);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
        OperationCounter counter(fakeFolder);

        fakeFolder.localModifier().rename(u"A/a1"_s, u"B/a1"_s);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());

        QCOMPARE(counter.nMOVE, 0);
        QCOMPARE(counter.nPUT, 0);
        QCOMPARE(counter.nDELETE, 0);
        const auto reply = replyFor(*fakeFolder.fileProvider(), u"moved A/a1 -> B/a1"_s);
        QVERIFY(reply && *reply);
        QCOMPARE((*reply)->value("item"_L1).toObject().value("path"_L1).toString(), u"Space/A/a1"_s);
        QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
        QVERIFY(QFileInfo::exists(fakeFolder.localPath() + u"A/a1"_s));
    }

    void testMovedAndModifiedKeepsTheItem()
    {
        QFETCH(bool, dehydrated);
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), Vfs::Mode::MacFileProvider, dehydrated);
        const QByteArray fileId = fakeFolder.fileProvider()->identifier(u"A/a1"_s);
        const QString etag = fakeFolder.syncJournal().getFileRecord(u"A/a1"_s).etag();
        OperationCounter counter(fakeFolder);

        fakeFolder.localModifier().rename(u"A/a1"_s, u"B/a1m"_s);
        fakeFolder.localModifier().setContents(u"B/a1m"_s, 64_B, 'N');
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());

        QCOMPARE(counter.nMOVE, 1);
        QCOMPARE(counter.nPUT, 1);
        QCOMPARE(counter.nDELETE, 0);
        QCOMPARE(fakeFolder.currentRemoteState().find(u"B/a1m"_s)->contentChar, 'N');
        const auto reply = replyFor(*fakeFolder.fileProvider(), u"modified B/a1m"_s);
        QVERIFY(reply && *reply);
        const auto item = (*reply)->value("item"_L1).toObject();
        QCOMPARE(item.value("fileId"_L1).toString().toUtf8(), fileId);
        QCOMPARE(item.value("path"_L1).toString(), u"Space/B/a1m"_s);
        QVERIFY(item.value("etag"_L1).toString() != etag);
        QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
    }

    void testMovedAndModifiedKeepsTheItem_data()
    {
        QTest::addColumn<bool>("dehydrated");
        QTest::newRow("dehydrated") << true;
        QTest::newRow("hydrated") << false;
    }

    void testStaleEditBecomesConflictCopy_data()
    {
        QTest::addColumn<bool>("uploadConflictFiles");
        QTest::newRow("local conflict copy") << false;
        QTest::newRow("uploaded conflict copy") << true;
    }

    void testStaleEditBecomesConflictCopy()
    {
        QFETCH(bool, uploadConflictFiles);
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), Vfs::Mode::MacFileProvider, false);
        auto capabilities = TestUtils::testCapabilities();
        capabilities.insert(u"uploadConflictFiles"_s, uploadConflictFiles);
        fakeFolder.account()->setCapabilities({fakeFolder.account()->url(), capabilities});

        fakeFolder.remoteModifier().setContents(u"A/a1"_s, 32_B, 'R');
        fakeFolder.localModifier().setContents(u"A/a1"_s, 16_B, 'L');
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());

        const auto reply = replyFor(*fakeFolder.fileProvider(), u"modified A/a1"_s);
        QVERIFY(reply && *reply);
        QVERIFY((*reply)->value("refetch"_L1).toBool());
        QCOMPARE(fakeFolder.currentRemoteState().find(u"A/a1"_s)->contentChar, 'R');

        auto localState = fakeFolder.currentLocalState();
        QCOMPARE(localState.find(u"A/a1"_s)->contentChar, 'R');
        const auto conflicts = conflictNames(localState.children[u"A"_s]);
        QCOMPARE(conflicts.size(), 1);
        QCOMPARE(localState.find(u"A/"_s + conflicts.first())->contentChar, 'L');

        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        const auto created = replyFor(*fakeFolder.fileProvider(), u"created A/"_s + conflicts.first());
        QVERIFY(created);
        if (uploadConflictFiles) {
            QVERIFY(*created);
            QCOMPARE(fakeFolder.currentRemoteState().find(u"A/"_s + conflicts.first())->contentChar, 'L');
        } else {
            QVERIFY(!*created);
            QCOMPARE(created->error().code, VfsErrorCode::Excluded);
            QVERIFY(!fakeFolder.currentRemoteState().find(u"A/"_s + conflicts.first()));
        }
    }

    void testReimportMakesNoTransfers()
    {
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), Vfs::Mode::MacFileProvider, false);
        OperationCounter counter(fakeFolder);
        fakeFolder.fileProvider()->clearReplies();

        fakeFolder.fileProvider()->reimport();
        fakeFolder.syncEngine().setLocalDiscoveryOptions(LocalDiscoveryStyle::FilesystemOnly);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());

        QCOMPARE(counter.nGET, 0);
        QCOMPARE(counter.nPUT, 0);
        QCOMPARE(counter.nMOVE, 0);
        QCOMPARE(counter.nDELETE, 0);
        QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
    }

    void testSpaceRootAndAccountRootRules()
    {
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), Vfs::Mode::MacFileProvider, true);
        auto &daemon = *fakeFolder.fileProvider();

        const auto removeRoot =
            localChange(daemon, {{u"space"_s, FakeFileProviderD::spaceId}, {u"kind"_s, u"removed"_s}, {u"fileId"_s, FakeFileProviderD::spaceId}});
        QVERIFY(!removeRoot);
        QCOMPARE(removeRoot.error().code, VfsErrorCode::Rejected);

        const auto createInAccountRoot =
            localChange(daemon, {{u"space"_s, QString()}, {u"kind"_s, u"created"_s}, {u"parentId"_s, QString()}, {u"name"_s, u"x"_s}, {u"type"_s, u"file"_s}});
        QVERIFY(!createInAccountRoot);
        QCOMPARE(createInAccountRoot.error().code, VfsErrorCode::Excluded);

        const QJsonObject reimportSpaceFolder{{u"space"_s, QString()}, {u"kind"_s, u"created"_s}, {u"parentId"_s, QString()},
            {u"name"_s, FakeFileProviderD::folderName}, {u"type"_s, u"dir"_s}, {u"mayAlreadyExist"_s, true}};
        const auto reimported = localChange(daemon, reimportSpaceFolder);
        QVERIFY(reimported);
        QCOMPARE(reimported->value("item"_L1).toObject().value("fileId"_L1).toString(), FakeFileProviderD::spaceId);

        auto collidingSpaceFolder = reimportSpaceFolder;
        collidingSpaceFolder[u"mayAlreadyExist"_s] = false;
        const auto colliding = localChange(daemon, collidingSpaceFolder);
        QVERIFY(colliding);
        QCOMPARE(colliding->value("item"_L1).toObject().value("fileId"_L1).toString(), FakeFileProviderD::spaceId);

        auto otherFolder = reimportSpaceFolder;
        otherFolder[u"name"_s] = u"Other"_s;
        const auto created = localChange(daemon, otherFolder);
        QVERIFY(!created);
        QCOMPARE(created.error().code, VfsErrorCode::Excluded);

        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
    }
};

QTEST_GUILESS_MAIN(TestMacFileProvider)
#include "testmacfileprovider.moc"
