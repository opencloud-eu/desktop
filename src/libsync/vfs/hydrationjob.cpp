// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2025 Hannah von Reth <h.vonreth@opencloud.eu>

#include "hydrationjob.h"

#include "libsync/common/syncjournaldb.h"
#include "libsync/networkjobs/getfilejob.h"
#include "vfs.h"

using namespace OCC;

HydrationJob::HydrationJob(Vfs *vfs, const QByteArray &fileId, std::unique_ptr<QIODevice> &&device, QObject *parent)
    : QObject(parent)
    , _vfs(vfs)
    , _fileId(fileId)
    , _device(std::move(device))
{
}

void HydrationJob::setTargetFile(const QString& fileName)
{
    _fileName = fileName;
}

QString HydrationJob::targetFileName() const
{
    return _fileName;
}

void HydrationJob::start()
{
    _vfs->params().journal->getFileRecordsByFileId(_fileId, [this](const SyncJournalFileRecord &record) {
        if (!_record.isValid()) {
            _record = record;
        }
    });
    if (!_record.isValid()) {
        Q_EMIT error(tr("Failed to find fileId: %1 in db").arg(QString::fromUtf8(_fileId)));
        Q_EMIT _vfs->needSync();
        return;
    }
    if (!OC_ENSURE(_device->open(QIODevice::WriteOnly))) {
        Q_EMIT error(_device->errorString());
        return;
    }

    Q_ASSERT(!_job);
    _job = new GETFileJob(_vfs->params().account, _vfs->params().baseUrl(), _record.path(), _device.get(), {}, {}, 0, this);
    _job->setExpectedContentLength(_record.size());
    _job->setMaxPendingDeviceBytes(_maxPendingDeviceBytes);
    _job->setPriority(QNetworkRequest::HighPriority);
    connect(_job, &GETFileJob::finishedSignal, this, [this] {
        QString errorMsg;
        if (_job->reply()->error() != 0 || (_job->httpStatusCode() != 200 && _job->httpStatusCode() != 204)) {
            errorMsg = _job->reply()->errorString();
        }

        const auto checkSize = [this, &errorMsg](qint64 size) {
            if (size != _record.size()) {
                errorMsg = tr("Unexpected file size transferred. Expected %1 received %2").arg(QString::number(_record.size()), QString::number(size));
                // assume that the local and the remote metadata are out of sync
                Q_EMIT _vfs->needSync();
            }
        };

        if (_job->contentLength() != -1) {
            checkSize(_job->resumeStart() + _job->contentLength());
        } else if (_job->httpStatusCode() == 404) {
            errorMsg = tr("File not found");
            // assume the file was renamed or deleted
            Q_EMIT _vfs->needSync();
        } else if (_job->aborted()) {
            errorMsg = tr("Aborted.");
        }

        if (errorMsg.isEmpty() && _vfs->appliesLocalChangesExternally() && !_job->etag().isEmpty() && _job->etag() != _record.etag()) {
            errorMsg = tr("The file changed on the server");
            Q_EMIT _vfs->needSync();
        }

        if (errorMsg.isEmpty()) {
            checkSize(_job->resumeStart() + _job->writtenBytes());
        }

        if (!errorMsg.isEmpty()) {
            Q_EMIT error(errorMsg);
            return;
        }

        Q_EMIT finished();
    });
    _job->start();
}

bool HydrationJob::serverUnreachable() const
{
    if (!_job || !_job->reply() || _job->aborted()) {
        return false;
    }
    switch (_job->reply()->error()) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::TimeoutError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::UnknownNetworkError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::ProxyNotFoundError:
    case QNetworkReply::ProxyTimeoutError:
        return true;
    default:
        return false;
    }
}

void HydrationJob::abort()
{
    if (_job) {
        _job->abort();
    }
}

Vfs *HydrationJob::vfs() const
{
    return _vfs;
}

SyncJournalFileRecord HydrationJob::record() const
{
    return _record;
}
