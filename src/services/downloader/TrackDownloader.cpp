#include "TrackDownloader.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"
#include "services/network/NetworkStreamer.h"
#include "utils/parser/MpegTsDemuxer.h"
#include "utils/parser/Id3Utils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QThreadPool>
#include <memory>
#include <algorithm>
#include <iostream>
#include <QCoreApplication>
#include <QPointer>

namespace {
    QByteArray makeUInt32BE(uint32_t size) {
        QByteArray b(4, 0);
        b[0] = (size >> 24) & 0xFF;
        b[1] = (size >> 16) & 0xFF;
        b[2] = (size >> 8) & 0xFF;
        b[3] = size & 0xFF;
        return b;
    }

    QByteArray createFrame(const QByteArray& id, const QByteArray& data) {
        QByteArray frame;
        frame.append(id.left(4));
        frame.append(makeUInt32BE(data.size()));
        frame.append('\0');
        frame.append('\0');
        frame.append(data);
        return frame;
    }

    QByteArray createTextFrame(const QByteArray& id, const QString& text) {
        QByteArray data;
        data.append((char)0x01);
        data.append((char)0xFF);
        data.append((char)0xFE);
        const ushort* utf16 = text.utf16();
        data.append(reinterpret_cast<const char*>(utf16), text.length() * 2);
        data.append('\0'); data.append('\0');
        return createFrame(id, data);
    }

    QByteArray createApicFrame(const QByteArray& imageData) {
        QByteArray data;
        data.append('\0');
        data.append("image/jpeg");
        data.append('\0');
        data.append((char)0x03);
        data.append('\0');
        data.append(imageData);
        return createFrame("APIC", data);
    }

    bool InjectID3v2(const QString& srcPartPath, const QString& finalPath, const Track& track, const QByteArray& coverData) {
        QByteArray tagData;
        tagData.append(createTextFrame("TIT2", QString::fromStdString(track.title)));
        tagData.append(createTextFrame("TPE1", QString::fromStdString(track.artist)));
        if (!coverData.isEmpty()) {
            tagData.append(createApicFrame(coverData));
        }

        QByteArray header;
        header.append("ID3");
        header.append((char)0x03);
        header.append('\0');
        header.append('\0');
        header.append(Id3Utils::MakeSyncSafe(static_cast<uint32_t>(tagData.size())));

        QFile srcFile(srcPartPath);
        if (!srcFile.open(QIODevice::ReadOnly)) {
            Logger::Log(LogLevel::ERROR, "TrackDownloader: Failed to open part file for ID3 tagging: " + srcPartPath.toStdString());
            return false;
        }

        QString tempPath = finalPath + ".tmp_id3";
        QFile dstFile(tempPath);
        if (!dstFile.open(QIODevice::WriteOnly)) {
            Logger::Log(LogLevel::ERROR, "TrackDownloader: Failed to create temp file for ID3 tagging: " + tempPath.toStdString());
            srcFile.close();
            return false;
        }

        bool ioError = (dstFile.write(header) != header.size()) || (dstFile.write(tagData) != tagData.size());

        constexpr qint64 kChunkSize = 64 * 1024; // 64 KB streaming buffer
        char buffer[kChunkSize];

        while (!ioError && !srcFile.atEnd()) {
            qint64 bytesRead = srcFile.read(buffer, sizeof(buffer));
            if (bytesRead < 0) {
                ioError = true;
                break;
            }
            if (bytesRead > 0 && dstFile.write(buffer, bytesRead) != bytesRead) {
                ioError = true;
                break;
            }
        }

        srcFile.close();
        dstFile.close();

        if (ioError) {
            Logger::Log(LogLevel::ERROR, "TrackDownloader: Error while streaming audio data during ID3 tagging: " + finalPath.toStdString());
            QFile::remove(tempPath);
            return false;
        }

        if (QFile::exists(finalPath)) {
            QFile::remove(finalPath);
        }
        if (!QFile::rename(tempPath, finalPath)) {
            Logger::Log(LogLevel::ERROR, "TrackDownloader: Failed to move tagged file to destination: " + finalPath.toStdString());
            QFile::remove(tempPath);
            return false;
        }

        QFile::remove(srcPartPath);
        return true;
    }

    void CleanupStaleTempFiles(const QString& dirPath) {
        if (dirPath.isEmpty()) return;
        QDir dir(dirPath);
        if (!dir.exists()) return;
        const QStringList stale = dir.entryList(QStringList() << "*.part" << "*.tmp_id3", QDir::Files);
        for (const QString& name : stale) {
            QFile::remove(dir.filePath(name));
        }
    }
}

TrackDownloader::TrackDownloader(QObject* parent, QNetworkAccessManager* manager)
    : QObject(parent), m_manager(manager ? manager : new QNetworkAccessManager(this)) {
    const QString downloadsDir = PathManager::GetDownloadsDir();
    QDir().mkpath(downloadsDir);
    CleanupStaleTempFiles(downloadsDir);
    const QString customDir = PathManager::GetCustomDownloadsDir();
    if (!customDir.isEmpty() && customDir != downloadsDir) {
        CleanupStaleTempFiles(customDir);
    }
    const QString audioCacheDir = PathManager::GetAudioCacheDir();
    if (!audioCacheDir.isEmpty() && audioCacheDir != downloadsDir && audioCacheDir != customDir) {
        CleanupStaleTempFiles(audioCacheDir);
    }
}

TrackDownloader::~TrackDownloader() {
    for (const QString& partPath : std::as_const(m_activePartPaths)) {
        QFile::remove(partPath);
    }
    m_activePartPaths.clear();
}

void TrackDownloader::Download(const Track& track, const std::string& urlStr, const QString& customDir, std::function<void(bool success)> onFinished) {
    std::string safeName = track.GetSafeFilename();

    QString filePath = PathManager::GetDownloadFilePath(safeName, "mp3", customDir);
    QString aacPath = PathManager::GetDownloadFilePath(safeName, "aac", customDir);
    QString partPath = filePath + ".part";
    auto syncPrint = [](const std::string& text) {
        Logger::Log(LogLevel::INFO, text);
    };

    if (QFile::exists(filePath) || QFile::exists(aacPath)) {
        Logger::Log(LogLevel::INFO, "[Загрузчик] Трек уже скачан: " + safeName);
        if (onFinished) onFinished(true);
        return;
    }
    if (m_activePartPaths.contains(partPath)) {
        Logger::Log(LogLevel::INFO, "[Загрузчик] Трек уже скачивается: " + safeName);
        if (onFinished) onFinished(false);
        return;
    }

    QFileInfo fi(filePath);
    QDir().mkpath(fi.absolutePath());
    QFile::remove(partPath);

    Logger::Log(LogLevel::INFO, "[Загрузчик] Старт загрузки (Universal Native): " + safeName);

    NetworkStreamer* streamer = new NetworkStreamer(this, m_manager);
    streamer->SetThrottlingEnabled(false);
    std::shared_ptr<QFile> file = std::make_shared<QFile>(partPath);
    if (!file->open(QIODevice::WriteOnly)) {
        Logger::Log(LogLevel::ERROR, "[Ошибка] Не удалось создать временный файл для сохранения: " + safeName);
        streamer->deleteLater();
        if (onFinished) onFinished(false);
        return;
    }
    m_activePartPaths.insert(partPath);

    auto isAacFormat = std::make_shared<bool>(false);

    // Вся та логика схлопнулась вот в этот элегантный объект!
    auto demuxer = std::make_shared<MpegTsDemuxer>([file, isAacFormat](const uint8_t* payload, size_t size, AudioFormat format) {
        if (format == AudioFormat::AAC_ADTS) {
            *isAacFormat = true;
        }
        file->write(reinterpret_cast<const char*>(payload), size);
    });

    connect(streamer, &NetworkStreamer::DataReceived, [demuxer](const QByteArray& data) {
        demuxer->ProcessBytes(reinterpret_cast<const uint8_t*>(data.constData()), data.size());
    });

    QPointer<TrackDownloader> safeThis(this);

    connect(streamer, &NetworkStreamer::DownloadError, this, [safeThis, streamer, file, partPath, safeName, onFinished](const std::string& err) {
        file->close();
        QFile::remove(partPath);
        if (safeThis) {
            safeThis->m_activePartPaths.remove(partPath);
        }
        streamer->deleteLater();
        Logger::Log(LogLevel::ERROR, "[Загрузчик] Ошибка скачивания " + safeName + ": " + err);
        if (onFinished) onFinished(false);
    });

    connect(streamer, &NetworkStreamer::DownloadFinished, this, [safeThis, streamer, file, track, filePath, aacPath, partPath, safeName, isAacFormat, syncPrint, onFinished]() {
        file->close();
        streamer->deleteLater();

        if (!safeThis) {
            QFile::remove(partPath);
            if (onFinished) onFinished(false);
            return;
        }

        QString finalPath = *isAacFormat ? aacPath : filePath;
        auto finalizeAsync = [safeThis, partPath, finalPath, track, syncPrint, onFinished](const QByteArray& coverData) {
            QThreadPool::globalInstance()->start([safeThis, partPath, finalPath, track, coverData, syncPrint, onFinished]() {
                bool ok = InjectID3v2(partPath, finalPath, track, coverData);
                if (!ok) {
                    if (QFile::exists(finalPath)) {
                        QFile::remove(finalPath);
                    }
                    ok = QFile::rename(partPath, finalPath);
                    if (!ok) {
                        QFile::remove(partPath);
                    }
                }
                if (ok) {
                    syncPrint("[Загрузка] " + track.artist + " - " + track.title + " успешно сохранен.");
                } else {
                    Logger::Log(LogLevel::ERROR, "TrackDownloader: Failed to finalize download for " + finalPath.toStdString());
                }
                if (safeThis) {
                    QMetaObject::invokeMethod(safeThis, [safeThis, partPath, onFinished, ok]() {
                        if (safeThis) {
                            safeThis->m_activePartPaths.remove(partPath);
                        }
                        if (onFinished) onFinished(ok);
                    }, Qt::QueuedConnection);
                } else if (onFinished) {
                    onFinished(ok);
                }
            });
        };

        if (track.coverUrl.empty()) {
            finalizeAsync(QByteArray());
            return;
        }

        QNetworkRequest request((QUrl(QString::fromStdString(track.coverUrl))));
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
        request.setTransferTimeout(10000);
        QNetworkReply* reply = safeThis->m_manager->get(request);

        connect(reply, &QNetworkReply::finished, safeThis, [safeThis, reply, partPath, finalizeAsync, onFinished]() {
            reply->deleteLater();
            if (!safeThis) {
                QFile::remove(partPath);
                if (onFinished) onFinished(false);
                return;
            }

            QByteArray coverData;
            if (reply->error() == QNetworkReply::NoError) {
                coverData = reply->readAll();
            }

            finalizeAsync(coverData);
        });
    });

    streamer->StartDownload(urlStr);
}