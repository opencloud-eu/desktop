// SPDX-License-Identifier: GPL-2.0-or-later

#include "createremotefolderjob.h"

#include "libsync/networkjobs.h"

#include <QLoggingCategory>

using namespace OCC;

Q_LOGGING_CATEGORY(lcCreateRemoteFolderJob, "sync.networkjob.createremotefolder", QtInfoMsg)

CreateRemoteFolderJob::CreateRemoteFolderJob(AccountPtr account, const QUrl &baseUrl, const QString &path, QObject *parent)
    : QObject(parent)
    , _account(account)
    , _baseUrl(baseUrl)
    , _path(path)
    , _segments(path.split(QLatin1Char('/'), Qt::SkipEmptyParts))
{
}

void CreateRemoteFolderJob::start()
{
    if (_segments.isEmpty()) {
        // the root always exists
        QMetaObject::invokeMethod(this, [this] { done(true); }, Qt::QueuedConnection);
        return;
    }
    auto *job = new PropfindJob(_account, _baseUrl, _segments.join(QLatin1Char('/')), PropfindJob::Depth::Zero, this);
    job->setProperties({QByteArrayLiteral("resourcetype")});
    connect(job, &PropfindJob::finishedWithoutError, this, [this] { done(true); });
    connect(job, &PropfindJob::finishedWithError, this, [this, job] {
        if (job->httpStatusCode() == 404) {
            qCInfo(lcCreateRemoteFolderJob) << _path << u"does not exist, creating it";
            createSegment(1);
        } else {
            done(false, job->reply()->errorString());
        }
    });
    job->start();
}

const QStringList &CreateRemoteFolderJob::createdFolders() const
{
    return _createdFolders;
}

QString CreateRemoteFolderJob::errorString() const
{
    return _errorString;
}

void CreateRemoteFolderJob::createSegment(qsizetype depth)
{
    if (depth > _segments.size()) {
        done(true);
        return;
    }
    const QString path = _segments.first(depth).join(QLatin1Char('/'));
    auto *job = new MkColJob(_account, _baseUrl, path, {}, this);
    connect(job, &MkColJob::finishedWithoutError, this, [this, path, depth] {
        _createdFolders.append(path);
        createSegment(depth + 1);
    });
    connect(job, &MkColJob::finishedWithError, this, [this, job, depth](QNetworkReply *reply) {
        // 405 Method Not Allowed: the folder already exists
        if (job->httpStatusCode() == 405) {
            createSegment(depth + 1);
        } else {
            done(false, reply->errorString());
        }
    });
    job->start();
}

void CreateRemoteFolderJob::done(bool success, const QString &errorString)
{
    _errorString = errorString;
    Q_EMIT finished(success);
    deleteLater();
}
