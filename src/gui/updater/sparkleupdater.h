// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Daniel Molkentin <danimo@owncloud.com>

#ifndef SPARKLEUPDATER_H
#define SPARKLEUPDATER_H

#include "updater/updater.h"

#include <QObject>

namespace OCC {

class SparkleUpdater : public Updater
{
    Q_OBJECT
public:
    SparkleUpdater(const QUrl &appCastUrl);
    ~SparkleUpdater() override;

    void setUpdateUrl(const QUrl &url);

    // unused in this updater
    void checkForUpdate() override;
    void backgroundCheckForUpdate() override;

    QString statusString();

private:
    class Private;
    Private *d;
};

} // namespace OCC

#endif // SPARKLEUPDATER_H
