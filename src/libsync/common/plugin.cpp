// SPDX-License-Identifier: LGPL-2.1-or-later
// SPDX-FileCopyrightText: Dominik Schmidt <dschmidt@owncloud.com>

#include "plugin.h"

namespace OCC {

PluginFactory::~PluginFactory() = default;
bool PluginFactory::checkAvailability() const
{
    return true;
}

QString pluginFileName(const QString &type, const QString &name)
{
    return QStringLiteral("OpenCloud_%2_%3").arg(type, name);
}

}
