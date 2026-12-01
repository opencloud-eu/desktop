// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Olivier Goffart <ogoffart@woboq.com>

#pragma once

#include <QString>

namespace OCC {
/**
 * @brief Open the file manager with the specified file pre-selected
 * @ingroup gui
 */
void showInFileManager(const QString &localPath);
}
