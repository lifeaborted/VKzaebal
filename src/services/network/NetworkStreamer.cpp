#include "NetworkStreamer.h"
#include "utils/parser/Id3Utils.h"
#include "utils/logger/Logger.h"
#include "core/api/vk/VkDeviceManager.h"

#include <QNetworkRequest>
#include <QUrl>
#include <QStringList>
#include <QStringTokenizer>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QThreadPool>
#include <QPointer>
#include <QCoreApplication>
#include <QSslError>


static void SetupStreamingRequest(QNetworkRequest& req, const QUrl& url) {
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    // Гарантируем, что аудиопоток никогда не пишется в дисковый HTTP-кэш Qt
    req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    QString host = url.host().toLower();
    if (host.contains("vk") || host.contains("okcdn")) {
        req.setRawHeader("User-Agent", VkDeviceManager::Instance().GetAudioUserAgent().toUtf8());
        req.setRawHeader("x-vk-android-client", "new");
    } else {
        req.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36");
    }
}

NetworkStreamer::NetworkStreamer(QObject* parent, QNetworkAccessManager* manager)
    : QObject(parent), m_manager(manager ? manager : new QNetworkAccessManager(this)), m_reply(nullptr) {
    Logger::Log(LogLevel::INFO, "NetworkStreamer created.");
}

NetworkStreamer::~NetworkStreamer() {
    StopDownload();
    Logger::Log(LogLevel::INFO, "NetworkStreamer destroyed.");
}

void NetworkStreamer::StartDownload(const std::string& urlString) {
    StartDownloadWithOffset(urlString, 0);
}

void NetworkStreamer::StartDownloadWithOffset(const std::string& urlString, qint64 startByteOffset) {
    Logger::Log(LogLevel::INFO, "Starting network stream from: " + urlString +
                (startByteOffset > 0 ? " (offset=" + std::to_string(startByteOffset) + ")" : ""));
    StopDownload();
    m_decryptedMonolith.clear();
    m_decryptedMonolith.squeeze();
    m_monolithSeekTargetSec = -1.0;
    uint64_t currentGen = m_streamGeneration.load(std::memory_order_relaxed);
    m_pendingSeekPos = -1.0;
    m_totalFileSize = 0;
    m_streamType = StreamType::DirectHttp;
    m_baseUrl = QUrl(QString::fromStdString(urlString));

    QUrl url(QString::fromStdString(urlString));
    QNetworkRequest request(url);
    m_baseUrl = url;

    SetupStreamingRequest(request, url);

    bool isHls = (urlString.find(".m3u8") != std::string::npos);
    if (!isHls && startByteOffset > 0) {
        request.setRawHeader("Range", QString("bytes=%1-").arg(startByteOffset).toUtf8());
        m_bytesToSkip = startByteOffset;
        m_expectRangeResponse = true;
        m_downloadedBytes = startByteOffset;
    } else {
        m_bytesToSkip = 0;
        m_expectRangeResponse = false;
        m_downloadedBytes = 0;
    }

    m_reply = m_manager->get(request);
    connect(m_reply, &QNetworkReply::sslErrors, this, [this](const QList<QSslError>&) {
        if (m_reply) m_reply->ignoreSslErrors();
    });
    m_reply->setReadBufferSize(512 * 1024);
    m_isBytePaused = false;
    m_isTimePaused = false;
    m_downloadedPositionSec = 0.0;
    m_currentPlaybackSec = 0.0;
    m_seekStartSec = 0.0;

    if (isHls) {
        connect(m_reply, &QNetworkReply::finished, this, [this, url, currentGen]() {
            if (m_streamGeneration.load(std::memory_order_relaxed) != currentGen) {
                if (m_reply) {
                    m_reply->deleteLater();
                    m_reply = nullptr;
                }
                return;
            }
            if (m_reply && m_reply->error() == QNetworkReply::NoError) {
                QString manifest = m_reply->readAll();
                m_reply->deleteLater();
                m_reply = nullptr;

                ParseM3u8(manifest, url);
            } else {
                Logger::Log(LogLevel::ERROR, "Failed to download .m3u8 manifest");
                emit DownloadError("Failed to download .m3u8 manifest");
                if (m_reply) {
                    m_reply->deleteLater();
                    m_reply = nullptr;
                }
            }
        });
        connect(m_reply, &QNetworkReply::errorOccurred, this, &NetworkStreamer::OnErrorOccurred);
    }
    else {
        connect(m_reply, &QNetworkReply::readyRead, this, &NetworkStreamer::OnReadyRead);
        connect(m_reply, &QNetworkReply::finished, this, &NetworkStreamer::OnChunkFinished);
        connect(m_reply, &QNetworkReply::errorOccurred, this, &NetworkStreamer::OnErrorOccurred);
    }
}

void NetworkStreamer::StopDownload() {
    m_streamGeneration.fetch_add(1, std::memory_order_relaxed);
    m_chunkQueue.clear();
    m_hlsChunks.clear();
    m_currentChunk = HlsChunk();
    m_hasInitMap = false;
    m_initMapEmitted = false;
    m_initMapChunk = HlsChunk();
    m_isBytePaused = false;
    m_isTimePaused = false;
    m_bytesToSkip = 0;
    m_expectRangeResponse = false;
    m_readyChunks.clear();
    m_chunksInFlight = 0;
    m_consecutiveChunkErrors = 0;
    m_currentChunkData.clear();
    m_currentChunkData.squeeze();
    m_aesKey.clear();
    m_loadedKeyUrl = QUrl();
    m_decryptedMonolith.clear();
    m_decryptedMonolith.squeeze();
    m_monolithSeekTargetSec = -1.0;
    if (m_reply) {
        Logger::Log(LogLevel::INFO, "Aborting network stream.");
        
        m_reply->disconnect();

        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
}

void NetworkStreamer::AbortInFlightChunks() {
    m_streamGeneration.fetch_add(1, std::memory_order_relaxed);
    m_chunkQueue.clear();
    m_currentChunk = HlsChunk();
    m_isBytePaused = false;
    m_isTimePaused = false;
    m_bytesToSkip = 0;
    m_expectRangeResponse = false;
    m_readyChunks.clear();
    m_chunksInFlight = 0;
    m_consecutiveChunkErrors = 0;
    m_currentChunkData.clear();
    m_currentChunkData.squeeze();
    if (m_reply) {
        Logger::Log(LogLevel::INFO, "NetworkStreamer: Aborting in-flight reply for seek.");
        m_reply->disconnect();
        m_reply->abort();
        m_reply->deleteLater();
        m_reply = nullptr;
    }
}

void NetworkStreamer::ParseM3u8(const QString& manifestData, const QUrl& baseUrl) {
    QRegularExpression keyRegex("#EXT-X-KEY:METHOD=([A-Za-z0-9_-]+)(?:,URI=\"([^\"]+)\")?(?:,IV=(?:0x)?([0-9a-fA-F]+))?");
    QRegularExpression seqRegex("#EXT-X-MEDIA-SEQUENCE:(\\d+)");
    QRegularExpression mapRegex("#EXT-X-MAP:.*URI=\"([^\"]+)\"");

    uint64_t currentMediaSeq = 0;
    QRegularExpressionMatch seqMatch = seqRegex.match(manifestData);
    if (seqMatch.hasMatch()) {
        currentMediaSeq = seqMatch.captured(1).toULongLong();
    }
    m_baseMediaSequence = currentMediaSeq;
    uint64_t nextEmitSeq = 0;
    m_nextEmitSequence = 0;
    m_readyChunks.clear();
    m_chunksInFlight = 0;
    m_hasInitMap = false;
    m_initMapEmitted = false;
    m_initMapChunk = HlsChunk();

    QUrlQuery baseQuery(baseUrl);
    m_hlsChunks.clear();
    m_chunkQueue.clear();

    bool currentIsEncrypted = false;
    QUrl currentKeyUrl;
    QByteArray currentIv;
    double currentDuration = 0.0;
    bool hasAnyEncrypted = false;

    for (auto rawLine : QStringTokenizer{manifestData, u'\n'}) {
        QStringView trimmed = rawLine.trimmed();

        QRegularExpressionMatch match = keyRegex.match(trimmed);
        if (match.hasMatch()) {
            QString method = match.captured(1).toUpper();
            if (method == "NONE") {
                currentIsEncrypted = false;
                currentKeyUrl = QUrl();
                currentIv.clear();
            } else if (method == "AES-128") {
                currentIsEncrypted = true;
                hasAnyEncrypted = true;
                currentKeyUrl = baseUrl.resolved(QUrl(match.captured(2)));

                QUrlQuery keyQuery(currentKeyUrl);
                for (const auto& item : baseQuery.queryItems()) {
                    if (!keyQuery.hasQueryItem(item.first)) {
                        keyQuery.addQueryItem(item.first, item.second);
                    }
                }
                currentKeyUrl.setQuery(keyQuery);

                if (!match.captured(3).isEmpty()) {
                    currentIv = QByteArray::fromHex(match.captured(3).toUtf8());
                } else {
                    currentIv.clear();
                }
            }
            continue;
        }

        if (!m_hasInitMap && trimmed.startsWith(u"#EXT-X-MAP:")) {
            QRegularExpressionMatch mapMatch = mapRegex.match(trimmed);
            if (mapMatch.hasMatch()) {
                QUrl mapUrl = baseUrl.resolved(QUrl(mapMatch.captured(1)));
                QUrlQuery mapQuery(mapUrl);
                for (const auto& item : baseQuery.queryItems()) {
                    if (!mapQuery.hasQueryItem(item.first)) {
                        mapQuery.addQueryItem(item.first, item.second);
                    }
                }
                mapUrl.setQuery(mapQuery);

                m_initMapChunk = HlsChunk();
                m_initMapChunk.url = mapUrl;
                m_initMapChunk.durationSec = 0.0;
                m_initMapChunk.isEncrypted = currentIsEncrypted;
                m_initMapChunk.keyUrl = currentKeyUrl;
                m_initMapChunk.iv = currentIv;
                m_initMapChunk.mediaSequence = currentMediaSeq;
                m_initMapChunk.emitSequence = nextEmitSeq++;

                m_hasInitMap = true;
                m_chunkQueue.enqueue(m_initMapChunk);
                Logger::Log(LogLevel::INFO, "NetworkStreamer: Parsed EXT-X-MAP init segment: " + mapUrl.toString().toStdString());
            }
            continue;
        }

        if (trimmed.startsWith(u"#EXTINF:")) {
            QStringView valStr = trimmed.sliced(8);
            auto commaPos = valStr.indexOf(u',');
            if (commaPos != -1) valStr = valStr.first(commaPos);
            currentDuration = valStr.toDouble();
            continue;
        }

        if (trimmed.isEmpty() || trimmed.startsWith(u'#')) continue;

        QUrl chunkUrl = baseUrl.resolved(QUrl(trimmed.toString()));
        QUrlQuery chunkQuery(chunkUrl);
        for (const auto& item : baseQuery.queryItems()) {
            if (!chunkQuery.hasQueryItem(item.first)) {
                chunkQuery.addQueryItem(item.first, item.second);
            }
        }
        chunkUrl.setQuery(chunkQuery);

        HlsChunk chunk;
        chunk.url = chunkUrl;
        chunk.durationSec = currentDuration;
        chunk.isEncrypted = currentIsEncrypted;
        chunk.keyUrl = currentKeyUrl;
        chunk.iv = currentIv;
        chunk.mediaSequence = currentMediaSeq++;
        chunk.emitSequence = nextEmitSeq++;

        m_hlsChunks.push_back(chunk);
        m_chunkQueue.enqueue(chunk);
    }

    if (m_hlsChunks.size() == 1 && hasAnyEncrypted) {
        m_streamType = StreamType::EncryptedMonolith;
    } else if (hasAnyEncrypted) {
        m_streamType = StreamType::HlsEncrypted;
    } else {
        m_streamType = StreamType::HlsUnencrypted;
    }

    Logger::Log(LogLevel::INFO, "Parsed " + std::to_string(m_hlsChunks.size()) + " audio chunks. Has Encrypted: " + (hasAnyEncrypted ? "Yes" : "No"));
    if (m_pendingSeekPos >= 0.0) {
        double pos = m_pendingSeekPos;
        m_pendingSeekPos = -1.0;
        SeekTo(pos);
    } else {
        DownloadNextChunk();
    }
}

void NetworkStreamer::DownloadKey(const QUrl& keyUrl) {
    Logger::Log(LogLevel::INFO, "Downloading AES-128 key: " + keyUrl.toString().toStdString());
    m_loadedKeyUrl = keyUrl;
    QNetworkRequest request(keyUrl);
    SetupStreamingRequest(request, keyUrl);

    m_reply = m_manager->get(request);
    connect(m_reply, &QNetworkReply::sslErrors, this, [this](const QList<QSslError>&) {
        if (m_reply) m_reply->ignoreSslErrors();
    });

    uint64_t currentGen = m_streamGeneration.load(std::memory_order_relaxed);
    connect(m_reply, &QNetworkReply::finished, this, [this, currentGen]() {
        if (m_streamGeneration.load(std::memory_order_relaxed) != currentGen) {
            if (m_reply) {
                m_reply->deleteLater();
                m_reply = nullptr;
            }
            return;
        }
        if (m_reply && m_reply->error() == QNetworkReply::NoError) {
            m_aesKey = m_reply->readAll();
            if (m_aesKey.isEmpty()) {
                Logger::Log(LogLevel::ERROR, "Downloaded AES key is empty.");
                m_loadedKeyUrl = QUrl();
                m_reply->deleteLater();
                m_reply = nullptr;
                emit DownloadError("Downloaded AES key is empty");
                return;
            }
            Logger::Log(LogLevel::INFO, "AES key downloaded successfully.");

            m_reply->deleteLater();
            m_reply = nullptr;

            StartChunkDownload();
        } else {
            std::string errStr = m_reply ? m_reply->errorString().toStdString() : "Unknown error";
            Logger::Log(LogLevel::ERROR, "Failed to download AES key: " + errStr);
            m_loadedKeyUrl = QUrl();
            m_aesKey.clear();
            if (m_reply) {
                m_reply->deleteLater();
                m_reply = nullptr;
            }
            emit DownloadError("Failed to download AES key: " + errStr);
        }
    });
}

void NetworkStreamer::DownloadNextChunk() {
    if (IsPaused()) {
        Logger::Log(LogLevel::INFO, "NetworkStreamer: Download paused (watermark). Not dequeuing next chunk.");
        return;
    }

    if (m_chunkQueue.isEmpty()) {
        if (m_readyChunks.empty() && !m_reply && m_chunksInFlight == 0) {
            Logger::Log(LogLevel::INFO, "All chunks downloaded and processed for current track.");
            emit DownloadFinished();
        }
        return;
    }

    m_currentChunk = m_chunkQueue.dequeue();

    if (m_currentChunk.isEncrypted && (m_aesKey.isEmpty() || m_loadedKeyUrl != m_currentChunk.keyUrl)) {
        DownloadKey(m_currentChunk.keyUrl);
        return;
    }

    StartChunkDownload();
}

void NetworkStreamer::StartChunkDownload() {
    m_currentChunkData.clear();
    m_currentChunkData.reserve(128 * 1024);

    Logger::Log(LogLevel::INFO, "StartChunkDownload: seq=" + std::to_string(m_currentChunk.mediaSequence) +
                " url=" + m_currentChunk.url.fileName().toStdString());

    QNetworkRequest request(m_currentChunk.url);
    SetupStreamingRequest(request, m_currentChunk.url);

    m_reply = m_manager->get(request);
    connect(m_reply, &QNetworkReply::sslErrors, this, [this](const QList<QSslError>&) {
        if (m_reply) m_reply->ignoreSslErrors();
    });
    m_reply->setReadBufferSize(512 * 1024);

    connect(m_reply, &QNetworkReply::readyRead, this, &NetworkStreamer::OnReadyRead);
    connect(m_reply, &QNetworkReply::finished, this, &NetworkStreamer::OnChunkFinished);
    connect(m_reply, &QNetworkReply::errorOccurred, this, &NetworkStreamer::OnErrorOccurred);
}

void NetworkStreamer::OnReadyRead() {
    if (!m_reply) return;
    if (IsPaused()) return;

    if (m_streamType == StreamType::DirectHttp && (m_totalFileSize == 0 || m_expectRangeResponse)) {
        m_expectRangeResponse = false;
        int statusCode = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (statusCode == 206) {
            m_bytesToSkip = 0; // Range header was respected by server
            if (m_totalFileSize == 0) {
                QByteArray cr = m_reply->rawHeader("Content-Range");
                if (!cr.isEmpty()) {
                    int slashIdx = cr.lastIndexOf('/');
                    if (slashIdx != -1) {
                        m_totalFileSize = cr.mid(slashIdx + 1).toLongLong();
                    }
                }
            }
        }
        if (m_totalFileSize == 0) {
            m_totalFileSize = m_reply->header(QNetworkRequest::ContentLengthHeader).toLongLong();
        }

        if (m_pendingSeekPos > 0.0 && m_totalFileSize > 0 && m_trackDurationSec > 0) {
            double pos = m_pendingSeekPos;
            m_pendingSeekPos = -1.0;
            SeekTo(pos);
            return;
        }
    }

    QByteArray newData = m_reply->readAll();

    if (m_streamType != StreamType::DirectHttp) {
        m_currentChunkData.append(newData);
    } else {
        if (m_bytesToSkip > 0) {
            qint64 skipNow = std::min<qint64>(static_cast<qint64>(newData.size()), m_bytesToSkip);
            newData.remove(0, skipNow);
            m_bytesToSkip -= skipNow;
        }

        if (!newData.isEmpty()) {
            m_downloadedBytes += newData.size();
            if (m_totalFileSize > 0 && m_trackDurationSec > 0) {
                m_downloadedPositionSec = m_seekStartSec +
                    (static_cast<double>(m_downloadedBytes) / static_cast<double>(m_totalFileSize)) *
                    static_cast<double>(m_trackDurationSec);
                if (m_throttlingEnabled && m_downloadedPositionSec - m_currentPlaybackSec >= BUFFER_AHEAD_MAX && !m_isTimePaused) {
                    m_isTimePaused = true;
                    Logger::Log(LogLevel::INFO, "Time buffer window limit reached (downloaded=" +
                                std::to_string(m_downloadedPositionSec) + "s, pos=" +
                                std::to_string(m_currentPlaybackSec) + "s). Pausing network read.");
                }
            }
            emit DataReceived(newData);
        }
    }
}

void NetworkStreamer::OnChunkFinished() {
    if (!m_reply) return;

    QNetworkReply* reply = m_reply;
    m_reply = nullptr;
    reply->deleteLater();

    Logger::Log(LogLevel::INFO, "OnChunkFinished: url=" + reply->url().fileName().toStdString() +
                " err=" + std::to_string(reply->error()) +
                " bytes=" + std::to_string(reply->bytesAvailable()));

    if (reply->error() != QNetworkReply::NoError) {
        Logger::Log(LogLevel::ERROR, "OnChunkFinished network error: " + reply->errorString().toStdString());
        if (m_streamType == StreamType::DirectHttp) {
            emit DownloadFinished();
        } else {
            m_consecutiveChunkErrors++;
            DeliverChunk(m_currentChunk.emitSequence, QByteArray(), m_streamGeneration.load(std::memory_order_relaxed), false);
            if (m_consecutiveChunkErrors >= 3) {
                emit DownloadError("HLS stream failed after 3 consecutive chunk errors: " + reply->errorString().toStdString());
                return;
            }
            if (!IsPaused() && !m_chunkQueue.isEmpty()) {
                DownloadNextChunk();
            } else if (m_chunkQueue.isEmpty() && m_readyChunks.empty() && m_chunksInFlight == 0) {
                emit DownloadFinished();
            }
        }
        return;
    }
    m_consecutiveChunkErrors = 0;

    QByteArray newData = reply->readAll();
    if (m_streamType == StreamType::DirectHttp) {
        if (m_bytesToSkip > 0) {
            qint64 skipNow = std::min<qint64>(static_cast<qint64>(newData.size()), m_bytesToSkip);
            newData.remove(0, skipNow);
            m_bytesToSkip -= skipNow;
        }
        if (!newData.isEmpty()) {
            m_downloadedBytes += newData.size();
            if (m_totalFileSize > 0 && m_trackDurationSec > 0) {
                m_downloadedPositionSec = m_seekStartSec +
                    (static_cast<double>(m_downloadedBytes) / static_cast<double>(m_totalFileSize)) *
                    static_cast<double>(m_trackDurationSec);
                if (m_throttlingEnabled && m_downloadedPositionSec - m_currentPlaybackSec >= BUFFER_AHEAD_MAX && !m_isTimePaused) {
                    m_isTimePaused = true;
                    Logger::Log(LogLevel::INFO, "Time buffer window limit reached (downloaded=" +
                                std::to_string(m_downloadedPositionSec) + "s, pos=" +
                                std::to_string(m_currentPlaybackSec) + "s). Pausing network read.");
                }
            }
            emit DataReceived(newData);
        }
        emit DownloadFinished();
        return;
    }

    m_currentChunkData.append(newData);

    // HLS Stream
    HlsChunk completedChunk = m_currentChunk;
    QByteArray chunkData = std::move(m_currentChunkData);
    m_currentChunkData.clear();

    uint64_t mediaSeq = completedChunk.mediaSequence;
    uint64_t emitSeq = completedChunk.emitSequence;
    bool isInitMapChunk = m_hasInitMap && !m_initMapEmitted && (completedChunk.url == m_initMapChunk.url);
    uint64_t currentGen = m_streamGeneration.load(std::memory_order_relaxed);

    m_downloadedPositionSec += completedChunk.durationSec;
    if (m_throttlingEnabled && m_downloadedPositionSec - m_currentPlaybackSec >= BUFFER_AHEAD_MAX && !m_isTimePaused) {
        m_isTimePaused = true;
        Logger::Log(LogLevel::INFO, "Time buffer window limit reached (downloaded=" +
                    std::to_string(m_downloadedPositionSec) + "s, pos=" +
                    std::to_string(m_currentPlaybackSec) + "s). Pausing network read.");
    }

    // --- PIPELINING: Скачивание следующего чанка запускаем СРАЗУ, не дожидаясь окончания дешифровки! ---
    if (!IsPaused() && !m_chunkQueue.isEmpty()) {
        DownloadNextChunk();
    }

    if (completedChunk.isEncrypted) {
        // Защита от мусорных HTML-страниц от ВК
        if (chunkData.startsWith("<!DOCTYPE") || chunkData.startsWith("<html")) {
            Logger::Log(LogLevel::ERROR, "NetworkStreamer: Returned HTML instead of audio!");
            DeliverChunk(emitSeq, QByteArray(), currentGen, false);
            return;
        }

        m_chunksInFlight++;
        QByteArray key = m_aesKey;
        QByteArray iv = completedChunk.iv;
        QPointer<NetworkStreamer> safeThis(this);

        QThreadPool::globalInstance()->start([safeThis, chunkData = std::move(chunkData), key, iv, mediaSeq, emitSeq, isInitMapChunk, currentGen]() mutable {
            if (chunkData.isEmpty() || !safeThis || safeThis->m_streamGeneration.load(std::memory_order_relaxed) != currentGen) {
                if (safeThis) {
                    QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, emitSeq, currentGen]() {
                        if (safeThis) safeThis->DeliverChunk(emitSeq, QByteArray(), currentGen, true);
                    }, Qt::QueuedConnection);
                }
                return;
            }

            uint8_t firstByte = static_cast<uint8_t>(chunkData[0]);
            bool willDecrypt = !(firstByte == 0x47 && chunkData.size() % 188 == 0);
            if (willDecrypt) {
                int id3Size = 0;
                size_t parsedId3 = Id3Utils::ParseHeaderTotalSize(
                    reinterpret_cast<const uint8_t*>(chunkData.constData()),
                    static_cast<size_t>(chunkData.size()));
                if (parsedId3 > 0 && parsedId3 <= static_cast<size_t>(chunkData.size())) {
                    id3Size = static_cast<int>(parsedId3);
                }

                int cipherSize = chunkData.size() - id3Size;
                if (cipherSize > 0) {
                    if (cipherSize % 16 != 0) {
                        int padding = 16 - (cipherSize % 16);
                        chunkData.append(padding, '\0');
                        cipherSize += padding;
                    }

                    if (key.size() == 16) {
                        QByteArray currentIV = iv;
                        if (currentIV.size() != 16) {
                            if (currentIV.isEmpty()) {
                                currentIV = QByteArray(16, 0);
                                uint64_t tempSeq = mediaSeq;
                                for (int i = 15; i >= 8; --i) {
                                    currentIV[i] = tempSeq & 0xFF;
                                    tempSeq >>= 8;
                                }
                            } else {
                                currentIV.resize(16, '\0');
                            }
                        }

                        struct AES_ctx ctx;
                        AES_init_ctx_iv(&ctx, reinterpret_cast<const uint8_t*>(key.constData()),
                                              reinterpret_cast<const uint8_t*>(currentIV.constData()));

                        uint8_t* cipherDataPtr = reinterpret_cast<uint8_t*>(chunkData.data()) + id3Size;
                        AES_CBC_decrypt_buffer(&ctx, cipherDataPtr, cipherSize);

                        // Удаляем PKCS#7 паддинг после дешифровки AES-128
                        if (chunkData.size() > id3Size) {
                            uint8_t pad = static_cast<uint8_t>(chunkData[chunkData.size() - 1]);
                            if (pad > 0 && pad <= 16 && (chunkData.size() - id3Size) >= pad) {
                                bool validPad = true;
                                for (int p = 0; p < pad; ++p) {
                                    if (static_cast<uint8_t>(chunkData[chunkData.size() - 1 - p]) != pad) {
                                        validPad = false;
                                        break;
                                    }
                                }
                                if (validPad) {
                                    chunkData.chop(pad);
                                }
                            }
                        }

                        // Удаляем ID3-тег, если он предшествовал аудиоданным
                        if (id3Size > 0 && chunkData.size() >= id3Size) {
                            chunkData.remove(0, id3Size);
                        }

                        // Для MPEG-TS потоков: отсекаем неполные TS-пакеты на конце чанка
                        if (chunkData.size() >= 188 && static_cast<uint8_t>(chunkData[0]) == 0x47) {
                            size_t remainder = chunkData.size() % 188;
                            if (remainder != 0) {
                                chunkData.chop(static_cast<qsizetype>(remainder));
                            }
                        }
                    } else {
                        chunkData.clear();
                    }
                }
            }

            if (!safeThis || safeThis->m_streamGeneration.load(std::memory_order_relaxed) != currentGen) {
                if (safeThis) {
                    QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, emitSeq, currentGen]() {
                        if (safeThis) safeThis->DeliverChunk(emitSeq, QByteArray(), currentGen, true);
                    }, Qt::QueuedConnection);
                }
                return;
            }

            QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, chunkData = std::move(chunkData), emitSeq, isInitMapChunk, currentGen]() mutable {
                if (safeThis) {
                    if (isInitMapChunk && !chunkData.isEmpty() && safeThis->m_streamGeneration.load(std::memory_order_relaxed) == currentGen) {
                        safeThis->m_initMapEmitted = true;
                    }
                    safeThis->DeliverChunk(emitSeq, std::move(chunkData), currentGen, true);
                }
            }, Qt::QueuedConnection);
        });
    } else {
        // Незашифрованный HLS чанк (например, seg-01 или seg-02 в выборочно зашифрованном манифесте ВК)
        if (!chunkData.isEmpty()) {
            size_t parsedId3 = Id3Utils::ParseHeaderTotalSize(
                reinterpret_cast<const uint8_t*>(chunkData.constData()),
                static_cast<size_t>(chunkData.size()));
            if (parsedId3 > 0 && parsedId3 <= static_cast<size_t>(chunkData.size())) {
                chunkData.remove(0, static_cast<qsizetype>(parsedId3));
            }
            if (chunkData.size() >= 188 && static_cast<uint8_t>(chunkData[0]) == 0x47) {
                size_t rem = chunkData.size() % 188;
                if (rem != 0) {
                    chunkData.chop(static_cast<qsizetype>(rem));
                }
            }
        }
        if (isInitMapChunk && !chunkData.isEmpty()) {
            m_initMapEmitted = true;
        }
        DeliverChunk(emitSeq, std::move(chunkData), currentGen, false);
    }
}

void NetworkStreamer::DeliverChunk(uint64_t seq, QByteArray data, uint64_t currentGen, bool wasEncrypted) {
    if (m_streamGeneration.load(std::memory_order_relaxed) != currentGen) {
        return;
    }

    if (wasEncrypted) {
        m_chunksInFlight--;
        if (m_chunksInFlight < 0) m_chunksInFlight = 0;
    }

    m_readyChunks[seq] = std::move(data);

    // Дрейним реордер-буфер строго по возрастанию seq
    while (!m_readyChunks.empty() && m_readyChunks.begin()->first == m_nextEmitSequence) {
        auto it = m_readyChunks.begin();
        QByteArray chunkToEmit = std::move(it->second);
        uint64_t emittedSeq = it->first;
        m_readyChunks.erase(it);
        m_nextEmitSequence++;

        if (!chunkToEmit.isEmpty()) {
            if (m_streamType == StreamType::EncryptedMonolith) {
                if (chunkToEmit.size() <= MAX_MONOLITH_CACHE_BYTES) {
                    m_decryptedMonolith = chunkToEmit;
                }
                if (m_monolithSeekTargetSec >= 0.0) {
                    double target = m_monolithSeekTargetSec;
                    m_monolithSeekTargetSec = -1.0;
                    if (!m_decryptedMonolith.isEmpty()) {
                        EmitMonolithSliceFrom(target);
                        return;
                    }
                }
            }
            Logger::Log(LogLevel::INFO, "Emitted chunk seq=" + std::to_string(emittedSeq) + " size=" + std::to_string(chunkToEmit.size()));
            emit DataReceived(chunkToEmit);
        }
    }

    if (m_chunkQueue.isEmpty() && m_readyChunks.empty() && !m_reply && m_chunksInFlight == 0) {
        Logger::Log(LogLevel::INFO, "All chunks downloaded and processed for current track.");
        emit DownloadFinished();
    }
}

void NetworkStreamer::UpdatePlaybackPosition(double currentSeconds) {
    m_currentPlaybackSec = currentSeconds;
    if (m_isTimePaused) {
        bool canResume = (m_streamType != StreamType::DirectHttp) ||
                         (m_totalFileSize > 0 && m_trackDurationSec > 0);
        if (canResume && (m_downloadedPositionSec - m_currentPlaybackSec <= BUFFER_AHEAD_MIN)) {
            m_isTimePaused = false;
            Logger::Log(LogLevel::INFO, "Time buffer window below threshold (downloaded=" +
                        std::to_string(m_downloadedPositionSec) + "s, pos=" +
                        std::to_string(m_currentPlaybackSec) + "s).");
            TryResumeNetworkRead();
        }
    }
}

void NetworkStreamer::PauseDownload() {
    if (!m_isBytePaused) {
        m_isBytePaused = true;
        Logger::Log(LogLevel::INFO, "Byte buffer limit reached (downloaded=" +
                    std::to_string(m_downloadedPositionSec) + "s, pos=" +
                    std::to_string(m_currentPlaybackSec) + "s). Pausing network read.");
    }
}

void NetworkStreamer::ResumeDownload() {
    if (m_isBytePaused) {
        m_isBytePaused = false;
        Logger::Log(LogLevel::INFO, "Byte buffer below low watermark (downloaded=" +
                    std::to_string(m_downloadedPositionSec) + "s, pos=" +
                    std::to_string(m_currentPlaybackSec) + "s).");
        TryResumeNetworkRead();
    }
}

void NetworkStreamer::TryResumeNetworkRead() {
    if (IsPaused()) return;
    Logger::Log(LogLevel::INFO, "Resuming network read.");
    if (m_streamType == StreamType::DirectHttp) {
        if (m_reply && m_reply->bytesAvailable() > 0) {
            OnReadyRead();
        }
    } else {
        if (!m_reply && !m_chunkQueue.isEmpty()) {
            DownloadNextChunk();
        }
    }
}

void NetworkStreamer::OnErrorOccurred(QNetworkReply::NetworkError code) {
    if (m_reply) {
        std::string err = m_reply->errorString().toStdString();
        Logger::Log(LogLevel::ERROR, "Network error (" + std::to_string(code) + "): " + err);
        if (m_streamType == StreamType::DirectHttp || m_streamType == StreamType::Unknown) {
            emit DownloadError(err);
        }
    }
}

void NetworkStreamer::SeekTo(double targetSeconds) {
    if (m_hlsChunks.isEmpty() && m_totalFileSize == 0) {
        m_pendingSeekPos = targetSeconds;
        Logger::Log(LogLevel::INFO, "NetworkStreamer: Manifest not loaded yet. Seek deferred to " + std::to_string(targetSeconds) + "s.");
        return;
    }
    AbortInFlightChunks();
    m_currentChunkData.clear();
    emit SeekStarted();

    if (m_streamType == StreamType::DirectHttp) {
        if (m_totalFileSize > 0 && m_trackDurationSec > 0) {
            m_downloadedBytes = 0;
            m_seekStartSec = targetSeconds;
            m_downloadedPositionSec = targetSeconds;
            m_currentPlaybackSec = targetSeconds;
            m_isBytePaused = false;
            m_isTimePaused = false;
            qint64 targetByte = static_cast<qint64>((targetSeconds / m_trackDurationSec) * m_totalFileSize);
            m_bytesToSkip = targetByte;
            m_expectRangeResponse = true;
            Logger::Log(LogLevel::INFO, "NetworkStreamer: [Direct HTTP] Requesting bytes=" + std::to_string(targetByte) + "-");

            QNetworkRequest request(m_baseUrl);
            request.setRawHeader("Range", QString("bytes=%1-").arg(targetByte).toUtf8());
            SetupStreamingRequest(request, m_baseUrl);

            m_reply = m_manager->get(request);
            connect(m_reply, &QNetworkReply::sslErrors, this, [this](const QList<QSslError>&) {
                if (m_reply) m_reply->ignoreSslErrors();
            });
            m_reply->setReadBufferSize(512 * 1024);
            connect(m_reply, &QNetworkReply::readyRead, this, &NetworkStreamer::OnReadyRead);
            connect(m_reply, &QNetworkReply::finished, this, &NetworkStreamer::OnChunkFinished);
            connect(m_reply, &QNetworkReply::errorOccurred, this, &NetworkStreamer::OnErrorOccurred);
        }
    }
    else if (m_streamType == StreamType::HlsEncrypted || m_streamType == StreamType::HlsUnencrypted) {
        double accumulatedTime = 0.0;
        int targetIndex = 0;

        for (int i = 0; i < m_hlsChunks.size(); ++i) {
            if (accumulatedTime + m_hlsChunks[i].durationSec > targetSeconds) {
                targetIndex = i;
                break;
            }

            if (i == m_hlsChunks.size() - 1) {
                targetIndex = i;
                break;
            }
            accumulatedTime += m_hlsChunks[i].durationSec;
        }

        if (targetSeconds > accumulatedTime + m_hlsChunks[targetIndex].durationSec) {
            targetSeconds = accumulatedTime + m_hlsChunks[targetIndex].durationSec - 0.1;
        }



        m_chunkQueue.clear();
        uint64_t seekEmitSeq = 0;
        if (m_hasInitMap && !m_initMapEmitted) {
            HlsChunk initCopy = m_initMapChunk;
            initCopy.emitSequence = seekEmitSeq++;
            m_chunkQueue.enqueue(initCopy);
        }
        for (int i = targetIndex; i < m_hlsChunks.size(); ++i) {
            HlsChunk c = m_hlsChunks[i];
            c.emitSequence = seekEmitSeq++;
            m_chunkQueue.enqueue(c);
        }
        m_nextEmitSequence = 0;
        m_readyChunks.clear();
        m_chunksInFlight = 0;
        m_isBytePaused = false;
        m_isTimePaused = false;
        m_currentPlaybackSec = targetSeconds;
        m_downloadedPositionSec = accumulatedTime;

        double skipSeconds = targetSeconds - accumulatedTime;
        if (skipSeconds < 0.0) skipSeconds = 0.0;

        emit ExactSeekOffset(skipSeconds);

        Logger::Log(LogLevel::INFO, "NetworkStreamer: Jumping to chunk " + std::to_string(targetIndex) + ". Skip PCM: " + std::to_string(skipSeconds) + "s");
        DownloadNextChunk();
    }
    else if (m_streamType == StreamType::EncryptedMonolith) {
        if (!m_decryptedMonolith.isEmpty()) {
            EmitMonolithSliceFrom(targetSeconds);
        } else if (!m_hlsChunks.isEmpty()) {
            m_monolithSeekTargetSec = targetSeconds;
            m_chunkQueue.clear();
            HlsChunk c = m_hlsChunks[0];
            c.emitSequence = 0;
            m_chunkQueue.enqueue(c);
            m_nextEmitSequence = 0;
            m_readyChunks.clear();
            m_chunksInFlight = 0;
            m_isBytePaused = false;
            m_isTimePaused = false;
            Logger::Log(LogLevel::INFO, "NetworkStreamer: [EncryptedMonolith] Downloading monolith to seek to " + std::to_string(targetSeconds) + "s.");
            DownloadNextChunk();
        }
    }
}

void NetworkStreamer::EmitMonolithSliceFrom(double targetSeconds) {
    double totalDur = (!m_hlsChunks.isEmpty() && m_hlsChunks[0].durationSec > 0.0)
        ? m_hlsChunks[0].durationSec
        : static_cast<double>(m_trackDurationSec);
    if (targetSeconds < 0.0) targetSeconds = 0.0;
    if (totalDur > 0.0 && targetSeconds > totalDur) targetSeconds = totalDur;

    qint64 totalSize = m_decryptedMonolith.size();
    qint64 targetByte = (totalDur > 0.0 && totalSize > 0)
        ? static_cast<qint64>((targetSeconds / totalDur) * static_cast<double>(totalSize))
        : 0;
    if (targetByte < 0) targetByte = 0;
    if (totalSize > 0 && targetByte >= totalSize) targetByte = totalSize - 1;

    double skipSeconds = 0.0;
    if (totalSize >= 188 && static_cast<uint8_t>(m_decryptedMonolith[0]) == 0x47) {
        targetByte -= (targetByte % 188);
        double byteSec = (totalDur > 0.0)
            ? (static_cast<double>(targetByte) / static_cast<double>(totalSize)) * totalDur
            : 0.0;
        skipSeconds = std::max(0.0, targetSeconds - byteSec);
    } else if (totalSize > 1) {
        qint64 scanEnd = std::min<qint64>(targetByte + 8192, totalSize - 1);
        for (qint64 i = targetByte; i < scanEnd; ++i) {
            uint8_t b0 = static_cast<uint8_t>(m_decryptedMonolith[static_cast<qsizetype>(i)]);
            uint8_t b1 = static_cast<uint8_t>(m_decryptedMonolith[static_cast<qsizetype>(i + 1)]);
            if (b0 == 0xFF && (b1 & 0xE0) == 0xE0) {
                targetByte = i;
                break;
            }
        }
        skipSeconds = 0.0;
    }

    m_currentPlaybackSec = targetSeconds;
    m_downloadedPositionSec = totalDur;
    m_isBytePaused = false;
    m_isTimePaused = false;

    Logger::Log(LogLevel::INFO, "NetworkStreamer: [EncryptedMonolith] Seeking to " + std::to_string(targetSeconds) +
                "s (byte=" + std::to_string(targetByte) + "/" + std::to_string(totalSize) +
                ", skipPcm=" + std::to_string(skipSeconds) + "s)");
    emit ExactSeekOffset(skipSeconds);
    emit DataReceived(m_decryptedMonolith.mid(static_cast<qsizetype>(targetByte)));
    emit DownloadFinished();
}