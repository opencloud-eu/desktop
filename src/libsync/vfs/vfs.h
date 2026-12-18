// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Christian Kamm <mail@ckamm.de>

#pragma once

#include "filesystem.h"
#include "libsync/accountfwd.h"
#include "libsync/common/pinstate.h"
#include "libsync/common/result.h"
#include "libsync/common/syncfilestatus.h"
#include "libsync/common/utility.h"
#include "libsync/localinfo.h"
#include "libsync/opencloudsynclib.h"
#include "libsync/path.h"

#include <QObject>
#include <QSharedPointer>
#include <QUrl>
#include <QVersionNumber>

#include <filesystem>
#include <memory>

namespace OCC {

class Account;
class SyncJournalDb;
class SyncFileItem;
class SyncEngine;
class HydrationJob;
class PluginFactory;

/** Collection of parameters for initializing a Vfs instance. */
struct OPENCLOUD_SYNC_EXPORT VfsSetupParams
{
    explicit VfsSetupParams(const AccountPtr &account, const QUrl &baseUrl, const QString &spaceId, const QString &folderDisplayName, SyncEngine *syncEngine);

    QString folderDisplayName() const;

    /// Account url, credentials etc for network calls
    AccountPtr account;

    /** Access to the sync folder's database.
     *
     * Note: The journal must live at least until the Vfs::stop() call.
     */
    SyncJournalDb *journal = nullptr;

    /// Strings potentially passed on to the platform
    QString providerDisplayName;
    QString providerName;
    QVersionNumber providerVersion;
    QString socketPath;

    const QUrl &baseUrl() const { return _baseUrl; }
    const QString &spaceId() const { return _spaceId; }

    SyncEngine *syncEngine() const;

    QString filesystemPath() const;
    const FileSystem::Path &root() const;

private:
    QUrl _baseUrl;
    SyncEngine *_syncEngine;
    QString _spaceId;
    QString _folderDisplayName;
    FileSystem::Path _root;
};

/** Interface describing how to deal with virtual/placeholder files.
 *
 * There are different ways of representing files locally that will only
 * be filled with data (hydrated) on demand. One such way would be suffixed
 * files, others could be FUSE based or use Windows CfAPI.
 *
 * This interface intends to decouple the sync algorithm and Folder from
 * the details of how a particular VFS solution works.
 *
 * An instance is usually created through a plugin via the createVfsFromPlugin()
 * function.
 */
class OPENCLOUD_SYNC_EXPORT Vfs : public QObject
{
    Q_OBJECT

public:
    /** The kind of VFS in use (or no-VFS)
     *
     * Currently plugins and modes are one-to-one but that's not required.
     * The raw integer values are used in Qml
     */
    enum class Mode : uint8_t { Off = 0, WindowsCfApi = 1, OpenVFS = 2, MacFileProvider = 3 };
    Q_ENUM(Mode)
    enum class ConvertToPlaceholderResult : uint8_t { Ok, Locked };
    Q_ENUM(ConvertToPlaceholderResult)
    enum class LocalChangeKind : uint8_t { Created, Modified, Moved, Removed };
    Q_ENUM(LocalChangeKind)

    static Optional<Mode> modeFromString(const QString &str);

    enum class AvailabilityError : uint8_t {
        // Availability can't be retrieved due to db error
        DbError,
        // Availability not available since the item doesn't exist
        NoSuchItem,
    };
    using AvailabilityResult = Result<VfsItemAvailability, AvailabilityError>;

public:
    explicit Vfs(QObject *parent = nullptr);
    ~Vfs() override;

    virtual Mode mode() const = 0;

    /// Access to the parameters the instance was start()ed with.
    const VfsSetupParams &params() const { return *_setupParams.get(); }

    /** Initializes interaction with the VFS provider.
     *
     * The plugin-specific work is done in startImpl().
     */
    void start(const VfsSetupParams &params);

    /// Stop interaction with VFS provider. Like when the client application quits.
    virtual void stop() = 0;

    /// Deregister the folder with the sync provider, like when a folder is removed.
    virtual void unregisterFolder() = 0;


    /** Whether the socket api should show pin state options
     *
     * Some plugins might provide alternate shell integration, making the normal
     * context menu actions redundant.
     */
    virtual bool socketApiPinStateActionsShown() const = 0;

    virtual bool appliesLocalChangesExternally() const { return false; }

    virtual bool isLocalItemRemoved(const QString &relativePath) const
    {
        Q_UNUSED(relativePath);
        return true;
    }

    virtual bool isLocalItemReported(const QString &relativePath) const
    {
        Q_UNUSED(relativePath);
        return true;
    }

    virtual bool isLocalItemMovedAway(const QString &relativePath) const
    {
        Q_UNUSED(relativePath);
        return false;
    }

    virtual bool isDatalessDirectory(const QString &absolutePath) const
    {
        Q_UNUSED(absolutePath);
        return false;
    }

    /// Create a new dehydrated placeholder. Called from PropagateDownload.
    [[nodiscard]] virtual Result<void, QString> createPlaceholder(const SyncFileItem &item) = 0;

    /** Discovery hook: even unchanged files may need UPDATE_METADATA.
     *
     * For instance cfapi vfs wants local hydrated non-placeholder files to
     * become hydrated placeholder files.
     */
    [[nodiscard]] virtual bool needsMetadataUpdate(const SyncFileItem &item) = 0;

    /// Determine whether the file at the given absolute path is a dehydrated placeholder.
    [[nodiscard]] virtual bool isDehydratedPlaceholder(const QString &filePath) = 0;

    /** Similar to isDehydratedPlaceholder() but used from sync discovery.
     *
     * This function shall set stat->type if appropriate.
     * It may rely on stat->path and stat_data (platform specific data).
     *
     * Returning true means that type was fully determined.
     */
    [[nodiscard]] virtual LocalInfo statTypeVirtualFile(LocalInfo &&fileInfo) = 0;

    /** Sets the pin state for the item at a path.
     *
     * The pin state is set on the item and for all items below it.
     *
     * Usually this would forward to setting the pin state flag in the db table,
     * but some vfs plugins will store the pin state in file attributes instead.
     *
     * relFilePath is relative to the sync folder. Can be "" for root folder.
     */
    [[nodiscard]] virtual bool setPinState(const QString &relFilePath, PinState state) = 0;

    /** Returns the pin state of an item at a path.
     *
     * Usually backed by the db's effectivePinState() function but some vfs
     * plugins will override it to retrieve the state from elsewhere.
     *
     * relFilePath is relative to the sync folder. Can be "" for root folder.
     *
     * Returns none on retrieval error.
     */
    [[nodiscard]] virtual Optional<PinState> pinState(const QString &relFilePath) = 0;

    /** Returns availability status of an item at a path.
     *
     * The availability is a condensed user-facing version of PinState. See
     * VfsItemAvailability for details.
     *
     * folderPath is relative to the sync folder. Can be "" for root folder.
     */
    [[nodiscard]] virtual AvailabilityResult availability(const QString &folderPath) = 0;

    /** Removes all virtual file db entries and dehydrated local placeholders.
     *
     * Particularly useful when switching off vfs mode or switching to a
     * different kind of vfs.
     */
    void wipeDehydratedVirtualFiles();


    /** Start a hydration (download of remote contents) of a file.
     *
     * The fileId is the SyncFileItem::id() value of the file to hydrate.
     * The targetPath is the absolute path to the local file to hydrate.
     *
     * Returns a QFuture<Result> void if successful and QFuture<Result> QString if an error occurs.
     */
    [[nodiscard]] virtual HydrationJob* hydrateFile(const QByteArray &fileId, const QString &targetPath);

    // for a move, relativePath is the source of the move
    virtual void localChangeReported(LocalChangeKind kind, const QString &relativePath, const QString &oldRelativePath);
    virtual void localChangeAbandoned(LocalChangeKind kind, const QString &relativePath);

public Q_SLOTS:
    /** Update in-sync state based on SyncFileStatusTracker signal.
     *
     * For some vfs plugins the icons aren't based on SocketAPI but rather on data shared
     * via the vfs plugin. The connection to SyncFileStatusTracker allows both to be based
     * on the same data.
     */
    virtual void fileStatusChanged(const QString &systemFileName, OCC::SyncFileStatus fileStatus) = 0;

Q_SIGNALS:
    /// start complete
    void started();

    /// we encountered an error
    void error(const QString &error);

    /// The vfs plugin detected that the meta data are out of sync and requests a sync with the server
    void needSync();

protected:
    /** Update placeholder metadata during discovery.
     *
     * If the remote metadata changes, the local placeholder's metadata should possibly
     * change as well.
     */
    [[nodiscard]] virtual Result<ConvertToPlaceholderResult, QString> updateMetadata(
        const SyncFileItem &item, const QString &filePath, const QString &replacesFile) = 0;

    /** Setup the plugin for the folder.
     *
     * For example, the VFS provider might monitor files to be able to start a file
     * hydration (download of a file's remote contents) when the user wants to open
     * it.
     *
     * Usually some registration needs to be done with the backend. This function
     * should take care of it if necessary.
     */
    virtual void startImpl(const VfsSetupParams &params) = 0;

private:
    // the parameters passed to start()
    std::unique_ptr<VfsSetupParams> _setupParams;

    friend class OwncloudPropagator;
};

class OPENCLOUD_SYNC_EXPORT VfsPluginManager
{
public:
    /// Check whether the plugin for the mode is available.
    bool isVfsPluginAvailable(Vfs::Mode mode) const;

    /// Return the best available VFS mode.
    Vfs::Mode bestAvailableVfsMode() const;
    /// Create a VFS instance for the mode, returns nullptr on failure.
    std::unique_ptr<Vfs> createVfsFromPlugin(Vfs::Mode mode) const;

    Result<void, QString> prepare(const QString &path, const QUuid &accountUuid, Vfs::Mode mode) const;

    static const VfsPluginManager &instance();

protected:
    VfsPluginManager() = default;
    std::pair<QString, PluginFactory *> createVfsPluginFactory(Vfs::Mode mode) const;


private:
    PluginFactory *createPluginFactoryInternal(Vfs::Mode mode) const;

    static VfsPluginManager *_instance;

    mutable QMap<Vfs::Mode, PluginFactory *> _pluginCache;
};

template <>
OPENCLOUD_SYNC_EXPORT QString Utility::enumToString(Vfs::Mode mode);

} // namespace OCC
