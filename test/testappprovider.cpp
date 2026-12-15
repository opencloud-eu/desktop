// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include <QTest>

#include "libsync/appprovider.h"
#include "testutils/testutils.h"

#include <QJsonArray>
#include <QJsonObject>

using namespace OCC;
using namespace Qt::StringLiterals;

class TestAppProvider : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testMatchesByExtensionOnly()
    {
        const AppProvider provider(QJsonObject{{u"mime-types"_s,
            QJsonArray{QJsonObject{{u"mime_type"_s, u"application/pdf"_s}, {u"extension"_s, u"pdf"_s}, {u"default_application"_s, u"Viewer"_s}}}}});

        auto dir = TestUtils::createTempDir();
        const auto write = [&dir](const QString &name, const QByteArray &content) {
            QFile file(dir.filePath(name));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write(content);
        };
        write(u"document.pdf"_s, "plain text");
        write(u"document"_s, "%PDF-1.7\n");

        QCOMPARE(provider.app(dir.filePath(u"document.pdf"_s)).defaultApplication, u"Viewer"_s);
        QVERIFY(provider.app(dir.filePath(u"document"_s)).defaultApplication.isEmpty());
    }
};

QTEST_GUILESS_MAIN(TestAppProvider)
#include "testappprovider.moc"
