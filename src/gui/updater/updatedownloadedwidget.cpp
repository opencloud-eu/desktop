// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2023 Fabian Müller <fmueller@owncloud.com>

#include "updatedownloadedwidget.h"
#include "theme.h"
#include "ui_updatedownloadedwidget.h"

#include <QDialogButtonBox>
#include <QPushButton>

namespace OCC {

UpdateDownloadedWidget::UpdateDownloadedWidget(QWidget *parent, const QString &statusMessage)
    : QWidget(parent)
    , _ui(new ::Ui::UpdateDownloadedWidget)
{
    _ui->setupUi(this);

    _ui->iconLabel->setPixmap(Resources::JsonTheme::instance().applicationIcon().pixmap(128, 128));
    _ui->iconLabel->setText(QString());

    _ui->descriptionLabel->setText(statusMessage);

    connect(_ui->buttonBox, &QDialogButtonBox::rejected, this, &UpdateDownloadedWidget::reject);
    connect(_ui->buttonBox, &QDialogButtonBox::accepted, this, &UpdateDownloadedWidget::accept);

    const auto noButton = _ui->buttonBox->button(QDialogButtonBox::No);
    const auto yesButton = _ui->buttonBox->button(QDialogButtonBox::Yes);

    noButton->setText(tr("Restart later"));

    yesButton->setText(tr("Restart now"));
    yesButton->setDefault(true);
}

UpdateDownloadedWidget::~UpdateDownloadedWidget()
{
    delete _ui;
}

void UpdateDownloadedWidget::accept()
{
    Q_EMIT accepted();
    Q_EMIT finished();
}

void UpdateDownloadedWidget::reject()
{
    Q_EMIT finished();
}
} // OCC namespace
