// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Dominik Schmidt <dev@dominik-schmidt.de>
// SPDX-FileCopyrightText: Klaas Freitag <freitag@owncloud.com>
// SPDX-FileCopyrightText: Roeland Jago Douma <roeland@famdouma.nl>

#include "socketapi.h"
#include "scheduling/syncscheduler.h"
#include "socketapi_p.h"

#include "gui/commonstrings.h"

#include "accountmanager.h"
#include "common/asserts.h"
#include "common/syncjournalfilerecord.h"
#include "common/version.h"
#include "filesystem.h"
#include "folder.h"
#include "folderman.h"
#include "guiutility.h"
#include "resources/jsontheme.h"
#include "syncengine.h"
#include "syncfileitem.h"
#include "theme.h"
#include "vfs/hydrationjob.h"
#include "vfs/vfsaccount.h"

#include <QApplication>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLocalSocket>
#include <QMessageBox>
#include <QMetaMethod>
#include <QMetaObject>
#include <QMimeDatabase>
#include <QScopedPointer>
#include <QUrl>
#include <array>


#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QWidget>
#include <QBuffer>

#include <QClipboard>

using namespace Qt::Literals::StringLiterals;

// This is the version that is returned when the client asks for the VERSION.
// The first number should be changed if there is an incompatible change that breaks old clients.
// The second number should be changed when there are new features.
#define MIRALL_SOCKET_API_VERSION "1.1"

namespace {

const auto vfsActionIds = std::to_array<QLatin1String>({QLatin1String("OPEN_APP_LINK"), QLatin1String("SHARE"), QLatin1String("COPY_PRIVATE_LINK"),
    QLatin1String("OPEN_PRIVATE_LINK"), QLatin1String("OPEN_PRIVATE_LINK_VERSIONS")});

bool isVfsAction(const QString &id)
{
    return std::find(vfsActionIds.cbegin(), vfsActionIds.cend(), id) != vfsActionIds.cend();
}

void replyVfs(const QSharedPointer<OCC::SocketApiJobV2> &job, const OCC::VfsReply &reply)
{
    if (reply) {
        job->success(*reply);
    } else {
        job->failure(reply.error().message, OCC::VfsError::codeName(reply.error().code));
    }
}

class SocketForwardingDevice : public QIODevice
{
public:
    explicit SocketForwardingDevice(QLocalSocket *socket)
        : _socket(socket)
    {
        connect(socket, &QLocalSocket::bytesWritten, this, &QIODevice::bytesWritten);
    }

    bool isSequential() const override { return true; }
    qint64 bytesToWrite() const override { return _socket ? _socket->bytesToWrite() : 0; }

protected:
    qint64 readData(char *, qint64) override { return -1; }
    qint64 writeData(const char *data, qint64 len) override { return _socket ? _socket->write(data, len) : -1; }

private:
    QPointer<QLocalSocket> _socket;
};

const QString unregisterpathMessageC()
{
    return QStringLiteral("UNREGISTER_PATH");
}

const QLatin1Char RecordSeparator()
{
    return QLatin1Char('\x1e');
}

QStringList split(const QString &data)
{
    // TODO: string ref?
    return data.split(RecordSeparator());
}

static QString buildMessage(const QString &verb, const QString &path, const QString &status = QString())
{
    QString msg(verb);

    if (!status.isEmpty()) {
        msg += QLatin1Char(':') + status;
    }
    if (!path.isEmpty()) {
        const QFileInfo fi(path);
        msg += QLatin1Char(':') + QDir::toNativeSeparators(fi.absoluteFilePath());
    }
    return msg;
}
}

namespace OCC {

Q_LOGGING_CATEGORY(lcSocketApi, "gui.socketapi", QtInfoMsg)

void SocketListener::sendMessage(const QString &message, bool doWait) const
{
    if (!socket) {
        qCInfo(lcSocketApi) << u"Not sending message to dead socket:" << message;
        return;
    }

    if (message.startsWith(QLatin1String("V2/VFS_"))) {
        qCDebug(lcSocketApi) << u"Sending SocketAPI message -->" << message << u"to" << socket;
    } else {
        qCInfo(lcSocketApi) << u"Sending SocketAPI message -->" << message << u"to" << socket;
    }
    QString localMessage = message;
    if (!localMessage.endsWith(QLatin1Char('\n'))) {
        localMessage.append(QLatin1Char('\n'));
    }

    QByteArray bytesToSend = localMessage.toUtf8();
    qint64 sent = socket->write(bytesToSend);
    if (doWait) {
        socket->waitForBytesWritten(1000);
    }
    if (sent != bytesToSend.length()) {
        qCWarning(lcSocketApi) << u"Could not send all data on socket for " << localMessage;
    }
}

SocketApi::SocketApi(QObject *parent)
    : QObject(parent)
{
    qRegisterMetaType<SocketListener *>("SocketListener*");
    qRegisterMetaType<QSharedPointer<SocketApiJob>>("QSharedPointer<SocketApiJob>");
    qRegisterMetaType<QSharedPointer<SocketApiJobV2>>("QSharedPointer<SocketApiJobV2>");

    _socketPath = Utility::socketApiSocketPath();

    // Wire up the server instance to us, so we can accept new connections:
    connect(&_localServer, &QLocalServer::newConnection, this, &SocketApi::slotNewConnection);

    connect(AccountManager::instance(), &AccountManager::accountRemoved, this, [this](const auto &accountState) {
        if (_registeredAccounts.contains(accountState->account())) {
            unregisterAccount(accountState->account());
        }
    });
}

SocketApi::~SocketApi()
{
    qCDebug(lcSocketApi) << u"dtor";
    _localServer.close();
    // All remaining sockets will be destroyed with _localServer, their parent
    OC_ASSERT(_listeners.isEmpty() || _listeners.first()->socket->parent() == &_localServer);
    _listeners.clear();
}

void SocketApi::setSocketPath(const QString &socketPath)
{
    _socketPath = socketPath;
}

void SocketApi::startShellIntegration()
{
    if (!Utility::prepareSocketApiDirectory(_socketPath)) {
        qCWarning(lcSocketApi) << u"can't prepare the directory of" << _socketPath << u", the socket API is not available";
        return;
    }

    // Remove any old socket that might be lying around:
    QLocalServer::removeServer(_socketPath);

    if (_localServer.listen(_socketPath)) {
        qCInfo(lcSocketApi) << u"server started, listening at " << _socketPath;
    } else {
        qCWarning(lcSocketApi) << u"can't start server" << _socketPath << _localServer.errorString();
    }
}

void SocketApi::slotNewConnection()
{
    QLocalSocket *socket = _localServer.nextPendingConnection();

    if (!socket) {
        return;
    }
    qCInfo(lcSocketApi) << u"New connection" << socket;
    connect(socket, &QLocalSocket::readyRead, this, &SocketApi::slotReadSocket);
    connect(socket, &QLocalSocket::disconnected, this, [socket] {
        qCInfo(lcSocketApi) << u"Lost connection " << socket;
        // will trigger destroyed in the next execution of the main loop
        // a direct removal can cause issues when iterating on _listeners
        socket->deleteLater();
    });
    connect(socket, &QLocalSocket::destroyed, this, [socket, this] { _listeners.remove(socket); });
    OC_ASSERT(socket->readAll().isEmpty());

    auto listener = QSharedPointer<SocketListener>::create(socket);
    _listeners.insert(socket, listener);
    for (const auto &a : std::as_const(_registeredAccounts)) {
        if (a->hasDefaultSyncRoot()) {
            broadcastMessage(buildRegisterPathMessage(Utility::stripTrailingSlash(a->defaultSyncRoot())));
        }
    }
    for (Folder *f : FolderMan::instance()->folders()) {
        if (f->canSync()) {
            QString message = buildRegisterPathMessage(Utility::stripTrailingSlash(f->path()));
            listener->sendMessage(message);
        }
    }
}

void SocketApi::slotReadSocket()
{
    QLocalSocket *socket = qobject_cast<QLocalSocket *>(sender());
    OC_ENFORCE(socket);

    // Find the SocketListener
    //
    // It's possible for the disconnected() signal to be triggered before
    // the readyRead() signals are received - in that case there won't be a
    // valid listener. We execute the handler anyway, but it will work with
    // a SocketListener that doesn't send any messages.
    static auto invalidListener = QSharedPointer<SocketListener>::create(nullptr);
    const auto listener = _listeners.value(socket, invalidListener);
    while (socket->canReadLine()) {
        // Make sure to normalize the input from the socket to
        // make sure that the path will match, especially on OS X.
        QString line = QString::fromUtf8(socket->readLine()).normalized(QString::NormalizationForm_C);
        // Note: do NOT use QString::trimmed() here! That will also remove any trailing spaces (which _are_ part of the filename)!
        line.chop(1); // remove the '\n'

        if (line.startsWith(QLatin1String("VFS_STREAM:"))) {
            handleStreamConnection(socket, line.mid(11));
            return;
        }
        if (line.startsWith(QLatin1String("V2/VFS_"))) {
            qCDebug(lcSocketApi) << u"Received SocketAPI message <--" << line << u"from" << socket;
        } else {
            qCInfo(lcSocketApi) << u"Received SocketAPI message <--" << line << u"from" << socket;
        }
        const int argPos = line.indexOf(QLatin1Char(':'));
        const QString command = line.mid(0, argPos).toUpper();
        const int indexOfMethod = [&] {
            QByteArray functionWithArguments = QByteArrayLiteral("command_");
            if (command.startsWith(QLatin1String("ASYNC_"))) {
                functionWithArguments += command.toUtf8() + QByteArrayLiteral("(QSharedPointer<SocketApiJob>)");
            } else if (command.startsWith(QLatin1String("V2/"))) {
                functionWithArguments += QByteArrayLiteral("V2_") + command.mid(3).toUtf8() + QByteArrayLiteral("(QSharedPointer<OCC::SocketApiJobV2>)");
            } else {
                functionWithArguments += command.toUtf8() + QByteArrayLiteral("(QString,OCC::SocketListener*)");
            }
            Q_ASSERT(staticMetaObject.normalizedSignature(functionWithArguments.constData()) == functionWithArguments);
            const auto out = staticMetaObject.indexOfMethod(functionWithArguments.constData());
            if (out == -1 && !command.startsWith("V2/"_L1)) {
                listener->sendError(QStringLiteral("Function %1 not found").arg(QString::fromUtf8(functionWithArguments)));
            }
            return out;
        }();

        const auto argument = argPos != -1 ? line.mid(argPos + 1) : QString();
        if (command.startsWith(QLatin1String("ASYNC_"))) {
            auto arguments = argument.split(QLatin1Char('|'));
            if (arguments.size() != 2) {
                listener->sendError(QStringLiteral("argument count is wrong"));
                continue;
            }

            auto json = QJsonDocument::fromJson(arguments[1].toUtf8()).object();

            auto jobId = arguments[0];

            auto socketApiJob = QSharedPointer<SocketApiJob>(new SocketApiJob(jobId, listener, json), &QObject::deleteLater);
            if (indexOfMethod != -1) {
                staticMetaObject.method(indexOfMethod)
                    .invoke(this, Qt::QueuedConnection,
                        Q_ARG(QSharedPointer<SocketApiJob>, socketApiJob));
            } else {
                qCWarning(lcSocketApi) << u"The command is not supported by this version of the client:" << command << u"with argument:" << argument;
                socketApiJob->reject(QStringLiteral("command not found"));
            }
        } else if (command.startsWith(QLatin1String("V2/"))) {
            QJsonParseError error;
            const auto json = QJsonDocument::fromJson(argument.toUtf8(), &error).object();
            if (error.error != QJsonParseError::NoError) {
                qCWarning(lcSocketApi()) << u"Invalid json" << argument << error.errorString();
                listener->sendError(error.errorString());
                continue;
            }
            if (!json.value(u"id"_s).isString() || json.value(u"id"_s).toString().isEmpty()) {
                qCWarning(lcSocketApi()) << u"V2 message without id" << argument;
                listener->sendError(u"%1 without id"_s.arg(command));
                continue;
            }
            auto socketApiJob = QSharedPointer<SocketApiJobV2>::create(listener, command, json);
            if (indexOfMethod != -1) {
                staticMetaObject.method(indexOfMethod)
                    .invoke(this, Qt::QueuedConnection,
                        Q_ARG(QSharedPointer<SocketApiJobV2>, socketApiJob));
            } else {
                qCWarning(lcSocketApi) << u"The command is not supported by this version of the client:" << command << u"with argument:" << argument;
                socketApiJob->failure(QStringLiteral("command not found"));
            }
        } else {
            if (indexOfMethod != -1) {
                // to ensure that listener is still valid we need to call it with Qt::DirectConnection
                OC_ASSERT(thread() == QThread::currentThread())
                staticMetaObject.method(indexOfMethod).invoke(this, Qt::DirectConnection, Q_ARG(QString, argument), Q_ARG(SocketListener *, listener.data()));
            }
        }
    }
}


void SocketApi::registerAccount(const AccountPtr &a)
{
    // Make sure not to register twice to each connected client
    if (_registeredAccounts.contains(a)) {
        return;
    }

    if (a->hasDefaultSyncRoot()) {
        broadcastMessage(buildRegisterPathMessage(Utility::stripTrailingSlash(a->defaultSyncRoot())));
    }
    _registeredAccounts.insert(a);
}

void SocketApi::unregisterAccount(const AccountPtr &a)
{
    if (!_registeredAccounts.contains(a)) {
        return;
    }

    if (a->hasDefaultSyncRoot()) {
        broadcastMessage(buildMessage(unregisterpathMessageC(), Utility::stripTrailingSlash(a->defaultSyncRoot())));
    }
    _registeredAccounts.remove(a);
}

void SocketApi::slotRegisterPath(Folder *folder)
{
    // Make sure not to register twice to each connected client
    if (_registeredFolders.contains(folder))
        return;

    broadcastMessage(buildRegisterPathMessage(Utility::stripTrailingSlash(folder->path())));
    _registeredFolders.insert(folder);
}

void SocketApi::slotUnregisterPath(Folder *folder)
{
    if (!_registeredFolders.contains(folder))
        return;

    broadcastMessage(buildMessage(unregisterpathMessageC(), Utility::stripTrailingSlash(folder->path()), QString()), true);
    _registeredFolders.remove(folder);
}

void SocketApi::slotUpdateFolderView(Folder *f)
{
    if (_listeners.isEmpty()) {
        return;
    }

    if (f) {
        // do only send UPDATE_VIEW for a couple of status
        switch (f->syncResult().status()) {
        case SyncResult::Success:
            Q_FALLTHROUGH();
        case SyncResult::Paused:
            Q_FALLTHROUGH();
        case SyncResult::Problem:
            Q_FALLTHROUGH();
        case SyncResult::Error: {
            const QString rootPath = Utility::stripTrailingSlash(f->path());
            broadcastStatusPushMessage(rootPath, f->syncEngine().syncFileStatusTracker().fileStatus(QString()));

            broadcastMessage(buildMessage(QStringLiteral("UPDATE_VIEW"), rootPath));
            break;
        }
        case SyncResult::SetupError:
            [[fallthrough]];
        case OCC::SyncResult::Undefined:
            Q_FALLTHROUGH();
        case OCC::SyncResult::Queued:
            Q_FALLTHROUGH();
        case OCC::SyncResult::SyncRunning:
            Q_FALLTHROUGH();
        case OCC::SyncResult::Offline:
            qCDebug(lcSocketApi) << u"Not sending UPDATE_VIEW for" << f->path() << u"because status() is" << f->syncResult().status();
        }
    }
}

void SocketApi::broadcastMessage(const QString &msg, bool doWait)
{
    for (const auto &listener : std::as_const(_listeners)) {
        listener->sendMessage(msg, doWait);
    }
}

void SocketApi::broadcastStatusPushMessage(const QString &systemPath, SyncFileStatus fileStatus)
{
    QString msg = buildMessage(QStringLiteral("STATUS"), systemPath, fileStatus.toSocketAPIString());
    Q_ASSERT(!systemPath.endsWith(QLatin1Char('/')));
    auto directoryHash = qHash(systemPath.left(systemPath.lastIndexOf(QLatin1Char('/'))));
    for (const auto &listener : std::as_const(_listeners)) {
        listener->sendMessageIfDirectoryMonitored(msg, directoryHash);
    }
}

void SocketApi::command_RETRIEVE_FOLDER_STATUS(const QString &argument, SocketListener *listener)
{
    // This command is the same as RETRIEVE_FILE_STATUS
    command_RETRIEVE_FILE_STATUS(argument, listener);
}

void SocketApi::command_RETRIEVE_FILE_STATUS(const QString &argument, SocketListener *listener)
{
    QString statusString;

    auto fileData = FileData::get(argument);
    if (!fileData.folder) {
        // this can happen in offline mode e.g.: nothing to worry about
        statusString = SyncFileStatus(SyncFileStatus::StatusNone).toSocketAPIString();
    } else {
        // The user probably visited this directory in the file shell.
        // Let the listener know that it should now send status pushes for sibblings of this file.
        QString directory = fileData.localPath.left(fileData.localPath.lastIndexOf(QLatin1Char('/')));
        listener->registerMonitoredDirectory(qHash(directory));

        statusString = fileData.syncFileStatus().toSocketAPIString();

#ifdef Q_OS_LINUX
        // append vfs status in case...
        QString vfsStatus;
        const auto fileType = fileData.journalRecord().type();
        if (fileType == ItemTypeVirtualFileDownload || fileType == ItemTypeVirtualFile) {
            vfsStatus = QStringLiteral("+VIRT");
        }
        const auto pState = fileData.folder->vfs().pinState(fileData.folderRelativePath);
        if (pState) {
            if (*pState == PinState::AlwaysLocal) {
                vfsStatus += QStringLiteral("+AL");
            } else if (*pState == PinState::OnlineOnly) {
                vfsStatus += QStringLiteral("+OO");
            }
        }
        statusString.append(vfsStatus);
#endif
    }

    const QString message = QStringLiteral("STATUS:") % statusString % QLatin1Char(':') % QDir::toNativeSeparators(argument);
    listener->sendMessage(message);
}

void SocketApi::command_SHARE(const QString &localFile, SocketListener *listener)
{
    auto fileData = FileData::get(localFile);
    auto shareFolder = fileData.folder;
    if (!shareFolder) {
        const QString message = QLatin1String("SHARE:NOP:") + QDir::toNativeSeparators(localFile);
        // files that are not within a sync folder are not synced.
        listener->sendMessage(message);
    } else if (!shareFolder->accountState()->isConnected()) {
        const QString message = QLatin1String("SHARE:NOTCONNECTED:") + QDir::toNativeSeparators(localFile);
        // if the folder isn't connected, don't open the share dialog
        listener->sendMessage(message);
    } else {
        // If the file doesn't have a journal record, it might not be uploaded yet
        if (!fileData.journalRecord().isValid()) {
            const QString message = QLatin1String("SHARE:NOTSYNCED:") + QDir::toNativeSeparators(localFile);
            listener->sendMessage(message);
            return;
        }

        auto &remotePath = fileData.folderRelativePath;

        // Can't share root folder
        if (remotePath == QLatin1String("/")) {
            const QString message = QLatin1String("SHARE:CANNOTSHAREROOT:") + QDir::toNativeSeparators(localFile);
            listener->sendMessage(message);
            return;
        }

        const QString message = QLatin1String("SHARE:OK:") + QDir::toNativeSeparators(localFile);
        listener->sendMessage(message);

        if (fileData.folder->accountState()->account()->capabilities().filesSharing().sharing_roles) {
            fetchPrivateLinkUrl(fileData.folder->accountState()->account(), fileData.folder->webDavUrl(), remotePath, this, [](const QUrl &url) {
                const auto queryUrl = Utility::concatUrlPath(url, QString(), {{QStringLiteral("details"), QStringLiteral("sharing")}});
                Utility::openBrowser(queryUrl, nullptr);
            });
        }
    }
}

void SocketApi::command_VERSION(const QString &, SocketListener *listener)
{
    listener->sendMessage(QStringLiteral("VERSION:%1:%2:%3").arg(OCC::Version::versionWithBuildNumber().toString(),
                                                                 QStringLiteral(MIRALL_SOCKET_API_VERSION),
                                                                 QString::number(qApp->applicationPid())));
}

void SocketApi::command_SHARE_MENU_TITLE(const QString &, SocketListener *listener)
{
    listener->sendMessage(
        QLatin1String("SHARE_MENU_TITLE:") + tr("Share with %1", "parameter is OpenCloud").arg(Resources::JsonTheme::instance().applicationDisplayName()));
}

// Fetches the private link url asynchronously and then calls the target slot
void SocketApi::fetchPrivateLinkUrlHelper(const QString &localFile, const std::function<void(const QUrl &url)> &targetFun)
{
    auto fileData = FileData::get(localFile);
    if (!fileData.folder) {
        qCWarning(lcSocketApi) << u"Unknown path" << localFile;
        return;
    }

    if (!fileData.isSyncFolder()) {
        auto record = fileData.journalRecord();
        if (!record.isValid())
            return;
    }

    fetchPrivateLinkUrl(fileData.folder->accountState()->account(), fileData.folder->webDavUrl(), fileData.folderRelativePath, this, targetFun);
}

void SocketApi::command_COPY_PRIVATE_LINK(const QString &localFile, SocketListener *)
{
    fetchPrivateLinkUrlHelper(localFile, &SocketApi::copyUrlToClipboard);
}

void SocketApi::command_EMAIL_PRIVATE_LINK(const QString &localFile, SocketListener *)
{
    fetchPrivateLinkUrlHelper(localFile, &SocketApi::emailPrivateLink);
}

void SocketApi::command_OPEN_PRIVATE_LINK(const QString &localFile, SocketListener *)
{
    fetchPrivateLinkUrlHelper(localFile, &SocketApi::openPrivateLink);
}

void SocketApi::command_OPEN_PRIVATE_LINK_VERSIONS(const QString &localFile, SocketListener *)
{
    const auto fileData = FileData::get(localFile);
    if (fileData.isValid() && fileData.folder->accountState()->account()->capabilities().filesSharing().sharing_roles) {
        fetchPrivateLinkUrl(fileData.folder->accountState()->account(), fileData.folder->webDavUrl(), fileData.folderRelativePath, this, [](const QUrl &url) {
            const auto queryUrl = Utility::concatUrlPath(url, QString(), {{QStringLiteral("details"), QStringLiteral("versions")}});
            Utility::openBrowser(queryUrl, nullptr);
        });
    } else {
        fetchPrivateLinkUrlHelper(localFile, [](const QUrl &link) {
            Utility::openBrowser(Utility::concatUrlPath(link, {}, {{QStringLiteral("details"), QStringLiteral("versionsTabView")}}), nullptr);
        });
    }
}

void SocketApi::copyUrlToClipboard(const QUrl &link)
{
    QApplication::clipboard()->setText(link.toString());
}

void SocketApi::command_MAKE_AVAILABLE_LOCALLY(const QString &filesArg, SocketListener *)
{
    const QStringList files = split(filesArg);

    for (const auto &file : files) {
        auto data = FileData::get(file);
        if (!data.folder || !data.folder->isReady())
            continue;

        // Update the pin state on all items
        std::ignore = data.folder->vfs().setPinState(data.folderRelativePath, PinState::AlwaysLocal);

        // Trigger sync
        data.folder->schedulePathForLocalDiscovery(data.folderRelativePath);
        FolderMan::instance()->scheduler()->enqueueFolder(data.folder, SyncScheduler::Priority::Medium);
    }
}

/* Go over all the files and replace them by a virtual file */
void SocketApi::command_MAKE_ONLINE_ONLY(const QString &filesArg, SocketListener *)
{
    const QStringList files = split(filesArg);

    for (const auto &file : files) {
        auto data = FileData::get(file);
        if (!data.folder || !data.folder->isReady())
            continue;

        // Update the pin state on all items
        std::ignore = data.folder->vfs().setPinState(data.folderRelativePath, PinState::OnlineOnly);

        // Trigger sync
        data.folder->schedulePathForLocalDiscovery(data.folderRelativePath);
        FolderMan::instance()->scheduler()->enqueueFolder(data.folder, SyncScheduler::Priority::Medium);
    }
}

void SocketApi::command_DELETE_ITEM(const QString &localFile, SocketListener *)
{
    QFileInfo info(localFile);

    auto result = QMessageBox::question(
        nullptr, tr("Confirm deletion"),
        info.isDir()
            ? tr("Do you want to delete the directory »%1« and all its contents permanently?").arg(info.dir().dirName())
            : tr("Do you want to delete the file »%1« permanently?").arg(info.fileName()),
        QMessageBox::Yes, QMessageBox::No);
    if (result != QMessageBox::Yes)
        return;

    if (info.isDir()) {
        FileSystem::RemoveEntryList removed;
        FileSystem::RemoveEntryList locked;
        FileSystem::RemoveErrorList errors;
        FileSystem::removeRecursively(localFile, &removed, &locked, &errors);
    } else {
        QFile(localFile).remove();
    }
}

void SocketApi::command_MOVE_ITEM(const QString &localFile, SocketListener *)
{
    auto fileData = FileData::get(localFile);
    auto parentDir = fileData.parentFolder();
    if (!fileData.folder)
        return; // should not have shown menu item

    QString defaultDirAndName = fileData.folderRelativePath;

    // If it's a conflict, we want to save it under the base name by default
    if (Utility::isConflictFile(defaultDirAndName)) {
        defaultDirAndName = fileData.folder->journalDb()->conflictFileBaseName(fileData.folderRelativePath);
    }

    // If the parent doesn't accept new files, go to the root of the sync folder
    QFileInfo fileInfo(localFile);
    auto parentRecord = parentDir.journalRecord();
    if ((fileInfo.isFile() && !parentRecord.remotePerm().hasPermission(RemotePermissions::CanAddFile))
        || (fileInfo.isDir() && !parentRecord.remotePerm().hasPermission(RemotePermissions::CanAddSubDirectories))) {
        defaultDirAndName = QFileInfo(defaultDirAndName).fileName();
    }

    // Add back the folder path
    defaultDirAndName = QDir(fileData.folder->path()).filePath(defaultDirAndName);

    auto target = QFileDialog::getSaveFileName(
        nullptr,
        tr("Select new location..."),
        defaultDirAndName,
        QString(), nullptr, QFileDialog::HideNameFilterDetails);
    if (target.isEmpty())
        return;

    QString error;
    if (!FileSystem::uncheckedRenameReplace(localFile, target, &error)) {
        qCWarning(lcSocketApi) << u"Rename error:" << error;
        QMessageBox::warning(
            nullptr, tr("Error"),
            tr("Moving file failed:\n\n%1").arg(error));
    }
}

Q_INVOKABLE void OCC::SocketApi::command_OPEN_APP_LINK(const QString &localFile, [[maybe_unused]] SocketListener *listener)
{
    const auto data = FileData::get(localFile);
    if (OC_ENSURE(data.folder)) {
        const auto &provider = data.folder->accountState()->account()->appProvider();
        const auto record = data.journalRecord();
        if (record.isValid()) {
            provider.open(data.folder->accountState()->account(), localFile, record.fileId());
        }
    }
}

void SocketApi::command_V2_LIST_ACCOUNTS(const QSharedPointer<SocketApiJobV2> &job) const
{
    QJsonArray out;
    for (const auto &acc : AccountManager::instance()->accounts()) {
        out << QJsonObject(
            {{QStringLiteral("name"), acc->account()->displayNameWithHost()}, {QStringLiteral("uuid"), acc->account()->uuid().toString(QUuid::WithoutBraces)}});
    }
    job->success({{QStringLiteral("accounts"), out}});
}

void SocketApi::command_V2_HYDRATE_FILE(const QSharedPointer<SocketApiJobV2> &job) const
{
    const auto &arguments = job->arguments();

    const QByteArray fileId = arguments[QStringLiteral("fileId")].toString().toUtf8();
    const QString targetPath = arguments[QStringLiteral("file")].toString();

    auto fileData = FileData::get(targetPath);

    if (fileData.folder) {
        HydrationJob *hydJob = fileData.folder->vfs().hydrateFile(fileId, targetPath);

        if (hydJob) {
            connect(hydJob, &HydrationJob::finished, this, [job, hydJob] {
                job->success({{QStringLiteral("status"), QStringLiteral("OK")}});
                hydJob->deleteLater();
            });
            connect(hydJob, &HydrationJob::error, this, [job, hydJob](const QString& err) {
                job->success({{QStringLiteral("status"), QStringLiteral("ERROR")}, {QStringLiteral("error"), err}});
                hydJob->deleteLater();
            });
            hydJob->start();
        } else {
            qCDebug(lcSocketApi) << "Hydration job for" << fileId << "already running";
        }
    } else {
        job->failure(QStringLiteral("cannot hydrate unknown file"));
    }
}

void SocketApi::command_V2_VFS_HELLO(const QSharedPointer<SocketApiJobV2> &job) const
{
    const int version = job->arguments().value(QStringLiteral("protocolVersion")).toInt();
    job->listener()->vfsHelloReceived = version == VfsAccount::protocolVersion;
    if (!job->listener()->vfsHelloReceived) {
        qCWarning(lcSocketApi) << u"VFS protocol mismatch, the extension speaks" << version << u"the client" << VfsAccount::protocolVersion;
    }
    job->success({{QStringLiteral("protocolVersion"), VfsAccount::protocolVersion}});
}

VfsAccount *SocketApi::vfsAccountForJob(const QSharedPointer<SocketApiJobV2> &job) const
{
    if (!job->listener() || !job->listener()->vfsHelloReceived) {
        job->failure(QStringLiteral("V2/VFS_HELLO with protocol version %1 is required first").arg(VfsAccount::protocolVersion), QStringLiteral("unavailable"));
        return nullptr;
    }
    const QUuid uuid(job->arguments().value(QStringLiteral("account")).toString());
    const auto accounts = AccountManager::instance()->accounts();
    const bool known = std::any_of(accounts.cbegin(), accounts.cend(), [&uuid](const AccountStatePtr &state) { return state->account()->uuid() == uuid; });
    if (uuid.isNull() || !known) {
        job->failure(QStringLiteral("Unknown account %1").arg(job->arguments().value(QStringLiteral("account")).toString()), QStringLiteral("notFound"));
        return nullptr;
    }
    return FolderMan::instance()->vfsAccount(uuid);
}

void SocketApi::command_V2_VFS_GET_ITEM(const QSharedPointer<SocketApiJobV2> &job) const
{
    if (auto *account = vfsAccountForJob(job)) {
        replyVfs(job,
            account->item(job->arguments().value(QStringLiteral("space")).toString(), job->arguments().value(QStringLiteral("fileId")).toString().toUtf8()));
    }
}

void SocketApi::command_V2_VFS_LIST_ITEMS(const QSharedPointer<SocketApiJobV2> &job) const
{
    if (auto *account = vfsAccountForJob(job)) {
        const auto &arguments = job->arguments();
        replyVfs(job,
            account->listItems(arguments.value(QStringLiteral("space")).toString(), arguments.value(QStringLiteral("parentId")).toString().toUtf8(),
                arguments.value(QStringLiteral("cursor")).toString()));
    }
}

void SocketApi::command_V2_VFS_GET_CHANGES(const QSharedPointer<SocketApiJobV2> &job) const
{
    if (auto *account = vfsAccountForJob(job)) {
        replyVfs(job, account->changes(job->arguments().value(QStringLiteral("since")).toString()));
    }
}

void SocketApi::command_V2_VFS_LOCAL_CHANGE(const QSharedPointer<SocketApiJobV2> &job) const
{
    if (auto *account = vfsAccountForJob(job)) {
        account->localChange(job->arguments(), [job](const VfsReply &reply) { replyVfs(job, reply); });
    }
}

void SocketApi::command_V2_VFS_HYDRATE_FILE(const QSharedPointer<SocketApiJobV2> &job)
{
    auto *account = vfsAccountForJob(job);
    if (!account) {
        return;
    }
    const auto &arguments = job->arguments();
    if (!arguments.value(QStringLiteral("stream")).toBool()) {
        job->failure(QStringLiteral("V2/VFS_HYDRATE_FILE only supports stream mode, use V2/HYDRATE_FILE with a path"), QStringLiteral("rejected"));
        return;
    }
    const QString spaceId = arguments.value(QStringLiteral("space")).toString();
    const QByteArray fileId = arguments.value(QStringLiteral("fileId")).toString().toUtf8();
    const auto item = account->item(spaceId, fileId);
    if (!item) {
        replyVfs(job, item);
        return;
    }
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    auto expiry = std::make_shared<QTimer>();
    expiry->setSingleShot(true);
    expiry->setInterval(VfsSpace::replyTimeout);
    connect(expiry.get(), &QTimer::timeout, this, [this, token] {
        const auto pending = _pendingStreams.take(token);
        if (pending.job) {
            pending.job->failure(QStringLiteral("The stream was not opened in time"), QStringLiteral("unavailable"));
        }
    });
    expiry->start();
    _pendingStreams.insert(token, {job, account->space(spaceId), fileId, expiry});
    job->success({{QStringLiteral("token"), token}, {QStringLiteral("item"), item->value(QStringLiteral("item"))}});
}

void SocketApi::handleStreamConnection(QLocalSocket *socket, const QString &token)
{
    disconnect(socket, &QLocalSocket::readyRead, this, &SocketApi::slotReadSocket);
    _listeners.remove(socket);

    const auto pending = _pendingStreams.take(token);
    if (!pending.job) {
        qCWarning(lcSocketApi) << u"Unknown stream token" << token;
        socket->disconnectFromServer();
        return;
    }
    pending.expiry->stop();
    if (!pending.space) {
        socket->disconnectFromServer();
        pending.job->failure(QStringLiteral("The folder was unloaded"), QStringLiteral("unavailable"));
        return;
    }
    auto hydration = pending.space->hydrate(pending.fileId, std::make_unique<SocketForwardingDevice>(socket), this);
    if (!hydration) {
        socket->disconnectFromServer();
        replyVfs(pending.job, hydration.error());
        return;
    }
    HydrationJob *job = *hydration;
    job->setMaxPendingDeviceBytes(1024 * 1024);
    socket->write("VFS_STREAM_BEGIN\n");

    const auto connection = connect(socket, &QLocalSocket::disconnected, job, &HydrationJob::abort);
    const auto mainJob = pending.job;
    const auto space = pending.space;
    const auto fileId = pending.fileId;
    connect(job, &HydrationJob::finished, this, [job, socket = QPointer<QLocalSocket>(socket), connection, mainJob, space, fileId] {
        disconnect(connection);
        if (socket) {
            socket->disconnectFromServer();
        }
        const auto item = space ? space->item(fileId) : VfsReply(VfsError{VfsErrorCode::Unavailable, QStringLiteral("The folder was unloaded")});
        if (item) {
            mainJob->success({{QStringLiteral("status"), QStringLiteral("OK")}, {QStringLiteral("item"), *item}});
        } else {
            replyVfs(mainJob, item);
        }
        job->deleteLater();
    });
    connect(job, &HydrationJob::error, this, [job, socket = QPointer<QLocalSocket>(socket), connection, mainJob](const QString &error) {
        disconnect(connection);
        if (socket) {
            socket->abort();
        }
        mainJob->failure(error, job->serverUnreachable() ? QStringLiteral("unavailable") : QStringLiteral("cannotSync"));
        job->deleteLater();
    });
    job->start();
}

QStringList SocketApi::localPathsForVfsItems(VfsAccount *account, const QJsonArray &items) const
{
    QStringList paths;
    for (const auto &value : items) {
        const auto object = value.toObject();
        auto *space = account->space(object.value(QStringLiteral("space")).toString());
        if (!space) {
            continue;
        }
        const auto relativePath = space->relativePathForFileId(object.value(QStringLiteral("fileId")).toString().toUtf8());
        if (relativePath) {
            paths.append(space->localPath(*relativePath));
        }
    }
    return paths;
}

void SocketApi::command_V2_VFS_GET_ACTIONS(const QSharedPointer<SocketApiJobV2> &job) const
{
    auto *account = vfsAccountForJob(job);
    if (!account) {
        return;
    }
    QJsonArray actions;
    const QStringList paths = localPathsForVfsItems(account, job->arguments().value(QStringLiteral("items")).toArray());
    if (!paths.isEmpty()) {
        for (const auto &item : menuItems(paths)) {
            if (isVfsAction(item.id)) {
                actions.append(QJsonObject{{QStringLiteral("id"), item.id}, {QStringLiteral("text"), item.text}, {QStringLiteral("enabled"), item.enabled}});
            }
        }
    }
    job->success({{QStringLiteral("actions"), actions}});
}

void SocketApi::command_V2_VFS_RUN_ACTION(const QSharedPointer<SocketApiJobV2> &job)
{
    auto *account = vfsAccountForJob(job);
    if (!account) {
        return;
    }
    const QString action = job->arguments().value(QStringLiteral("action")).toString();
    if (!isVfsAction(action)) {
        job->failure(QStringLiteral("Unknown action %1").arg(action), QStringLiteral("rejected"));
        return;
    }
    const QStringList paths = localPathsForVfsItems(account, job->arguments().value(QStringLiteral("items")).toArray());
    if (paths.isEmpty()) {
        job->failure(QStringLiteral("Unknown items"), QStringLiteral("notFound"));
        return;
    }
    const QByteArray signature = QByteArrayLiteral("command_") + action.toUtf8() + QByteArrayLiteral("(QString,SocketListener*)");
    const int index = staticMetaObject.indexOfMethod(signature.constData());
    if (index == -1) {
        job->failure(QStringLiteral("Unknown action %1").arg(action), QStringLiteral("rejected"));
        return;
    }
    staticMetaObject.method(index).invoke(this, Qt::DirectConnection, Q_ARG(QString, paths.first()), Q_ARG(SocketListener *, job->listener()));
    job->success({});
}

QStringList SocketApi::vfsItemActions(const AccountPtr &account, const SyncJournalFileRecord &record)
{
    QStringList out;
    const auto &capabilities = account->capabilities();
    if (!record.isDirectory()) {
        const auto mimeType = QMimeDatabase().mimeTypeForFile(record.path(), QMimeDatabase::MatchExtension);
        if (!account->appProvider().app(mimeType).defaultApplication.isEmpty()) {
            out.append(QStringLiteral("OPEN_APP_LINK"));
        }
    }
    if (capabilities.shareAPI() && (record.remotePerm().isNull() || record.remotePerm().hasPermission(RemotePermissions::CanReshare))) {
        out.append(QStringLiteral("SHARE"));
    }
    if (capabilities.privateLinkPropertyAvailable()) {
        out.append(QStringLiteral("COPY_PRIVATE_LINK"));
        out.append(QStringLiteral("OPEN_PRIVATE_LINK"));
    }
    if (capabilities.versioningEnabled() && !record.isDirectory()
        && (capabilities.privateLinkDetailsParamAvailable() || capabilities.filesSharing().sharing_roles)) {
        out.append(QStringLiteral("OPEN_PRIVATE_LINK_VERSIONS"));
    }
    return out;
}

void SocketApi::command_V2_GET_CLIENT_ICON(const QSharedPointer<SocketApiJobV2> &job) const
{
    OC_ASSERT(job);
    const auto &arguments = job->arguments();

    const auto size = arguments.value(QStringLiteral("size"));
    if (size.isUndefined()) {
        qCWarning(lcSocketApi) << u"Icon size not given in " << Q_FUNC_INFO;
        job->failure(QStringLiteral("cannot get client icon"));
        return;
    }

    QByteArray data;
    // return an empty answer if the end point was disabled
    if (Theme::instance()->enableSocketApiIconSupport()) {
        const QIcon appIcon = Resources::JsonTheme::instance().applicationIcon();
        qCDebug(lcSocketApi) << Q_FUNC_INFO << u" got icon from theme: " << appIcon;

        // convert to pixmap (might be smaller if size is not available)
        const QPixmap pixmap = appIcon.pixmap(QSize(size.toInt(), size.toInt()));

        // Convert pixmap to in-memory PNG
        QByteArray png;
        QBuffer pngBuffer(&png);
        auto success = pngBuffer.open(QIODevice::WriteOnly);
        if (!success) {
            qCWarning(lcSocketApi) << u"Error opening buffer for png in " << Q_FUNC_INFO;
            job->failure(QStringLiteral("cannot get client icon"));
            return;
        }

        success = pixmap.save(&pngBuffer, "PNG");
        if (!success) {
            qCWarning(lcSocketApi) << u"Error saving client icon as png in " << Q_FUNC_INFO;
            job->failure(QStringLiteral("cannot get client icon"));
            return;
        }

        data = pngBuffer.data().toBase64();
    }
    job->success({ { QStringLiteral("png"), QString::fromUtf8(data) } });
}

void SocketApi::emailPrivateLink(const QUrl &link)
{
    Utility::openEmailComposer(
        tr("I shared something with you"),
        link.toString(),
        nullptr);
}

void OCC::SocketApi::openPrivateLink(const QUrl &link)
{
    Utility::openBrowser(link, nullptr);
}

void SocketApi::command_GET_STRINGS(const QString &argument, SocketListener *listener)
{
    static std::array<std::pair<QString, QString>, 5> strings{{
        {QStringLiteral("SHARE_MENU_TITLE"), tr("Share...")},
        {QStringLiteral("CONTEXT_MENU_TITLE"), Resources::JsonTheme::instance().applicationDisplayName()},
        {QStringLiteral("COPY_PRIVATE_LINK_MENU_TITLE"), tr("Copy private link to clipboard")},
        {QStringLiteral("EMAIL_PRIVATE_LINK_MENU_TITLE"), tr("Send private link by email...")},
#ifdef Q_OS_WIN
        // an icon resource as used by the Windows Explorer integration
        {QStringLiteral("CONTEXT_MENU_ICON"), QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + QStringLiteral(",0")},
#endif
    }};
    listener->sendMessage(QStringLiteral("GET_STRINGS:BEGIN"));
    for (const auto &key_value : strings) {
        if (argument.isEmpty() || argument == key_value.first) {
            listener->sendMessage(QStringLiteral("STRING:%1:%2").arg(key_value.first, key_value.second));
        }
    }
    listener->sendMessage(QStringLiteral("GET_STRINGS:END"));
}

QList<SocketApi::MenuItem> SocketApi::sharingMenuItems(const FileData &fileData) const
{
    QList<MenuItem> items;
    const auto capabilities = fileData.folder->accountState()->account()->capabilities();
    if (!capabilities.shareAPI()) {
        return items;
    }
    auto record = fileData.journalRecord();
    bool isOnTheServer = record.isValid();

    // If sharing is globally disabled, do not show any sharing entries.
    // If there is no permission to share for this file, add a disabled entry saying so
    if (isOnTheServer && !record.remotePerm().isNull() && !record.remotePerm().hasPermission(RemotePermissions::CanReshare)) {
        items.append({u"DISABLED"_s, !record.isDirectory() ? tr("Resharing this file is not allowed") : tr("Resharing this folder is not allowed"), false});
    } else {
        items.append({u"SHARE"_s, tr("Share..."), isOnTheServer});
    }

    if (capabilities.privateLinkPropertyAvailable()) {
        items.append({u"COPY_PRIVATE_LINK"_s, tr("Copy private link to clipboard"), isOnTheServer});
    }
    return items;
}

SocketApi::FileData SocketApi::FileData::get(const QString &localFile)
{
    FileData data;

    data.localPath = QDir::cleanPath(localFile);
    if (data.localPath.endsWith(QLatin1Char('/')))
        data.localPath.chop(1);

    data.folder = FolderMan::instance()->folderForPath(data.localPath, &data.folderRelativePath);
    if (!data.folder)
        return data;
    return data;
}

bool OCC::SocketApi::FileData::isSyncFolder() const
{
    return folderRelativePath.isEmpty();
}

SyncFileStatus SocketApi::FileData::syncFileStatus() const
{
    if (!folder || !folder->canSync()) {
        return SyncFileStatus::StatusNone;
    }
    return folder->syncEngine().syncFileStatusTracker().fileStatus(folderRelativePath);
}

SyncJournalFileRecord SocketApi::FileData::journalRecord() const
{
    if (!folder)
        return {};
    return folder->journalDb()->getFileRecord(folderRelativePath);
}

SocketApi::FileData SocketApi::FileData::parentFolder() const
{
    return FileData::get(QFileInfo(localPath).dir().path());
}

bool SocketApi::FileData::isValid() const
{
    return folder;
}

QList<SocketApi::MenuItem> SocketApi::menuItems(const QStringList &files) const
{
    QList<MenuItem> items;

    // Some options only show for single files
    if (files.size() == 1) {
        const FileData fileData = FileData::get(files.first());
        if (fileData.isValid() && fileData.folder->accountState()->isConnected()) {
            const auto &capabilities = fileData.folder->accountState()->account()->capabilities();
            if (!fileData.isSyncFolder()) {
                const auto record = fileData.journalRecord();
                const bool isOnTheServer = record.isValid();

                const auto app = fileData.folder->accountState()->account()->appProvider().app(fileData.localPath);
                if (!app.defaultApplication.isEmpty()) {
                    items.append({u"OPEN_APP_LINK"_s, tr("Open in %1").arg(app.defaultApplication), isOnTheServer});
                }

                items.append(sharingMenuItems(fileData));

                if (capabilities.privateLinkPropertyAvailable()) {
                    items.append({u"OPEN_PRIVATE_LINK"_s, CommonStrings::showInWebBrowser(), isOnTheServer});
                }
                // Add link to versions pane if possible
                if (capabilities.versioningEnabled() && isOnTheServer && !record.isDirectory()) {
                    if (capabilities.privateLinkDetailsParamAvailable() || capabilities.filesSharing().sharing_roles) {
                        items.append({u"OPEN_PRIVATE_LINK_VERSIONS"_s, tr("Show file versions in web browser"), isOnTheServer});
                    }
                }

                // Conflict files get conflict resolution actions
                const bool isConflict = Utility::isConflictFile(fileData.folderRelativePath);
                if (isConflict || !isOnTheServer) {
                    // Check whether this new file is in a read-only directory
                    const QFileInfo fileInfo(fileData.localPath);
                    const auto parentDir = fileData.parentFolder();
                    const auto parentRecord = parentDir.journalRecord();
                    const bool canAddToDir = !parentRecord.remotePerm().isNull()
                        && ((fileInfo.isFile() && parentRecord.remotePerm().hasPermission(RemotePermissions::CanAddFile))
                            || (fileInfo.isDir() && parentRecord.remotePerm().hasPermission(RemotePermissions::CanAddSubDirectories)));
                    const bool canChangeFile = !isOnTheServer
                        || (record.remotePerm().hasPermission(RemotePermissions::CanDelete) && record.remotePerm().hasPermission(RemotePermissions::CanMove)
                            && record.remotePerm().hasPermission(RemotePermissions::CanRename));

                    if (isConflict && canChangeFile) {
                        if (canAddToDir) {
                            if (isOnTheServer) {
                                // Conflict file that is already uploaded
                                items.append({u"MOVE_ITEM"_s, tr("Rename...")});
                            } else {
                                // Local-only conflict file
                                items.append({u"MOVE_ITEM"_s, tr("Rename and upload...")});
                            }
                        } else {
                            if (isOnTheServer) {
                                // Uploaded conflict file in read-only directory
                                items.append({u"MOVE_ITEM"_s, tr("Move and rename...")});
                            } else {
                                if (isOnTheServer) {
                                    // Uploaded conflict file in read-only directory
                                    items.append({u"MOVE_ITEM"_s, tr("Move and rename...")});
                                } else {
                                    // Local-only conflict file in a read-only dir
                                    items.append({u"MOVE_ITEM"_s, tr("Move, rename and upload...")});
                                }
                            }
                            items.append({u"DELETE_ITEM"_s, tr("Delete local changes")});
                        }

                        // File in a read-only directory?
                        if (!isConflict && !isOnTheServer && !canAddToDir) {
                            items.append({u"MOVE_ITEM"_s, tr("Move and upload...")});
                            items.append({u"DELETE_ITEM"_s, tr("Delete")});
                        }
                    }
                }
            } else {
                // we are a sync root
                if (capabilities.privateLinkPropertyAvailable()) {
                    items.append({u"OPEN_PRIVATE_LINK"_s, CommonStrings::showInWebBrowser()});
                }
            }
        }
    }
    // Find the common sync folder.
    // syncFolder will be null if files are in different folders.
    Folder *folder = nullptr;
    for (const auto &file : files) {
        auto f = FolderMan::instance()->folderForPath(file);
        if (f != folder) {
            if (!folder) {
                folder = f;
            } else {
                folder = nullptr;
                break;
            }
        }
    }
    // File availability actions
    if (folder
        && folder->isReady()
        && folder->virtualFilesEnabled()
        && folder->vfs().socketApiPinStateActionsShown()) {
        OC_ENFORCE(!files.isEmpty());

        // Determine the combined availability status of the files
        auto combined = Optional<VfsItemAvailability>();
        auto merge = [](VfsItemAvailability lhs, VfsItemAvailability rhs) {
            if (lhs == rhs)
                return lhs;
            if (int(lhs) > int(rhs))
                std::swap(lhs, rhs); // reduce cases ensuring lhs < rhs
            if (lhs == VfsItemAvailability::AlwaysLocal && rhs == VfsItemAvailability::AllHydrated)
                return VfsItemAvailability::AllHydrated;
            if (lhs == VfsItemAvailability::AllDehydrated && rhs == VfsItemAvailability::OnlineOnly)
                return VfsItemAvailability::AllDehydrated;
            return VfsItemAvailability::Mixed;
        };
        for (const auto &file : files) {
            if (!folder->isReady()) {
                continue;
            }
            const auto fileData = FileData::get(file);
            auto availability = folder->vfs().availability(fileData.folderRelativePath);
            if (!availability) {
                if (availability.error() == Vfs::AvailabilityError::DbError)
                    availability = VfsItemAvailability::Mixed;
                if (availability.error() == Vfs::AvailabilityError::NoSuchItem)
                    continue;
            }
            if (!combined) {
                combined = *availability;
            } else {
                combined = merge(*combined, *availability);
            }
        }

        // TODO: Should be a submenu, should use icons
        auto makePinContextMenu = [&](bool makeAvailableLocally, bool freeSpace) {
            items.append({u"SEPARATOR"_s, QString(), false});
            items.append({u"CURRENT_PIN"_s, Utility::enumToDisplayName(combined.get()), false});
            items.append({u"MAKE_AVAILABLE_LOCALLY"_s, Utility::vfsPinActionText(), makeAvailableLocally});
            items.append({u"MAKE_ONLINE_ONLY"_s, Utility::vfsFreeSpaceActionText(), freeSpace});
        };

        if (combined) {
            switch (*combined) {
            case VfsItemAvailability::AlwaysLocal:
                makePinContextMenu(false, true);
                break;
            case VfsItemAvailability::AllHydrated:
            case VfsItemAvailability::Mixed:
                makePinContextMenu(true, true);
                break;
            case VfsItemAvailability::AllDehydrated:
            case VfsItemAvailability::OnlineOnly:
                makePinContextMenu(true, false);
                break;
            }
        }
    }

    return items;
}

void SocketApi::command_GET_MENU_ITEMS(const QString &argument, OCC::SocketListener *listener)
{
    listener->sendMessage(u"GET_MENU_ITEMS:BEGIN"_s);
    for (const auto &item : Utility::asConstRange(menuItems(split(argument)))) {
        if (item.id == "SEPARATOR"_L1) {
            listener->sendMessage(u"MENU_SEPARATOR:d::"_s);
        } else {
            listener->sendMessage(u"MENU_ITEM:%1%2%3"_s.arg(item.id, item.enabled ? u"::"_s : u":d:"_s, item.text));
        }
    }
    listener->sendMessage(u"GET_MENU_ITEMS:END"_s);
}

QString SocketApi::buildRegisterPathMessage(const QString &path)
{
    QFileInfo fi(path);
    QString message = QStringLiteral("REGISTER_PATH:");
    message.append(QDir::toNativeSeparators(fi.absoluteFilePath()));
    return message;
}

void SocketApiJob::resolve(const QString &response)
{
    _socketListener->sendMessage(QStringLiteral("RESOLVE|") + _jobId + QLatin1Char('|') + response);
}

void SocketApiJob::resolve(const QJsonObject &response)
{
    resolve(QString::fromUtf8(QJsonDocument { response }.toJson()));
}

void SocketApiJob::reject(const QString &response)
{
    _socketListener->sendMessage(QStringLiteral("REJECT|") + _jobId + QLatin1Char('|') + response);
}

SocketApiJobV2::SocketApiJobV2(const QSharedPointer<SocketListener> &socketListener, const QString &command, const QJsonObject &arguments)
    : _socketListener(socketListener)
    , _command(command)
    , _jobId(arguments[QStringLiteral("id")].toString())
    , _arguments(arguments[QStringLiteral("arguments")].toObject())
{
}

void SocketApiJobV2::success(const QJsonObject &response) const
{
    doFinish(response);
}

void SocketApiJobV2::failure(const QString &error) const
{
    doFinish({ { QStringLiteral("error"), error } });
}

void SocketApiJobV2::failure(const QString &error, const QString &code) const
{
    doFinish({{QStringLiteral("error"), error}, {QStringLiteral("code"), code}});
}

void SocketApiJobV2::doFinish(const QJsonObject &obj) const
{
    QJsonObject data { { QStringLiteral("id"), _jobId }, { QStringLiteral("arguments"), obj } };
    if (!_warning.isEmpty()) {
        data[QStringLiteral("warning")] = _warning;
    }
    _socketListener->sendMessage(_command + QStringLiteral("_RESULT:") + QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
    Q_EMIT finished();
}

QString SocketApiJobV2::warning() const
{
    return _warning;
}

void SocketApiJobV2::setWarning(const QString &warning)
{
    _warning = warning;
}

} // namespace OCC
