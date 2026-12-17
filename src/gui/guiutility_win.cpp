// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Erik Verbruggen <erik@verbruggen.consulting>

#include "guiutility.h"

// windows.h mus be included before appmodel.h
#include <windows.h>

#include <appmodel.h>

namespace OCC {

bool Utility::prepareSocketApiDirectory(const QString &)
{
    return true;
}

QString Utility::socketApiSocketPath()
{
    return QStringLiteral(R"(\\.\pipe\OpenCloud-%1)").arg(qEnvironmentVariable("USERNAME"));
}

bool Utility::isInstalledByStore()
{
    uint32_t length = 0;
    return GetCurrentPackageFamilyName(&length, nullptr) != APPMODEL_ERROR_NO_PACKAGE;
}

} // namespace OCC
