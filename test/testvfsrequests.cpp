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

    void requestSync(const QSet<QString> &relativePaths) override
    {
        requested.unite(relativePaths);
        ++requests;
    }
    QStringList itemActions(const SyncJournalFileRecord &) const override { return {u"SHARE"_s}; }
    Vfs *spaceVfs() const override { return _folder.vfs().data(); }

    QSet<QString> requested;
    int requests = 0;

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

struct Reply
{
    std::optional<VfsReply> value;
    VfsReplyCallback callback()
    {
        return [this](const VfsReply &reply) { value = reply; };
    }
    QJsonObject item() const { return value->get().value("item"_L1).toObject(); }
};

QJsonObject change(const QString &kind, const QString &space, const QByteArray &fileId, const QJsonObject &extra = {})
{
    QJsonObject out = extra;
    out.insert(u"kind"_s, kind);
    out.insert(u"space"_s, space);
    out.insert(u"fileId"_s, QString::fromUtf8(fileId));
    return out;
}

QStringList names(const QJsonArray &items)
{
    QStringList out;
    for (const auto &item : items) {
        out.append(item.toObject().value("name"_L1).toString());
    }
    out.sort();
    return out;
}

QStringList findConflicts(const FileInfo &dir)
{
    QStringList conflicts;
    for (const auto &item : dir.children) {
        if (item.name.contains("(conflicted copy"_L1)) {
            conflicts.append(item.path());
        }
    }
    return conflicts;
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
        QVERIFY(!a1Item.value("sharedWithMe"_L1).toBool());

        const QString sharesId = u"a0ca6a90-a365-4782-871e-d44447bbc668$a0ca6a90-a365-4782-871e-d44447bbc668"_s;
        VfsSpace shares(sharesId, u"Shares"_s, &f.folder.syncEngine(), &f.folder.syncJournal(), &f.host);
        QVERIFY(shares.item(f.fileId(u"A/a1"_s))->value("sharedWithMe"_L1).toBool());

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

    void testCreated()
    {
        Fixture f;
        f.folder.localModifier().insert(u"A/new"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        Reply reply;
        f.account.localChange(
            change(u"created"_s, u"s1"_s, {}, {{u"parentId"_s, QString::fromUtf8(f.fileId(u"A"_s))}, {u"name"_s, u"new"_s}}), reply.callback());
        QVERIFY(!reply.value);
        QCOMPARE(f.host.requested, QSet<QString>({u"A/new"_s}));

        QVERIFY(f.folder.syncOnce());
        QVERIFY(reply.value);
        QVERIFY(*reply.value);
        QCOMPARE(reply.item().value("path"_L1).toString(), u"Space/A/new"_s);
        QCOMPARE(reply.item().value("fileId"_L1).toString(), QString::fromUtf8(f.fileId(u"A/new"_s)));
        QVERIFY(!reply.value->get().value("refetch"_L1).toBool());
        QVERIFY(f.folder.currentRemoteState().find(u"A/new"_s));
    }

    void testCreatedReplyWaitsForANewSync()
    {
        Fixture f;
        f.folder.localModifier().insert(u"A/new"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        f.folder.scheduleSync();
        QSignalSpy started(&f.folder.syncEngine(), &SyncEngine::syncStarting);
        QVERIFY(started.wait());

        Reply reply;
        f.account.localChange(
            change(u"created"_s, u"s1"_s, {}, {{u"parentId"_s, QString::fromUtf8(f.fileId(u"A"_s))}, {u"name"_s, u"new2"_s}}), reply.callback());
        f.folder.localModifier().insert(u"A/new2"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        QVERIFY(f.folder.execUntilFinished());
        QVERIFY(!reply.value);

        QVERIFY(f.folder.syncOnce());
        QVERIFY(reply.value);
        QVERIFY(*reply.value);
        QCOMPARE(reply.item().value("path"_L1).toString(), u"Space/A/new2"_s);
    }

    void testCreatedExisting()
    {
        Fixture f;
        const QString a1 = f.folder.localPath() + "A/a1"_L1;
        const auto inode = FileSystem::getInode(a1);
        QVERIFY(inode);
        const auto args = change(u"created"_s, u"s1"_s, {}, {{u"parentId"_s, QString::fromUtf8(f.fileId(u"A"_s))}, {u"name"_s, u"a1"_s}});

        Reply same;
        f.account.localChange(args, same.callback());
        QVERIFY(same.value && *same.value);
        QCOMPARE(same.item().value("fileId"_L1).toString(), QString::fromUtf8(f.fileId(u"A/a1"_s)));

        auto record = f.folder.syncJournal().getFileRecord(u"A/a1"_s);
        record.setInode(1);
        QVERIFY(f.folder.syncJournal().setFileRecord(record));

        Reply collision;
        f.account.localChange(args, collision.callback());
        QVERIFY(collision.value);
        QCOMPARE(collision.value->error().code, VfsErrorCode::Conflict);

        auto reimport = args;
        reimport.insert(u"mayAlreadyExist"_s, true);
        Reply existing;
        f.account.localChange(reimport, existing.callback());
        QVERIFY(existing.value && *existing.value);
        QCOMPARE(existing.item().value("fileId"_L1).toString(), QString::fromUtf8(f.fileId(u"A/a1"_s)));
        QCOMPARE(f.folder.syncJournal().getFileRecord(u"A/a1"_s).inode(), *inode);
        QCOMPARE(f.host.requests, 0);
    }

    void testMoveWithStaleInode()
    {
        Fixture f;
        const QByteArray id = f.fileId(u"A/a1"_s);
        auto record = f.folder.syncJournal().getFileRecord(u"A/a1"_s);
        record.setInode(1);
        QVERIFY(f.folder.syncJournal().setFileRecord(record));

        f.folder.localModifier().rename(u"A/a1"_s, u"B/moved"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        Reply reply;
        f.account.localChange(
            change(u"moved"_s, u"s1"_s, id, {{u"parentId"_s, QString::fromUtf8(f.fileId(u"B"_s))}, {u"name"_s, u"moved"_s}}), reply.callback());
        QCOMPARE(f.host.requested, QSet<QString>({u"A/a1"_s, u"B/moved"_s}));

        OperationCounter counter(f.folder);
        QVERIFY(f.folder.syncOnce());
        QCOMPARE(counter.nMOVE, 1);
        QCOMPARE(counter.nDELETE, 0);
        QCOMPARE(counter.nPUT, 0);
        QCOMPARE(f.folder.currentLocalState(), f.folder.currentRemoteState());

        QVERIFY(reply.value && *reply.value);
        QCOMPARE(reply.item().value("fileId"_L1).toString(), QString::fromUtf8(id));
        QCOMPARE(reply.item().value("path"_L1).toString(), u"Space/B/moved"_s);
    }

    void testModified()
    {
        Fixture f;
        const QByteArray id = f.fileId(u"A/a1"_s);

        Reply metadata;
        f.account.localChange(change(u"modified"_s, u"s1"_s, id, {{u"content"_s, false}}), metadata.callback());
        QVERIFY(metadata.value && *metadata.value);
        QCOMPARE(f.host.requests, 0);

        f.folder.localModifier().appendByte(u"A/a1"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        Reply content;
        f.account.localChange(
            change(u"modified"_s, u"s1"_s, id, {{u"baseEtag"_s, f.folder.syncJournal().getFileRecord(u"A/a1"_s).etag()}}), content.callback());
        QVERIFY(!content.value);
        QVERIFY(f.folder.syncOnce());
        QVERIFY(content.value && *content.value);
        QVERIFY(!content.value->get().value("refetch"_L1).toBool());
        QCOMPARE(f.folder.currentRemoteState().find(u"A/a1"_s)->fileSize, quint64{5});
        QCOMPARE(content.item().value("etag"_L1).toString(), f.folder.syncJournal().getFileRecord(u"A/a1"_s).etag());
    }

    void testModifiedInShareJailKeepsFileIdWhenUploadReturnsAnother()
    {
        Fixture f;
        f.folder.switchToVfs(QSharedPointer<Vfs>(VfsPluginManager::instance().createVfsFromPlugin(Vfs::Mode::Off).release()),
            u"a0ca6a90-a365-4782-871e-d44447bbc668$a0ca6a90-a365-4782-871e-d44447bbc668!a0ca6a90-a365-4782-871e-d44447bbc668"_s);
        const QByteArray id = f.fileId(u"A/a1"_s);
        f.folder.setServerOverride([&f](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *device) -> QNetworkReply * {
            if (op != QNetworkAccessManager::PutOperation) {
                return nullptr;
            }
            auto *reply = new FakePutReply(f.folder.remoteModifier(), op, request, device->readAll(), &f.folder);
            auto *remote = f.folder.remoteModifier().find(u"A/a1"_s);
            const QByteArray listedId = remote->fileId;
            remote->fileId = "uploadId";
            QObject::connect(reply, &QNetworkReply::finished, reply, [remote, listedId] { remote->fileId = listedId; });
            return reply;
        });

        f.folder.localModifier().appendByte(u"A/a1"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        Reply reply;
        f.account.localChange(change(u"modified"_s, u"s1"_s, id, {{u"baseEtag"_s, f.folder.syncJournal().getFileRecord(u"A/a1"_s).etag()}}), reply.callback());
        QVERIFY(f.folder.syncOnce());

        QVERIFY(reply.value && *reply.value);
        QCOMPARE(reply.item().value("fileId"_L1).toString(), QString::fromUtf8(id));
        QCOMPARE(f.fileId(u"A/a1"_s), id);
    }

    void testModifiedWithStaleBaseEtag()
    {
        Fixture f;
        const QByteArray id = f.fileId(u"A/a1"_s);
        const QString baseEtag = f.folder.syncJournal().getFileRecord(u"A/a1"_s).etag();
        f.folder.remoteModifier().setContents(u"A/a1"_s, quint64{6}, 'R');
        QVERIFY(f.folder.syncOnce());
        QVERIFY(f.folder.syncJournal().getFileRecord(u"A/a1"_s).etag() != baseEtag);

        f.folder.localModifier().setContents(u"A/a1"_s, quint64{7}, 'L');
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        Reply reply;
        f.account.localChange(change(u"modified"_s, u"s1"_s, id, {{u"baseEtag"_s, baseEtag}}), reply.callback());
        QVERIFY(f.folder.syncOnce());

        QVERIFY(reply.value && *reply.value);
        QVERIFY(reply.value->get().value("refetch"_L1).toBool());
        QCOMPARE(f.folder.currentRemoteState().find(u"A/a1"_s)->contentChar, 'R');
        QCOMPARE(f.folder.currentLocalState().find(u"A/a1"_s)->contentChar, 'R');
        const auto conflicts = findConflicts(f.folder.currentLocalState().children[u"A"_s]);
        QCOMPARE(conflicts.size(), 1);
    }

    void testModifiedReportedAfterItsUpload()
    {
        Fixture f;
        const QByteArray id = f.fileId(u"A/a1"_s);
        const QString baseEtag = f.folder.syncJournal().getFileRecord(u"A/a1"_s).etag();
        f.folder.localModifier().setContents(u"A/a1"_s, quint64{7}, 'L');
        QVERIFY(f.folder.applyLocalModificationsAndSync());
        QVERIFY(f.folder.syncJournal().getFileRecord(u"A/a1"_s).etag() != baseEtag);

        Reply reply;
        f.account.localChange(change(u"modified"_s, u"s1"_s, id, {{u"baseEtag"_s, baseEtag}}), reply.callback());
        QVERIFY(f.folder.syncOnce());

        QVERIFY(reply.value && *reply.value);
        QVERIFY(!reply.value->get().value("refetch"_L1).toBool());
        QCOMPARE(f.folder.currentRemoteState().find(u"A/a1"_s)->contentChar, 'L');
        QVERIFY(findConflicts(f.folder.currentLocalState().children[u"A"_s]).isEmpty());
    }

    void testModifiedReportedAfterItsUploadAndARename()
    {
        Fixture f;
        const QByteArray id = f.fileId(u"A/a1"_s);
        const QString baseEtag = f.folder.syncJournal().getFileRecord(u"A/a1"_s).etag();
        f.folder.localModifier().setContents(u"A/a1"_s, quint64{7}, 'L');
        QVERIFY(f.folder.applyLocalModificationsAndSync());
        f.folder.localModifier().rename(u"A/a1"_s, u"A/renamed"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());

        Reply reply;
        f.account.localChange(change(u"modified"_s, u"s1"_s, id, {{u"baseEtag"_s, baseEtag}}), reply.callback());
        QVERIFY(f.folder.syncOnce());

        QVERIFY(reply.value && *reply.value);
        QVERIFY(!reply.value->get().value("refetch"_L1).toBool());
        QCOMPARE(f.folder.currentRemoteState().find(u"A/renamed"_s)->contentChar, 'L');
        QVERIFY(findConflicts(f.folder.currentLocalState().children[u"A"_s]).isEmpty());
    }

    void testRemoved()
    {
        FileInfo fileInfo = FileInfo::A12_B12_C12_S12();
        fileInfo.find(u"A/a2"_s)->permissions = RemotePermissions::fromServerString(u"WNV"_s);
        Fixture f(fileInfo);

        f.folder.localModifier().remove(u"A/a1"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        Reply removed;
        f.account.localChange(change(u"removed"_s, u"s1"_s, f.fileId(u"A/a1"_s)), removed.callback());
        f.folder.localModifier().remove(u"A/a2"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        Reply restored;
        f.account.localChange(change(u"removed"_s, u"s1"_s, f.fileId(u"A/a2"_s)), restored.callback());
        QVERIFY(f.folder.syncOnce());

        QVERIFY(removed.value && *removed.value);
        QVERIFY(removed.value->get().isEmpty());
        QVERIFY(!f.folder.currentRemoteState().find(u"A/a1"_s));
        QVERIFY(restored.value);
        QCOMPARE(restored.value->error().code, VfsErrorCode::Rejected);
        QVERIFY(f.folder.currentLocalState().find(u"A/a2"_s));

        Reply unknown;
        f.account.localChange(change(u"removed"_s, u"s1"_s, "gone"), unknown.callback());
        QVERIFY(unknown.value && *unknown.value);
    }

    void testExcluded()
    {
        Fixture f;
        f.folder.syncEngine().addManualExclude(u"*.excluded"_s);
        Reply created;
        f.account.localChange(change(u"created"_s, u"s1"_s, {}, {{u"parentId"_s, u"s1"_s}, {u"name"_s, u"x.excluded"_s}}), created.callback());
        QVERIFY(created.value);
        QCOMPARE(created.value->error().code, VfsErrorCode::Excluded);

        Reply moved;
        f.folder.localModifier().rename(u"A/a1"_s, u"A/a1.excluded"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        f.account.localChange(change(u"moved"_s, u"s1"_s, f.fileId(u"A/a1"_s), {{u"name"_s, u"a1.excluded"_s}}), moved.callback());
        QVERIFY(moved.value);
        QCOMPARE(moved.value->error().code, VfsErrorCode::Excluded);
        QCOMPARE(f.host.requested, QSet<QString>({u"A/a1"_s}));

        Reply invalid;
        f.account.localChange(change(u"created"_s, u"s1"_s, {}, {{u"parentId"_s, u"s1"_s}, {u"name"_s, u".."_s}}), invalid.callback());
        QCOMPARE(invalid.value->error().code, VfsErrorCode::Rejected);
    }

    void testAccountAndSpaceRoots()
    {
        Fixture f;
        Reply createInRoot;
        f.account.localChange({{u"kind"_s, u"created"_s}, {u"space"_s, QString()}, {u"name"_s, u"x"_s}}, createInRoot.callback());
        QCOMPARE(createInRoot.value->error().code, VfsErrorCode::Excluded);

        Reply removeRoot;
        f.account.localChange(change(u"removed"_s, u"s1"_s, "s1"), removeRoot.callback());
        QCOMPARE(removeRoot.value->error().code, VfsErrorCode::Rejected);

        Reply renameRoot;
        f.account.localChange(change(u"moved"_s, u"s1"_s, "s1", {{u"name"_s, u"Renamed"_s}}), renameRoot.callback());
        QVERIFY(renameRoot.value && *renameRoot.value);
        QCOMPARE(renameRoot.item().value("name"_L1).toString(), u"Space"_s);

        Reply unknownKind;
        f.account.localChange(change(u"exploded"_s, u"s1"_s, "s1"), unknownKind.callback());
        QCOMPARE(unknownKind.value->error().code, VfsErrorCode::Rejected);
        QCOMPARE(f.host.requests, 0);
    }

    void testPendingRepliesOnShutdown()
    {
        Fixture f;
        f.folder.localModifier().insert(u"A/new"_s);
        QVERIFY(f.folder.applyLocalModificationsWithoutSync());
        Reply reply;
        f.account.localChange(
            change(u"created"_s, u"s1"_s, {}, {{u"parentId"_s, QString::fromUtf8(f.fileId(u"A"_s))}, {u"name"_s, u"new"_s}}), reply.callback());
        QVERIFY(!reply.value);
        f.space.reset();
        QVERIFY(reply.value);
        QCOMPARE(reply.value->error().code, VfsErrorCode::Unavailable);
        QVERIFY(!f.account.space(u"s1"_s));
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
        QSignalSpy removedSpy(&f.account, &VfsAccount::leftoverRemoved);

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
        Reply modified;
        f.account.localChange(change(u"modified"_s, u"old"_s, a1), modified.callback());
        QCOMPARE(modified.value->error().code, VfsErrorCode::CannotSync);
        Reply removed;
        f.account.localChange(change(u"removed"_s, u"old"_s, a1), removed.callback());
        QVERIFY(removed.value && *removed.value);

        Reply removedRoot;
        f.account.localChange(change(u"removed"_s, u"old"_s, "old"), removedRoot.callback());
        QVERIFY(removedRoot.value && *removedRoot.value);
        QCOMPARE(removedSpy.size(), 1);
        QVERIFY(!f.account.space(u"old"_s));
        QCOMPARE(f.account.spaces().size(), 1);
        QCOMPARE(f.host.requests, 0);
    }
};

QTEST_GUILESS_MAIN(TestVfsRequests)
#include "testvfsrequests.moc"
