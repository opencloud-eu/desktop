// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Daniel Molkentin <danimo@owncloud.com>
// SPDX-FileCopyrightText: Erik Verbruggen <erik@verbruggen.consulting>

#include "guiutility.h"

#include "resources/jsontheme.h"

namespace OCC {

QString Utility::socketApiSocketPath()
{
    return QStringLiteral("%1.socketApi").arg(Resources::JsonTheme::instance().organizationDomain());
}

bool Utility::isInstalledByStore()
{
    return false;
}

} // namespace OCC
