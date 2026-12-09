// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Hannah von Reth <h.vonreth@opencloud.eu>

#include "gui/macOS/fileproviderdomainmanager.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QLoggingCategory>
#include <QPointer>
#include <QThread>

#import <FileProvider/FileProvider.h>
#import <Foundation/Foundation.h>

#include <sys/resource.h>
#include <sys/stat.h>

using namespace Qt::Literals::StringLiterals;
using namespace std::chrono_literals;

namespace OCC {

Q_LOGGING_CATEGORY(lcFileProvider, "gui.fileprovider", QtInfoMsg)

namespace {
    QString errorString(NSError *error)
    {
        return error ? QString::fromNSString(error.localizedDescription) : QString();
    }

    QString domainIdentifier(const QUuid &account)
    {
        return account.toString(QUuid::WithoutBraces);
    }

    NSFileProviderDomain *makeDomain(const QString &identifier, const QString &displayName = {})
    {
        return [[NSFileProviderDomain alloc] initWithIdentifier:identifier.toNSString() displayName:displayName.toNSString()];
    }

    NSFileProviderDomain *makeDomain(const QUuid &account, const QString &displayName = {})
    {
        return makeDomain(domainIdentifier(account), displayName);
    }

    template <typename F>
    void onGuiThread(QObject *context, F &&f)
    {
        QMetaObject::invokeMethod(context, std::forward<F>(f), Qt::QueuedConnection);
    }
}

class MaterializingThread : public QThread
{
public:
    void enqueue(std::function<void()> &&task) { QMetaObject::invokeMethod(_worker, std::move(task), Qt::QueuedConnection); }

    void start()
    {
        _worker = new QObject;
        _worker->moveToThread(this);
        QThread::start();
    }

    ~MaterializingThread() override
    {
        quit();
        wait();
        delete _worker;
    }

protected:
    void run() override
    {
        setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_THREAD, IOPOL_MATERIALIZE_DATALESS_FILES_ON);
        exec();
    }

private:
    QObject *_worker = nullptr;
};

FileProviderDomainManager::FileProviderDomainManager(QObject *parent)
    : QObject(parent)
    , _materializer(std::make_unique<MaterializingThread>())
{
    _materializer->start();
    _signalTimer.setSingleShot(true);
    _signalTimer.setInterval(200ms);
    connect(&_signalTimer, &QTimer::timeout, this, &FileProviderDomainManager::flushSignals);
    _domainChangeTimer.setSingleShot(true);
    _domainChangeTimer.setInterval(500ms);
    connect(&_domainChangeTimer, &QTimer::timeout, this, &FileProviderDomainManager::domainsChanged);

    QPointer<FileProviderDomainManager> self(this);
    id observer = [NSNotificationCenter.defaultCenter addObserverForName:NSFileProviderDomainDidChange
                                                                  object:nil
                                                                   queue:nil
                                                              usingBlock:^(NSNotification *) {
                                                                  onGuiThread(self.data(), [self] {
                                                                      qCDebug(lcFileProvider) << u"The file provider domains changed";
                                                                      if (self) {
                                                                          self->_domainChangeTimer.start();
                                                                      }
                                                                  });
                                                              }];
    _observer = (__bridge_retained void *)observer;
}

FileProviderDomainManager::~FileProviderDomainManager()
{
    if (_observer) {
        id observer = (__bridge_transfer id)_observer;
        [NSNotificationCenter.defaultCenter removeObserver:observer];
    }
}

void FileProviderDomainManager::disableProcessMaterialization()
{
    if (setiopolicy_np(IOPOL_TYPE_VFS_MATERIALIZE_DATALESS_FILES, IOPOL_SCOPE_PROCESS, IOPOL_MATERIALIZE_DATALESS_FILES_OFF) != 0) {
        qCWarning(lcFileProvider) << u"Failed to disable the materialization of dataless files" << strerror(errno);
    }
}

QString FileProviderDomainManager::systemSettingsUrl()
{
    return u"x-apple.systempreferences:com.apple.ExtensionsPreferences?extensionPointIdentifier=com.apple.fileprovider-nonui"_s;
}

void FileProviderDomainManager::setProviderEnabled(bool enabled)
{
    if (_providerEnabled != enabled) {
        _providerEnabled = enabled;
        qCInfo(lcFileProvider) << u"The file provider is" << (enabled ? u"enabled" : u"disabled");
        Q_EMIT providerEnabledChanged(enabled);
    }
}

void FileProviderDomainManager::removeJournalsBelow(const QString &path)
{
    if (path.isEmpty()) {
        return;
    }
    QDirIterator it(
        path, {u".sync_journal.db*"_s, u"._sync_*.db*"_s, u".sync_*.db*"_s}, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString file = it.next();
        if (!QFile::remove(file)) {
            qCWarning(lcFileProvider) << u"Failed to remove the journal" << file;
        }
    }
}

void FileProviderDomainManager::reconcile(const QList<KnownAccount> &knownAccounts, const std::function<void(const ReconcileResult &)> &doneCallback)
{
    QPointer<FileProviderDomainManager> self(this);
    const QList<KnownAccount> accounts = knownAccounts;
    const std::function<void(const ReconcileResult &)> done = doneCallback;
    [NSFileProviderManager getDomainsWithCompletionHandler:^(NSArray<NSFileProviderDomain *> *domains, NSError *error) {
        QHash<QString, bool> existing;
        QHash<QString, QString> displayNames;
        QSet<QString> disconnected;
        for (NSFileProviderDomain *domain in domains) {
            const QString identifier = QString::fromNSString(domain.identifier);
            qCDebug(lcFileProvider) << u"Domain" << identifier << QString::fromNSString(domain.displayName) << u"userEnabled" << domain.userEnabled
                                    << u"disconnected" << domain.disconnected;
            existing.insert(identifier, domain.userEnabled);
            displayNames.insert(identifier, QString::fromNSString(domain.displayName));
            if (domain.disconnected) {
                disconnected.insert(identifier);
            }
        }
        const QString errorMessage = errorString(error);
        onGuiThread(self.data(), [self, existing, displayNames, disconnected, errorMessage, accounts, done] {
            if (!self) {
                return;
            }
            auto result = std::make_shared<ReconcileResult>();
            if (!errorMessage.isEmpty()) {
                qCWarning(lcFileProvider) << u"Failed to list the file provider domains:" << errorMessage;
                done(*result);
                return;
            }
            bool enabled = true;
            QSet<QString> known;
            for (const auto &account : accounts) {
                known.insert(domainIdentifier(account.uuid));
            }
            auto pending = std::make_shared<int>(1);
            auto finishOne = [self, result, pending, done] {
                if (--*pending == 0 && self) {
                    done(*result);
                }
            };
            for (auto it = existing.cbegin(); it != existing.cend(); ++it) {
                if (known.contains(it.key())) {
                    enabled &= it.value();
                    if (disconnected.contains(it.key())) {
                        self->reconnect(it.key(), displayNames.value(it.key()));
                    }
                    self->signalReachable(it.key());
                    continue;
                }
                if (self->_removedIdentifiers.contains(it.key())) {
                    continue;
                }
                self->_removedIdentifiers.insert(it.key());
                qCInfo(lcFileProvider) << u"Removing the unknown file provider domain" << it.key();
                ++*pending;
                self->removeDomainIdentifier(it.key(), [result, finishOne](const QString &path, const QString &) {
                    if (!path.isEmpty()) {
                        result->preservedPaths.append(path);
                    }
                    finishOne();
                });
            }
            for (const auto &account : accounts) {
                const QString identifier = domainIdentifier(account.uuid);
                if (account.domainCreated && existing.contains(identifier) && !account.displayName.isEmpty()
                    && displayNames.value(identifier) != account.displayName) {
                    qCInfo(lcFileProvider) << u"Restoring the name of the file provider domain" << identifier << displayNames.value(identifier) << u"->"
                                           << account.displayName;
                    ++*pending;
                    [NSFileProviderManager addDomain:makeDomain(identifier, account.displayName)
                                   completionHandler:^(NSError *error) {
                                       const QString message = errorString(error);
                                       onGuiThread(self.data(), [identifier, message, finishOne] {
                                           if (!message.isEmpty()) {
                                               qCWarning(lcFileProvider) << u"Failed to restore the name of the file provider domain" << identifier << message;
                                           }
                                           finishOne();
                                       });
                                   }];
                }
                if (account.domainCreated && !existing.contains(identifier)) {
                    qCInfo(lcFileProvider) << u"Re-adding the missing file provider domain of" << account.uuid;
                    ++*pending;
                    self->addDomain(account.uuid, account.displayName, [result, finishOne, account](const QString &path, const QString &name, const QString &) {
                        if (!path.isEmpty()) {
                            result->readded.insert(account.uuid);
                            if (name != account.displayName) {
                                result->renamed.insert(account.uuid, name);
                            }
                        }
                        finishOne();
                    });
                }
            }
            self->setProviderEnabled(enabled);
            finishOne();
        });
    }];
}

void FileProviderDomainManager::addDomain(const QUuid &account, const QString &displayName, const AddedCallback &callback)
{
    addDomainNamed(account, displayName, 1, callback);
}

void FileProviderDomainManager::addDomainNamed(const QUuid &accountId, const QString &baseName, int attempt, const AddedCallback &addedCallback)
{
    QPointer<FileProviderDomainManager> self(this);
    const QUuid account = accountId;
    const QString base = baseName;
    const AddedCallback callback = addedCallback;
    const QString name = attempt == 1 ? base : u"%1 (%2)"_s.arg(base).arg(attempt);
    [NSFileProviderManager addDomain:makeDomain(account, name)
                   completionHandler:^(NSError *error) {
                       const bool nameTaken = [error.domain isEqualToString:NSCocoaErrorDomain] && error.code == NSFileWriteFileExistsError;
                       const QString message = errorString(error);
                       onGuiThread(self.data(), [self, account, base, name, attempt, callback, nameTaken, message] {
                           if (!self) {
                               return;
                           }
                           if (nameTaken && attempt < 20) {
                               qCInfo(lcFileProvider) << u"The location of the file provider domain" << name << u"exists, trying another name";
                               self->addDomainNamed(account, base, attempt + 1, callback);
                           } else if (!message.isEmpty()) {
                               callback({}, name, message);
                           } else {
                               self->rootPath(account, [callback, name](const QString &path, const QString &error) { callback(path, name, error); });
                           }
                       });
                   }];
}

void FileProviderDomainManager::rootPath(const QUuid &account, const PathCallback &pathCallback)
{
    QPointer<FileProviderDomainManager> self(this);
    const PathCallback callback = pathCallback;
    NSFileProviderManager *manager = [NSFileProviderManager managerForDomain:makeDomain(account)];
    [manager getUserVisibleURLForItemIdentifier:NSFileProviderRootContainerItemIdentifier
                              completionHandler:^(NSURL *url, NSError *error) {
                                  const QString path = QString::fromNSString(url.path);
                                  const QString message = errorString(error);
                                  onGuiThread(self.data(), [callback, path, message] {
                                      if (path.isEmpty()) {
                                          callback({}, message.isEmpty() ? u"The file provider domain has no location"_s : message);
                                      } else {
                                          callback(path, {});
                                      }
                                  });
                              }];
}

void FileProviderDomainManager::removeDomain(const QUuid &account, const PathCallback &callback)
{
    removeDomainIdentifier(domainIdentifier(account), callback);
}

void FileProviderDomainManager::removeDomainIdentifier(const QString &identifier, const PathCallback &pathCallback)
{
    QPointer<FileProviderDomainManager> self(this);
    const QString account = identifier;
    const PathCallback callback = pathCallback;
    [NSFileProviderManager removeDomain:makeDomain(account)
                                   mode:NSFileProviderDomainRemovalModePreserveDownloadedUserData
                      completionHandler:^(NSURL *preservedLocation, NSError *error) {
                          const QString path = QString::fromNSString(preservedLocation.path);
                          const QString message = errorString(error);
                          onGuiThread(self.data(), [account, callback, path, message] {
                              if (!message.isEmpty()) {
                                  qCWarning(lcFileProvider) << u"Failed to remove the file provider domain" << account << message;
                                  callback({}, message);
                                  return;
                              }
                              removeJournalsBelow(path);
                              qCInfo(lcFileProvider) << u"Removed the file provider domain" << account << u"the downloaded files are kept in" << path;
                              callback(path, {});
                          });
                      }];
}

void FileProviderDomainManager::disconnectDomains(const QList<QUuid> &accounts, const QString &reason)
{
    QSet<QString> identifiers;
    for (const auto &account : accounts) {
        identifiers.insert(domainIdentifier(account));
    }
    NSString *localizedReason = reason.toNSString();
    dispatch_group_t group = dispatch_group_create();
    dispatch_group_enter(group);
    [NSFileProviderManager getDomainsWithCompletionHandler:^(NSArray<NSFileProviderDomain *> *domains, NSError *) {
        for (NSFileProviderDomain *domain in domains) {
            const QString identifier = QString::fromNSString(domain.identifier);
            NSFileProviderManager *manager = [NSFileProviderManager managerForDomain:domain];
            if (!identifiers.contains(identifier) || domain.disconnected || !manager) {
                continue;
            }
            dispatch_group_enter(group);
            [manager disconnectWithReason:localizedReason
                                  options:NSFileProviderManagerDisconnectionOptionsTemporary
                        completionHandler:^(NSError *error) {
                            if (error) {
                                qCWarning(lcFileProvider) << u"Failed to disconnect the file provider domain" << identifier << errorString(error);
                            } else {
                                qCInfo(lcFileProvider) << u"Disconnected the file provider domain" << identifier;
                            }
                            dispatch_group_leave(group);
                        }];
        }
        dispatch_group_leave(group);
    }];
    if (dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) != 0) {
        qCWarning(lcFileProvider) << u"Timed out disconnecting the file provider domains";
    }
    dispatch_release(group);
}

void FileProviderDomainManager::reconnect(const QString &identifier, const QString &displayName)
{
    NSFileProviderManager *manager = [NSFileProviderManager managerForDomain:makeDomain(identifier, displayName)];
    const QString domain = identifier;
    [manager reconnectWithCompletionHandler:^(NSError *error) {
        if (error) {
            qCWarning(lcFileProvider) << u"Failed to reconnect the file provider domain" << domain << errorString(error);
        } else {
            qCInfo(lcFileProvider) << u"Reconnected the file provider domain" << domain;
        }
    }];
}

void FileProviderDomainManager::signalReachable(const QString &identifier)
{
    if (_signaledReachable.contains(identifier)) {
        return;
    }
    _signaledReachable.insert(identifier);
    NSFileProviderManager *manager = [NSFileProviderManager managerForDomain:makeDomain(identifier)];
    NSError *unreachable = [NSError errorWithDomain:NSFileProviderErrorDomain code:NSFileProviderErrorServerUnreachable userInfo:nil];
    const QString domain = identifier;
    [manager signalErrorResolved:unreachable
               completionHandler:^(NSError *error) {
                   if (error) {
                       qCDebug(lcFileProvider) << u"signalErrorResolved failed for" << domain << errorString(error);
                   }
               }];
}

void FileProviderDomainManager::signalChanges(const QUuid &account)
{
    _pendingSignals.insert(account);
    if (!_signalTimer.isActive()) {
        _signalTimer.start();
    }
}

void FileProviderDomainManager::flushSignals()
{
    for (const auto &account : std::exchange(_pendingSignals, {})) {
        NSFileProviderManager *manager = [NSFileProviderManager managerForDomain:makeDomain(account)];
        [manager signalEnumeratorForContainerItemIdentifier:NSFileProviderWorkingSetContainerItemIdentifier
                                          completionHandler:^(NSError *error) {
                                              if (error) {
                                                  qCDebug(lcFileProvider) << u"signalEnumerator failed" << errorString(error);
                                              }
                                          }];
    }
}

void FileProviderDomainManager::reimport(const QUuid &account, const QString &space)
{
    const QString spaceId = space;
    NSFileProviderManager *manager = [NSFileProviderManager managerForDomain:makeDomain(account)];
    NSString *identifier = u"%1|%1"_s.arg(spaceId).toNSString();
    [manager reimportItemsBelowItemWithIdentifier:identifier
                                completionHandler:^(NSError *error) {
                                    if ([error.domain isEqualToString:NSFileProviderErrorDomain] && error.code == NSFileProviderErrorNoSuchItem) {
                                        qCDebug(lcFileProvider) << u"Nothing to reimport for" << spaceId;
                                    } else if (error) {
                                        qCWarning(lcFileProvider) << u"Reimport of" << spaceId << u"failed" << errorString(error);
                                    }
                                }];
}

void FileProviderDomainManager::materialize(const QStringList &paths, const std::function<void(const Result<void, QString> &)> &callback)
{
    QPointer<FileProviderDomainManager> self(this);
    _materializer->enqueue([self, paths, callback] {
        QStringList errors;
        const auto deadline = std::chrono::steady_clock::now() + 30s;
        for (const auto &path : paths) {
            struct stat info;
            int rc = stat(QFile::encodeName(path).constData(), &info);
            while (rc != 0 && errno == ENOENT && std::chrono::steady_clock::now() < deadline) {
                QThread::msleep(250);
                rc = stat(QFile::encodeName(path).constData(), &info);
            }
            if (rc != 0) {
                errors.append(u"Failed to access %1: %2"_s.arg(path, QString::fromLocal8Bit(strerror(errno))));
                continue;
            }
            if (S_ISDIR(info.st_mode)) {
                std::ignore = QDir(path).entryList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot);
            }
        }
        onGuiThread(self.data(), [callback, errors] {
            if (errors.isEmpty()) {
                callback({});
            } else {
                callback(errors.join(u'\n'));
            }
        });
    });
}

}
