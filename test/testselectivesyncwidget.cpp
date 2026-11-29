/*
   This software is in the public domain, furnished "as is", without technical
   support, and with no warranty, express or implied, as to its usefulness for
   any purpose.
*/

#include "testutils/syncenginetestutils.h"
#include "testutils/testutils.h"

#include "libsync/common/utility.h"
#include "selectivesyncwidget.h"

#include <QLabel>
#include <QTreeWidget>
#include <QtTest>

using namespace OCC;

namespace {

QStringList childNames(const QTreeWidgetItem *item)
{
    QStringList names;
    for (int i = 0; i < item->childCount(); ++i) {
        names.append(item->child(i)->text(0));
    }
    return names;
}

QTreeWidgetItem *child(const QTreeWidgetItem *item, const QString &name)
{
    for (int i = 0; i < item->childCount(); ++i) {
        if (item->child(i)->text(0) == name) {
            return item->child(i);
        }
    }
    return nullptr;
}

/**
 * Remote layout:
 *   /             size 3500
 *   A/            size 1000
 *   A/sub/        size 300
 *   A/file
 *   B/            size 2000
 *   C/            size 0
 *   C/sub/
 *   vault/        a vault, must not be shown
 *   excluded~/    matches the default exclude list, must not be shown
 *   file
 */
void setupRemote(FakeFolder &fakeFolder)
{
    auto &remote = fakeFolder.remoteModifier();
    remote.mkdir(QStringLiteral("A"));
    remote.mkdir(QStringLiteral("A/sub"));
    remote.insert(QStringLiteral("A/file"));
    remote.mkdir(QStringLiteral("B"));
    remote.mkdir(QStringLiteral("C"));
    remote.mkdir(QStringLiteral("C/sub"));
    remote.mkdir(QStringLiteral("vault"));
    remote.mkdir(QStringLiteral("excluded~"));
    remote.insert(QStringLiteral("file"));

    auto setSize = [&remote](const QString &path, qint64 size) {
        remote.find(path)->extraDavProperties = QStringLiteral("<oc:size>%1</oc:size>").arg(size).toUtf8();
    };
    remote.extraDavProperties = QByteArrayLiteral("<oc:size>3500</oc:size>");
    setSize(QStringLiteral("A"), 1000);
    setSize(QStringLiteral("A/sub"), 300);
    setSize(QStringLiteral("B"), 2000);
    setSize(QStringLiteral("C"), 0);
    remote.find(QStringLiteral("vault"))->extraDavProperties = QByteArrayLiteral("<integrity-id xmlns=\"ocrclone\">abc</integrity-id>");
}

}

class TestSelectiveSyncWidget : public QObject
{
    Q_OBJECT

    struct Fixture
    {
        Fixture()
            : fakeFolder(FileInfo{})
        {
            setupRemote(fakeFolder);
            widget = std::make_unique<SelectiveSyncWidget>(fakeFolder.account());
            widget->setDavUrl(TestUtils::dummyDavUrl());
            tree = widget->findChild<QTreeWidget *>();
        }

        QTreeWidgetItem *root() const { return tree->topLevelItem(0); }

        FakeFolder fakeFolder;
        std::unique_ptr<SelectiveSyncWidget> widget;
        QTreeWidget *tree = nullptr;
    };

private Q_SLOTS:
    void initTestCase() { TestUtils::folderMan(); }

    void testListsTopLevelFolders()
    {
        Fixture f;
        QVERIFY(f.tree);
        f.widget->setFolderInfo(QStringLiteral("Personal"));
        QTRY_VERIFY(f.root());

        QCOMPARE(f.root()->text(0), QStringLiteral("Personal"));
        QCOMPARE(f.root()->checkState(0), Qt::Checked);
        QVERIFY(f.root()->isExpanded());
        // sorted, without files, vaults and excluded folders
        QCOMPARE(childNames(f.root()), (QStringList{QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C")}));

        auto *a = child(f.root(), QStringLiteral("A"));
        QCOMPARE(a->data(0, Qt::UserRole).toString(), QStringLiteral("A"));
        QCOMPARE(a->toolTip(0), QStringLiteral("A"));
        QCOMPARE(a->checkState(0), Qt::Checked);
        QCOMPARE(a->childIndicatorPolicy(), QTreeWidgetItem::ShowIndicator);

        // sizes
        QCOMPARE(a->data(1, Qt::UserRole).toLongLong(), 1000);
        QCOMPARE(a->text(1), Utility::octetsToString(1000));
        QCOMPARE(child(f.root(), QStringLiteral("B"))->data(1, Qt::UserRole).toLongLong(), 2000);
        QCOMPARE(child(f.root(), QStringLiteral("C"))->data(1, Qt::UserRole).toLongLong(), 0);

        QCOMPARE(f.widget->createBlackList(), QSet<QString>{});
        // fully checked: the size of the root folder as reported by the server
        QCOMPARE(f.widget->estimatedSize(), 3500);
    }

    void testExpandLoadsSubFolders()
    {
        Fixture f;
        f.widget->setFolderInfo(QStringLiteral("Personal"));
        QTRY_VERIFY(f.root());

        auto *a = child(f.root(), QStringLiteral("A"));
        a->setExpanded(true);
        QTRY_COMPARE(childNames(a), QStringList{QStringLiteral("sub")});
        auto *sub = child(a, QStringLiteral("sub"));
        QCOMPARE(sub->data(0, Qt::UserRole).toString(), QStringLiteral("A/sub"));
        QCOMPARE(sub->data(1, Qt::UserRole).toLongLong(), 300);
        QCOMPARE(sub->checkState(0), Qt::Checked);

        // a folder without sub folders loses its expansion indicator once it was listed
        sub->setExpanded(true);
        QTRY_COMPARE(sub->childIndicatorPolicy(), QTreeWidgetItem::DontShowIndicator);
        QCOMPARE(sub->childCount(), 0);
    }

    void testBlackList()
    {
        Fixture f;
        f.widget->setFolderInfo(QStringLiteral("Personal"));
        QTRY_VERIFY(f.root());

        child(f.root(), QStringLiteral("B"))->setCheckState(0, Qt::Unchecked);
        QCOMPARE(f.root()->checkState(0), Qt::PartiallyChecked);
        QCOMPARE(f.widget->createBlackList(), QSet<QString>{QStringLiteral("B/")});
        // partially checked: the sum of the checked folders
        QCOMPARE(f.widget->estimatedSize(), 1000 + 0);

        f.root()->setCheckState(0, Qt::Unchecked);
        QCOMPARE(f.widget->createBlackList(), (QSet<QString>{QStringLiteral("A/"), QStringLiteral("B/"), QStringLiteral("C/")}));
        QCOMPARE(f.widget->estimatedSize(), 0);
    }

    void testOldBlackList()
    {
        Fixture f;
        f.widget->setFolderInfo(QStringLiteral("Personal"), {QStringLiteral("B/"), QStringLiteral("A/sub/")});
        QTRY_VERIFY(f.root());

        QCOMPARE(f.root()->checkState(0), Qt::PartiallyChecked);
        QCOMPARE(child(f.root(), QStringLiteral("A"))->checkState(0), Qt::PartiallyChecked);
        QCOMPARE(child(f.root(), QStringLiteral("B"))->checkState(0), Qt::Unchecked);
        QCOMPARE(child(f.root(), QStringLiteral("C"))->checkState(0), Qt::Checked);

        auto *a = child(f.root(), QStringLiteral("A"));
        a->setExpanded(true);
        QTRY_VERIFY(child(a, QStringLiteral("sub")));
        QCOMPARE(child(a, QStringLiteral("sub"))->checkState(0), Qt::Unchecked);

        QCOMPARE(f.widget->createBlackList(), (QSet<QString>{QStringLiteral("B/"), QStringLiteral("A/sub/")}));
    }

    void testNoSubFolders()
    {
        FakeFolder fakeFolder(FileInfo{});
        fakeFolder.remoteModifier().insert(QStringLiteral("file"));
        SelectiveSyncWidget widget(fakeFolder.account());
        widget.setDavUrl(TestUtils::dummyDavUrl());
        widget.setFolderInfo(QStringLiteral("Personal"));
        auto *tree = widget.findChild<QTreeWidget *>();

        const auto hasNoSubFoldersLabel = [&widget] {
            const auto labels = widget.findChildren<QLabel *>();
            return std::any_of(labels.cbegin(), labels.cend(),
                [](const QLabel *label) { return label->text() == QStringLiteral("Currently there are no subfolders on the server."); });
        };
        QTRY_VERIFY(hasNoSubFoldersLabel());
        QCOMPARE(tree->topLevelItemCount(), 0);
    }
};

QTEST_MAIN(TestSelectiveSyncWidget)
#include "testselectivesyncwidget.moc"
