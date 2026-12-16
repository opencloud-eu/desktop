// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "testutils/syncenginetestutils.h"
#include "testutils/testutils.h"

#include "gui/accountstate.h"
#include "gui/folderman.h"
#include "gui/socketapi/socketapi.h"
#include "libsync/account.h"
#include "libsync/vfs/vfsaccount.h"

#include <QJsonDocument>
#include <QLocalSocket>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace OCC;
using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

namespace {

class Client
{
public:
    explicit Client(const QString &path)
    {
        _socket.connectToServer(path);
        if (!_socket.waitForConnected(5000)) {
            qWarning() << "failed to connect to" << path << _socket.errorString();
        }
    }

    void send(const QByteArray &line)
    {
        _socket.write(line + '\n');
        _socket.flush();
    }

    void sendV2(const QString &command, const QString &id, const QJsonObject &arguments)
    {
        send(command.toUtf8() + ':' + QJsonDocument(QJsonObject{{u"id"_s, id}, {u"arguments"_s, arguments}}).toJson(QJsonDocument::Compact));
    }

    QByteArray waitForLine(const QByteArray &prefix)
    {
        QDeadlineTimer deadline(10s);
        while (!deadline.hasExpired()) {
            while (_socket.canReadLine()) {
                QByteArray line = _socket.readLine();
                line.chop(1);
                if (line.startsWith(prefix)) {
                    return line;
                }
            }
            if (_socket.state() != QLocalSocket::ConnectedState && !_socket.bytesAvailable()) {
                break;
            }
            QTest::qWait(10);
        }
        return {};
    }

    QJsonObject waitForResult(const QString &command, const QString &id)
    {
        const QByteArray prefix = command.toUtf8() + "_RESULT:";
        for (;;) {
            const QByteArray line = waitForLine(prefix);
            if (line.isEmpty()) {
                return {};
            }
            const auto object = QJsonDocument::fromJson(line.mid(prefix.size())).object();
            if (object.value("id"_L1).toString() == id) {
                return object.value("arguments"_L1).toObject();
            }
        }
    }

    QJsonObject request(const QString &command, const QJsonObject &arguments)
    {
        const QString id = QString::number(++_lastId);
        sendV2(command, id, arguments);
        return waitForResult(command, id);
    }

    QByteArray readUntilDisconnected()
    {
        QByteArray out;
        QDeadlineTimer deadline(10s);
        while (!deadline.hasExpired()) {
            out += _socket.readAll();
            if (_socket.state() == QLocalSocket::UnconnectedState) {
                out += _socket.readAll();
                break;
            }
            QTest::qWait(5);
        }
        return out;
    }

    QLocalSocket &socket() { return _socket; }

private:
    QLocalSocket _socket;
    int _lastId = 0;
};

class TestHost : public VfsSpaceHost
{
public:
    explicit TestHost(FakeFolder &folder)
        : _folder(folder)
    {
    }
    void requestSync(const QSet<QString> &) override { }
    QStringList itemActions(const SyncJournalFileRecord &) const override { return {}; }
    Vfs *spaceVfs() const override { return _folder.vfs().data(); }

private:
    FakeFolder &_folder;
};
}

class TestSocketApi : public QObject
{
    Q_OBJECT

    QTemporaryDir _dir{QDir::tempPath() + "/ocsock-XXXXXX"_L1};
    QString _path;

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(_dir.isValid());
        _path = _dir.filePath(u"s"_s);
        auto *socketApi = TestUtils::folderMan()->socketApi();
        socketApi->setSocketPath(_path);
        socketApi->startShellIntegration();
        QLocalSocket probe;
        probe.connectToServer(_path);
        QVERIFY(probe.waitForConnected(5000));
    }

    void testHello()
    {
        auto account = TestUtils::createDummyAccount();
        const QString uuid = account->account()->uuid().toString(QUuid::WithoutBraces);
        Client client(_path);

        auto reply = client.request(u"V2/VFS_GET_ITEM"_s, {{u"account"_s, uuid}});
        QCOMPARE(reply.value("code"_L1).toString(), u"unavailable"_s);

        reply = client.request(u"V2/VFS_HELLO"_s, {{u"protocolVersion"_s, 99}});
        QCOMPARE(reply.value("protocolVersion"_L1).toInt(), VfsAccount::protocolVersion);
        reply = client.request(u"V2/VFS_GET_ITEM"_s, {{u"account"_s, uuid}});
        QCOMPARE(reply.value("code"_L1).toString(), u"unavailable"_s);

        reply = client.request(u"V2/VFS_HELLO"_s, {{u"protocolVersion"_s, VfsAccount::protocolVersion}});
        QCOMPARE(reply.value("protocolVersion"_L1).toInt(), VfsAccount::protocolVersion);
        reply = client.request(u"V2/VFS_GET_ITEM"_s, {{u"account"_s, uuid}});
        QVERIFY(!reply.contains("error"_L1));
        QCOMPARE(reply.value("item"_L1).toObject().value("type"_L1).toString(), u"dir"_s);

        Client other(_path);
        reply = other.request(u"V2/VFS_GET_ITEM"_s, {{u"account"_s, uuid}});
        QCOMPARE(reply.value("code"_L1).toString(), u"unavailable"_s);
    }

    void testErrorCodes()
    {
        auto account = TestUtils::createDummyAccount();
        const QString uuid = account->account()->uuid().toString(QUuid::WithoutBraces);
        Client client(_path);
        client.request(u"V2/VFS_HELLO"_s, {{u"protocolVersion"_s, VfsAccount::protocolVersion}});

        auto reply = client.request(u"V2/VFS_GET_ITEM"_s, {{u"account"_s, QUuid::createUuid().toString(QUuid::WithoutBraces)}});
        QCOMPARE(reply.value("code"_L1).toString(), u"notFound"_s);
        QVERIFY(!reply.value("error"_L1).toString().isEmpty());

        reply = client.request(u"V2/VFS_GET_ITEM"_s, {{u"account"_s, uuid}, {u"space"_s, u"nope"_s}, {u"fileId"_s, u"x"_s}});
        QCOMPARE(reply.value("code"_L1).toString(), u"notFound"_s);

        reply = client.request(u"V2/VFS_GET_CHANGES"_s, {{u"account"_s, uuid}, {u"since"_s, u"bogus"_s}});
        QCOMPARE(reply.value("code"_L1).toString(), u"anchorExpired"_s);

        reply = client.request(u"V2/VFS_LIST_ITEMS"_s, {{u"account"_s, uuid}});
        QCOMPARE(reply.value("items"_L1).toArray().size(), 0);
        QCOMPARE(reply.value("nextCursor"_L1).toString(), QString());

        reply = client.request(u"V2/VFS_LOCAL_CHANGE"_s, {{u"account"_s, uuid}, {u"kind"_s, u"created"_s}, {u"name"_s, u"x"_s}});
        QCOMPARE(reply.value("code"_L1).toString(), u"excluded"_s);

        reply = client.request(u"V2/VFS_HYDRATE_FILE"_s, {{u"account"_s, uuid}, {u"space"_s, u"nope"_s}, {u"fileId"_s, u"x"_s}});
        QCOMPARE(reply.value("code"_L1).toString(), u"rejected"_s);

        reply = client.request(u"V2/VFS_RUN_ACTION"_s, {{u"account"_s, uuid}, {u"action"_s, u"DELETE_ITEM"_s}});
        QCOMPARE(reply.value("code"_L1).toString(), u"rejected"_s);
        reply = client.request(u"V2/VFS_RUN_ACTION"_s, {{u"account"_s, uuid}, {u"action"_s, u"SHARE"_s}, {u"items"_s, QJsonArray()}});
        QCOMPARE(reply.value("code"_L1).toString(), u"notFound"_s);
        reply = client.request(u"V2/VFS_GET_ACTIONS"_s, {{u"account"_s, uuid}, {u"items"_s, QJsonArray()}});
        QCOMPARE(reply.value("actions"_L1).toArray(), QJsonArray());
    }

    void testMalformedMessages()
    {
        Client client(_path);
        client.send("V2/VFS_HELLO:{\"arguments\":{}}");
        QVERIFY(client.waitForLine("ERROR:").contains("without id"));
        client.send("V2/VFS_HELLO:{\"id\":1,\"arguments\":{}}");
        QVERIFY(client.waitForLine("ERROR:").contains("without id"));
        client.send("V2/VFS_HELLO:{not json");
        QVERIFY(!client.waitForLine("ERROR:").isEmpty());
        client.send("NOT_A_COMMAND:foo");
        QVERIFY(client.waitForLine("ERROR:").contains("not found"));

        auto reply = client.request(u"V2/NOT_A_COMMAND"_s, {});
        QVERIFY(!reply.value("error"_L1).toString().isEmpty());

        reply = client.request(u"V2/VFS_HELLO"_s, {{u"protocolVersion"_s, VfsAccount::protocolVersion}});
        QCOMPARE(reply.value("protocolVersion"_L1).toInt(), VfsAccount::protocolVersion);
        QCOMPARE(client.socket().state(), QLocalSocket::ConnectedState);
    }

    void testHydrateFileWithoutHello()
    {
        Client client(_path);
        const auto reply = client.request(u"V2/HYDRATE_FILE"_s, {{u"file"_s, u"/does/not/exist"_s}});
        QVERIFY(!reply.value("error"_L1).toString().isEmpty());
        QVERIFY(reply.value("code"_L1).toString().isEmpty());
    }

    void testStream()
    {
        auto account = TestUtils::createDummyAccount();
        const QString uuid = account->account()->uuid().toString(QUuid::WithoutBraces);
        FakeFolder folder(FileInfo::A12_B12_C12_S12());
        folder.remoteModifier().insert(u"A/big"_s, quint64{2 * 1024 * 1024}, 'Z');
        QVERIFY(folder.syncOnce());
        TestHost host(folder);
        VfsSpace space(u"s1"_s, u"Space"_s, &folder.syncEngine(), &folder.syncJournal(), &host);
        FolderMan::instance()->vfsAccount(account->account()->uuid())->addSpace(&space);
        const QString fileId = QString::fromUtf8(folder.syncJournal().getFileRecord(u"A/big"_s).fileId());

        Client client(_path);
        client.request(u"V2/VFS_HELLO"_s, {{u"protocolVersion"_s, VfsAccount::protocolVersion}});

        auto reply = client.request(u"V2/VFS_HYDRATE_FILE"_s, {{u"account"_s, uuid}, {u"space"_s, u"s1"_s}, {u"fileId"_s, u"unknown"_s}, {u"stream"_s, true}});
        QCOMPARE(reply.value("code"_L1).toString(), u"notFound"_s);

        const QString id = u"stream1"_s;
        client.sendV2(u"V2/VFS_HYDRATE_FILE"_s, id, {{u"account"_s, uuid}, {u"space"_s, u"s1"_s}, {u"fileId"_s, fileId}, {u"stream"_s, true}});
        reply = client.waitForResult(u"V2/VFS_HYDRATE_FILE"_s, id);
        const QString token = reply.value("token"_L1).toString();
        QVERIFY(!token.isEmpty());

        Client stream(_path);
        stream.send("VFS_STREAM:" + token.toUtf8());
        const QByteArray raw = stream.readUntilDisconnected();
        const QByteArray marker = "VFS_STREAM_BEGIN\n";
        const auto begin = raw.indexOf(marker);
        QVERIFY(begin != -1);
        const QByteArray payload = raw.mid(begin + marker.size());
        QCOMPARE(payload.size(), 2 * 1024 * 1024);
        QCOMPARE(payload.count('Z'), 2 * 1024 * 1024);

        const auto status = client.waitForResult(u"V2/VFS_HYDRATE_FILE"_s, id);
        QCOMPARE(status.value("status"_L1).toString(), u"OK"_s);
        QCOMPARE(status.value("item"_L1).toObject().value("fileId"_L1).toString(), fileId);

        Client reused(_path);
        reused.send("VFS_STREAM:" + token.toUtf8());
        QVERIFY(!reused.readUntilDisconnected().contains(marker));
    }

    void testStreamOffline()
    {
        auto account = TestUtils::createDummyAccount();
        const QString uuid = account->account()->uuid().toString(QUuid::WithoutBraces);
        FakeFolder folder(FileInfo::A12_B12_C12_S12());
        QVERIFY(folder.syncOnce());
        TestHost host(folder);
        VfsSpace space(u"s1"_s, u"Space"_s, &folder.syncEngine(), &folder.syncJournal(), &host);
        FolderMan::instance()->vfsAccount(account->account()->uuid())->addSpace(&space);
        const QString fileId = QString::fromUtf8(folder.syncJournal().getFileRecord(u"A/a1"_s).fileId());
        folder.setServerOverride([this](QNetworkAccessManager::Operation op, const QNetworkRequest &request, QIODevice *) -> QNetworkReply * {
            if (op != QNetworkAccessManager::GetOperation) {
                return nullptr;
            }
            auto reply = new FakeErrorReply(op, request, this, 0);
            reply->setError(QNetworkReply::HostNotFoundError, u"Host not found"_s);
            reply->setAttribute(QNetworkRequest::HttpStatusCodeAttribute, QVariant());
            return reply;
        });

        Client client(_path);
        client.request(u"V2/VFS_HELLO"_s, {{u"protocolVersion"_s, VfsAccount::protocolVersion}});
        const QString id = u"offline1"_s;
        client.sendV2(u"V2/VFS_HYDRATE_FILE"_s, id, {{u"account"_s, uuid}, {u"space"_s, u"s1"_s}, {u"fileId"_s, fileId}, {u"stream"_s, true}});
        const QString token = client.waitForResult(u"V2/VFS_HYDRATE_FILE"_s, id).value("token"_L1).toString();
        QVERIFY(!token.isEmpty());

        Client stream(_path);
        stream.send("VFS_STREAM:" + token.toUtf8());
        stream.readUntilDisconnected();
        QCOMPARE(client.waitForResult(u"V2/VFS_HYDRATE_FILE"_s, id).value("code"_L1).toString(), u"unavailable"_s);
    }
};

QTEST_GUILESS_MAIN(TestSocketApi)
#include "testsocketapi.moc"
