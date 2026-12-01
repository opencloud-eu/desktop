// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2023 Erik Verbruggen <erik@verbruggen.consulting>

#include "newversionavailablewidget.h"
#include "theme.h"
#include "ui_newversionavailablewidget.h"

#include <QDialogButtonBox>
#include <QPushButton>

namespace OCC {

NewVersionAvailableWidget::NewVersionAvailableWidget(QWidget *parent, const QString &statusMessage)
    : QWidget(parent)
    , _ui(new ::Ui::Ui_NewVersionAvailableWidget)
{
    _ui->setupUi(this);

    _ui->icon->setPixmap(Resources::JsonTheme::instance().applicationIcon().pixmap(128, 128));
    _ui->label->setText(statusMessage);

    QPushButton *skipButton = _ui->buttonBox->addButton(tr("Skip this version"), QDialogButtonBox::ResetRole);
    QPushButton *getUpdateButton = _ui->buttonBox->addButton(tr("Get update"), QDialogButtonBox::AcceptRole);
    QPushButton *rejectButton = _ui->buttonBox->addButton(tr("Skip this time"), QDialogButtonBox::AcceptRole);

    connect(skipButton, &QAbstractButton::clicked, this, &NewVersionAvailableWidget::skipVersion);
    connect(rejectButton, &QAbstractButton::clicked, this, &NewVersionAvailableWidget::notNow);
    connect(getUpdateButton, &QAbstractButton::clicked, this, &NewVersionAvailableWidget::getUpdate);
}

NewVersionAvailableWidget::~NewVersionAvailableWidget()
{
    delete _ui;
}

void NewVersionAvailableWidget::skipVersion()
{
    Q_EMIT versionSkipped();
    Q_EMIT finished();
}

void NewVersionAvailableWidget::notNow()
{
    Q_EMIT noUpdateNow();
    Q_EMIT finished();
}

void NewVersionAvailableWidget::getUpdate()
{
    Q_EMIT updateNow();
    Q_EMIT finished();
}

} // OCC namespace
