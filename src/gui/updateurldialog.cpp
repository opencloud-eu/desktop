// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Fabian Müller <fmueller@owncloud.com>

#include "updateurldialog.h"


namespace OCC {

UpdateUrlDialog::UpdateUrlDialog(const QString &title, const QString &content, const QUrl &oldUrl, const QUrl &newUrl, QWidget *parent)
    : OCQuickWidget(parent)
    , _oldUrl(oldUrl)
    , _newUrl(newUrl)
    , _content(content)
{
    setWindowTitle(title);
    setOCContext(QUrl(QStringLiteral("qrc:/qt/qml/eu/OpenCloud/gui/qml/UpdateUrlDialog.qml")), parent, this, QJSEngine::CppOwnership);
}

UpdateUrlDialog *UpdateUrlDialog::fromAccount(AccountPtr account, const QUrl &newUrl, QWidget *parent)
{
    auto *dialog = new UpdateUrlDialog(tr("Url update requested for %1").arg(account->displayNameWithHost()),
        tr("The URL for <b>%1</b> changed from:<br><b>%2</b> to:<br> <b>%3</b>.<br><br>Do you want to accept the new URL permanently?<br>"
           "This will cause an application restart.")
            .arg(account->displayNameWithHost(), account->url().toString(), newUrl.toString()),
        account->url(), newUrl, parent);
    dialog->_requiresRestart = true;
    Q_EMIT dialog->requiresRestartChanged();
    return dialog;
}
}
