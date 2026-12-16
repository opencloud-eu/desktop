// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: Hannah von Reth <hannah.vonreth@owncloud.com>

#pragma once

#include "libsync/networkjobs/simplenetworkjob.h"
#include "libsync/propagateupload.h"

namespace OCC {
Q_DECLARE_LOGGING_CATEGORY(lcPropagateUploadTUS)

class PropagateUploadFileTUS : public PropagateUploadFileCommon
{
    Q_OBJECT

private:
    SimpleNetworkJob *makeCreationWithUploadJob(QNetworkRequest *request, std::unique_ptr<UploadDevice> &&device);
    QNetworkRequest prepareRequest(const quint64 &chunkSize);
    std::unique_ptr<UploadDevice> prepareDevice(const quint64 &chunkSize);

    void startNextChunk();
    void slotChunkFinished();
    void finalize(const QString &etag, const QByteArray &fileId);

    quint64 _currentOffset = 0;
    QUrl _location;
    // whether a new upload was started because the one we tried to resume was gone
    bool _restartedUpload = false;

public:
    PropagateUploadFileTUS(OwncloudPropagator *propagator, const SyncFileItemPtr &item);

    void doStartUpload() override;
public Q_SLOTS:
    void abort(OCC::PropagatorJob::AbortType abortType) override;
};

}
