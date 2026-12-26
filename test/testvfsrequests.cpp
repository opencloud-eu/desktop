// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "testutils/syncenginetestutils.h"
#include "testutils/testutils.h"

#include "libsync/filesystem.h"
#include "libsync/syncengine.h"
#include "libsync/vfs/hydrationjob.h"
#include "libsync/vfs/vfsaccount.h"

#include <QBuffer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

#include <optional>

using namespace OCC;
using namespace Qt::StringLiterals;

namespace {

class TestHost : public VfsSpaceHost
{
public:
    explicit TestHost(FakeFolder &folder)
        : _folder(folder)
    {
    }

    QStringList itemActions(const SyncJournalFileRecord &) const override { return {u"SHARE"_s}; }
    Vfs *spaceVfs() const override { return _folder.vfs().data(); }

private:
    FakeFolder &_folder;
};

struct Fixture
{
    explicit Fixture(const FileInfo &fileInfo = FileInfo::A12_B12_C12_S12())
        : folder(fileInfo)
        , host(folder)
        , account(QUuid::createUuid())
        , space(std::make_unique<VfsSpace>(u"s1"_s, u"Space"_s, &folder.syncEngine(), &folder.syncJournal(), &host))
    {
        account.addSpace(space.get());
    }

    QByteArray fileId(const QString &path) const { return folder.syncJournal().getFileRecord(path).fileId(); }

    FakeFolder folder;
    TestHost host;
    VfsAccount account;
    std::unique_ptr<VfsSpace> space;
};

QStringList names(const QJsonArray &items)
{
    QStringList out;
    for (const auto &item : items) {
        out.append(item.toObject().value("name"_L1).toString());
    }
    out.sort();
    return out;
}

QSet<QByteArray> ids(const QJsonArray &items)
{
    QSet<QByteArray> out;
    for (const auto &item : items) {
        out.insert(item.toObject().value("fileId"_L1).toString().toUtf8());
    }
    return out;
}

class SlowDevice : public QIODevice
{
public:
    explicit SlowDevice(QByteArray &sink)
        : _sink(sink)
    {
        _drain.setInterval(1);
        connect(&_drain, &QTimer::timeout, this, [this] {
            const qint64 n = std::min<qint64>(_pending, 4096);
            if (n > 0) {
                _pending -= n;
                Q_EMIT bytesWritten(n);
            }
        });
        _drain.start();
    }

    bool isSequential() const override { return true; }
    qint64 bytesToWrite() const override { return _pending; }

    qint64 maxPending = 0;

protected:
    qint64 readData(char *, qint64) override { return -1; }
    qint64 writeData(const char *data, qint64 len) override
    {
        _sink.append(data, len);
        _pending += len;
        maxPending = std::max(maxPending, _pending);
        return len;
    }

private:
    QByteArray &_sink;
    qint64 _pending = 0;
    QTimer _drain;
};

}

class TestVfsRequests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testItems()
    {
        Fixture f;
        const auto root = f.account.item(QString(), {});
        QVERIFY(root);
        QCOMPARE(root->value("item"_L1).toObject().value("type"_L1).toString(), u"dir"_s);

        const auto spaces = f.account.listItems(QString(), {}, {});
        QVERIFY(spaces);
        const auto spaceItems = spaces->value("items"_L1).toArray();
        QCOMPARE(spaceItems.size(), 1);
        QCOMPARE(spaceItems.at(0).toObject().value("fileId"_L1).toString(), u"s1"_s);
        QCOMPARE(spaceItems.at(0).toObject().value("permissions"_L1).toString(), u"CK"_s);

        const auto children = f.account.listItems(u"s1"_s, {}, {});
        QVERIFY(children);
        QCOMPARE(names(children->value("items"_L1).toArray()), QStringList({u"A"_s, u"B"_s, u"C"_s, u"S"_s}));
        for (const auto &child : children->value("items"_L1).toArray()) {
            QCOMPARE(child.toObject().value("parentId"_L1).toString(), u"s1"_s);
        }

        const auto a1 = f.account.item(u"s1"_s, f.fileId(u"A/a1"_s));
        QVERIFY(a1);
        const auto a1Item = a1->value("item"_L1).toObject();
        QCOMPARE(a1Item.value("path"_L1).toString(), u"Space/A/a1"_s);
        QCOMPARE(a1Item.value("parentId"_L1).toString(), QString::fromUtf8(f.fileId(u"A"_s)));
        QCOMPARE(a1Item.value("size"_L1).toInteger(), 4);
        QCOMPARE(a1Item.value("type"_L1).toString(), u"file"_s);
        QCOMPARE(a1Item.value("actions"_L1).toArray(), QJsonArray({u"SHARE"_s}));
        QVERIFY(f.account.item(u"s1"_s, f.fileId(u"S"_s))->value("item"_L1).toObject().value("isShared"_L1).toBool());

        QCOMPARE(f.account.item(u"s1"_s, "unknown").error().code, VfsErrorCode::NotFound);
        QCOMPARE(f.account.item(u"other"_s, "unknown").error().code, VfsErrorCode::NotFound);
        f.account.setLoaded(false);
        QCOMPARE(f.account.item(u"s1"_s, "unknown").error().code, VfsErrorCode::Unavailable);
        QCOMPARE(f.account.item(u"other"_s, "unknown").error().code, VfsErrorCode::Unavailable);
        QCOMPARE(f.account.listItems(QString(), "*", {}).error().code, VfsErrorCode::Unavailable);
        f.account.setLoaded(true);

        const auto all = f.account.listItems(QString(), "*", {});
        QVERIFY(all);
        const auto allItems = all->value("items"_L1).toArray();
        QCOMPARE(allItems.size(), 2 + 4 + 8);
        for (const auto &item : allItems) {
            const auto object = item.toObject();
            if (!object.value("space"_L1).toString().isEmpty() && object.value("fileId"_L1).toString() != "s1"_L1) {
                QVERIFY(!object.value("parentId"_L1).toString().isEmpty());
            }
        }
    }

    void testPaging()
    {
        Fixture f;
        f.folder.remoteModifier().mkdir(u"P"_s);
        for (int i = 0; i < 1100; ++i) {
            f.folder.remoteModifier().insert(u"P/f%1"_s.arg(i), quint64{1});
        }
        QVERIFY(f.folder.syncOnce());

        QSet<QByteArray> seen;
        auto page = f.account.listItems(u"s1"_s, f.fileId(u"P"_s), {});
        QVERIFY(page);
        QCOMPARE(page->value("items"_L1).toArray().size(), VfsAccount::pageSize);
        seen.unite(ids(page->value("items"_L1).toArray()));
        const QString firstCursor = page->value("nextCursor"_L1).toString();
        QVERIFY(!firstCursor.isEmpty());

        page = f.account.listItems(u"s1"_s, {}, firstCursor);
        QVERIFY(page);
        QCOMPARE(page->value("items"_L1).toArray().size(), VfsAccount::pageSize);
        seen.unite(ids(page->value("items"_L1).toArray()));

        page = f.account.listItems(u"s1"_s, {}, page->value("nextCursor"_L1).toString());
        QVERIFY(page);
        QCOMPARE(page->value("items"_L1).toArray().size(), 100);
        QVERIFY(page->value("nextCursor"_L1).toString().isEmpty());
        seen.unite(ids(page->value("items"_L1).toArray()));
        QCOMPARE(seen.size(), 1100);

        QCOMPARE(f.account.listItems(u"s1"_s, {}, firstCursor).error().code, VfsErrorCode::AnchorExpired);
        QCOMPARE(f.account.listItems(u"s1"_s, {}, u"garbage"_s).error().code, VfsErrorCode::AnchorExpired);
    }

    void testChanges()
    {
        Fixture f;
        const auto initial = f.account.changes({});
        QVERIFY(initial);
        QVERIFY(initial->value("changed"_L1).toArray().isEmpty());
        const QString anchor = initial->value("anchor"_L1).toString();

        const QByteArray b1 = f.fileId(u"B/b1"_s);
        QSignalSpy available(f.account.changeLog(), &VfsChangeLog::changesAvailable);
        f.folder.remoteModifier().appendByte(u"A/a1"_s);
        f.folder.remoteModifier().insert(u"A/new"_s);
        f.folder.remoteModifier().remove(u"B/b1"_s);
        QVERIFY(f.folder.syncOnce());
        QVERIFY(available.wait());
        QCOMPARE(available.size(), 1);

        const auto changes = f.account.changes(anchor);
        QVERIFY(changes);
        const auto changed = ids(changes->value("changed"_L1).toArray());
        QVERIFY(changed.contains(f.fileId(u"A/a1"_s)));
        QVERIFY(changed.contains(f.fileId(u"A/new"_s)));
        QVERIFY(!changed.contains(b1));
        const auto removed = changes->value("removed"_L1).toArray();
        QCOMPARE(removed.size(), 1);
        QCOMPARE(removed.at(0).toObject().value("fileId"_L1).toString(), QString::fromUtf8(b1));
        QCOMPARE(removed.at(0).toObject().value("space"_L1).toString(), u"s1"_s);
        QVERIFY(!changes->value("more"_L1).toBool());

        const auto none = f.account.changes(changes->value("anchor"_L1).toString());
        QVERIFY(none);
        QVERIFY(none->value("changed"_L1).toArray().isEmpty());
        QVERIFY(none->value("removed"_L1).toArray().isEmpty());

        QCOMPARE(f.account.changes(u"garbage"_s).error().code, VfsErrorCode::AnchorExpired);
        QCOMPARE(f.account.changes(u"otherrun:0"_s).error().code, VfsErrorCode::AnchorExpired);
        const QString run = anchor.left(anchor.lastIndexOf(':'_L1));
        QCOMPARE(f.account.changes(run + ":999"_L1).error().code, VfsErrorCode::AnchorExpired);
    }

    void testChangeLog()
    {
        VfsChangeLog log(3);
        const QString start = log.currentAnchor();
        log.addChanged({u"s"_s, "1"});
        const QString afterFirst = log.currentAnchor();
        log.addChanged({u"s"_s, "2"});
        log.addChanged({u"s"_s, "1"});
        log.addRemoved({u"s"_s, "2"});

        QCOMPARE(log.changesSince(start, 100).error().code, VfsErrorCode::AnchorExpired);
        const auto changes = log.changesSince(afterFirst, 100);
        QVERIFY(changes);
        QCOMPARE(changes->changed, QList<VfsItemId>({{u"s"_s, "1"}}));
        QCOMPARE(changes->removed, QList<VfsItemId>({{u"s"_s, "2"}}));
        QCOMPARE(changes->anchor, log.currentAnchor());

        const auto limited = log.changesSince(afterFirst, 1);
        QVERIFY(limited);
        QVERIFY(limited->more);
        QCOMPARE(limited->changed, QList<VfsItemId>({{u"s"_s, "2"}}));
        const auto rest = log.changesSince(limited->anchor, 100);
        QVERIFY(rest);
        QVERIFY(!rest->more);
    }

    void testStreamHydration()
    {
        Fixture f;
        f.folder.remoteModifier().insert(u"A/big"_s, quint64{300 * 1024}, 'B');
        QVERIFY(f.folder.syncOnce());

        QByteArray sink;
        auto device = std::make_unique<SlowDevice>(sink);
        auto *slow = device.get();
        QObject parent;
        auto job = f.space->hydrate(f.fileId(u"A/big"_s), std::move(device), &parent);
        QVERIFY(job);
        (*job)->setMaxPendingDeviceBytes(16 * 1024);
        QSignalSpy finished(*job, &HydrationJob::finished);
        QSignalSpy error(*job, &HydrationJob::error);
        (*job)->start();
        QTRY_VERIFY(!finished.isEmpty() || !error.isEmpty());
        QVERIFY(error.isEmpty());
        QCOMPARE(sink.size(), 300 * 1024);
        QCOMPARE(sink.count('B'), 300 * 1024);
        QVERIFY(slow->maxPending > 0);

        QCOMPARE(f.space->hydrate(f.fileId(u"A"_s), std::make_unique<QBuffer>(), &parent).error().code, VfsErrorCode::Rejected);
        QCOMPARE(f.space->hydrate("unknown", std::make_unique<QBuffer>(), &parent).error().code, VfsErrorCode::NotFound);
    }

    void testLeftover()
    {
        Fixture f;
        QTemporaryDir dir;
        const QString journalPath = dir.filePath(u"leftover.db"_s);
        {
            SyncJournalDb journal(journalPath);
            QVERIFY(f.folder.syncJournal().getFilesBelowPath(
                QString(), [&journal](const SyncJournalFileRecord &record) { QVERIFY(journal.setFileRecord(record)); }));
        }
        f.account.addLeftover(VfsSpace::createLeftover(u"old"_s, u"Old"_s, journalPath));

        const auto roots = f.account.listItems(QString(), {}, {});
        QCOMPARE(names(roots->value("items"_L1).toArray()), QStringList({u"Old"_s, u"Space"_s}));
        const auto oldRoot = f.account.item(u"old"_s, "old");
        QCOMPARE(oldRoot->value("item"_L1).toObject().value("permissions"_L1).toString(), u"D"_s);

        const QByteArray a1 = f.fileId(u"A/a1"_s);
        const auto item = f.account.item(u"old"_s, a1);
        QVERIFY(item);
        QCOMPARE(item->value("item"_L1).toObject().value("path"_L1).toString(), u"Old/A/a1"_s);
        QCOMPARE(item->value("item"_L1).toObject().value("permissions"_L1).toString(), u"D"_s);
        QVERIFY(f.account.listItems(u"old"_s, {}, {}));

        QObject parent;
        QCOMPARE(f.account.space(u"old"_s)->hydrate(a1, std::make_unique<QBuffer>(), &parent).error().code, VfsErrorCode::CannotSync);
    }
};

QTEST_GUILESS_MAIN(TestVfsRequests)
#include "testvfsrequests.moc"
