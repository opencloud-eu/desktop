// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#pragma once

#include "gui/opencloudguilib.h"

#include <QSet>
#include <QString>

namespace OCC {

namespace Translations {

    /**
    * @return translation files' filename prefix
    */
    OPENCLOUD_GUI_EXPORT const QString translationsFilePrefix();

    /**
    * @returntranslation files' filename suffix
    */
    OPENCLOUD_GUI_EXPORT const QString translationsFileSuffix();

    /**
     * @return path to translation files
     */
    OPENCLOUD_GUI_EXPORT QString translationsDirectoryPath();

    /**
     * @return list of locales for which translations are available
     */
    OPENCLOUD_GUI_EXPORT QSet<QString> listAvailableTranslations();

} // namespace Translations

} // namespace OCC
