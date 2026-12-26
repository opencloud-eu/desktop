/*
   This software is in the public domain, furnished "as is", without technical
   support, and with no warranty, express or implied, as to its usefulness for
   any purpose.
*/

#include "testutils/testutils.h"

#include "libsync/common/filesystembase.h"
#include "libsync/common/utility.h"
#include "libsync/filesystem.h"
#include "libsync/localinfo.h"

#ifdef Q_OS_WIN
// the lnk code requires some parts we usually no include
// also the include order is relevant
#undef WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <shlguid.h>
#include <shobjidl.h>

#include "libsync/common/utility_win.h"
#endif


#include <QDomDocument>
#include <QRandomGenerator>
#include <QScopedValueRollback>
#include <QTemporaryDir>
#include <QTest>
#include <QTranslator>


using namespace Qt::Literals::StringLiterals;
using namespace std::chrono_literals;

using namespace OCC::Utility;

namespace OCC {
OPENCLOUD_SYNC_EXPORT extern bool fsCasePreserving_override;
}

template <typename T>
concept CanAsConstRange = requires
{
    asConstRange(std::declval<T>());
};

class TestUtility : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testOctetsToString_data()
    {
        QTest::addColumn<qint64>("octets");
        QTest::addColumn<QString>("expected");

        // decimal (SI) units, like the web interface and the file managers on macOS and Linux
        QTest::newRow("0") << qint64(0) << u"0 bytes"_s;
        QTest::newRow("1") << qint64(1) << u"1 bytes"_s;
        QTest::newRow("999") << qint64(999) << u"999 bytes"_s;
        QTest::newRow("1000") << qint64(1000) << u"1 kB"_s;
        QTest::newRow("1024") << qint64(1024) << u"1 kB"_s;
        QTest::newRow("1499") << qint64(1499) << u"1 kB"_s;
        QTest::newRow("9910") << qint64(9910) << u"10 kB"_s;
        QTest::newRow("123456") << qint64(123456) << u"123 kB"_s;
        QTest::newRow("1 MB") << qint64(1000 * 1000) << u"1.0 MB"_s;
        QTest::newRow("1 MiB") << qint64(1024 * 1024) << u"1.0 MB"_s;
        QTest::newRow("1234567") << qint64(1234567) << u"1.2 MB"_s;
        QTest::newRow("123456789") << qint64(123456789) << u"123.5 MB"_s;
        QTest::newRow("1 GB") << qint64(1000LL * 1000 * 1000) << u"1.00 GB"_s;
        QTest::newRow("1 GiB") << qint64(1024LL * 1024 * 1024) << u"1.07 GB"_s;
        // https://github.com/opencloud-eu/desktop/issues/1212: a 50 GB quota is shown as 50 GB, not 46.57 GB
        QTest::newRow("50 GB") << qint64(50LL * 1000 * 1000 * 1000) << u"50.00 GB"_s;
        QTest::newRow("2 TB") << qint64(2LL * 1000 * 1000 * 1000 * 1000) << u"2.00 TB"_s;
    }

    void testOctetsToString()
    {
        QFETCH(qint64, octets);
        QFETCH(QString, expected);

        QLocale::setDefault(QLocale("en"_L1));
        QCOMPARE(octetsToString(octets), expected);
    }

    void testLaunchOnStartup()
    {
        QString postfix = QString::number(QRandomGenerator::global()->generate());

        const QString appName = "testLaunchOnStartup.%1"_L1.arg(postfix);
        const QString guiName = "LaunchOnStartup GUI Name"_L1;

        QVERIFY(hasLaunchOnStartup(appName) == false);
        setLaunchOnStartup(appName, guiName, true);
        QVERIFY(hasLaunchOnStartup(appName) == true);

        // autostart must not bring the main window to the front
#if defined(Q_OS_WIN)
        const QSettings runSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"), QSettings::NativeFormat);
        QCOMPARE(
            runSettings.value(appName).toString(), QStringLiteral("\"%1\" --no-show").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
#elif defined(Q_OS_LINUX)
        QFile desktopFile(QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/autostart/%1.desktop").arg(appName));
        QVERIFY(desktopFile.open(QIODevice::ReadOnly));
        const auto lines = QString::fromUtf8(desktopFile.readAll()).split(QLatin1Char('\n'));
        const auto exec = std::find_if(lines.cbegin(), lines.cend(), [](const QString &line) { return line.startsWith(QLatin1String("Exec=")); });
        QVERIFY(exec != lines.cend());
        QVERIFY(exec->endsWith(QLatin1String(" --no-show")));
#endif

        setLaunchOnStartup(appName, guiName, false);
        QVERIFY(hasLaunchOnStartup(appName) == false);
    }

    void testDurationToDescriptiveString_data()
    {
        QTest::addColumn<bool>("useTranslation");
        QTest::addColumn<std::chrono::milliseconds>("input");
        QTest::addColumn<QString>("output1");
        QTest::addColumn<QString>("output2");


        const QDateTime current = QDateTime::currentDateTimeUtc();
        QTest::newRow("0ms") << false << std::chrono::milliseconds(0ms) << u"0 second(s)"_s << QString();
        QTest::newRow("5ms") << false << std::chrono::milliseconds(5ms) << u"0 second(s)"_s << QString();
        QTest::newRow("1s") << false << std::chrono::milliseconds(1s) << u"1 second(s)"_s << QString();
        QTest::newRow("1005ms") << false << std::chrono::milliseconds(1005ms) << u"1 second(s)"_s << QString();
        QTest::newRow("56123ms") << false << std::chrono::milliseconds(56123ms) << u"56 second(s)"_s << QString();
        QTest::newRow("90s") << false << std::chrono::milliseconds(90s) << u"2 minute(s)"_s << u"1 minute(s) 30 second(s)"_s;
        QTest::newRow("3h") << false << std::chrono::milliseconds(3h) << u"3 hour(s)"_s << QString();
        QTest::newRow("3h + 20s") << false << std::chrono::milliseconds(3h + 20s) << u"3 hour(s)"_s << QString();
        QTest::newRow("3h + 70s") << false << std::chrono::milliseconds(3h + 70s) << u"3 hour(s)"_s << u"3 hour(s) 1 minute(s)"_s;
        QTest::newRow("3h + 100s") << false << std::chrono::milliseconds(3h + 100s) << u"3 hour(s)"_s << u"3 hour(s) 2 minute(s)"_s;
        QTest::newRow("4years") << false << std::chrono::milliseconds(current.addYears(4).addMonths(5).addDays(2).addSecs(23 * 60 * 60) - current)
                                << u"4 year(s)"_s << u"4 year(s) 5 month(s)"_s;
        QTest::newRow("2days") << false << std::chrono::milliseconds(current.addDays(2).addSecs(23 * 60 * 60) - current) << u"3 day(s)"_s
                               << u"2 day(s) 23 hour(s)"_s;


        QTest::newRow("0ms translated") << true << std::chrono::milliseconds(0ms) << u"0 seconds"_s << QString();
        QTest::newRow("5ms translated") << true << std::chrono::milliseconds(5ms) << u"0 seconds"_s << QString();
        QTest::newRow("1s translated") << true << std::chrono::milliseconds(1s) << u"1 second"_s << QString();
        QTest::newRow("1005ms translated") << true << std::chrono::milliseconds(1005ms) << u"1 second"_s << QString();
        QTest::newRow("56123ms translated") << true << std::chrono::milliseconds(56123ms) << u"56 seconds"_s << QString();
        QTest::newRow("90s translated") << true << std::chrono::milliseconds(90s) << u"2 minutes"_s << u"1 minute 30 seconds"_s;
        QTest::newRow("3h translated") << true << std::chrono::milliseconds(3h) << u"3 hours"_s << QString();
        QTest::newRow("3h + 20s translated") << true << std::chrono::milliseconds(3h + 20s) << u"3 hours"_s << QString();
        QTest::newRow("3h + 70s translated") << true << std::chrono::milliseconds(3h + 70s) << u"3 hours"_s << u"3 hours 1 minute"_s;
        QTest::newRow("3h + 100s translated") << true << std::chrono::milliseconds(3h + 100s) << u"3 hours"_s << u"3 hours 2 minutes"_s;
        QTest::newRow("4years translated") << true << std::chrono::milliseconds(current.addYears(4).addMonths(5).addDays(2).addSecs(23 * 60 * 60) - current)
                                           << u"4 years"_s << u"4 years 5 months"_s;
        QTest::newRow("2days translated") << true << std::chrono::milliseconds(current.addDays(2).addSecs(23 * 60 * 60) - current) << u"3 days"_s
                                          << u"2 days 23 hours"_s;
    }


    void testDurationToDescriptiveString()
    {
        QFETCH(bool, useTranslation);
        QFETCH(std::chrono::milliseconds, input);
        QFETCH(QString, output1);
        QFETCH(QString, output2);

        QScopedPointer<QTranslator> translator;
        if (useTranslation) {
            translator.reset(new QTranslator(QCoreApplication::instance()));
            QVERIFY(translator->load("desktop_en.ts"_L1, ":/client/translations/"_L1));
            QCoreApplication::instance()->installTranslator(translator.data());
        }

        QCOMPARE(durationToDescriptiveString1(input), output1);
        QCOMPARE(durationToDescriptiveString2(input), output2.isEmpty() ? output1 : output2);
    }

    void testTimeAgo()
    {
        // Both times in same timezone
        QDateTime d1 = QDateTime::fromString("2015-01-24T09:20:30+01:00"_L1, Qt::ISODate);
        QDateTime d2 = QDateTime::fromString("2015-01-23T09:20:30+01:00"_L1, Qt::ISODate);
        QString s = timeAgoInWords(d2, d1);
        QCOMPARE(s, QLatin1String("1 day(s) ago"));

        // Different timezones
        QDateTime earlyTS = QDateTime::fromString("2015-01-24T09:20:30+01:00"_L1, Qt::ISODate);
        QDateTime laterTS = QDateTime::fromString("2015-01-24T09:20:30-01:00"_L1, Qt::ISODate);
        s = timeAgoInWords(earlyTS, laterTS);
        QCOMPARE(s, QLatin1String("2 hour(s) ago"));

        // 'Now' in whatever timezone
        earlyTS = QDateTime::currentDateTime();
        laterTS = earlyTS;
        s = timeAgoInWords(earlyTS, laterTS );
        QCOMPARE(s, QLatin1String("now"));

        earlyTS = earlyTS.addSecs(-6);
        s = timeAgoInWords(earlyTS, laterTS );
        QCOMPARE(s, QLatin1String("less than a minute ago"));
    }

    void testFsCasePreserving()
    {
        QVERIFY(isMac() || isWindows() ? fsCasePreserving() : ! fsCasePreserving());
        QScopedValueRollback<bool> scope(OCC::fsCasePreserving_override);
        OCC::fsCasePreserving_override = 1;
        QVERIFY(fsCasePreserving());
        OCC::fsCasePreserving_override = 0;
        QVERIFY(! fsCasePreserving());
    }

    void testFileNamesEqual()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QDir dir2(dir.path());
        QVERIFY(dir2.mkpath("1"_L1));
        if( !fsCasePreserving() ) {
            QVERIFY(dir2.mkpath("TEST"_L1));
        }
        QVERIFY(dir2.mkpath("test/TESTI"_L1));
        QVERIFY(dir2.mkpath("TESTI"_L1));

        QString a = dir.path();
        QString b = dir.path();

        QVERIFY(fileNamesEqual(a, b));

        QVERIFY(fileNamesEqual(a + "/test"_L1, b + "/test"_L1)); // both exist
        QVERIFY(fileNamesEqual(a + "/test/TESTI"_L1, b + "/test/../test/TESTI"_L1)); // both exist

        QScopedValueRollback<bool> scope(OCC::fsCasePreserving_override, true);
        QVERIFY(fileNamesEqual(a + "/test"_L1, b + "/TEST"_L1)); // both exist

        QVERIFY(!fileNamesEqual(a + "/test"_L1, b + "/test/TESTI"_L1)); // both are different

        dir.remove();
    }

    void testIsChildOf_data()
    {
        QTest::addColumn<QString>("child");
        QTest::addColumn<QString>("parent");
        QTest::addColumn<OCC::FileSystem::ChildResults>("output");
        QTest::addColumn<bool>("casePreserving");

        int row = 0;
        const auto add = [&row](const QString &child, const QString &parent, OCC::FileSystem::ChildResults result, bool casePreserving = true) {
            const auto title = "Row: %1 CasePreserving %2: %3 is %4 child of %5"_L1.arg(
                QString::number(++row), casePreserving ? "yes"_L1 : "no"_L1, child, QDebug::toString(result), parent);
            QTest::addRow("%s", qUtf8Printable(title)) << child << parent << result << casePreserving;
        };
        add("/A/a"_L1, "/A"_L1, OCC::FileSystem::ChildResult::IsChild);
        add("/A/a"_L1, "/A/a"_L1, OCC::FileSystem::ChildResult::IsChild | OCC::FileSystem::ChildResult::IsEqual);
        add("/A/a"_L1, "/A/a/"_L1, OCC::FileSystem::ChildResult::IsChild | OCC::FileSystem::ChildResult::IsEqual);
        add("/A/a/"_L1, "/A/a/"_L1, OCC::FileSystem::ChildResult::IsChild | OCC::FileSystem::ChildResult::IsEqual);
        add("/A/a/"_L1, "/A/a"_L1, OCC::FileSystem::ChildResult::IsChild | OCC::FileSystem::ChildResult::IsEqual);
        add("C:/A/a"_L1, "C:/A"_L1, OCC::FileSystem::ChildResult::IsChild);
        add("C:/Aa"_L1, "C:/A"_L1, OCC::FileSystem::ChildResult::IsNoChild);
        add("A/a"_L1, "A"_L1, OCC::FileSystem::ChildResult::IsChild);
        add("a/a"_L1, "A"_L1, OCC::FileSystem::ChildResult::IsChild, true);
        add("a/a"_L1, "A"_L1, OCC::FileSystem::ChildResult::IsNoChild, false);
        add("Aa"_L1, "A"_L1, OCC::FileSystem::ChildResult::IsNoChild);
        add("A/a"_L1, "A"_L1, OCC::FileSystem::ChildResult::IsChild);
        add("A/a"_L1, "A/"_L1, OCC::FileSystem::ChildResult::IsChild);
        add(u"ä/a"_s, u"ä/"_s, OCC::FileSystem::ChildResult::IsChild);
        add(u"Ä/è/a"_s, u"Ä/è/"_s, OCC::FileSystem::ChildResult::IsChild);
        add(u"Ä/a"_s, u"Ä/"_s, OCC::FileSystem::ChildResult::IsChild);
        add("https://foo/bar"_L1, "https://foo"_L1, OCC::FileSystem::ChildResult::IsChild);
        add("https://foo/bar"_L1, "http://foo"_L1, OCC::FileSystem::ChildResult::IsNoChild);
        add("https://foo/bar"_L1, "http://foo/foo"_L1, OCC::FileSystem::ChildResult::IsNoChild);
        add("https://foo/bar"_L1, QString(), OCC::FileSystem::ChildResult::IsChild | OCC::FileSystem::ChildResult::IsParentEmpty);
#ifdef Q_OS_WIN
        // QDir::cleanPath converts \\ only on Windows
        add("C:/Program Files/test"_L1, "C:/Program Files"_L1, OCC::FileSystem::ChildResult::IsChild);
        add(R"(C:\Program Files\test)"_L1, "C:/Program Files"_L1, OCC::FileSystem::ChildResult::IsChild);
        add(R"(C:\Program Files\test\)"_L1, "C:/Program Files\\"_L1, OCC::FileSystem::ChildResult::IsChild);
        add(R"(C:\Program Files\test\\\)"_L1, "C:/Program Files/test"_L1, OCC::FileSystem::ChildResult::IsChild | OCC::FileSystem::ChildResult::IsEqual);
#endif
    }

    void testIsChildOf()
    {
        const QScopedValueRollback<bool> rollback(OCC::fsCasePreserving_override);
        QFETCH(QString, child);
        QFETCH(QString, parent);
        QFETCH(OCC::FileSystem::ChildResults, output);
        QFETCH(bool, casePreserving);
        OCC::fsCasePreserving_override = casePreserving;
        QCOMPARE(OCC::FileSystem::isChildPathOf2(child, parent), output);
    }

    void testSanitizeForFileName_data()
    {
        QTest::addColumn<QString>("input");
        QTest::addColumn<QString>("output");

        QTest::newRow("")
            << "foobar"
            << "foobar";
        QTest::newRow("")
            << "a/b?c<d>e\\f:g*h|i\"j"
            << "abcdefghij";
        QTest::newRow("")
            << QString::fromLatin1("a\x01 b\x1f c\x80 d\x9f")
            << "a b c d";
    }

    void testSanitizeForFileName()
    {
        QFETCH(QString, input);
        QFETCH(QString, output);
        QCOMPARE(sanitizeForFileName(input), output);
    }

    void testNormalizeEtag()
    {
        ;

#define CHECK_NORMALIZE_ETAG(TEST, EXPECT) \
    QCOMPARE(OCC::Utility::normalizeEtag(QStringLiteral(TEST)), QStringLiteral(EXPECT));

        CHECK_NORMALIZE_ETAG("foo", "foo");
        CHECK_NORMALIZE_ETAG("\"foo\"", "foo");
        CHECK_NORMALIZE_ETAG("\"nar123\"", "nar123");
        CHECK_NORMALIZE_ETAG("", "");
        CHECK_NORMALIZE_ETAG("\"\"", "");

        /* Test with -gzip (all combinaison) */
        CHECK_NORMALIZE_ETAG("foo-gzip", "foo");
        CHECK_NORMALIZE_ETAG("\"foo\"-gzip", "foo");
        CHECK_NORMALIZE_ETAG("\"foo-gzip\"", "foo");
    }

    void testFileMetaData()
    {
        using namespace OCC::TestUtils;
        using namespace OCC::FileSystem;

        QTemporaryDir temp = createTempDir();
        QFile tempFile(temp.filePath("testfile"_L1));
        QVERIFY(tempFile.open(QIODevice::WriteOnly));
        QByteArray data(64, 'X');
        QCOMPARE(tempFile.write(data), data.size());
        tempFile.close();

        const auto fn = tempFile.fileName();
        const QString testKey = "testKey"_L1;
        const auto testValue(u"testValue"_s);

        QVERIFY(!Tags::get(fn, testKey).has_value());
        QVERIFY(Tags::set(fn, testKey, testValue));
        QCOMPARE(Tags::get(fn, testKey).value(), testValue);
        QVERIFY(Tags::remove(fn, testKey));
        QVERIFY(!Tags::get(fn, testKey).has_value());
    }

    void testDirMetaData()
    {
        using namespace OCC::TestUtils;
        using namespace OCC::FileSystem;

        QTemporaryDir tempDir = createTempDir();

        const auto fn = tempDir.path();
        const QString testKey = "testKey"_L1;
        const QString testValue(u"testValue"_s);

        QVERIFY(!Tags::get(fn, testKey).has_value());
        QVERIFY(Tags::set(fn, testKey, testValue));
        QCOMPARE(Tags::get(fn, testKey).value(), testValue);
        QVERIFY(Tags::remove(fn, testKey));
        QVERIFY(!Tags::get(fn, testKey).has_value());
    }
#ifdef Q_OS_WIN
    void testUtilityUnixTimeToLargeIntegerFiletime()
    {
        // Sun Jan 31 2038 23:00:00 GMT+0000
        time_t y2k38 = 2148591600;
        LARGE_INTEGER out;
        OCC::Utility::UnixTimeToLargeIntegerFiletime(y2k38, &out);
        // (2148591600 * 10000000) + 116444736000000000
        QCOMPARE(out.QuadPart, 137930652000000000);
    }


    void initTestLNK()
    {
        // can be replaced with a private api cal in 6.9
        // https://github.com/qt/qtbase/blob/a64bc279969b2cf8da6d0c07bf01683e57a8a30c/src/corelib/kernel/qfunctions_win.cpp#L48 in docker with the offscreen
        // backend this will initialise com, if com is already initialised nothing will happen
        HRESULT hres = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        // abort if failed
        Q_ASSERT(SUCCEEDED(hres));
    }

    void testLNK()
    {
        auto mkLNK = [](const std::wstring &path, const std::filesystem::path &target) -> bool {
            // https://learn.microsoft.com/en-us/windows/win32/shell/links?redirectedfrom=MSDN#Shellink_Creating_Shortcut
            IShellLink *psl;
            auto hres = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLink, (LPVOID *)&psl);
            if (SUCCEEDED(hres)) {
                IPersistFile *ppf;

                // Set the path to the shortcut target and add the description.
                psl->SetPath(path.data());
                psl->SetDescription(L"A test lnk");

                // Query IShellLink for the IPersistFile interface, used for saving the
                // shortcut in persistent storage.
                hres = psl->QueryInterface(IID_IPersistFile, (LPVOID *)&ppf);

                if (SUCCEEDED(hres)) {
                    hres = ppf->Save(target.native().data(), true);
                    if (SUCCEEDED(hres)) {
                        qDebug() << u"Created lnk" << target.native() << u"->" << path;
                    } else {
                        qCritical() << u"Failed to create lnk: Save" << OCC::Utility::formatWinError(hres);
                    }
                    ppf->Release();
                } else {
                    qCritical() << u"Failed to create lnk: QueryInterface" << OCC::Utility::formatWinError(hres);
                }
                psl->Release();
            } else {
                qCritical() << u"Failed to create lnk: CoCreateInstance" << OCC::Utility::formatWinError(hres);
            }
            return SUCCEEDED(hres);
        };

        // the test relies on different change times for this binary and the lnk, sleep to be sure
        QThread::currentThread()->sleep(1s);

        const auto tmp = OCC::TestUtils::createTempDir();

        {
            // historically Qt handles llnk filles as symlinks and resolves them
            // ensure w don't do the same
            const QString qtTarget = tmp.filePath(u"test.lnk"_s);
            const auto target = OCC::FileSystem::toFilesystemPath(qtTarget);
            // we must not use toFilesystemPath as we would get a \\?\ path which is not supported with shortcuts
            QVERIFY(mkLNK(qApp->applicationFilePath().toStdWString(), target));
            auto entry = std::filesystem::directory_entry{target};
            OCC::LocalInfo fileInfo(entry);
            const auto qFileInfo = QFileInfo(qtTarget);
            const auto qFileInfoTarget = QFileInfo(qtTarget);

            QVERIFY(qFileInfo.exists());
            QVERIFY(entry.exists());

            // fails as Qt resolves the path
            QCOMPARE_NE(entry.file_size(), qFileInfo.size());
            QCOMPARE_NE(OCC::FileSystem::fileTimeToTime_t(entry.last_write_time()), OCC::Utility::qDateTimeToTime_t(qFileInfo.metadataChangeTime()));

            QCOMPARE(entry.file_size(), fileInfo.size());
            QCOMPARE_NE(entry.file_size(), qFileInfoTarget.size());
            QCOMPARE(OCC::FileSystem::fileTimeToTime_t(entry.last_write_time()), fileInfo.modtime());
        }

        {
            const QString qtTarget = tmp.filePath(u"bad_test.lnk"_s);
            const auto target = OCC::FileSystem::toFilesystemPath(qtTarget);
            // create an invalid link
            QVERIFY(mkLNK(L"", target));
            auto entry = std::filesystem::directory_entry{target};
            OCC::LocalInfo fileInfo(entry);
            const auto qFileInfo = QFileInfo(qtTarget);

            QVERIFY(!qFileInfo.exists());
            QVERIFY(entry.exists());

            // Qt resolves the path, the target is invalid
            QCOMPARE(0, qFileInfo.size());
            QCOMPARE(0, OCC::Utility::qDateTimeToTime_t(qFileInfo.metadataChangeTime()));

            QCOMPARE(entry.file_size(), fileInfo.size());
            QCOMPARE(OCC::FileSystem::fileTimeToTime_t(entry.last_write_time()), fileInfo.modtime());
        }
    }

    void cleanupTestLNK() { CoUninitialize(); }
#endif

    void testFilesystem()
    {
        // validate that the different ways to access file metadata behave the same
        auto entry = std::filesystem::directory_entry{OCC::FileSystem::toFilesystemPath(qApp->applicationFilePath())};
        OCC::LocalInfo fileInfo(entry);
        QFileInfo qFileInfo(OCC::FileSystem::fromFilesystemPath(entry.path()));

        QCOMPARE(entry.file_size(), fileInfo.size());
        QCOMPARE(entry.file_size(), qFileInfo.size());
        QCOMPARE(entry.file_size(), OCC::FileSystem::getSize(entry.path()));

        QCOMPARE(OCC::FileSystem::fileTimeToTime_t(entry.last_write_time()), fileInfo.modtime());
        QCOMPARE(OCC::FileSystem::fileTimeToTime_t(entry.last_write_time()), OCC::Utility::qDateTimeToTime_t(qFileInfo.metadataChangeTime()));
        QCOMPARE(OCC::FileSystem::fileTimeToTime_t(entry.last_write_time()), OCC::FileSystem::getModTime(entry.path()));

        auto inode = OCC::FileSystem::getInode(entry.path());
        QVERIFY(inode.has_value());
        QCOMPARE(fileInfo.inode(), inode.value());
#ifdef Q_OS_WIN
        BY_HANDLE_FILE_INFORMATION winFileInfo = {};
        QVERIFY(GetFileInformationByHandle(OCC::Utility::Handle::createHandle(entry.path(), {.followSymlinks = false}), &winFileInfo));
        auto winInode = ULARGE_INTEGER{.LowPart = winFileInfo.nFileIndexLow, .HighPart = winFileInfo.nFileIndexHigh}.QuadPart;
        QCOMPARE(fileInfo.inode(), winInode);
#endif
    }

    void testCanonicalPath()
    {
        // we compare .native() for std::fiileystem::path, else Qt does actual file comparison
        std::error_code ec;
        // our build dir might be symlinked, ensure the input path is already canonical
        auto path = OCC::FileSystem::fromFilesystemPath(std::filesystem::canonical(qApp->applicationFilePath().toStdString(), ec));
        QVERIFY(ec.value() == 0);
        QCOMPARE(OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native(), OCC::FileSystem::toFilesystemPath(path).native());
        QCOMPARE(path, OCC::FileSystem::canonicalPath(path));

#ifdef Q_OS_WIN
        path = u"C:/"_s;
        QCOMPARE(path, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(OCC::FileSystem::toFilesystemPath(path).native(), OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());

        path = u"C:"_s;
        QCOMPARE("C:/"_L1, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(OCC::FileSystem::toFilesystemPath(path).native(), OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());


        // test non-existing file, which relies on lexical normalization rather than actual canonical path
        path = u"C:/fooo_bar"_s;
        QVERIFY(!QFileInfo::exists(path));
        QCOMPARE(path, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(OCC::FileSystem::toFilesystemPath(path).native(), OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());

        path = u"C:/fooo_bar/../foo/./../fooo_bar"_s;
        QVERIFY(!QFileInfo::exists(path));
        QCOMPARE(u"C:/fooo_bar"_s, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(
            OCC::FileSystem::toFilesystemPath(u"C:/fooo_bar"_s).native(), OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());

        // test multiple consecutive slashes
        path = u"C:///fooo_bar//test///file"_s;
        QVERIFY(!QFileInfo::exists(path));
        QCOMPARE(u"C:/fooo_bar/test/file"_s, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(OCC::FileSystem::toFilesystemPath(u"C:/fooo_bar/test/file"_s).native(),
            OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());

        // test trailing slashes
        path = u"C:/fooo_bar///"_s;
        QVERIFY(!QFileInfo::exists(path));
        QCOMPARE(u"C:/fooo_bar"_s, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(
            OCC::FileSystem::toFilesystemPath(u"C:/fooo_bar"_s).native(), OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());

        // test dot segments in middle of path
        path = u"C:/fooo_bar/./test/./file"_s;
        QVERIFY(!QFileInfo::exists(path));
        QCOMPARE(u"C:/fooo_bar/test/file"_s, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(OCC::FileSystem::toFilesystemPath(u"C:/fooo_bar/test/file"_s).native(),
            OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());

        // test mixed slashes on Windows
        path = u"C:\\fooo_bar/test\\file"_s;
        QVERIFY(!QFileInfo::exists(path));
        QCOMPARE(u"C:/fooo_bar/test/file"_s, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(OCC::FileSystem::toFilesystemPath(u"C:/fooo_bar/test/file"_s).native(),
            OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());

        // test UNC path
        path = u"\\\\server\\share\\path"_s;
        QCOMPARE(u"//server/share/path"_s, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(OCC::FileSystem::toFilesystemPath(u"//server/share/path"_s).native(),
            OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());
#else
        // test non-existing file, which relies on lexical normalization rather than actual canonical path
        path = u"/fooo_bar"_s;
        QVERIFY(!QFileInfo::exists(path));
        QCOMPARE(path, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(OCC::FileSystem::toFilesystemPath(path).native(), OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());

        path = u"/fooo_bar/../foo/./../fooo_bar"_s;
        QVERIFY(!QFileInfo::exists(path));
        QCOMPARE(u"/fooo_bar"_s, OCC::FileSystem::canonicalPath(path));
        QCOMPARE(OCC::FileSystem::toFilesystemPath(u"/fooo_bar"_s).native(), OCC::FileSystem::canonicalPath(OCC::FileSystem::toFilesystemPath(path)).native());
#endif
    }

    void testEnum()
    {
        // test whether enumValues returns all values
        auto list = QList{OCC::TestUtils::TestFlag::None, OCC::TestUtils::TestFlag::Flag0, OCC::TestUtils::TestFlag::Flag1, OCC::TestUtils::TestFlag::Flag3};
        for (auto x : OCC::Utility::enumValues<OCC::TestUtils::TestFlag>()) {
            QCOMPARE(list.removeAll(x), 1);
        }
        QCOMPARE(list.size(), 0);
    }

    void testAsConstRange()
    {
        static_assert(CanAsConstRange<QList<int>>);
        static_assert(!CanAsConstRange<QList<int> &>);
        static_assert(!CanAsConstRange<const QList<int> &>);
        static_assert(std::is_same_v<decltype(asConstRange(QList<int>{}).begin()), QList<int>::const_iterator>);

        const QList<int> list{1, 2, 3};
        QList<int> visited;
        const int *first = nullptr;
        for (const auto &value : asConstRange(QList<int>(list))) {
            if (!first) {
                first = &value;
            }
            visited.append(value);
        }
        QCOMPARE(visited, list);
        QCOMPARE(first, list.constData());
    }

#ifdef Q_OS_LINUX
    void testSetupFavLink()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QByteArray oldConfig = qgetenv("XDG_CONFIG_HOME");
        const QByteArray oldData = qgetenv("XDG_DATA_HOME");
        const auto restoreEnv = qScopeGuard([&] {
            qputenv("XDG_CONFIG_HOME", oldConfig);
            qputenv("XDG_DATA_HOME", oldData);
        });
        qputenv("XDG_CONFIG_HOME", dir.filePath(u"config"_s).toUtf8());
        qputenv("XDG_DATA_HOME", dir.filePath(u"data"_s).toUtf8());

        const QString folder = dir.filePath(u"Open Cloud"_s);
        const QByteArray folderUrl = QUrl::fromLocalFile(folder).toEncoded();
        const QByteArray similarUrl = QUrl::fromLocalFile(folder + u"2"_s).toEncoded();

        QVERIFY(QDir().mkpath(dir.filePath(u"data"_s)));
        const QString xbelPath = dir.filePath(u"data/user-places.xbel"_s);
        {
            QFile xbel(xbelPath);
            QVERIFY(xbel.open(QIODevice::WriteOnly));
            xbel.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<!DOCTYPE xbel>\n"
                       "<xbel xmlns:bookmark=\"http://www.freedesktop.org/standards/desktop-bookmarks\">\n"
                       " <bookmark href=\"file:///home/user\">\n"
                       "  <title>Home</title>\n"
                       " </bookmark>\n"
                       " <bookmark href=\"trash:/\">\n"
                       "  <title>Trash</title>\n"
                       " </bookmark>\n"
                       "</xbel>\n");
        }

        QVERIFY(QDir().mkpath(dir.filePath(u"config/gtk-3.0"_s)));
        const QString gtkPath = dir.filePath(u"config/gtk-3.0/bookmarks"_s);
        {
            QFile gtk(gtkPath);
            QVERIFY(gtk.open(QIODevice::WriteOnly));
            gtk.write(similarUrl + " Similar");
        }

        auto readGtk = [&gtkPath] {
            QFile gtk(gtkPath);
            return gtk.open(QIODevice::ReadOnly) ? gtk.readAll() : QByteArray();
        };
        auto readXbel = [&xbelPath] {
            QFile xbel(xbelPath);
            QDomDocument doc;
            if (xbel.open(QIODevice::ReadOnly)) {
                doc.setContent(&xbel);
            }
            return doc;
        };

        OCC::Utility::setupFavLink(folder, u"Cloud"_s, {}, false);
        OCC::Utility::setupFavLink(folder, u"Ignored"_s, {}, false);

        QCOMPARE(readGtk(), similarUrl + " Similar\n" + folderUrl + " Cloud\n");
        auto bookmarks = readXbel().documentElement().elementsByTagName(u"bookmark"_s);
        QCOMPARE(bookmarks.size(), 3);
        auto added = bookmarks.at(1).toElement();
        QCOMPARE(added.attribute(u"href"_s).toUtf8(), folderUrl);
        QCOMPARE(added.firstChildElement(u"title"_s).text(), u"Cloud"_s);
        QVERIFY(!added.elementsByTagName(u"bookmark:icon"_s).isEmpty());
        QCOMPARE(bookmarks.at(2).toElement().attribute(u"href"_s), u"trash:/"_s);

        OCC::Utility::setupFavLink(folder, u"Cloud - Alice"_s, {}, true);

        QCOMPARE(readGtk(), similarUrl + " Similar\n" + folderUrl + " Cloud - Alice\n");
        bookmarks = readXbel().documentElement().elementsByTagName(u"bookmark"_s);
        QCOMPARE(bookmarks.size(), 3);
        QCOMPARE(bookmarks.at(1).toElement().firstChildElement(u"title"_s).text(), u"Cloud - Alice"_s);

        QVERIFY(QFile::remove(xbelPath));
        QVERIFY(QFile::remove(gtkPath));
        OCC::Utility::setupFavLink(folder, {}, {}, false);
        QCOMPARE(readGtk(), folderUrl + " Open Cloud\n");
        QVERIFY(!QFile::exists(xbelPath));
    }
#endif
};

QTEST_GUILESS_MAIN(TestUtility)
#include "testutility.moc"
