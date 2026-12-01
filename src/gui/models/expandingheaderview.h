// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include <QHeaderView>

namespace OCC {

class ExpandingHeaderView : public QHeaderView
{
    Q_OBJECT
public:
    ExpandingHeaderView(const QString &objectName, QWidget *parent = nullptr);
    ~ExpandingHeaderView();

    int expandingColumn() const;
    void setExpandingColumn(int newExpandingColumn);

    void resizeColumns(bool reset = false);
    void addResetActionToMenu(QMenu *menu);

    bool resizeToContent() const;
    void setResizeToContent(bool newResizeToContent);

protected:
    void resizeEvent(QResizeEvent *event) override;


private:
    bool _requiresReset = false;
    bool _resizeToContent = false;
    int _expandingColumn = 0;
};

}
