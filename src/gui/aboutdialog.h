// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#ifndef ABOUTDIALOG_H
#define ABOUTDIALOG_H

#include <QDialog>


namespace OCC {

namespace Ui {
    class AboutDialog;
}

class AboutDialog : public QDialog
{
    Q_OBJECT

public:
    explicit AboutDialog(QWidget *parent = nullptr);
    ~AboutDialog();

private:
    void openBrowser(const QString &s);
    void openBrowserFromUrl(const QUrl &s);
    void setupUpdaterWidget();

private Q_SLOTS:
    void slotUpdateChannelChanged(int index);

private:
    Ui::AboutDialog *ui;
};

}
#endif // ABOUTDIALOG_H
