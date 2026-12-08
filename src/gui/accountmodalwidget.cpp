// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#include "accountmodalwidget.h"
#include "ui_accountmodalwidget.h"

#include "gui/qmlutils.h"

namespace OCC {

AccountModalWidget::AccountModalWidget(const QString &title, QWidget *widget, QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::AccountModalWidget)
{
    ui->setupUi(this);
    ui->groupBox->setTitle(title);
    ui->groupBox->layout()->addWidget(widget);

    connect(ui->buttonBox, &QDialogButtonBox::accepted, this, &AccountModalWidget::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, this, &AccountModalWidget::reject);
}


AccountModalWidget::AccountModalWidget(const QString &title, const QUrl &qmlSource, QObject *qmlContext, QWidget *parent)
    : AccountModalWidget(
          title,
          [&] {
              auto *out = new QmlUtils::OCQuickWidget;
              out->setOCContext(qmlSource, parent, qmlContext, QJSEngine::JavaScriptOwnership);
              return out;
          }(),
          parent)
{
}
void AccountModalWidget::setStandardButtons(QDialogButtonBox::StandardButtons buttons)
{
    ui->buttonBox->setStandardButtons(buttons);
}

QPushButton *AccountModalWidget::addButton(const QString &text, QDialogButtonBox::ButtonRole role)
{
    return ui->buttonBox->addButton(text, role);
}

void AccountModalWidget::accept()
{
    Q_EMIT accepted();
    Q_EMIT finished(Result::Accepted);
}

void AccountModalWidget::reject()
{
    Q_EMIT rejected();
    Q_EMIT finished(Result::Rejected);
}

} // OCC
