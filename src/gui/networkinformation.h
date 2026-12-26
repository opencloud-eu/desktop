// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Erik Verbruggen <erik@verbruggen.consulting>

#pragma once

#include "gui/opencloudguilib.h"

#include <QNetworkInformation>

namespace OCC {

/**
 * @brief Wrapper class for QNetworkInformation
 *
 * This class is used instead of QNetworkInformation so we do not need to check for an instance,
 * and to facilitate debugging by being able to force certain network states (i.e. captive portal).
 */
class OPENCLOUD_GUI_EXPORT NetworkInformation : public QObject
{
    Q_OBJECT

public:
    static NetworkInformation *instance();

    bool isMetered();

    /**
     * Whether the network state currently prevents syncing: behind a captive portal, or on a metered
     * connection while the user chose to pause syncing on metered connections.
     */
    bool isSyncPausedByNetwork();

    using Feature = QNetworkInformation::Feature;
    using Features = QNetworkInformation::Features;
    using Reachability = QNetworkInformation::Reachability;

    bool supports(Features features) const;

    bool isForcedCaptivePortal() const;
    void setForcedCaptivePortal(bool onoff);
    bool isBehindCaptivePortal() const;

    bool isForcedMetered() const;
    void setForcedMetered(bool onoff);

Q_SIGNALS:
    void isMeteredChanged(bool isMetered);
    void reachabilityChanged(OCC::NetworkInformation::Reachability reachability);
    void isBehindCaptivePortalChanged(bool state);

private Q_SLOTS:
    void slotIsBehindCaptivePortalChanged(bool state);

private:
    NetworkInformation();

    static NetworkInformation *_instance;

    bool _forcedCaptivePortal = false;

    bool _forcedMetered = false;
};

}
