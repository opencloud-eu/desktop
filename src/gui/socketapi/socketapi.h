// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Dominik Schmidt <dev@dominik-schmidt.de>

#pragma once

#include "gui/opencloudguilib.h"

#include "common/syncfilestatus.h"
#include "common/syncjournalfilerecord.h"
#include "libsync/accountfwd.h"
#include "syncfileitem.h"

#include <QLocalServer>
#include <QPointer>
#include <QTimer>

#include <memory>

class QUrl;
class QLocalSocket;

namespace OCC {

class SyncFileStatus;
class Folder;
class SocketListener;
class SocketApiJob;
class SocketApiJobV2;
class VfsAccount;
class VfsSpace;

Q_DECLARE_LOGGING_CATEGORY(lcSocketApi)

/**
 * @brief The SocketApi class
 * @ingroup gui
 */
class OPENCLOUD_GUI_EXPORT SocketApi : public QObject
{
    Q_OBJECT

public:
    struct MenuItem
    {
        QString id;
        QString text;
        bool enabled = true;
    };

    explicit SocketApi(QObject *parent = nullptr);
    ~SocketApi() override;

    void setSocketPath(const QString &socketPath);
    void startShellIntegration();

    static QStringList vfsItemActions(const AccountPtr &account, const SyncJournalFileRecord &record);

public Q_SLOTS:
    void registerAccount(const OCC::AccountPtr &a);
    void unregisterAccount(const OCC::AccountPtr &a);
    void slotUpdateFolderView(OCC::Folder *f);
    void slotUnregisterPath(OCC::Folder *f);
    void slotRegisterPath(OCC::Folder *f);
    void broadcastStatusPushMessage(const QString &systemPath, OCC::SyncFileStatus fileStatus);

private Q_SLOTS:
    void slotNewConnection();
    void slotReadSocket();

    static void copyUrlToClipboard(const QUrl &link);
    static void emailPrivateLink(const QUrl &link);
    static void openPrivateLink(const QUrl &link);

private:
    // Helper structure for getting information on a file
    // based on its local path - used for nearly all remote
    // actions.
    struct FileData
    {
        static FileData get(QStringView localFile);
        SyncFileStatus syncFileStatus() const;
        SyncJournalFileRecord journalRecord() const;
        FileData parentFolder() const;

        Folder *folder = nullptr;
        // Absolute path of the file locally. (May be a virtual file)
        QString localPath;
        // Relative path of the file locally, as in the DB. (May be a virtual file)
        QString folderRelativePath;

        bool isSyncFolder() const;

        bool isValid() const;
    };

    void broadcastMessage(const QString &msg, bool doWait = false);

    Q_INVOKABLE void command_RETRIEVE_FOLDER_STATUS(const QString &argument, OCC::SocketListener *listener);
    Q_INVOKABLE void command_RETRIEVE_FILE_STATUS(const QString &argument, OCC::SocketListener *listener);

    Q_INVOKABLE void command_VERSION(const QString &argument, OCC::SocketListener *listener);

    Q_INVOKABLE void command_SHARE_MENU_TITLE(const QString &argument, OCC::SocketListener *listener);

    // The context menu actions
    Q_INVOKABLE void command_SHARE(const QString &localFile, OCC::SocketListener *listener);
    Q_INVOKABLE void command_COPY_PRIVATE_LINK(const QString &localFile, OCC::SocketListener *listener);
    Q_INVOKABLE void command_EMAIL_PRIVATE_LINK(const QString &localFile, OCC::SocketListener *listener);
    Q_INVOKABLE void command_OPEN_PRIVATE_LINK(const QString &localFile, OCC::SocketListener *listener);
    Q_INVOKABLE void command_OPEN_PRIVATE_LINK_VERSIONS(const QString &localFile, OCC::SocketListener *listener);
    Q_INVOKABLE void command_MAKE_AVAILABLE_LOCALLY(const QString &filesArg, OCC::SocketListener *listener);
    Q_INVOKABLE void command_MAKE_ONLINE_ONLY(const QString &filesArg, OCC::SocketListener *listener);
    Q_INVOKABLE void command_DELETE_ITEM(const QString &localFile, OCC::SocketListener *listener);
    Q_INVOKABLE void command_MOVE_ITEM(const QString &localFile, OCC::SocketListener *listener);

    Q_INVOKABLE void command_OPEN_APP_LINK(const QString &localFile, OCC::SocketListener *listener);
    // External sync
    Q_INVOKABLE void command_V2_LIST_ACCOUNTS(const QSharedPointer<OCC::SocketApiJobV2> &job) const;

    Q_INVOKABLE void command_V2_HYDRATE_FILE(const QSharedPointer<OCC::SocketApiJobV2> &job) const;

    Q_INVOKABLE void command_V2_VFS_HELLO(const QSharedPointer<SocketApiJobV2> &job) const;
    Q_INVOKABLE void command_V2_VFS_GET_ITEM(const QSharedPointer<SocketApiJobV2> &job) const;
    Q_INVOKABLE void command_V2_VFS_LIST_ITEMS(const QSharedPointer<SocketApiJobV2> &job) const;
    Q_INVOKABLE void command_V2_VFS_GET_CHANGES(const QSharedPointer<SocketApiJobV2> &job) const;
    Q_INVOKABLE void command_V2_VFS_LOCAL_CHANGE(const QSharedPointer<SocketApiJobV2> &job) const;
    Q_INVOKABLE void command_V2_VFS_HYDRATE_FILE(const QSharedPointer<SocketApiJobV2> &job);
    Q_INVOKABLE void command_V2_VFS_GET_ACTIONS(const QSharedPointer<SocketApiJobV2> &job) const;
    Q_INVOKABLE void command_V2_VFS_RUN_ACTION(const QSharedPointer<SocketApiJobV2> &job);

    VfsAccount *vfsAccountForJob(const QSharedPointer<SocketApiJobV2> &job) const;
    QStringList localPathsForVfsItems(VfsAccount *account, const QJsonArray &items) const;
    void handleStreamConnection(QLocalSocket *socket, const QString &token);

    // Sends the id and the client icon as PNG image (base64 encoded) in Json key "png"
    // e.g. { "id" : "1", "arguments" : { "png" : "hswehs343dj8..." } } or an error message in key "error"
    //
    // Argument is a SocketApiJobV2 job which contains an id and the required icon size in Json format
    // e.g. { "id" : "1", "arguments" : { "size" : 16 } }
    Q_INVOKABLE void command_V2_GET_CLIENT_ICON(const QSharedPointer<OCC::SocketApiJobV2> &job) const;

    // Fetch the private link and call targetFun
    void fetchPrivateLinkUrlHelper(const QString &localFile, const std::function<void(const QUrl &url)> &targetFun);

    /** Sends translated/branded strings that may be useful to the integration */
    Q_INVOKABLE void command_GET_STRINGS(const QString &argument, OCC::SocketListener *listener);

    QList<MenuItem> sharingMenuItems(const FileData &fileData) const;
    QList<MenuItem> menuItems(const QList<QStringView> &files) const;

    /** Send the list of menu item. (added in version 1.1)
     * argument is a list of files for which the menu should be shown, separated by '\x1e'
     * Reply with  GET_MENU_ITEMS:BEGIN
     * followed by several MENU_ITEM:[Action]:[flag]:[Text]
     * If flag contains 'd', the menu should be disabled
     * and ends with GET_MENU_ITEMS:END
     */
    Q_INVOKABLE void command_GET_MENU_ITEMS(const QString &argument, OCC::SocketListener *listener);

    QString buildRegisterPathMessage(const QString &path);

    QString _socketPath;
    QSet<Folder *> _registeredFolders;
    QSet<AccountPtr> _registeredAccounts;
    QMap<QLocalSocket *, QSharedPointer<SocketListener>> _listeners;
    QLocalServer _localServer;

    struct PendingStream
    {
        QSharedPointer<SocketApiJobV2> job;
        QPointer<VfsSpace> space;
        QByteArray fileId;
        std::shared_ptr<QTimer> expiry;
    };
    QHash<QString, PendingStream> _pendingStreams;
};
}
