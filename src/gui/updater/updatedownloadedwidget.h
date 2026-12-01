// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2023 Fabian Müller <fmueller@owncloud.com>

#pragma once

#include <QScopedPointer>
#include <QWidget>

namespace Ui {
class UpdateDownloadedWidget;
}

namespace OCC {

class UpdateDownloadedWidget : public QWidget
{
    Q_OBJECT

public:
    explicit UpdateDownloadedWidget(QWidget *parent, const QString &statusMessage);
    ~UpdateDownloadedWidget();

public Q_SLOTS:
    void accept();
    void reject();

Q_SIGNALS:
    void accepted();
    void finished();

private:
    ::Ui::UpdateDownloadedWidget *_ui;
};

}
