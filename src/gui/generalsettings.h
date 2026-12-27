// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Daniel Molkentin <danimo@owncloud.com>

#ifndef MIRALL_GENERALSETTINGS_H
#define MIRALL_GENERALSETTINGS_H

#include "libsync/notificationchannel.h"
#include "qmlutils.h"

#include <QWidget>

namespace OCC {
namespace Ui {
    class GeneralSettings;
}

class LanguagePair
{
    Q_GADGET
    Q_PROPERTY(QString displayName MEMBER displayName CONSTANT)
    Q_PROPERTY(QString languageId MEMBER languageId CONSTANT)
    QML_VALUE_TYPE(languagePair)

public:
    QString displayName;
    QString languageId;
};

/**
 * @brief The GeneralSettings class
 * @ingroup gui
 */
class GeneralSettings : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(bool themeHasCrashReporter READ themeHasCrashReporter CONSTANT)
    Q_PROPERTY(bool crashReporter READ crashReporter WRITE setCrashReporter NOTIFY crashReporterChanged)
    Q_PROPERTY(bool moveToTrash READ moveToTrash WRITE setMoveToTrash NOTIFY moveToTrashChanged)
    Q_PROPERTY(QString language READ language WRITE setLanguage NOTIFY languageChanged)
    Q_PROPERTY(QList<LanguagePair> allLanguages READ allLanguages CONSTANT)
    Q_PROPERTY(bool supportsMetered READ supportsMetered CONSTANT)
    Q_PROPERTY(int useDownloadLimit READ useDownloadLimit WRITE setUseDownloadLimit NOTIFY useDownloadLimitChanged)
    Q_PROPERTY(int downloadLimit READ downloadLimit WRITE setDownloadLimit NOTIFY downloadLimitChanged)
    Q_PROPERTY(int useUploadLimit READ useUploadLimit WRITE setUseUploadLimit NOTIFY useUploadLimitChanged)
    Q_PROPERTY(int uploadLimit READ uploadLimit WRITE setUploadLimit NOTIFY uploadLimitChanged)
    Q_PROPERTY(bool pauseSyncWhenMetered READ pauseSyncWhenMetered WRITE setPauseSyncWhenMetered NOTIFY pauseSyncWhenMeteredChanged)
    Q_PROPERTY(QList<bool> notificationChannels READ notificationChannels WRITE setNotificationChannels NOTIFY notificationChannelsChanged)
    OC_DECLARE_WIDGET_FOCUS
    QML_ELEMENT
    QML_UNCREATABLE("C++ only")

public:
    explicit GeneralSettings(QWidget *parent = nullptr);
    ~GeneralSettings() override;

    bool themeHasCrashReporter() const;
    bool crashReporter() const;
    void setCrashReporter(bool enabled);
    bool moveToTrash() const;
    void setMoveToTrash(bool enabled);
    QString language() const;
    void setLanguage(QString lang);
    const QList<LanguagePair> &allLanguages() const;
    bool supportsMetered() const;
    int useDownloadLimit() const;
    void setUseDownloadLimit(int use);
    int downloadLimit() const;
    void setDownloadLimit(int limit);
    int useUploadLimit() const;
    void setUseUploadLimit(int use);
    int uploadLimit() const;
    void setUploadLimit(int limit);
    bool pauseSyncWhenMetered() const;
    void setPauseSyncWhenMetered(bool pause);
    QList<bool> notificationChannels() const;
    void setNotificationChannels(const QList<bool> &channels);

Q_SIGNALS:
    void crashReporterChanged();
    void moveToTrashChanged();
    void languageChanged();
    void useDownloadLimitChanged();
    void downloadLimitChanged();
    void useUploadLimitChanged();
    void uploadLimitChanged();
    void pauseSyncWhenMeteredChanged();
    void notificationChannelsChanged();

    void syncOptionsChanged();

public Q_SLOTS:
    void slotIgnoreFilesEditor();
    void slotLogBrowser();
    void slotAboutButton();

private:
    Ui::GeneralSettings *_ui;
    QList<LanguagePair> _allLanguages;
};


} // namespace OCC
#endif // MIRALL_GENERALSETTINGS_H
