/*
   This software is in the public domain, furnished "as is", without technical
   support, and with no warranty, express or implied, as to its usefulness for
   any purpose.
*/

#include "testutils/testutils.h"

#include "ignorelisteditor.h"

#include <QLabel>
#include <QtTest>

using namespace OCC;

class TestIgnoreListEditor : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // https://github.com/opencloud-eu/desktop/issues/1164
    void testDescriptionIsNotClipped()
    {
        IgnoreListEditor editor;
        auto *label = editor.findChild<QLabel *>(QStringLiteral("descriptionLabel"));
        QVERIFY(label);

        // a translation that is considerably longer than the English text, like the German one
        label->setText(label->text() + QLatin1Char(' ') + label->text());

        editor.show();
        QVERIFY(QTest::qWaitForWindowExposed(&editor));

        // make the label narrower than its preferred width, so the text needs more lines than its size hint assumes
        editor.resize(label->sizeHint().width() / 2, editor.height());
        QTRY_COMPARE(label->width() < label->sizeHint().width(), true);

        QVERIFY(label->wordWrap());
        QCOMPARE_GE(label->height(), label->heightForWidth(label->width()));
    }
};

QTEST_MAIN(TestIgnoreListEditor)
#include "testignorelisteditor.moc"
