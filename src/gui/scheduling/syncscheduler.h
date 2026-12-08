// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "etagwatcher.h"
#include "gui/folder.h"

#include <QObject>


class FolderPriorityQueue;

namespace OCC {

class FolderMan;

class SyncScheduler : public QObject
{
    Q_OBJECT
public:
    enum class Priority : uint8_t {
        // Normal sync triggered by etag change or something similar
        Low,

        // Related to a user action
        Medium,

        // Usually triggered by a user (ForceSync)
        High
    };
    Q_ENUM(Priority);

    explicit SyncScheduler(FolderMan *parent);
    ~SyncScheduler() override;

    void enqueueFolder(Folder *folder, Priority priority = Priority::Low);
    [[nodiscard]] bool isFolderQueued(Folder *folder) const;

    void start();

    void stop();

    bool hasCurrentRunningSyncRunning() const;
    Folder *currentSync();

    void terminateCurrentSync(const QString &reason);

    void setPauseSyncWhenMetered(bool pauseSyncWhenMetered);

    bool isRunning() const;


Q_SIGNALS:
    void isRunningChanged();

private:
    void startNext();

    bool _running = false;
    bool _pauseSyncWhenMetered;
    QPointer<Folder> _currentSync;
    FolderPriorityQueue *_queue;
    Utility::ChronoElapsedTimer _syncTimer;
};
}
