/*
 * SPDX-FileCopyrightText: 2020 Nextcloud GmbH and Nextcloud contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "cfapiwrapper.h"

#include "common/filesystembase.h"
#include "common/utility_win.h"
#include "filesystem.h"
#include "hydrationdevice.h"
#include "libsync/account.h"
#include "syncengine.h"
#include "theme.h"
#include "vfs_cfapi.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QLocalSocket>
#include <QLoggingCategory>
#include <QTimeZone>
#include <QUuid>
#include <QVersionNumber>

#include <comdef.h>
#include <ntstatus.h>
#include <sddl.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/windows.storage.provider.h>

#include <algorithm>
#include <chrono>
#include <thread>

Q_LOGGING_CATEGORY(lcCfApiWrapper, "sync.vfs.cfapi.wrapper", QtDebugMsg)

using namespace Qt::Literals::StringLiterals;
using namespace std::chrono_literals;

namespace winrt {
using namespace Windows::Foundation;
using namespace Windows::Storage;
using namespace Windows::Storage::Provider;
using namespace Windows::Foundation::Collections;
}

template <>
QString OCC::Utility::enumToDisplayName(CF_CALLBACK_DEHYDRATION_REASON reason)
{
    switch (reason) {
        OCC_UTIL_ENUM_DISPLAY_NAME(CF_CALLBACK_DEHYDRATION_REASON_NONE)
        OCC_UTIL_ENUM_DISPLAY_NAME(CF_CALLBACK_DEHYDRATION_REASON_USER_MANUAL)
        OCC_UTIL_ENUM_DISPLAY_NAME(CF_CALLBACK_DEHYDRATION_REASON_SYSTEM_LOW_SPACE)
        OCC_UTIL_ENUM_DISPLAY_NAME(CF_CALLBACK_DEHYDRATION_REASON_SYSTEM_INACTIVITY)
        OCC_UTIL_ENUM_DISPLAY_NAME(CF_CALLBACK_DEHYDRATION_REASON_SYSTEM_OS_UPGRADE)
    }
    Q_UNREACHABLE();
}

namespace {

std::mutex sRegister_mutex;
// retreive the pllaceholder info, by default we don't request the full FileIdentity
OCC::Result<std::vector<char>, int64_t> getPlaceholderInfo(
    const OCC::Utility::Handle &handle, CF_PLACEHOLDER_INFO_CLASS infoClass = CF_PLACEHOLDER_INFO_BASIC, bool withFileIdentity = false)
{
    std::vector<char> buffer(
        withFileIdentity ? 512 : (infoClass == CF_PLACEHOLDER_INFO_BASIC ? sizeof(CF_PLACEHOLDER_BASIC_INFO) : sizeof(CF_PLACEHOLDER_STANDARD_INFO)));
    DWORD actualSize = {};
    const int64_t result = CfGetPlaceholderInfo(handle.handle(), infoClass, buffer.data(), static_cast<DWORD>(buffer.size()), &actualSize);
    if (result == S_OK || (!withFileIdentity && result == HRESULT_FROM_WIN32(ERROR_MORE_DATA))) {
        if (withFileIdentity) {
            buffer.resize(actualSize);
        }
        return std::move(buffer);
    } else if (result == HRESULT_FROM_WIN32(ERROR_NOT_A_CLOUD_FILE)) {
        // native file, not yet converted
        return std::vector<char>{};
    } else {
        qCWarning(lcCfApiWrapper) << u"Failed to retrieve placeholder info:" << OCC::Utility::formatWinError(result);
        Q_ASSERT(false);
    }
    return {result};
}

OCC::CfApiWrapper::CallBackContext logCallback(const char *function, const CF_CALLBACK_INFO *callbackInfo, QMap<QByteArray, QVariant> &&extraArgs = {})
{
    OCC::CfApiWrapper::CallBackContext context{.vfs = reinterpret_cast<OCC::VfsCfApi *>(callbackInfo->CallbackContext),
        .path = QString(QString::fromWCharArray(callbackInfo->VolumeDosName) + QString::fromWCharArray(callbackInfo->NormalizedPath)),
        .transferKey = callbackInfo->TransferKey.QuadPart,
        .connectionKey = callbackInfo->ConnectionKey,
        .fileId = QByteArray(reinterpret_cast<const char *>(callbackInfo->FileIdentity), callbackInfo->FileIdentityLength),
        .extraArgs = std::move(extraArgs)};
    Q_ASSERT(context.vfs->metaObject()->className() == QByteArrayLiteral("OCC::VfsCfApi"));

    QString app = u"NULL"_s;
    QString appId;
    uint32_t pid{};


    if (callbackInfo->ProcessInfo) {
        app = QString::fromWCharArray(callbackInfo->ProcessInfo->ImagePath);
        appId = QString::fromWCharArray(callbackInfo->ProcessInfo->ApplicationId);
        pid = callbackInfo->ProcessInfo->ProcessId;
    }
    qCInfo(lcCfApiWrapper) << function << context << u"requested by application:" << app << u"PID:" << pid << u"AppID:" << appId;
    return context;
}

void CALLBACK cfApiFetchDataCallback(const CF_CALLBACK_INFO *callbackInfo, const CF_CALLBACK_PARAMETERS *parameters)
{
    const auto context = logCallback(Q_FUNC_INFO, callbackInfo, {{"reason", OCC::Utility::enumToDisplayName(parameters->FetchData.LastDehydrationReason)}});

    if (callbackInfo->ProcessInfo && QCoreApplication::applicationPid() == callbackInfo->ProcessInfo->ProcessId) {
        qCCritical(lcCfApiWrapper) << u"implicit hydration triggered by the client itself. Will lead to a deadlock. Cancel" << context.path
                                   << context.transferKey;
        Q_ASSERT(false);
        return;
    };
    // switch to main thread
    QTimer::singleShot(0, context.vfs, [context, fileSize = callbackInfo->FileSize.QuadPart] {
        Q_ASSERT(QThread::currentThread() == QCoreApplication::instance()->thread());
        if (auto *hydration = OCC::CfApiWrapper::HydrationDevice::requestHydration(context, fileSize, context.vfs)) {
            hydration->start();
        }
    });
}

OCC::Result<OCC::Vfs::ConvertToPlaceholderResult, QString> updatePlaceholderState(
    const OCC::Utility::Handle &handle, time_t modtime, qint64 size, const QByteArray &fileId, const std::filesystem::path &replacesPath, bool isHydrated)
{
    OCC::CfApiWrapper::PlaceHolderInfo<CF_PLACEHOLDER_BASIC_INFO> info;
    if (!replacesPath.empty()) {
        auto replacesHandle = OCC::Utility::Handle::createHandle(replacesPath);
        if (!replacesHandle) {
            const QString errorMessage = u"Couldn't create handle for placeholder %1 Error: %2"_s.arg(replacesPath.native(), replacesHandle.errorMessage());
            qCWarning(lcCfApiWrapper) << errorMessage;
            return errorMessage;
        }
        info = OCC::CfApiWrapper::findPlaceholderInfo<CF_PLACEHOLDER_BASIC_INFO>(replacesHandle);
    }
    if (!info) {
        info = OCC::CfApiWrapper::findPlaceholderInfo<CF_PLACEHOLDER_BASIC_INFO>(handle);
    }
    if (!info) {
        Q_ASSERT(false);
        return {u"Can't update non existing placeholder info"_s};
    }

    const auto previousPinState = info.pinState();

    std::optional<CF_FS_METADATA> metadata;
    if (!isHydrated) {
        metadata.emplace();
        metadata->FileSize.QuadPart = size;
        OCC::Utility::UnixTimeToLargeIntegerFiletime(modtime, &metadata->BasicInfo.CreationTime);
        metadata->BasicInfo.LastWriteTime = metadata->BasicInfo.CreationTime;
        metadata->BasicInfo.LastAccessTime = metadata->BasicInfo.CreationTime;
        metadata->BasicInfo.ChangeTime = metadata->BasicInfo.CreationTime;
    }
    qCInfo(lcCfApiWrapper) << u"updatePlaceholderState" << handle.path().native() << modtime << fileId;
    const qint64 result = CfUpdatePlaceholder(handle, metadata ? &metadata.value() : nullptr, fileId.data(), static_cast<DWORD>(fileId.size()), nullptr, 0,
        CF_UPDATE_FLAG_MARK_IN_SYNC, nullptr, nullptr);

    if (result != S_OK) {
        const QString errorMessage = u"Couldn't update placeholder info %1 Error: %2"_s.arg(handle.path().native(), OCC::Utility::formatWinError(result));
        qCWarning(lcCfApiWrapper) << errorMessage << replacesPath.native();
        return errorMessage;
    }

    // Pin state tends to be lost on updates, so restore it every time
    if (!setPinState(handle, previousPinState, OCC::CfApiWrapper::NoRecurse)) {
        return {u"Couldn't restore pin state"_s};
    }

    return OCC::Vfs::ConvertToPlaceholderResult::Ok;
}
}

void CALLBACK cfApiCancelFetchData(const CF_CALLBACK_INFO *callbackInfo, const CF_CALLBACK_PARAMETERS *)
{
    const auto context = logCallback(Q_FUNC_INFO, callbackInfo);

    qInfo(lcCfApiWrapper) << u"Cancel fetch data of" << context;
    QMetaObject::invokeMethod(context.vfs, [context] { context.vfs->cancelHydration(context); }, Qt::QueuedConnection);
}

void CALLBACK cfApiNotifyFileOpenCompletion(const CF_CALLBACK_INFO *callbackInfo, const CF_CALLBACK_PARAMETERS * /*callbackParameters*/)
{
    logCallback(Q_FUNC_INFO, callbackInfo);
}

void CALLBACK cfApiValidateData(const CF_CALLBACK_INFO *callbackInfo, const CF_CALLBACK_PARAMETERS * /*callbackParameters*/)
{
    logCallback(Q_FUNC_INFO, callbackInfo);
}

void CALLBACK cfApiCancelFetchPlaceHolders(const CF_CALLBACK_INFO *callbackInfo, const CF_CALLBACK_PARAMETERS * /*callbackParameters*/)
{
    logCallback(Q_FUNC_INFO, callbackInfo);
}

void CALLBACK cfApiRename(const CF_CALLBACK_INFO *callbackInfo, const CF_CALLBACK_PARAMETERS *callbackParameters)
{
    const QString target = QString::fromWCharArray(callbackInfo->VolumeDosName) + QString::fromWCharArray(callbackParameters->Rename.TargetPath);
    // isExcluded can't handle windows paths, as the target does not exist yet, we can't use QFileInfo::canonicalFilePath
    const auto qtPath = QString(target).replace('\\'_L1, '/'_L1);
    const auto context = logCallback(Q_FUNC_INFO, callbackInfo, {{"flags", QVariant::fromValue(QFlags(callbackParameters->Rename.Flags))}, {"target", target}});

    bool reject = false;
    // if both are managed by us, we prevent the move of  a placeholder to a folder where its ignored, as it would implicitly cause a deletion
    if (callbackParameters->Rename.Flags & (CF_CALLBACK_RENAME_FLAG_TARGET_IN_SCOPE | CF_CALLBACK_RENAME_FLAG_SOURCE_IN_SCOPE) &&
        // CF_CALLBACK_RENAME_FLAG_TARGET_IN_SCOPE is also set for any other sync root we manage
        // but in that case windows will hydrate the file before its moved
        OCC::FileSystem::isChildPathOf(target, context.vfs->params().filesystemPath()) && context.vfs->isDehydratedPlaceholder(context.path)
        && context.vfs->params().syncEngine()->isExcluded(qtPath)) {
        reject = true;
    }
    if (reject) {
        qCInfo(lcCfApiWrapper) << u"Rejecting rename of" << context;
    } else {
        qCInfo(lcCfApiWrapper) << u"Accepting rename of" << context;
    }

    CF_OPERATION_INFO opInfo = {};
    opInfo.StructSize = sizeof(opInfo);
    opInfo.ConnectionKey = callbackInfo->ConnectionKey;
    opInfo.TransferKey = callbackInfo->TransferKey;
    opInfo.Type = CF_OPERATION_TYPE_ACK_RENAME;

    CF_OPERATION_PARAMETERS params = {};
    params.ParamSize = CF_SIZE_OF_OP_PARAM(AckRename);
    params.AckRename.CompletionStatus = reject ? STATUS_CLOUD_FILE_NOT_SUPPORTED : STATUS_SUCCESS;


    if (auto result = CfExecute(&opInfo, &params); FAILED(result)) {
        qCWarning(lcCfApiWrapper) << u"CfExecute failed:" << OCC::Utility::formatWinError(result);
    }
}

void CALLBACK cfApiRenameCompletion(const CF_CALLBACK_INFO *callbackInfo, const CF_CALLBACK_PARAMETERS * /*callbackParameters*/)
{
    logCallback(Q_FUNC_INFO, callbackInfo);
}

void CALLBACK cfApiNotifyFileCloseCompletion(const CF_CALLBACK_INFO *callbackInfo, const CF_CALLBACK_PARAMETERS * /*callbackParameters*/)
{
    logCallback(Q_FUNC_INFO, callbackInfo);
}

CF_PIN_STATE pinStateToCfPinState(OCC::PinState state)
{
    switch (state) {
    case OCC::PinState::Inherited:
        return CF_PIN_STATE_INHERIT;
    case OCC::PinState::AlwaysLocal:
        return CF_PIN_STATE_PINNED;
    case OCC::PinState::OnlineOnly:
        return CF_PIN_STATE_UNPINNED;
    case OCC::PinState::Unspecified:
        return CF_PIN_STATE_UNSPECIFIED;
    case OCC::PinState::Excluded:
        return CF_PIN_STATE_EXCLUDED;
    }
    Q_UNREACHABLE();
}

CF_SET_PIN_FLAGS pinRecurseModeToCfSetPinFlags(OCC::CfApiWrapper::SetPinRecurseMode mode)
{
    switch (mode) {
    case OCC::CfApiWrapper::NoRecurse:
        return CF_SET_PIN_FLAG_NONE;
    case OCC::CfApiWrapper::Recurse:
        return CF_SET_PIN_FLAG_RECURSE;
    case OCC::CfApiWrapper::ChildrenOnly:
        return CF_SET_PIN_FLAG_RECURSE_ONLY;
    }
    Q_UNREACHABLE();
}

QString convertSidToStringSid(void *sid)
{
    wchar_t *stringSid = nullptr;
    if (!ConvertSidToStringSid(sid, &stringSid)) {
        return {};
    }

    const auto result = QString::fromWCharArray(stringSid);
    LocalFree(stringSid);
    return result;
}

std::unique_ptr<TOKEN_USER> getCurrentTokenInformation()
{
    const auto tokenHandle = GetCurrentThreadEffectiveToken();

    auto tokenInfoSize = DWORD{0};

    const auto tokenSizeCallSucceeded = ::GetTokenInformation(tokenHandle, TokenUser, nullptr, 0, &tokenInfoSize);
    const auto lastError = GetLastError();
    Q_ASSERT(!tokenSizeCallSucceeded && lastError == ERROR_INSUFFICIENT_BUFFER);
    if (tokenSizeCallSucceeded || lastError != ERROR_INSUFFICIENT_BUFFER) {
        qCCritical(lcCfApiWrapper) << u"GetTokenInformation for token size has failed with error" << lastError;
        return {};
    }

    std::unique_ptr<TOKEN_USER> tokenInfo;

    tokenInfo.reset(reinterpret_cast<TOKEN_USER *>(new char[tokenInfoSize]));
    if (!::GetTokenInformation(tokenHandle, TokenUser, tokenInfo.get(), tokenInfoSize, &tokenInfoSize)) {
        qCCritical(lcCfApiWrapper) << u"GetTokenInformation failed with error" << lastError;
        return {};
    }

    return tokenInfo;
}

QString retrieveWindowsSid()
{
    if (const auto tokenInfo = getCurrentTokenInformation()) {
        return convertSidToStringSid(tokenInfo->User.Sid);
    }

    return {};
}

QString createSyncRootID(const QString &providerName, const QUuid &accountUUID, const QString &syncRootPath)
{
    // We must set specific Registry keys to make the progress bar refresh correctly and also add status icons into Windows Explorer
    // More about this here: https://docs.microsoft.com/en-us/windows/win32/shell/integrate-cloud-storage
    const auto windowsSid = retrieveWindowsSid();
    Q_ASSERT(!windowsSid.isEmpty());
    if (windowsSid.isEmpty()) {
        qCWarning(lcCfApiWrapper) << u"Failed to set Registry keys for shell integration, as windowsSid is empty. Progress bar will not work.";
        return {};
    }

    // syncRootId should be: [storage provider ID]![Windows SID]![Account ID]![PathHash]
    // multiple sync folders for the same account) folder registry keys go like:
    // OpenCloud!S-1-5-21-2096452760-2617351404-2281157308-1001!AccountUUID!hash
    const auto stableFolderHash =
        QString::fromUtf8(QCryptographicHash::hash(QFileInfo(syncRootPath).canonicalFilePath().toUtf8(), QCryptographicHash::Sha256).toHex());
    return u"%1!%2!%3!%4"_s.arg(providerName, windowsSid, accountUUID.toString(QUuid::WithoutBraces), stableFolderHash);
}

QString hstringToQString(const winrt::hstring &s)
{
    return QString::fromWCharArray(s.c_str(), s.size());
}

// Validates an existing registration for folder, returns an error message if we must not register the folder
QString validateExistingSyncRoot(const winrt::IStorageFolder &folder, const QString &id, const OCC::VfsSetupParams &params)
{
    winrt::StorageProviderSyncRootInfo previousInfo{nullptr};
    qCDebug(lcCfApiWrapper) << u"Validating existing sync root for" << params.filesystemPath();
    try {
        previousInfo = winrt::StorageProviderSyncRootManager::GetSyncRootInformationForFolder(folder);
    } catch (const winrt::hresult_error &ex) {
        if (ex.code() == HRESULT_FROM_WIN32(ERROR_NOT_FOUND)) {
            // the folder is not part of a sync root yet
            qCDebug(lcCfApiWrapper) << u"No existing sync root for" << params.filesystemPath();
            return {};
        }
        return u"Failed to query the sync root information for %1: %2"_s.arg(params.filesystemPath(), OCC::Utility::formatWinError(ex.code()));
    }
    const QString oldId = hstringToQString(previousInfo.Id());
    if (oldId.isEmpty()) {
        return {};
    }
    const QString oldPath = hstringToQString(previousInfo.Path().Path());
    const QString oldDisplayName = hstringToQString(previousInfo.DisplayNameResource());
    const QString oldVersion = hstringToQString(previousInfo.Version());
    qCInfo(lcCfApiWrapper) << u"Found a registered sync root for" << params.filesystemPath() << u"Id:" << oldId << u"Path:" << oldPath << u"DisplayName:"
                           << oldDisplayName << u"Version:" << oldVersion;

    if (oldId != id) {
        if (!oldId.startsWith(params.providerName + u'!')) {
            return u"The folder %1 is used by a different client: %2"_s.arg(params.filesystemPath(), oldDisplayName);
        }
        // append an empty segment to normalise trailing separators
        const auto oldRoot = (OCC::FileSystem::Path(oldPath).get() / L"").lexically_normal();
        const auto root = (params.root().get() / L"").lexically_normal();
        if (oldRoot != root) {
            // the folder is located inside of another of our sync roots
            return u"The folder %1 is already managed by %2"_s.arg(params.filesystemPath(), oldDisplayName);
        }
        // a left over registration of ours for the same folder, the id changed for example because the account was set up again
        qCWarning(lcCfApiWrapper) << u"Removing outdated sync root registration" << oldId << u"replacing it with" << id;
        winrt::StorageProviderSyncRootManager::Unregister(previousInfo.Id());
        return {};
    }

    if (QVersionNumber::fromString(oldVersion) > params.providerVersion) {
        return u"Downgrading the folder %1 from %2 to %3 is not supported"_s.arg(params.filesystemPath(), oldVersion, params.providerVersion.toString());
    }
    return {};
}

void OCC::CfApiWrapper::registerSyncRoot(const VfsSetupParams &params, const std::function<void(QString)> &callback)
{
    const auto nativePath = QDir::toNativeSeparators(params.filesystemPath());
    winrt::StorageFolder::GetFolderFromPathAsync(reinterpret_cast<const wchar_t *>(nativePath.utf16()))
        .Completed([params, callback](const winrt::IAsyncOperation<winrt::StorageFolder> &result, winrt::AsyncStatus status) {
            if (status != winrt::AsyncStatus::Completed) {
                callback(u"Failed to retrieve folder info: %1"_s.arg(Utility::formatWinError(result.ErrorCode())));
                return;
            }
            try {
                const auto iconPath = QCoreApplication::applicationFilePath();
                const auto id = createSyncRootID(params.providerName, params.account->uuid(), params.filesystemPath());
                const auto version = params.providerVersion.toString();

                winrt::StorageProviderSyncRootInfo info;
                info.Id(reinterpret_cast<const wchar_t *>(id.utf16()));
                info.Path(result.GetResults());

                // displayed when an error occurs "Make sure OpenCloud is running on your PC, try again." and in the trash bin etc.
                const QString displayname = u"%1: %2"_s.arg(params.providerName, params.folderDisplayName());
                info.DisplayNameResource(reinterpret_cast<const wchar_t *>(displayname.utf16()));

                info.IconResource(reinterpret_cast<const wchar_t *>(iconPath.utf16()));
                info.HydrationPolicy(winrt::StorageProviderHydrationPolicy::Full);
                info.HydrationPolicyModifier(winrt::StorageProviderHydrationPolicyModifier::AutoDehydrationAllowed);
                info.PopulationPolicy(winrt::StorageProviderPopulationPolicy::AlwaysFull);
                info.InSyncPolicy(winrt::StorageProviderInSyncPolicy::PreserveInsyncForSyncEngine);
                info.HardlinkPolicy(winrt::StorageProviderHardlinkPolicy::None);
                info.Version(reinterpret_cast<const wchar_t *>(version.utf16()));
                info.AllowPinning(true);
                info.ShowSiblingsAsGroup(true);
                winrt::Uri uri(reinterpret_cast<const wchar_t *>(
                    u"%1/files/trash/project?fileId=%2"_s.arg(params.account->url().toString(QUrl::FullyEncoded), params.spaceId()).utf16()));
                info.RecycleBinUri(uri);

                {
                    // don't confuse Windows with parallel registrations
                    std::lock_guard lock(sRegister_mutex);
                    if (const auto error = validateExistingSyncRoot(info.Path(), id, params); !error.isEmpty()) {
                        callback(error);
                        return;
                    }
                    // With package identity Register intermittently fails with ERROR_NOT_FOUND, leaving an incomplete registration
                    // that can't be unregistered. Repeating the registration succeeds.
                    // It also intermittently fails with ERROR_NO_MORE_ITEMS ("No more data is available") and ERROR_KEY_DELETED
                    // ("Illegal operation attempted on a registry key that has been marked for deletion"), seen in CI on x64 and arm64.
                    constexpr int maxAttempts = 5;
                    const auto isTransientError = [](const winrt::hresult &code) {
                        return code == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) || code == HRESULT_FROM_WIN32(ERROR_NO_MORE_ITEMS)
                            || code == HRESULT_FROM_WIN32(ERROR_KEY_DELETED);
                    };
                    for (int attempt = 1;; ++attempt) {
                        try {
                            winrt::StorageProviderSyncRootManager::Register(info);
                            break;
                        } catch (const winrt::hresult_error &ex) {
                            if (!isTransientError(ex.code()) || attempt == maxAttempts) {
                                throw;
                            }
                            qCWarning(lcCfApiWrapper) << u"Failed to register sync root, retrying" << id << u"attempt:" << attempt
                                                      << OCC::Utility::formatWinError(ex.code());
                            std::this_thread::sleep_for(std::chrono::milliseconds(100 * attempt));
                        }
                    }
                }
                callback({});
            } catch (const winrt::hresult_error &ex) {
                callback(u"Failed to register sync root %1: %2"_s.arg(params.filesystemPath(), Utility::formatWinError(ex.code())));
            }
        });
}

#if 0
void unregisterSyncRootShellExtensions(const QString &providerName, const QString &folderAlias, const QString &accountDisplayName)
{
    const auto windowsSid = retrieveWindowsSid();
    Q_ASSERT(!windowsSid.isEmpty());
    if (windowsSid.isEmpty()) {
        qCWarning(lcCfApiWrapper) << u"Failed to unregister SyncRoot Shell Extensions!";
        return;
    }

    const auto syncRootId = QStringLiteral("%1!%2!%3!%4").arg(providerName).arg(windowsSid).arg(accountDisplayName).arg(folderAlias);

    const QString providerSyncRootIdRegistryKey = syncRootManagerRegKey + QStringLiteral("\\") + syncRootId;

    OCC::Utility::registryDeleteKeyValue(HKEY_LOCAL_MACHINE, providerSyncRootIdRegistryKey, QStringLiteral("ThumbnailProvider"));
    OCC::Utility::registryDeleteKeyValue(HKEY_LOCAL_MACHINE, providerSyncRootIdRegistryKey, QStringLiteral("CustomStateHandler"));

    qCInfo(lcCfApiWrapper) << u"Successfully unregistered SyncRoot Shell Extensions!";
}
#endif

OCC::Result<void, QString> OCC::CfApiWrapper::unregisterSyncRoot(const VfsSetupParams &params)
{
    try {
        std::lock_guard lock(sRegister_mutex);
        winrt::StorageProviderSyncRootManager::Unregister(
            reinterpret_cast<const wchar_t *>(createSyncRootID(params.providerName, params.account->uuid(), params.filesystemPath()).utf16()));
    } catch (winrt::hresult_error const &ex) {
        return u"unregisterSyncRoot failed: %1"_s.arg(Utility::formatWinError(ex.code()));
    }
    return {};
}

OCC::Result<CF_CONNECTION_KEY, QString> OCC::CfApiWrapper::connectSyncRoot(const std::filesystem::path &path, OCC::VfsCfApi *context)
{
    std::lock_guard lock(sRegister_mutex);
    CF_CONNECTION_KEY key;

    CF_CALLBACK_REGISTRATION cfApiCallbacks[] = {{CF_CALLBACK_TYPE_FETCH_DATA, cfApiFetchDataCallback}, //
        {CF_CALLBACK_TYPE_CANCEL_FETCH_DATA, cfApiCancelFetchData}, //
        {CF_CALLBACK_TYPE_NOTIFY_FILE_OPEN_COMPLETION, cfApiNotifyFileOpenCompletion}, //
        {CF_CALLBACK_TYPE_NOTIFY_FILE_CLOSE_COMPLETION, cfApiNotifyFileCloseCompletion}, //,
        {CF_CALLBACK_TYPE_VALIDATE_DATA, cfApiValidateData}, //
        {CF_CALLBACK_TYPE_CANCEL_FETCH_PLACEHOLDERS, cfApiCancelFetchPlaceHolders}, //
        {CF_CALLBACK_TYPE_NOTIFY_RENAME, cfApiRename}, //
        {CF_CALLBACK_TYPE_NOTIFY_RENAME_COMPLETION, cfApiRenameCompletion}, //
        CF_CALLBACK_REGISTRATION_END};

    const qint64 result = CfConnectSyncRoot(path.lexically_normal().c_str(), cfApiCallbacks, context,
        CF_CONNECT_FLAG_REQUIRE_PROCESS_INFO | CF_CONNECT_FLAG_REQUIRE_FULL_FILE_PATH | CF_CONNECT_FLAG_BLOCK_SELF_IMPLICIT_HYDRATION, &key);
    Q_ASSERT(result == S_OK);
    if (result != S_OK) {
        return OCC::Utility::formatWinError(result);
    } else {
        return {std::move(key)};
    }
}

OCC::Result<void, QString> OCC::CfApiWrapper::disconnectSyncRoot(CF_CONNECTION_KEY &&key)
{
    std::lock_guard lock(sRegister_mutex);
    const qint64 result = CfDisconnectSyncRoot(key);
    if (result != S_OK) {
        qCWarning(lcCfApiWrapper) << u"Disconnecting sync root failed" << OCC::Utility::formatWinError(result);
        Q_ASSERT(result == S_OK);
        return OCC::Utility::formatWinError(result);
    } else {
        return {};
    }
}

void OCC::CfApiWrapper::markDownloaded(const FileSystem::Path &path)
{
    const auto handle = Utility::Handle::createHandle(path, {.accessMode = FILE_WRITE_ATTRIBUTES});
    if (!handle) {
        qCWarning(lcCfApiWrapper) << u"Failed to mark as downloaded" << path << handle.errorMessage();
        return;
    }
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    if (!SetFileTime(handle, nullptr, &now, nullptr)) {
        qCWarning(lcCfApiWrapper) << u"Failed to mark as downloaded" << path << Utility::formatWinError(GetLastError());
    }
}

QDateTime OCC::CfApiWrapper::unchangedSince(const Utility::Handle &handle)
{
    // Windows also notices changes that preserve the size and modification time
    const auto info = findPlaceholderInfo<CF_PLACEHOLDER_BASIC_INFO>(handle);
    if (!info || info->InSyncState != CF_IN_SYNC_STATE_IN_SYNC) {
        return {};
    }
    FILETIME created;
    FILETIME accessed;
    FILETIME written;
    if (!GetFileTime(handle, &created, &accessed, &written)) {
        qCWarning(lcCfApiWrapper) << u"Failed to get the file times of" << handle.path().native() << OCC::Utility::formatWinError(GetLastError());
        return {};
    }
    const auto toDateTime = [](const FILETIME &time) {
        // FILETIME counts 100ns intervals since 1601-01-01
        constexpr qint64 unixEpoch = 116444736000000000;
        const qint64 value = (static_cast<qint64>(time.dwHighDateTime) << 32) | time.dwLowDateTime;
        return QDateTime::fromMSecsSinceEpoch((value - unixEpoch) / 10000, QTimeZone::UTC);
    };
    const auto times = {toDateTime(created), toDateTime(accessed), toDateTime(written)};
    return *std::max_element(times.begin(), times.end());
}

bool OCC::CfApiWrapper::isDehydratedPlaceholder(const FileSystem::Path &path)
{
    const auto handle = OCC::Utility::Handle::createHandle(path);
    if (!handle) {
        qCWarning(lcCfApiWrapper) << u"Failed to get file handle" << path << handle.errorMessage();
        return false;
    }
    FILE_ATTRIBUTE_TAG_INFO targInfo = {};
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &targInfo, sizeof(targInfo))) {
        const auto error = GetLastError();
        qCWarning(lcCfApiWrapper) << u"Failed to get file attribute tag info for" << path << OCC::Utility::formatWinError(error);
        return false;
    }
    const CF_PLACEHOLDER_STATE state = CfGetPlaceholderStateFromAttributeTag(targInfo.FileAttributes, targInfo.ReparseTag);
    if (state == CF_PLACEHOLDER_STATE_NO_STATES) {
        return false;
    }
    return state & CF_PLACEHOLDER_STATE_PARTIAL;
}

template <>
OCC::CfApiWrapper::PlaceHolderInfo<CF_PLACEHOLDER_BASIC_INFO> OCC::CfApiWrapper::findPlaceholderInfo(const Utility::Handle &handle, bool withFileIdentity)
{
    auto info = getPlaceholderInfo(handle, CF_PLACEHOLDER_INFO_BASIC, withFileIdentity);
    if (!info || info->empty()) {
        return {handle, {}};
    }
    return PlaceHolderInfo<CF_PLACEHOLDER_BASIC_INFO>(handle, std::move(*info));
}

template <>
OCC::CfApiWrapper::PlaceHolderInfo<CF_PLACEHOLDER_STANDARD_INFO> OCC::CfApiWrapper::findPlaceholderInfo(const Utility::Handle &handle, bool withFileIdentity)
{
    auto info = getPlaceholderInfo(handle, CF_PLACEHOLDER_INFO_STANDARD, withFileIdentity);
    if (!info || info->empty()) {
        return {handle, {}};
    }
    return PlaceHolderInfo<CF_PLACEHOLDER_STANDARD_INFO>(handle, std::move(*info));
}

OCC::Result<OCC::Vfs::ConvertToPlaceholderResult, QString> OCC::CfApiWrapper::setPinState(
    const Utility::Handle &handle, OCC::PinState state, SetPinRecurseMode mode)
{
    const auto cfState = pinStateToCfPinState(state);
    const auto flags = pinRecurseModeToCfSetPinFlags(mode);

    const qint64 result = CfSetPinState(handle, cfState, flags, nullptr);
    if (result == S_OK) {
        return OCC::Vfs::ConvertToPlaceholderResult::Ok;
    } else {
        qCWarning(lcCfApiWrapper) << u"Couldn't set pin state" << state << u"for" << handle.path().native() << u"with recurse mode" << mode << u":"
                                  << OCC::Utility::formatWinError(result);
        return {u"Couldn't set pin state"_s};
    }
}

OCC::Result<void, QString> OCC::CfApiWrapper::createPlaceholderInfo(
    const std::filesystem::path &path, time_t modtime, qint64 size, const QByteArray &fileId, bool isDirectory)
{
    const auto fileName = path.filename();
    const auto baseDir = path.parent_path().lexically_normal();
    CF_PLACEHOLDER_CREATE_INFO cloudEntry = {};
    cloudEntry.FileIdentity = fileId.data();
    cloudEntry.FileIdentityLength = static_cast<DWORD>(fileId.length());

    cloudEntry.RelativeFileName = fileName.c_str();
    cloudEntry.Flags = CF_PLACEHOLDER_CREATE_FLAG_MARK_IN_SYNC;
    cloudEntry.FsMetadata.FileSize.QuadPart = size;
    cloudEntry.FsMetadata.BasicInfo.FileAttributes = FILE_ATTRIBUTE_NORMAL;
    OCC::Utility::UnixTimeToLargeIntegerFiletime(modtime, &cloudEntry.FsMetadata.BasicInfo.CreationTime);
    cloudEntry.FsMetadata.BasicInfo.LastWriteTime = cloudEntry.FsMetadata.BasicInfo.CreationTime;
    cloudEntry.FsMetadata.BasicInfo.LastAccessTime = cloudEntry.FsMetadata.BasicInfo.CreationTime;
    cloudEntry.FsMetadata.BasicInfo.ChangeTime = cloudEntry.FsMetadata.BasicInfo.CreationTime;

    if (isDirectory) {
        cloudEntry.Flags |= CF_PLACEHOLDER_CREATE_FLAG_DISABLE_ON_DEMAND_POPULATION;
        cloudEntry.FsMetadata.BasicInfo.FileAttributes = FILE_ATTRIBUTE_DIRECTORY;
        cloudEntry.FsMetadata.FileSize.QuadPart = 0;
    }

    qCDebug(lcCfApiWrapper) << u"CfCreatePlaceholders" << path.native() << modtime;
    const qint64 result = CfCreatePlaceholders(baseDir.c_str(), &cloudEntry, 1, CF_CREATE_FLAG_NONE, nullptr);
    if (result != S_OK) {
        qCWarning(lcCfApiWrapper) << u"Couldn't create placeholder info for" << path.native() << u":" << Utility::formatWinError(result);
        return {u"Couldn't create placeholder info"_s};
    }

    const auto parentHandle = OCC::Utility::Handle::createHandle(baseDir);
    if (!parentHandle) {
        const QString errorMessage = u"Couldn't create handle for placeholder %1 Error: %2"_s.arg(parentHandle.path().native(), parentHandle.errorMessage());
        qCWarning(lcCfApiWrapper) << errorMessage;
        return errorMessage;
    }
    // The parent is not a placeholder yet if it was created locally and on the server with the same name:
    // it is only converted after all its children were propagated.
    const auto parentInfo = findPlaceholderInfo<CF_PLACEHOLDER_BASIC_INFO>(parentHandle);
    if (!parentInfo) {
        qCDebug(lcCfApiWrapper) << u"The parent of" << path.native() << u"is not a placeholder yet, using the inherited pin state";
    }
    const auto state = parentInfo && parentInfo.pinState() == PinState::OnlineOnly ? PinState::OnlineOnly : PinState::Inherited;

    const auto handle = OCC::Utility::Handle::createHandle(path);
    if (!handle) {
        const QString errorMessage = u"Couldn't create handle for placeholder %1 Error: %2"_s.arg(handle.path().native(), handle.errorMessage());
        qCWarning(lcCfApiWrapper) << errorMessage;
        return errorMessage;
    }
    if (!setPinState(handle, state, NoRecurse)) {
        return {u"Couldn't set the default inherit pin state"_s};
    }

    return {};
}

OCC::Result<OCC::Vfs::ConvertToPlaceholderResult, QString> OCC::CfApiWrapper::updatePlaceholderInfo(
    const Utility::Handle &handle, time_t modtime, qint64 size, const QByteArray &fileId, const std::filesystem::path &replacesPath, bool isHydrated)
{
    return updatePlaceholderState(handle, modtime, size, fileId, replacesPath, isHydrated);
}

OCC::Result<OCC::Vfs::ConvertToPlaceholderResult, QString> OCC::CfApiWrapper::dehydratePlaceholder(const Utility::Handle &handle, const QByteArray &fileId)
{
    const auto info = findPlaceholderInfo<CF_PLACEHOLDER_BASIC_INFO>(handle);
    if (info) {
        const qint64 result = CfUpdatePlaceholder(handle, nullptr, fileId.data(), static_cast<DWORD>(fileId.size()), nullptr, 0,
            CF_UPDATE_FLAG_MARK_IN_SYNC | CF_UPDATE_FLAG_DEHYDRATE, nullptr, nullptr);
        if (result != S_OK) {
            const auto errorMessage = u"Couldn't update placeholder info %1 Error: %2"_s.arg(handle.path().native(), OCC::Utility::formatWinError(result));
            qCWarning(lcCfApiWrapper) << errorMessage;
            return errorMessage;
        }
    } else {
        const qint64 result = CfConvertToPlaceholder(
            handle, fileId.data(), static_cast<DWORD>(fileId.size()), CF_CONVERT_FLAG_MARK_IN_SYNC | CF_CONVERT_FLAG_DEHYDRATE, nullptr, nullptr);

        if (result != S_OK) {
            const auto errorMessage = u"Couldn't convert to placeholder %1 Error: %2"_s.arg(handle.path().native(), OCC::Utility::formatWinError(result));
            qCWarning(lcCfApiWrapper) << errorMessage;
            return errorMessage;
        }
        setPinState(handle, OCC::PinState::OnlineOnly, OCC::CfApiWrapper::NoRecurse);
    }
    return OCC::Vfs::ConvertToPlaceholderResult::Ok;
}

OCC::Result<OCC::Vfs::ConvertToPlaceholderResult, QString> OCC::CfApiWrapper::convertToPlaceholder(
    const Utility::Handle &handle, time_t modtime, qint64 size, const QByteArray &fileId, const std::filesystem::path &replacesPath)
{
    const qint64 result = CfConvertToPlaceholder(handle, fileId.data(), static_cast<DWORD>(fileId.size()), CF_CONVERT_FLAG_MARK_IN_SYNC, nullptr, nullptr);
    Q_ASSERT(result == S_OK);
    if (result != S_OK) {
        const auto errorMessage = u"Couldn't convert to placeholder %1 Error: %2"_s.arg(handle.path().native(), OCC::Utility::formatWinError(result));
        qCWarning(lcCfApiWrapper) << errorMessage;
        return errorMessage;
    }
    // we are converting an existing file, so it must be hydrated
    return updatePlaceholderState(handle, modtime, size, fileId, replacesPath, true);
}

OCC::Result<OCC::Vfs::ConvertToPlaceholderResult, QString> OCC::CfApiWrapper::updatePlaceholderMarkInSync(const Utility::Handle &handle)
{
    if (auto result = CfSetInSyncState(handle, CF_IN_SYNC_STATE_IN_SYNC, CF_SET_IN_SYNC_FLAG_NONE, nullptr); SUCCEEDED(result)) {
        return OCC::Vfs::ConvertToPlaceholderResult::Ok;
    } else {
        if (result == HRESULT_FROM_WIN32(ERROR_NOT_A_CLOUD_FILE)) {
            return u"»%1« is not a cloud file"_s.arg(FileSystem::fromFilesystemPath(handle.path()));
        }
        const auto error = u"updatePlaceholderMarkInSync failed: %1"_s.arg(Utility::formatWinError(result));
        qCWarning(lcCfApiWrapper) << error;
        return error;
    }
}

bool OCC::CfApiWrapper::isPlaceHolderInSync(const Utility::Handle &handle)
{
    if (const auto originalInfo = findPlaceholderInfo<CF_PLACEHOLDER_BASIC_INFO>(handle)) {
        return originalInfo->InSyncState == CF_IN_SYNC_STATE_IN_SYNC;
    }
    return true;
}

QDebug operator<<(QDebug debug, const OCC::CfApiWrapper::CallBackContext &context)
{
    QDebugStateSaver saver(debug);
    debug.setAutoInsertSpaces(false);
    debug << u"cfapiCallback(" << context.path << u", " << context.requestHexId();
    for (const auto &[k, v] : context.extraArgs.asKeyValueRange()) {
        debug << u", ";
        debug.noquote() << k << u"=";
        debug.quote() << v;
    };
    debug << u")";
    return debug.maybeSpace();
}
