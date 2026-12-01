// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Erik Verbruggen <erik@verbruggen.consulting>

#include "guiutility.h"
#include "theme.h"

#include <QStandardPaths>

namespace OCC {

void Utility::startShellIntegration()
{
}

QString Utility::socketApiSocketPath()
{
    return QStringLiteral("%1/OpenCloud/socket").arg(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation));
}

bool Utility::isInstalledByStore()
{
    return false;
}

} // namespace OCC
