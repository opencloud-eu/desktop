// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#include "csync.h"

#include <QMetaEnum>

QDebug operator<<(QDebug debug, const SyncInstructions &enumValue)
{
    static const QMetaEnum me = QMetaEnum::fromType<SyncInstruction>();
    QDebugStateSaver saver(debug);
    debug.nospace().noquote() << me.enumName() << u"(" << me.valueToKeys(enumValue) << u")";
    return debug;
}
