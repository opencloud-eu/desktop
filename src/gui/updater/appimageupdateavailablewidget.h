// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2022 Fabian Müller <fmueller@owncloud.com>

#pragma once

#include <QDialog>
#include <QScopedPointer>
#include <QVersionNumber>

namespace Ui {
class AppImageUpdateAvailableWidgetUi;
}

namespace OCC {

/**
 * @brief Dialog shown when updates for the running AppImage are available
 * @ingroup gui
 */
class AppImageUpdateAvailableWidget : public QWidget
{
    Q_OBJECT
public:
    explicit AppImageUpdateAvailableWidget(const QVersionNumber &currentVersion, const QVersionNumber &newVersion, QWidget *parent = nullptr);

    ~AppImageUpdateAvailableWidget() override;

Q_SIGNALS:
    /**
     * Emitted when an update is explicitly skipped by the user.
     */
    void skipUpdateButtonClicked();

    /// Emitted when the cancel button is clicked.
    void rejected();

    /// Emitted when the ok button is clicked.
    void accepted();

private:
    ::Ui::AppImageUpdateAvailableWidgetUi *_ui;
};

}
