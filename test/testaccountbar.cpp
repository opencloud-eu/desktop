/*
 * This software is in the public domain, furnished "as is", without technical
 * support, and with no warranty, express or implied, as to its usefulness for
 * any purpose.
 */

#include "gui/settingsdialog.h"
#include "testutils/testutils.h"

#include <QApplication>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWidget>
#include <QTemporaryFile>
#include <QtTest>

using namespace OCC;

namespace {
QList<QQuickItem *> accountButtons(QQuickItem *root)
{
    QList<QQuickItem *> buttons;
    const auto items = root->findChildren<QQuickItem *>();
    for (auto *item : items) {
        if (QString::fromUtf8(item->metaObject()->className()).startsWith(QLatin1String("AccountButton"))) {
            buttons.append(item);
        }
    }
    return buttons;
}

QQuickItem *labelOf(QQuickItem *button)
{
    auto *content = button->property("contentItem").value<QQuickItem *>();
    const auto children = content->childItems();
    for (auto *child : children) {
        if (child->property("text").toString() == button->property("text").toString()) {
            return child;
        }
    }
    return nullptr;
}
}

class TestAccountBar : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // the style used on Windows, it has less padding in the bar than the macOS style
        QQuickStyle::setStyle(QStringLiteral("Fusion"));
    }

    void testLabelsFitInsideTheButtons()
    {
        TestUtils::folderMan();

        SettingsDialog dialog;
        // the bar must not depend on the screen size, e.g. a laptop with 150% scaling
        dialog.resize(dialog.minimumSize());
        dialog.show();
        QVERIFY(QTest::qWaitForWindowExposed(&dialog));

        auto *widget = dialog.findChild<QQuickWidget *>(QStringLiteral("quickWidget"));
        QVERIFY(widget);
        QVERIFY(widget->rootObject());
        QTRY_VERIFY(!accountButtons(widget->rootObject()).isEmpty());

        for (auto *button : accountButtons(widget->rootObject())) {
            auto *label = labelOf(button);
            QVERIFY2(label, qPrintable(button->property("text").toString()));
            const qreal textBottom = label->mapToItem(button, QPointF(0, label->property("contentHeight").toReal())).y();
            const qreal contentBottom = button->height() - button->property("bottomPadding").toReal();
            qDebug() << button->property("text").toString() << "text bottom" << textBottom << "content bottom" << contentBottom << "bar height"
                     << widget->height();
            QVERIFY2(textBottom <= contentBottom,
                qPrintable(QStringLiteral("text of \"%1\" ends at %2, below the content area ending at %3 (bar height %4)")
                        .arg(button->property("text").toString())
                        .arg(textBottom)
                        .arg(contentBottom)
                        .arg(widget->height())));
        }
    }
};

int main(int argc, char *argv[])
{
    // the logical screen of a 1920x1080 laptop with 150% scaling, a common setup on Windows
    QTemporaryFile screenConfig;
    if (!screenConfig.open()) {
        return 1;
    }
    screenConfig.write(R"({ "screens": [ { "name": "laptop", "x": 0, "y": 0, "width": 1280, "height": 720, "logicalDpi": 96 } ] })");
    screenConfig.flush();
    qputenv("QT_QPA_PLATFORM", QStringLiteral("offscreen:configfile=%1").arg(screenConfig.fileName()).toUtf8());

    QApplication app(argc, argv);
    TestAccountBar test;
    return QTest::qExec(&test, argc, argv);
}

#include "testaccountbar.moc"
