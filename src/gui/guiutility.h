// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Christian Kamm <mail@ckamm.de>

#pragma once

#include "gui/opencloudguilib.h"

#include "common/pinstate.h"

#include <QLoggingCategory>
#include <QString>
#include <QUrl>
#include <QWidget>

namespace OCC {

Q_DECLARE_LOGGING_CATEGORY(lcGuiUtility)

namespace Utility {

    /** Open a URL in the browser.
     *
     * If launching the browser fails, display a message.
     */
    bool openBrowser(const QUrl &url, QWidget *errorWidgetParent);

    /** Start composing a new email message.
     *
     * If launching the email program fails, display a message.
     */
    bool openEmailComposer(const QString &subject, const QString &body,
        QWidget *errorWidgetParent);

    /** Translated text for "making items always available locally" */
    QString vfsPinActionText();

    /** Translated text for "free up local space" (and unpinning the item) */
    QString vfsFreeSpaceActionText();

    bool prepareSocketApiDirectory(const QString &socketPath);

    QString socketApiSocketPath();

    bool isInstalledByStore();
} // namespace Utility
} // namespace OCC
