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

#include <QBuffer>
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

class BufferedFakeGetReply : public FakeGetReply
{
    Q_OBJECT
public:
    using FakeGetReply::FakeGetReply;

    void respond() override
    {
        payload = fileInfo->contentChar;
        size = fileInfo->contentSize;
        setHeader(QNetworkRequest::ContentLengthHeader, size);
        setAttribute(QNetworkRequest::HttpStatusCodeAttribute, 200);
        setRawHeader("OC-ETag", fileInfo->etag.toUtf8());
        setRawHeader("ETag", fileInfo->etag.toUtf8());
        setRawHeader("OC-FileId", fileInfo->fileId);
        setRawHeader("X-OC-Mtime", QByteArray::number(fileInfo->lastModifiedInSecondsUTC()));
        Q_EMIT metaDataChanged();
        receive();
    }

    qint64 bytesAvailable() const override { return _buffered + QIODevice::bytesAvailable(); }

    qint64 readData(char *data, qint64 maxlen) override
    {
        const qint64 len = std::min(_buffered, maxlen);
        std::fill_n(data, len, payload);
        _buffered -= len;
        size -= len;
        if (len > 0) {
            QTimer::singleShot(0, this, &BufferedFakeGetReply::receive);
        }
        return len;
    }

private:
    void receive()
    {
        if (isFinished()) {
            return;
        }
        const qint64 missing = size - _buffered;
        const qint64 received = readBufferSize() > 0 ? std::min(missing, readBufferSize() - _buffered) : missing;
        if (received > 0) {
            _buffered += received;
            Q_EMIT readyRead();
        }
        if (_buffered == size) {
            checkedFinished();
        }
    }

    qint64 _buffered = 0;
};

class SlowDevice : public QIODevice
{
    Q_OBJECT
public:
    SlowDevice()
    {
        _drain.setInterval(1ms);
        connect(&_drain, &QTimer::timeout, this, [this] {
            const qint64 n = std::min<qint64>(_pending, 4_KiB);
            if (n > 0) {
                _pending -= n;
                Q_EMIT bytesWritten(n);
            }
        });
        _drain.start();
    }

    bool isSequential() const override { return true; }
    qint64 bytesToWrite() const override { return _pending; }

    QByteArray written;
    qint64 maxPending = 0;

protected:
    qint64 readData(char *, qint64) override { return -1; }
    qint64 writeData(const char *data, qint64 len) override
    {
        written.append(data, len);
        _pending += len;
        maxPending = std::max(maxPending, _pending);
        return len;
    }

private:
    QTimer _drain;
    qint64 _pending = 0;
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
        if (VfsPluginManager::instance().isVfsPluginAvailable(Vfs::Mode::MacFileProvider)) {
            QTest::newRow("Vfs::Mode::MacFileProvider dehydrated") << Vfs::Mode::MacFileProvider << true;
            QTest::newRow("Vfs::Mode::MacFileProvider hydrated") << Vfs::Mode::MacFileProvider << false;
        }
    }

    void testResume()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);
        if (vfsMode == Vfs::Mode::MacFileProvider && !filesAreDehydrated) {
            QSKIP("Content is fetched by fileproviderd, not during the sync");
        }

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
        if (vfsMode == Vfs::Mode::MacFileProvider && !filesAreDehydrated) {
            QSKIP("Content is fetched by fileproviderd, not during the sync");
        }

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
        if (vfsMode == Vfs::Mode::MacFileProvider && !filesAreDehydrated) {
            QSKIP("Content is fetched by fileproviderd, not during the sync");
        }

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
        if (vfsMode == Vfs::Mode::MacFileProvider && !filesAreDehydrated) {
            QSKIP("Content is fetched by fileproviderd, not during the sync");
        }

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
        if (vfsMode == Vfs::Mode::MacFileProvider && !filesAreDehydrated) {
            QSKIP("Content is fetched by fileproviderd, not during the sync");
        }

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

    void testHydrationIntoSlowDevice_data()
    {
        QTest::addColumn<qint64>("maxPendingDeviceBytes");
        QTest::newRow("unlimited") << qint64{0};
        QTest::newRow("16 KiB") << qint64{16_KiB};
    }

    void testHydrationIntoSlowDevice()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);
        QFETCH(qint64, maxPendingDeviceBytes);

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        fakeFolder.remoteModifier().insert(u"A/big"_s, 128_KiB, 'B');
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            if (op == QNetworkAccessManager::GetOperation && request.url().path().endsWith("A/big"_L1)) {
                return new BufferedFakeGetReply(fakeFolder.remoteModifier(), op, request, this);
            }
            return nullptr;
        });

        auto device = std::make_unique<SlowDevice>();
        auto *slow = device.get();
        auto *job = new HydrationJob(fakeFolder.vfs().data(), fakeFolder.remoteModifier().find(u"A/big"_s)->fileId, std::move(device), this);
        job->setMaxPendingDeviceBytes(maxPendingDeviceBytes);
        QSignalSpy finished(job, &HydrationJob::finished);
        QSignalSpy error(job, &HydrationJob::error);
        job->start();
        QTRY_VERIFY(!finished.isEmpty() || !error.isEmpty());
        QVERIFY2(error.isEmpty(), qPrintable(error.value(0).value(0).toString()));
        const qint64 size = 128_KiB;
        QCOMPARE(slow->written.size(), size);
        QCOMPARE(slow->written.count('B'), size);
        if (maxPendingDeviceBytes > 0) {
            QCOMPARE_LE(slow->maxPending, 4 * maxPendingDeviceBytes);
        } else {
            QCOMPARE(slow->maxPending, size);
        }
        delete job;
    }

    void testHydrationWithMissingBytes()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);

        FakeFolder fakeFolder(FileInfo::A12_B12_C12_S12(), vfsMode, filesAreDehydrated);
        fakeFolder.remoteModifier().insert(u"A/short"_s, 4_KiB);
        QVERIFY(fakeFolder.applyLocalModificationsAndSync());
        fakeFolder.setServerOverride([&](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            if (op == QNetworkAccessManager::GetOperation && request.url().path().endsWith("A/short"_L1)) {
                auto *reply = new BrokenFakeGetReply(fakeFolder.remoteModifier(), op, request, this);
                reply->fakeSize = 1_KiB;
                return reply;
            }
            return nullptr;
        });

        auto *job = new HydrationJob(fakeFolder.vfs().data(), fakeFolder.remoteModifier().find(u"A/short"_s)->fileId, std::make_unique<QBuffer>(), this);
        QSignalSpy finished(job, &HydrationJob::finished);
        QSignalSpy error(job, &HydrationJob::error);
        job->start();
        QTRY_VERIFY(!finished.isEmpty() || !error.isEmpty());
        QVERIFY(finished.isEmpty());
        QVERIFY(error.value(0).value(0).toString().contains("Unexpected file size"_L1));
        delete job;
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

    void testTooEarlyRediscoversParent()
    {
        QFETCH_GLOBAL(Vfs::Mode, vfsMode);
        QFETCH_GLOBAL(bool, filesAreDehydrated);
        if (vfsMode == Vfs::Mode::MacFileProvider && !filesAreDehydrated) {
            QSKIP("Content is fetched by fileproviderd, not during the sync");
        }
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
