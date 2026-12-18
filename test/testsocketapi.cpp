// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "testutils/syncenginetestutils.h"
#include "testutils/testutils.h"

#include "gui/accountstate.h"
#include "gui/folderman.h"
#include "gui/socketapi/socketapi.h"
#include "libsync/account.h"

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

    QLocalSocket &socket() { return _socket; }

private:
    QLocalSocket _socket;
    int _lastId = 0;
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

    void testMalformedMessages()
    {
        Client client(_path);
        client.send("V2/LIST_ACCOUNTS:{\"arguments\":{}}");
        QVERIFY(client.waitForLine("ERROR:").contains("without id"));
        client.send("V2/LIST_ACCOUNTS:{\"id\":1,\"arguments\":{}}");
        QVERIFY(client.waitForLine("ERROR:").contains("without id"));
        client.send("V2/LIST_ACCOUNTS:{not json");
        QVERIFY(!client.waitForLine("ERROR:").isEmpty());
        client.send("NOT_A_COMMAND:foo");
        QVERIFY(client.waitForLine("ERROR:").contains("not found"));

        auto reply = client.request(u"V2/NOT_A_COMMAND"_s, {});
        QVERIFY(!reply.value("error"_L1).toString().isEmpty());

        reply = client.request(u"V2/LIST_ACCOUNTS"_s, {});
        QVERIFY(reply.contains("accounts"_L1));
        QCOMPARE(client.socket().state(), QLocalSocket::ConnectedState);
    }
};

QTEST_GUILESS_MAIN(TestSocketApi)
#include "testsocketapi.moc"
