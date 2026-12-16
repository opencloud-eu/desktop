// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Duncan Mac-Vicar P. <duncan@kde.org>

#pragma once

#include "gui/opencloudguilib.h"
#include "gui/updatenotifier.h"

#include "common/asserts.h"
#include "libsync/accountfwd.h"

#include <QPointer>
#include <QSystemTrayIcon>

namespace CrashReporter {
class Handler;
}

namespace OCC {

class SettingsDialog;
class AboutDialog;
class Systray;
class NotificationManager;

class OPENCLOUD_GUI_EXPORT Application : public QObject
{
    Q_OBJECT
public:
    static std::unique_ptr<Application> createInstance(const QString &displayLanguage, bool debugMode);
    ~Application();

    bool debugMode();

    QString displayLanguage() const;

    AccountStatePtr addNewAccount(AccountPtr newAccount);

    void showSettings();

    SettingsDialog *settingsDialog() const;

    void showAbout();

    NotificationManager *notificationManager() const;

    void runNewAccountWizard();

    QSystemTrayIcon *systemTrayIcon() const;

    UpdateNotifier *updateNotifier() const;

protected Q_SLOTS:
    void slotCleanup();
    void slotAccountStateAdded(OCC::AccountStatePtr accountState) const;

private:
    explicit Application(const QString &displayLanguage, bool debugMode);

    const bool _debugMode = false;
    SettingsDialog *_settingsDialog = nullptr;

    QString _displayLanguage;
    Systray *_systray;

    UpdateNotifier *_updateNotifier;

    NotificationManager *_notificationManager = nullptr;

    // keeping a pointer on those dialogs allows us to make sure they will be shown only once
    QPointer<AboutDialog> _aboutDialog;

    static Application *_instance;
    friend Application *ocApp();
    friend bool isOcApp();
};
/**
 *
 * @return whether the Application singleton is available, this must always be true unless we are a unit test...
 */
inline bool isOcApp()
{
    return Application::_instance;
}

inline Application *ocApp()
{
    Q_ASSERT(isOcApp());
    return Application::_instance;
}

} // namespace OCC
