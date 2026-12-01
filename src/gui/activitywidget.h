// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Klaas Freitag <freitag@owncloud.com>

#pragma once

#include "account.h"

#include <QWidget>

class QTabWidget;

namespace OCC {
class ProtocolWidget;
class IssuesWidget;


/**
 * @brief The ActivitySettings class
 * @ingroup gui
 *
 * Implements a tab for the settings dialog, displaying the three activity
 * lists.
 */
class ActivitySettings : public QWidget
{
    Q_OBJECT
public:
    explicit ActivitySettings(QWidget *parent = nullptr);
    ~ActivitySettings() override;

public Q_SLOTS:
    void slotShowIssuesTab();

private:
    QTabWidget *_tab;

    ProtocolWidget *_protocolWidget;
    IssuesWidget *_issuesWidget;
};
}
