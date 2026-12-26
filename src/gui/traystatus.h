// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include "gui/opencloudguilib.h"
#include "libsync/syncresult.h"

#include <QObject>

namespace OCC {

/**
 * @brief The overall status shown by the tray icon
 * @ingroup gui
 *
 * Combines the state of all accounts and folders into one SyncResult and a tool tip,
 * and recomputes them whenever one of them changes.
 */
class OPENCLOUD_GUI_EXPORT TrayStatus : public QObject
{
    Q_OBJECT
public:
    explicit TrayStatus(QObject *parent = nullptr);

    const SyncResult &syncResult() const;
    QString toolTip() const;

public Q_SLOTS:
    void recompute();

Q_SIGNALS:
    void changed();

private:
    void update(const SyncResult &result, const QString &toolTip);

    SyncResult _syncResult;
    QString _toolTip;
};

}
