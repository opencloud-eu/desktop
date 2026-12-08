// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2023 Fabian Müller <fmueller@owncloud.com>

#pragma once

#include <QScopedPointer>
#include <QWidget>

namespace Ui {
class Ui_NewVersionAvailableWidget;
}

namespace OCC {

class NewVersionAvailableWidget : public QWidget
{
    Q_OBJECT

public:
    explicit NewVersionAvailableWidget(QWidget *parent, const QString &statusMessage);
    ~NewVersionAvailableWidget();

private Q_SLOTS:
    void skipVersion();
    void notNow();
    void getUpdate();

Q_SIGNALS:
    void versionSkipped();
    void noUpdateNow();
    void updateNow();
    void finished();

private:
    ::Ui::Ui_NewVersionAvailableWidget *_ui;
};

}
