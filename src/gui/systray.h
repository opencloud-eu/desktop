// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Cédric Bellegarde <gnumdk@gmail.com>

#pragma once

#include "libsync/accountfwd.h"
#include "theme.h"

#include <QSystemTrayIcon>

class QIcon;

namespace OCC {
/**
 * @brief The Systray class
 * @ingroup gui
 */
class Systray : public QSystemTrayIcon
{
    Q_OBJECT

public:
    Systray(QObject *parent = nullptr);

    void setToolTip(const QString &tip);


private:
    void slotTrayMessageIfServerUnsupported(Account *account);

    void slotComputeOverallSyncStatus();

    void computeContextMenu();
};

} // namespace OCC
