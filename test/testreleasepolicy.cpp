// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 OpenCloud contributors

#include "libsync/vfs/releasepolicy.h"
#include "testutils/syncenginetestutils.h"

#ifdef Q_OS_WIN
#include "libsync/common/utility_win.h"
#endif

#include <QProcess>
#include <QSignalSpy>
#include <QTest>
#include <QTimeZone>

using namespace OCC;
using namespace Qt::Literals::StringLiterals;
using namespace std::chrono_literals;

namespace {
constexpr qint64 oneGB = 1000 * 1000 * 1000;
const QDateTime now(QDate(2026, 6, 30), QTime(12, 0), QTimeZone::UTC);

QDateTime daysAgo(int days)
{
    return now.addDays(-days);
}

ReleasePolicy policy()
{
    return {.maxAge = std::chrono::days(30), .largeFileSize = oneGB, .maxAgeLarge = std::chrono::days(10), .enabledSince = daysAgo(100)};
}

#ifdef Q_OS_WIN
// The files on disk have real timestamps, so look at them from the future
QStringList releaseAfter(FakeFolder &fakeFolder, int days, qint64 largeFileSize = oneGB)
{
    const auto today = QDateTime::currentDateTimeUtc();
    auto p = policy();
    p.largeFileSize = largeFileSize;
    p.enabledSince = today.addDays(-100);
    auto out = fakeFolder.vfs()->releaseUnchangedFiles(p, today.addDays(days));
    out.sort();
    return out;
}

// All files are available locally and none of them is pinned
std::unique_ptr<FakeFolder> createHydratedFolder()
{
    auto fakeFolder = std::make_unique<FakeFolder>(FileInfo::A12_B12_C12_S12(), Vfs::Mode::WindowsCfApi, false);
    OC_ENFORCE(fakeFolder->vfs()->setPinState({}, PinState::Unspecified));
    OC_ENFORCE(fakeFolder->syncOnce());
    return fakeFolder;
}

// Reads the file in a different process, our own can't trigger the download
QByteArray readFile(const QString &path)
{
    QProcess process;
    QSignalSpy spy(&process, &QProcess::finished);
    process.start(u"cmd.exe"_s, {u"/d"_s, u"/c"_s, u"type"_s, QDir::toNativeSeparators(path)});
    // keep the event loop running to provide the content
    OC_ENFORCE(spy.wait(30s));
    OC_ENFORCE(process.exitCode() == 0);
    return process.readAllStandardOutput();
}
#endif
}

class TestReleasePolicy : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testShouldRelease_data()
    {
        QTest::addColumn<qint64>("size");
        QTest::addColumn<int>("unchangedDays");
        QTest::addColumn<bool>("expected");

        QTest::newRow("small, recent") << qint64(1000) << 29 << false;
        QTest::newRow("small, unchanged") << qint64(1000) << 30 << true;
        QTest::newRow("just below the limit") << oneGB - 1 << 10 << false;
        QTest::newRow("large, recent") << oneGB << 9 << false;
        QTest::newRow("large, unchanged") << oneGB << 10 << true;
    }

    void testShouldRelease()
    {
        QFETCH(qint64, size);
        QFETCH(int, unchangedDays);
        QFETCH(bool, expected);
        QCOMPARE(policy().shouldRelease(size, daysAgo(unchangedDays), now), expected);
    }

    void testDisabled() { QVERIFY(!ReleasePolicy{}.shouldRelease(oneGB, daysAgo(1000), now)); }

    void testUnknownDate() { QVERIFY(!policy().shouldRelease(oneGB, {}, now)); }

    void testGracePeriod()
    {
        // enabled 5 days ago, nothing may be released yet
        auto p = policy();
        p.enabledSince = daysAgo(5);
        QVERIFY(!p.shouldRelease(oneGB, daysAgo(1000), now));
        p.enabledSince = daysAgo(10);
        QVERIFY(p.shouldRelease(oneGB, daysAgo(1000), now));
    }

    void testLargeFilesAreNeverKeptLonger()
    {
        auto p = policy();
        p.maxAge = std::chrono::days(5);
        QCOMPARE(p.maxAgeFor(oneGB), std::chrono::days(5));
    }

    void testNoLargeFileRule()
    {
        auto p = policy();
        p.largeFileSize = 0;
        QCOMPARE(p.maxAgeFor(oneGB), std::chrono::days(30));
    }

#ifdef Q_OS_WIN
    void testReleaseUnchanged()
    {
        const auto fakeFolder = createHydratedFolder();
        OperationCounter counter;
        fakeFolder->setServerOverride(counter.functor());

        QCOMPARE(releaseAfter(*fakeFolder, 29), QStringList());
        QCOMPARE(releaseAfter(*fakeFolder, 31), QStringList({u"A/a1"_s, u"A/a2"_s, u"B/b1"_s, u"B/b2"_s, u"C/c1"_s, u"C/c2"_s, u"S/s1"_s, u"S/s2"_s}));
        QVERIFY(fakeFolder->syncOnce());

        // the files are still there and nothing was transferred
        auto local = fakeFolder->currentLocalState();
        for (const auto &file : {u"A/a1"_s, u"B/b2"_s, u"S/s2"_s}) {
            QVERIFY(local.find(file));
            QVERIFY(fakeFolder->isDehydratedPlaceholder(fakeFolder->localPath() + file));
            QVERIFY(fakeFolder->currentRemoteState().find(file));
        }
        QCOMPARE(counter.nGET, 0);
        QCOMPARE(counter.nPUT, 0);
        QCOMPARE(counter.nDELETE, 0);

        QCOMPARE(releaseAfter(*fakeFolder, 100), QStringList());
    }

    void testOpenReleasedFile()
    {
        const auto fakeFolder = createHydratedFolder();
        const QString file = u"A/a1"_s;
        const QString localFile = fakeFolder->localPath() + file;
        // the content was not changed for a long time
        fakeFolder->remoteModifier().setContents(file, quint64(20), 'X');
        fakeFolder->remoteModifier().setModTime(file, QDateTime::currentDateTimeUtc().addYears(-1));
        QVERIFY(fakeFolder->syncOnce());
        QVERIFY(releaseAfter(*fakeFolder, 31).contains(file));
        QVERIFY(fakeFolder->syncOnce());
        QVERIFY(fakeFolder->isDehydratedPlaceholder(localFile));

        QCOMPARE(readFile(localFile), QByteArray(20, 'X'));
        QTRY_VERIFY(fakeFolder->syncJournal().getFileRecord(file).isFile());
        QVERIFY(!fakeFolder->isDehydratedPlaceholder(localFile));

        // it stays available until it was not used for another 30 days
        QVERIFY(fakeFolder->syncOnce());
        QVERIFY(!fakeFolder->isDehydratedPlaceholder(localFile));
        QCOMPARE(releaseAfter(*fakeFolder, 29), QStringList());
        QCOMPARE(releaseAfter(*fakeFolder, 31), QStringList(file));
        QVERIFY(fakeFolder->syncOnce());
        QVERIFY(fakeFolder->isDehydratedPlaceholder(localFile));
    }

    void testDownloadStartsTheTime()
    {
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), Vfs::Mode::WindowsCfApi, true);
        QVERIFY(fakeFolder.vfs()->setPinState({}, PinState::Unspecified));
        const QString file = u"A/old"_s;
        const auto modTime = QDateTime::currentDateTimeUtc().addYears(-1);
        fakeFolder.remoteModifier().insert(file, quint64(20), 'X');
        fakeFolder.remoteModifier().setModTime(file, modTime);
        QVERIFY(fakeFolder.syncOnce());
        QVERIFY(fakeFolder.isDehydratedPlaceholder(fakeFolder.localPath() + file));
        // the placeholder itself is as old as the file on the server
        QCOMPARE(fakeFolder.vfs()->unchangedSince(file).toSecsSinceEpoch(), modTime.toSecsSinceEpoch());

        QCOMPARE(readFile(fakeFolder.localPath() + file), QByteArray(20, 'X'));
        QTRY_VERIFY(fakeFolder.syncJournal().getFileRecord(file).isFile());
        QCOMPARE(QFileInfo(fakeFolder.localPath() + file).lastModified().toSecsSinceEpoch(), modTime.toSecsSinceEpoch());
        QCOMPARE(releaseAfter(fakeFolder, 29), QStringList());
        QCOMPARE(releaseAfter(fakeFolder, 31), QStringList(file));
    }

    void testLargeFiles()
    {
        const auto fakeFolder = createHydratedFolder();
        fakeFolder->localModifier().insert(u"A/large"_s, quint64(5000));
        QVERIFY(fakeFolder->applyLocalModificationsAndSync());
        QCOMPARE(releaseAfter(*fakeFolder, 9, 5000), QStringList());
        QCOMPARE(releaseAfter(*fakeFolder, 11, 5000), QStringList(u"A/large"_s));
    }

    void testKeepsPinnedFiles()
    {
        const auto fakeFolder = createHydratedFolder();
        QVERIFY(fakeFolder->vfs()->setPinState(u"A"_s, PinState::AlwaysLocal));
        QVERIFY(fakeFolder->vfs()->setPinState(u"B/b1"_s, PinState::AlwaysLocal));
        QVERIFY(fakeFolder->syncOnce());
        // added after the folder was pinned
        fakeFolder->localModifier().insert(u"A/local"_s, quint64(100));
        fakeFolder->remoteModifier().insert(u"A/remote"_s, quint64(100));
        QVERIFY(fakeFolder->applyLocalModificationsAndSync());

        QCOMPARE(releaseAfter(*fakeFolder, 31), QStringList({u"B/b2"_s, u"C/c1"_s, u"C/c2"_s, u"S/s1"_s, u"S/s2"_s}));
        QVERIFY(fakeFolder->syncOnce());
        for (const auto &file : {u"A/a1"_s, u"A/a2"_s, u"A/local"_s, u"B/b1"_s}) {
            QVERIFY2(!fakeFolder->isDehydratedPlaceholder(fakeFolder->localPath() + file), qPrintable(file));
        }
    }

    void testKeepsPinnedRoot()
    {
        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), Vfs::Mode::WindowsCfApi, false);
        QCOMPARE(releaseAfter(fakeFolder, 31), QStringList());
    }

    void testKeepsFilesInUse()
    {
        const auto fakeFolder = createHydratedFolder();
        const auto handle = Utility::Handle::createHandle(
            FileSystem::toFilesystemPath(fakeFolder->localPath() + u"A/a1"_s), {.accessMode = GENERIC_READ, .shareMode = FILE_SHARE_READ});
        QVERIFY(handle);
        const auto released = releaseAfter(*fakeFolder, 31);
        QVERIFY(!released.contains(u"A/a1"_s));
        QVERIFY(released.contains(u"A/a2"_s));
    }

    void testKeepsChangedFiles()
    {
        const auto fakeFolder = createHydratedFolder();
        const auto modTime = QFileInfo(fakeFolder->localPath() + u"B/b1"_s).lastModified();
        fakeFolder->localModifier().appendByte(u"A/a1"_s);
        // some applications preserve the size and modification time
        fakeFolder->localModifier().setContents(u"B/b1"_s, fakeFolder->currentRemoteState().find(u"B/b1"_s)->contentSize, 'X');
        fakeFolder->localModifier().setModTime(u"B/b1"_s, modTime);
        QVERIFY(fakeFolder->applyLocalModificationsWithoutSync());
        QCOMPARE(QFileInfo(fakeFolder->localPath() + u"B/b1"_s).lastModified(), modTime);

        const auto released = releaseAfter(*fakeFolder, 31);
        QVERIFY(!released.contains(u"A/a1"_s));
        QVERIFY(!released.contains(u"B/b1"_s));
        QVERIFY(released.contains(u"A/a2"_s));

        QVERIFY(fakeFolder->syncOnce());
        QCOMPARE(readFile(fakeFolder->localPath() + u"B/b1"_s).at(0), 'X');
    }
#endif
};

QTEST_GUILESS_MAIN(TestReleasePolicy)
#include "testreleasepolicy.moc"
