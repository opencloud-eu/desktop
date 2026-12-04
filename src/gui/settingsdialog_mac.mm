// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#include "settingsdialog_mac.h"
#include "common/utility.h"

#import <AppKit/AppKit.h>
#include <QDebug>

void setActivationPolicy(ActivationPolicy policy)
{
    NSApplicationActivationPolicy mode = NSApplicationActivationPolicyRegular;
    switch (policy) {
    case ActivationPolicy::Regular:
        mode = NSApplicationActivationPolicyRegular;
        break;
    case ActivationPolicy::Accessory:
        mode = NSApplicationActivationPolicyAccessory;
        break;
    case ActivationPolicy::Prohibited:
        mode = NSApplicationActivationPolicyProhibited;
        break;
    }

    if (mode != NSApp.activationPolicy) {
        if (![NSApp setActivationPolicy:mode]) {
            qWarning() << "setActivationPolicy" << static_cast<int>(policy) << "failed";
        }
    }
}
