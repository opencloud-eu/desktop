// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Erik Verbruggen <erik@verbruggen.consulting>

#include "guiutility.h"
#include "theme.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace OCC {

bool Utility::prepareSocketApiDirectory(const QString &socketPath)
{
    const QDir dir = QFileInfo(socketPath).dir();
    if (dir.exists()) {
        return true;
    }
    if (!dir.mkpath(QStringLiteral("."))) {
        return false;
    }
    return QFile::setPermissions(dir.path(), QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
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
