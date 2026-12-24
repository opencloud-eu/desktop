/*
 *    This software is in the public domain, furnished "as is", without technical
 *    support, and with no warranty, express or implied, as to its usefulness for
 *    any purpose.
 *
 */


#include "libsync/owncloudpropagator.h"
#include "libsync/syncengine.h"
#include "libsync/vfs/hydrationjob.h"
#include "testutils/syncenginetestutils.h"

#include <QTest>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

using namespace Qt::Literals::StringLiterals;
using namespace std::chrono_literals;
using namespace OCC;

static constexpr auto stopAfter = 3_MiB;

/** A FakeGetReply that sends max 'fakeSize' bytes, but whose ContentLength has the corect size */
class BrokenFakeGetReply : public FakeGetReply
{
    Q_OBJECT
public:
    using FakeGetReply::FakeGetReply;
    qint64 fakeSize = stopAfter;

    qint64 bytesAvailable() const override
    {
        switch (state) {
        case State::Ok:
            return std::min(size, fakeSize) + QIODevice::bytesAvailable();
        default:
            return FakeGetReply::bytesAvailable();
        }
    }

    qint64 readData(char *data, qint64 maxlen) override
    {
        qint64 len = std::min(qint64{ fakeSize }, maxlen);
        std::fill_n(data, len, payload);
        size -= len;
        fakeSize -= len;
        return len;
    }
};

/** A BrokenFakeGetReply that reports a closed connection once 'fakeSize' bytes were read */
class DisconnectingFakeGetReply : public BrokenFakeGetReply
{
    Q_OBJECT
public:
    using BrokenFakeGetReply::BrokenFakeGetReply;

    qint64 readData(char *data, qint64 maxlen) override
    {
        const auto len = BrokenFakeGetReply::readData(data, maxlen);
        if (fakeSize == 0) {
            setError(RemoteHostClosedError, u"Connection closed"_s);
        }
        return len;
    }
};


SyncFileItemPtr getItem(const QSignalSpy &spy, const QString &path)
{
    for (const QList<QVariant> &args : spy) {
        auto item = args[0].value<SyncFileItemPtr>();
        if (item->destination() == path)
            return item;
    }
    return {};
}


class TestDownload : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase_data()
    {
        QTest::addColumn<Vfs::Mode>("vfsMode");
        QTest::addColumn<bool>("filesAreDehydrated");

        QTest::newRow("Vfs::Mode::Off") << Vfs::Mode::Off << false;

        if (VfsPluginManager::instance().isVfsPluginAvailable(Vfs::Mode::OpenVFS)) {
            QTest::newRow("Vfs::Mode::Xattr dehydrdeated") << Vfs::Mode::OpenVFS << false;
            QTest::newRow("Vfs::Mode::Xattr hydrated") << Vfs::Mode::OpenVFS << true;
        }

        if (VfsPluginManager::instance().isVfsPluginAvailable(Vfs::Mode::WindowsCfApi)) {
            QTest::newRow("Vfs::Mode::WindowsCfApi dehydrated") << Vfs::Mode::WindowsCfApi << true;
            QTest::newRow("Vfs::Mode::WindowsCfApi hydrated") << Vfs::Mode::WindowsCfApi << false;
        } else if (Utility::isWindows()) {
            qWarning("Skipping Vfs::Mode::WindowsCfApi");
        }
    }

    void testResume()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        fakeFolder.syncEngine().setIgnoreHiddenFiles(true);
        QSignalSpy completeSpy(&fakeFolder.syncEngine(), &SyncEngine::itemCompleted);
        auto size = 30_MiB;
        fakeFolder.remoteModifier().insert("A/a0"_L1, size);

        // First, download only the first 3 MB of the file
        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            if (op == QNetworkAccessManager::GetOperation && request.url().path().endsWith(QLatin1String("A/a0"))) {
                return new BrokenFakeGetReply(fakeFolder.remoteModifier(), op, request, this);
            }
            return nullptr;
        });

        if (filesAreDehydrated) {
            QVERIFY(fakeFolder.applyLocalModificationsAndSync()); // The sync should succeed, because there are no downloads, and only the placeholders get created
        } else {
            QVERIFY(!fakeFolder.applyLocalModificationsAndSync()); // The sync should fail because not all the files were downloaded
            QCOMPARE(getItem(completeSpy, "A/a0"_L1)->_status, SyncFileItem::SoftError);
            QCOMPARE(getItem(completeSpy, "A/a0"_L1)->_errorString, "The file could not be downloaded completely."_L1);
            QVERIFY(fakeFolder.syncEngine().isAnotherSyncNeeded());

            // Now, we need to restart, this time, it should resume.
            QByteArray rangeRequest;
            QByteArray rangeReply;
            OperationCounter counter;

            fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *device) -> QNetworkReply * {
                counter.serverOverride(op, request, device);
                if (op == QNetworkAccessManager::GetOperation && request.url().path().endsWith(QLatin1String("A/a0"))) {
                    rangeRequest = request.rawHeader("Range");
                    auto reply = new FakeGetReply(fakeFolder.remoteModifier(), op, request, this);
                    connect(reply, &FakeGetReply::metaDataChanged, reply, [&, reply] {
                        rangeReply = reply->rawHeader("Content-Range");
                    });
                    return reply;
                }
                return nullptr;
            });
            fakeFolder.syncJournal().wipeErrorBlacklist();
            QVERIFY(fakeFolder.applyLocalModificationsAndSync()); // now this should succeed
            QCOMPARE(rangeRequest, QByteArrayLiteral("bytes=") + QByteArray::number(stopAfter) + '-');
            QCOMPARE(rangeReply, QByteArrayLiteral("bytes ") + QByteArray::number(stopAfter) + '-');
            QCOMPARE(counter.nGET, 1);

            QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
        }
    }


    void testResumeInNextSync()
    {
        /*
         * Same as testResume but we simulate a new sync from the Folder class, with a partial discovery.
         */
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        fakeFolder.syncEngine().setIgnoreHiddenFiles(true);
        QSignalSpy completeSpy(&fakeFolder.syncEngine(), &SyncEngine::itemCompleted);
        constexpr auto size = 30_MiB;
        fakeFolder.remoteModifier().insert("A/a0"_L1, size);

        // First, download only the first 3 MB of the file
        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            if (op == QNetworkAccessManager::GetOperation && request.url().path().endsWith(QLatin1String("A/a0"))) {
                return new BrokenFakeGetReply(fakeFolder.remoteModifier(), op, request, this);
            }
            return nullptr;
        });

        if (filesAreDehydrated) {
            QVERIFY(fakeFolder.applyLocalModificationsAndSync()); // The sync should succeed, because there are no downloads, and only the placeholders get created
        } else {
            QVERIFY(!fakeFolder.applyLocalModificationsAndSync()); // The sync should fail because not all the files were downloaded
            QCOMPARE(getItem(completeSpy, "A/a0"_L1)->_status, SyncFileItem::SoftError);
            QCOMPARE(getItem(completeSpy, "A/a0"_L1)->_errorString, "The file could not be downloaded completely."_L1);
            QVERIFY(fakeFolder.syncEngine().isAnotherSyncNeeded());

            QByteArray ranges;
            fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
                if (op == QNetworkAccessManager::GetOperation && request.url().path().endsWith(QLatin1String("A/a0"))) {
                    ranges = request.rawHeader("Range");
                }
                return nullptr;
            });
            fakeFolder.syncJournal().wipeErrorBlacklist();
            // perform a partial sync
            fakeFolder.syncEngine().setLocalDiscoveryOptions(OCC::LocalDiscoveryStyle::DatabaseAndFilesystem, {});
            QVERIFY(fakeFolder.applyLocalModificationsAndSync()); // now this should succeed
            QCOMPARE(ranges, QByteArray("bytes=" + QByteArray::number(stopAfter) + "-"));
            QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
        }
    }

    void testErrorMessage () {
        // This test's main goal is to test that the error string from the server is shown in the UI

        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        fakeFolder.syncEngine().setIgnoreHiddenFiles(true);
        QSignalSpy completeSpy(&fakeFolder.syncEngine(), &SyncEngine::itemCompleted);
        const auto size = 3_MiB + 500_KiB;
        fakeFolder.remoteModifier().insert("A/broken"_L1, size);

        QString serverMessage = "The file was not downloaded because the tests wants so!"_L1;

        // First, download only the first 3 MB of the file
        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            if (op == QNetworkAccessManager::GetOperation && request.url().path().endsWith(QLatin1String("A/broken"))) {
                return new FakeErrorReply(op, request, this, 400,
                    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                    "<d:error xmlns:d=\"DAV:\" xmlns:s=\"http://sabredav.org/ns\">\n"
                    "<s:exception>Sabre\\DAV\\Exception\\Forbidden</s:exception>\n"
                    "<s:message>"
                        + serverMessage.toUtf8()
                        + "</s:message>\n"
                          "</d:error>");
            }
            return nullptr;
        });

        bool timedOut = false;
        QTimer::singleShot(10s, &fakeFolder.syncEngine(), [&]() {
            timedOut = true;
            fakeFolder.syncEngine().abort({});
        });
        if (filesAreDehydrated) {
            QVERIFY(fakeFolder.applyLocalModificationsAndSync()); // Success, because files are never downloaded
        } else {
            QVERIFY(!fakeFolder.applyLocalModificationsAndSync()); // Fail because A/broken
            QVERIFY(!timedOut);
            QCOMPARE(getItem(completeSpy, "A/broken"_L1)->_status, SyncFileItem::NormalError);
            QVERIFY(getItem(completeSpy, "A/broken"_L1)->_errorString.contains(serverMessage));
        }
    }

    void serverMaintenence() {
        // Server in maintenance must abort the sync.

        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        fakeFolder.remoteModifier().insert("A/broken"_L1);
        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            if (op == QNetworkAccessManager::GetOperation) {
                return new FakeErrorReply(op, request, this, 503,
                    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                    "<d:error xmlns:d=\"DAV:\" xmlns:s=\"http://sabredav.org/ns\">\n"
                    "<s:exception>Sabre\\DAV\\Exception\\ServiceUnavailable</s:exception>\n"
                    "<s:message>System in maintenance mode.</s:message>\n"
                    "</d:error>");
            }
            return nullptr;
        });

        QSignalSpy completeSpy(&fakeFolder.syncEngine(), &SyncEngine::itemCompleted);
        if (filesAreDehydrated) {
            QVERIFY(fakeFolder.applyLocalModificationsAndSync()); // Success, because files are never downloaded
        } else {
            QVERIFY(!fakeFolder.applyLocalModificationsAndSync()); // Fail because A/broken
            // FatalError means the sync was aborted, which is what we want
            QCOMPARE(getItem(completeSpy, "A/broken"_L1)->_status, SyncFileItem::FatalError);
            QVERIFY(getItem(completeSpy, "A/broken"_L1)->_errorString.contains("System in maintenance mode"_L1));
        }
    }

    void testHttp2Resend()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        fakeFolder.remoteModifier().insert("A/resendme"_L1, 300_B);

        QString serverMessage = "Needs to be resend on a new connection!"_L1;
        int resendActual = 0;
        int resendExpected = 2;

        // First, download only the first 3 MB of the file
        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            if (op == QNetworkAccessManager::GetOperation && request.url().path().endsWith(QLatin1String("A/resendme")) && resendActual < resendExpected) {
                auto errorReply = new FakeErrorReply(op, request, this, 400, "ignore this body");
                errorReply->setError(QNetworkReply::ContentReSendError, serverMessage);
                errorReply->setAttribute(QNetworkRequest::Http2WasUsedAttribute, true);
                errorReply->setAttribute(QNetworkRequest::HttpStatusCodeAttribute, QVariant());
                resendActual += 1;
                return errorReply;
            }
            return nullptr;
        });

        if (filesAreDehydrated) {
            QVERIFY(fakeFolder.applyLocalModificationsAndSync()); // Success, because files are never downloaded
        } else {
            QVERIFY(fakeFolder.applyLocalModificationsAndSync());
            QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
            QCOMPARE(resendActual, 2);

            fakeFolder.remoteModifier().appendByte("A/resendme"_L1);
            resendActual = 0;
            resendExpected = 10;

            QSignalSpy completeSpy(&fakeFolder.syncEngine(), &SyncEngine::itemCompleted);
            QVERIFY(!fakeFolder.applyLocalModificationsAndSync());
            QCOMPARE(resendActual, 6); // AbstractNetworkJob::MaxRetryCount + 1
            QCOMPARE(getItem(completeSpy, "A/resendme"_L1)->_status, SyncFileItem::NormalError);
            QVERIFY(getItem(completeSpy, "A/resendme"_L1)->_errorString.contains(serverMessage));
        }
    }

    void testDehydrated404()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);
        if (!filesAreDehydrated) {
            QSKIP("404 test only applies to dehydrated files");
        }

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        QSignalSpy needSyncSpy(fakeFolder.vfs().get(), &Vfs::needSync);

        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            // fail once
            if (op == QNetworkAccessManager::GetOperation && request.url().path().endsWith("A/a1"_L1) && needSyncSpy.isEmpty()) {
                return new FakeErrorReply(op, request, this, 404, "Not Found");
            }
            return nullptr;
        });

        // this will fail as the file no longer exists on the remote, it was either renamed or deleted
        // the 404 will trigger a needSync signal
        fakeFolder.localModifier().appendByte(u"A/a1"_s);
        QVERIFY(!fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(needSyncSpy.count(), 1);

        // now the local write will succeed
        fakeFolder.localModifier().appendByte(u"A/a1"_s);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
    }

    void testHydration_data()
    {
        QTest::addColumn<bool>("connectionLost");
        QTest::addColumn<bool>("syncWhileHydrating");

        QTest::newRow("success") << false << false;
        QTest::newRow("success, sync while hydrating") << false << true;
        QTest::newRow("connection lost") << true << false;
        QTest::newRow("connection lost, sync while hydrating") << true << true;
    }

    void testHydration()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);
        QFETCH(bool, connectionLost);
        QFETCH(bool, syncWhileHydrating);
        if (vfsMode != Vfs::Mode::OpenVFS || !filesAreDehydrated) {
            QSKIP("Only applies to dehydrated OpenVFS files");
        }

        FakeFolder fakeFolder(FileInfo(), vfsMode, filesAreDehydrated);
        const auto name = u"a0"_s;
        const auto path = fakeFolder.localPath() + name;
        fakeFolder.remoteModifier().insert(name, 30_MiB);
        QVERIFY(fakeFolder.vfs()->setPinState({}, PinState::Unspecified));
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QVERIFY(fakeFolder.isDehydratedPlaceholder(path));
        const auto remoteState = fakeFolder.currentRemoteState();
        const auto modTime = FileSystem::getModTime(FileSystem::toFilesystemPath(path));

        OperationCounter counter;
        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *device) -> QNetworkReply * {
            counter.serverOverride(op, request, device);
            if (connectionLost && op == QNetworkAccessManager::GetOperation) {
                return new DisconnectingFakeGetReply(fakeFolder.remoteModifier(), op, request, this);
            }
            return nullptr;
        });

        const auto record = fakeFolder.syncJournal().getFileRecord(name);
        QVERIFY(record.isValid());
        auto *job = fakeFolder.vfs()->hydrateFile(record.fileId(), path);
        QVERIFY(job);
        if (syncWhileHydrating) {
            QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        }
        QSignalSpy finishedSpy(job, &HydrationJob::finished);
        QSignalSpy errorSpy(job, &HydrationJob::error);
        job->start();
        QTRY_COMPARE(finishedSpy.count() + errorSpy.count(), 1);
        QCOMPARE(errorSpy.count(), connectionLost ? 1 : 0);

        QCOMPARE(fakeFolder.isDehydratedPlaceholder(path), connectionLost);
        QCOMPARE(FileSystem::getModTime(FileSystem::toFilesystemPath(path)), modTime);

        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(counter.nPUT, 0);
        QCOMPARE(fakeFolder.currentRemoteState(), remoteState);
        QCOMPARE(fakeFolder.isDehydratedPlaceholder(path), connectionLost);
        if (!connectionLost) {
            QCOMPARE(fakeFolder.currentLocalState(), remoteState);
        }
    }

    void testInterruptedHydration()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);
        if (vfsMode != Vfs::Mode::OpenVFS || !filesAreDehydrated) {
            QSKIP("Only applies to dehydrated OpenVFS files");
        }

        FakeFolder fakeFolder(FileInfo(), vfsMode, filesAreDehydrated);
        const auto name = u"a0"_s;
        const auto path = fakeFolder.localPath() + name;
        fakeFolder.remoteModifier().insert(name);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        const auto remoteState = fakeFolder.currentRemoteState();

        // the client is terminated while the file is incomplete
        std::unique_ptr<HydrationJob> job(fakeFolder.vfs()->hydrateFile(fakeFolder.syncJournal().getFileRecord(name).fileId(), path));
        QVERIFY(job);
        QFile file(path);
        QVERIFY(file.open(QFile::WriteOnly));
        QVERIFY(file.write("a") == 1);
        file.close();
        QVERIFY(!fakeFolder.isDehydratedPlaceholder(path));
        fakeFolder.switchToVfs(QSharedPointer<Vfs>(VfsPluginManager::instance().createVfsFromPlugin(vfsMode).release()));

        QVERIFY(fakeFolder.isDehydratedPlaceholder(path));
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(fakeFolder.currentRemoteState(), remoteState);
    }

    void testMakeAvailableLocally()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);
        if (vfsMode != Vfs::Mode::OpenVFS || !filesAreDehydrated) {
            QSKIP("Only applies to dehydrated OpenVFS files");
        }

        FakeFolder fakeFolder(FileInfo(), vfsMode, filesAreDehydrated);
        const auto name = u"a0"_s;
        fakeFolder.remoteModifier().insert(name);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QVERIFY(fakeFolder.isDehydratedPlaceholder(fakeFolder.localPath() + name));

        const auto remoteState = fakeFolder.currentRemoteState();
        QVERIFY(fakeFolder.vfs()->setPinState(name, PinState::AlwaysLocal));
        const auto downloaded = fakeFolder.applyLocalModificationsAndSync();
        fakeFolder.syncJournal().wipeErrorBlacklist();
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(fakeFolder.currentRemoteState(), remoteState);
        QCOMPARE(fakeFolder.currentLocalState(), remoteState);
        QVERIFY(downloaded);

        // local changes are still detected
        fakeFolder.localModifier().appendByte(name);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(fakeFolder.currentRemoteState().find(name)->contentSize, FileModifier::DefaultFileSize + 1);
        QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
    }

    void testTooEarlyRediscoversParent()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);
        if (filesAreDehydrated) {
            QSKIP("Dehydrated files are not downloaded");
        }

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        ItemCompletedSpy completeSpy(fakeFolder);
        fakeFolder.remoteModifier().insert("A/early"_L1);

        bool tooEarly = true;
        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            if (tooEarly && op == QNetworkAccessManager::GetOperation && request.url().path().endsWith(QLatin1String("A/early"))) {
                return new FakeErrorReply(op, request, this, 425);
            }
            return nullptr;
        });

        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(completeSpy.findItem("A/early"_L1)->_status, SyncFileItem::Message);
        QVERIFY(!fakeFolder.currentLocalState().find("A/early"_L1));

        tooEarly = false;
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        QCOMPARE(fakeFolder.currentLocalState(), fakeFolder.currentRemoteState());
    }

    void testFileName()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        fakeFolder.syncEngine().setIgnoreHiddenFiles(true);
        const auto size = 1_MiB;
        fakeFolder.remoteModifier().insert(u"A/a0"_s, size);

        // https://github.com/nextcloud/desktop/pull/6456 claimed paths starting with # are not supported
        fakeFolder.remoteModifier().insert(u"A/#a0"_s, size);
        fakeFolder.remoteModifier().mkdir(u"#A"_s);
        fakeFolder.remoteModifier().insert(u"#A/#a0"_s, size);

        // Test various problematic unicode characters
        fakeFolder.remoteModifier().insert(u"A/file_with_emoji_😀.txt"_s, size);
        fakeFolder.remoteModifier().insert(u"A/café_file.txt"_s, size);
        fakeFolder.remoteModifier().insert(u"A/файл.txt"_s, size); // Cyrillic
        fakeFolder.remoteModifier().insert(u"A/文件.txt"_s, size); // Chinese
        fakeFolder.remoteModifier().insert(u"A/ファイル.txt"_s, size); // Japanese
        fakeFolder.remoteModifier().insert(u"A/مستند.txt"_s, size); // Arabic (RTL)
        fakeFolder.remoteModifier().insert(u"A/file\u200Bwith\u200Bzero\u200Bwidth.txt"_s, size); // Zero-width spaces
        fakeFolder.remoteModifier().insert(u"A/combined_ü_character.txt"_s, size); // Combining diacritics
        fakeFolder.remoteModifier().insert(u"A/file\u202Ewith\u202CRTL.txt"_s, size); // RTL override marks
        fakeFolder.remoteModifier().insert(u"A/🎉🎊celebration🎈.txt"_s, size); // Multiple emojis


        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
    }
};

QTEST_GUILESS_MAIN(TestDownload)
#include "testdownload.moc"
