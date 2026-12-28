#include "CoverCacheService.h"
#include "utils/path/PathManager.h"
#include "utils/logger/Logger.h"
#include "services/config/ConfigurationService.h"

#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QCryptographicHash>
#include <QImage>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <algorithm>
#include <QThreadPool>
#include <QPointer>
#include <atomic>

namespace services::cache {

CoverCacheService& CoverCacheService::Instance() {
    static CoverCacheService s_instance;
    return s_instance;
}

CoverCacheService::CoverCacheService(QObject* parent)
    : QObject(parent)
    , m_netManager(new QNetworkAccessManager(this)) {
}

CoverCacheService::~CoverCacheService() = default;

QString CoverCacheService::GetDiskPath(const QString& remoteUrl, bool isThumbnail) const {
    QByteArray hash = QCryptographicHash::hash(remoteUrl.toUtf8(), QCryptographicHash::Md5).toHex();
    QString fileName = QString::fromUtf8(hash) + (isThumbnail ? "_thumb.covers" : ".covers");
    return PathManager::GetCoversDir() + "/" + fileName;
}

QString CoverCacheService::GetCoverPath(const QString& remoteUrl, bool isThumbnail) {
    if (remoteUrl.isEmpty()) {
        ConfigurationService config;
        QString customCover = config.GetCustomDefaultCoverPath();
        if (!customCover.isEmpty() && QFile::exists(customCover)) {
            return customCover;
        }
        return QString();
    }
    QString diskPath = GetDiskPath(remoteUrl, isThumbnail);
    if (QFile::exists(diskPath)) {
        PathManager::TouchFile(diskPath);
        return diskPath;
    }
    return QString();
}

QString CoverCacheService::GetCoverUrl(const QString& remoteUrl, bool isThumbnail) {
    if (remoteUrl.isEmpty()) {
        ConfigurationService config;
        QString customCover = config.GetCustomDefaultCoverPath();
        if (!customCover.isEmpty() && QFile::exists(customCover)) {
            return QUrl::fromLocalFile(customCover).toString();
        }
        return QString();
    }
    if (remoteUrl.startsWith("file:") || remoteUrl.startsWith("qrc:")) {
        return remoteUrl;
    }

    QString dedupeKey = remoteUrl + (isThumbnail ? "_t" : "_f");
    auto it = m_verifiedLocalUrls.find(dedupeKey);
    if (it != m_verifiedLocalUrls.end()) {
        QString localPath = QUrl(it.value()).toLocalFile();
        if (QFile::exists(localPath)) {
            PathManager::TouchFile(localPath);
            return it.value();
        }
        m_verifiedLocalUrls.erase(it);
    }

    QString diskPath = GetDiskPath(remoteUrl, isThumbnail);
    if (QFile::exists(diskPath)) {
        PathManager::TouchFile(diskPath);
        QString localUrl = QUrl::fromLocalFile(diskPath).toString();
        m_verifiedLocalUrls.insert(dedupeKey, localUrl);
        return localUrl;
    }

    if (!m_activeAndPendingUrls.contains(dedupeKey)) {
        m_activeAndPendingUrls.insert(dedupeKey);
        m_downloadQueue.enqueue({remoteUrl, diskPath, isThumbnail});
        ProcessDownloadQueue();
    }

    return QString();
}

void CoverCacheService::ProcessDownloadQueue() {
    while (m_activeDownloads < MAX_CONCURRENT_DOWNLOADS && !m_downloadQueue.isEmpty()) {
        DownloadTask task = m_downloadQueue.dequeue();
        StartDownload(task);
    }
}

void CoverCacheService::StartDownload(const DownloadTask& task) {
    m_activeDownloads++;

    QNetworkRequest request(QUrl(task.url));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_netManager->get(request);

    connect(reply, &QNetworkReply::sslErrors, this, [reply](const QList<QSslError>&) {
        reply->ignoreSslErrors();
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, task]() {
        reply->deleteLater();
        m_activeDownloads--;
        QString dedupeKey = task.url + (task.isThumbnail ? "_t" : "_f");

        if (reply->error() == QNetworkReply::NoError) {
            QByteArray data = reply->readAll();
            if (!data.isEmpty()) {
                QPointer<CoverCacheService> safeThis(this);
                QThreadPool::globalInstance()->start([safeThis, task, dedupeKey, data = std::move(data)]() {
                    bool savedOk = false;
                    QImage img;
                    if (img.loadFromData(data)) {
                        if (task.isThumbnail) {
                            img = img.scaled(140, 140, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                        }
                        if (img.save(task.localPath, "JPG", 85)) {
                            savedOk = true;
                            PathManager::TouchFile(task.localPath);
                            static std::atomic<int> s_enforceCounter{0};
                            if (++s_enforceCounter % 25 == 0) {
                                int limit = safeThis ? safeThis->GetMaxCacheMb() : 50;
                                PathManager::EnforceCacheLimit(PathManager::GetCoversDir(), limit);
                            }
                        }
                    }

                    if (safeThis) {
                        QMetaObject::invokeMethod(safeThis, [safeThis, task, dedupeKey, savedOk]() {
                            if (!safeThis) return;
                            safeThis->m_activeAndPendingUrls.remove(dedupeKey);
                            if (savedOk) {
                                QString localUrl = QUrl::fromLocalFile(task.localPath).toString();
                                safeThis->m_verifiedLocalUrls.insert(dedupeKey, localUrl);
                                emit safeThis->CoverCached(task.url, localUrl);
                            }
                        }, Qt::QueuedConnection);
                    }
                });
            } else {
                m_activeAndPendingUrls.remove(dedupeKey);
            }
        } else {
            m_activeAndPendingUrls.remove(dedupeKey);
        }

        ProcessDownloadQueue();
    });
}

void CoverCacheService::ClearMemoryCache() {
    m_verifiedLocalUrls.clear();
    m_activeAndPendingUrls.clear();
    m_downloadQueue.clear();
}

void CoverCacheService::ClearDiskCache() {
    QDir dir(PathManager::GetCoversDir());
    if (dir.exists()) {
        QFileInfoList list = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
        for (const QFileInfo& fi : list) {
            if (fi.fileName() == ".nomedia") continue;
            QFile::remove(fi.absoluteFilePath());
        }
    }
}

void CoverCacheService::ClearCache() {
    ClearMemoryCache();
    ClearDiskCache();
}

void CoverCacheService::SetMaxCacheMb(int mb) {
    m_maxCacheMb.store(std::clamp(mb, 10, 2000));
}

int CoverCacheService::GetMaxCacheMb() const {
    return m_maxCacheMb.load();
}

} // namespace services::cache
