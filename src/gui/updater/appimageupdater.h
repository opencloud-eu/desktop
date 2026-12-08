// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2022 Fabian Müller <fmueller@owncloud.com>

#pragma once

#include <QObject>
#include <QString>

#include <updater/ocupdater.h>

namespace OCC {

/**
 * @brief AppImage Updater using AppImageUpdate
 * @ingroup gui
 */
class AppImageUpdater : public OCUpdater
{
    Q_OBJECT

public:
    explicit AppImageUpdater(const QUrl &url);
    void backgroundCheckForUpdate() override;

private:
    void versionInfoArrived(const UpdateInfo &succeeded) override;
};

} // namespace OCC
