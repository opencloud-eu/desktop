// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once
#include "gui/qmlutils.h"

#include "libsync/account.h"
#include "libsync/graphapi/space.h"

#include <QSortFilterProxyModel>
#include <QWidget>

namespace Ui {
class SpacesBrowser;
}

namespace OCC::Spaces {
class SpacesModel;

class SpacesBrowser : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(QSortFilterProxyModel *model MEMBER _sortModel READ model CONSTANT)
    Q_PROPERTY(OCC::GraphApi::Space *currentSpace MEMBER _currentSpace READ currentSpace NOTIFY currentSpaceChanged)
    QML_ELEMENT
    QML_UNCREATABLE("C++ only")
    OC_DECLARE_WIDGET_FOCUS
public:
    explicit SpacesBrowser(QWidget *parent = nullptr);
    ~SpacesBrowser();

    void setAccount(OCC::AccountPtr acc);

    GraphApi::Space *currentSpace();

    QSortFilterProxyModel *model();

Q_SIGNALS:
    void currentSpaceChanged(OCC::GraphApi::Space *space);

private:
    ::Ui::SpacesBrowser *ui;

    OCC::AccountPtr _acc;
    SpacesModel *_model;
    QSortFilterProxyModel *_sortModel;
    GraphApi::Space *_currentSpace = nullptr;
};

}
