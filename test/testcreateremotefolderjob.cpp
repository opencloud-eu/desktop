/*
   This software is in the public domain, furnished "as is", without technical
   support, and with no warranty, express or implied, as to its usefulness for
   any purpose.
*/

#include "testutils/syncenginetestutils.h"
#include "testutils/testutils.h"

#include "libsync/networkjobs/createremotefolderjob.h"

#include <QSignalSpy>
#include <QtTest>

using namespace OCC;

class TestCreateRemoteFolderJob : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // https://github.com/opencloud-eu/desktop/issues/154
    void testCreateRemoteFolder_data()
    {
        QTest::addColumn<QString>("path");
        QTest::addColumn<QStringList>("expectedCreated");

        QTest::newRow("root") << QString() << QStringList{};
        QTest::newRow("existing") << QStringLiteral("A") << QStringList{};
        QTest::newRow("missing") << QStringLiteral("new") << QStringList{QStringLiteral("new")};
        QTest::newRow("missing nested") << QStringLiteral("x/y/z") << QStringList{QStringLiteral("x"), QStringLiteral("x/y"), QStringLiteral("x/y/z")};
        QTest::newRow("existing parent") << QStringLiteral("A/new/deeper") << QStringList{QStringLiteral("A/new"), QStringLiteral("A/new/deeper")};
        QTest::newRow("slashes") << QStringLiteral("/lead//trail/") << QStringList{QStringLiteral("lead"), QStringLiteral("lead/trail")};
    }

    void testCreateRemoteFolder()
    {
        QFETCH(QString, path);
        QFETCH(QStringList, expectedCreated);

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12());

        auto *job = new CreateRemoteFolderJob(fakeFolder.account(), TestUtils::dummyDavUrl(), path);
        QStringList created;
        connect(job, &CreateRemoteFolderJob::finished, this, [job, &created](bool success) {
            QVERIFY(success);
            created = job->createdFolders();
        });
        QSignalSpy finishedSpy(job, &CreateRemoteFolderJob::finished);
        job->start();
        QVERIFY(finishedSpy.wait());

        QCOMPARE(created, expectedCreated);
        for (const auto &folder : expectedCreated) {
            const auto *info = fakeFolder.currentRemoteState().find(folder);
            QVERIFY(info);
            QVERIFY(info->isDir);
        }
        // existing content must not be touched
        QVERIFY(fakeFolder.currentRemoteState().find(QStringLiteral("A/a1")));
        QVERIFY(fakeFolder.currentRemoteState().find(QStringLiteral("A/a2")));
    }

    void testServerError()
    {
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12());
        fakeFolder.serverErrorPaths().append(QStringLiteral("x/y"), 403);

        auto *job = new CreateRemoteFolderJob(fakeFolder.account(), TestUtils::dummyDavUrl(), QStringLiteral("x/y/z"));
        QSignalSpy finishedSpy(job, &CreateRemoteFolderJob::finished);
        job->start();
        QVERIFY(finishedSpy.wait());

        QCOMPARE(finishedSpy.first().first().toBool(), false);
        QVERIFY(!fakeFolder.currentRemoteState().find(QStringLiteral("x/y/z")));
    }
};

QTEST_GUILESS_MAIN(TestCreateRemoteFolderJob)
#include "testcreateremotefolderjob.moc"
