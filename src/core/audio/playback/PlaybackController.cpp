#include "PlaybackController.h"
#include "core/audio/IAudioEngine.h"
#include "core/playlist/PlaylistManager.h"
#include "core/api/IAudioProvider.h"
#include "services/network/NetworkStreamer.h"
#include "services/downloader/TrackDownloader.h"
#include "services/config/ConfigurationService.h"
#include "services/database/DatabaseManager.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"

#include <QFile>
#include <QTimer>
#include <QPointer>
#include <QCoreApplication>
#include <QSettings>
#include <QThreadPool>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSslError>

#include "core/api/vk/VkDeviceManager.h"

PlaybackController::PlaybackController(IAudioEngine& audio, PlaylistManager& playlist, NetworkStreamer& streamer, QNetworkAccessManager* nam, QObject* parent)
    : QObject(parent), m_audio(audio), m_playlist(playlist), m_streamer(streamer), m_nam(nam) {
    if (!m_nam) {
        m_nam = new QNetworkAccessManager(this);
    }
    m_debounceTimer = new QTimer(this);
    m_debounceTimer->setSingleShot(true);
    connect(m_debounceTimer, &QTimer::timeout, this, [this]() {
        ExecuteAttemptPlay(m_pendingTrack, 1, m_pendingGen);
    });

    connect(&m_streamer, &NetworkStreamer::DataReceived, this, [this](const QByteArray& data) {
        m_streamErrorCount = 0;
        if (!data.isEmpty()) {
            m_hasReceivedAudioData = true;
        }
        if (!m_currentStreamTruncatedOrSeeked) {
            if (m_currentStreamBuffer.size() + data.size() <= 6 * 1024 * 1024) {
                m_currentStreamBuffer.append(data);
            } else {
                m_currentStreamTruncatedOrSeeked = true;
                m_currentStreamBuffer.clear();
                m_currentStreamBuffer.squeeze();
            }
        }
    });

    connect(&m_streamer, &NetworkStreamer::DownloadFinished, this, [this]() {
        if (!m_currentStreamTruncatedOrSeeked && !m_currentStreamBuffer.isEmpty()) {
            m_currentStreamComplete = true;
        }
    });

    connect(&m_streamer, &NetworkStreamer::SeekStarted, this, [this]() {
        m_currentStreamTruncatedOrSeeked = true;
        m_currentStreamComplete = false;
        m_currentStreamBuffer.clear();
        m_currentStreamBuffer.squeeze();
    });

    connect(&m_streamer, &NetworkStreamer::DownloadError, this, [this](const std::string& err) {
        Logger::Log(LogLevel::WARNING, "PlaybackController: Streamer download error: " + err);
        m_streamErrorCount++;
        IAudioProvider* provider = (m_providerResolver && !m_currentPlayingTrack.source.empty())
            ? m_providerResolver(m_currentPlayingTrack.source)
            : m_currentProvider;

        if (m_streamErrorCount <= 1 && !m_hasReceivedAudioData && !m_currentPlayingTrack.artist.empty() && provider) {
            std::string query = m_currentPlayingTrack.artist + " " + m_currentPlayingTrack.title;
            Logger::Log(LogLevel::INFO, "PlaybackController: Stream failed with HTTP error, attempting fallback search: " + query);
            m_isLoadingTrack = !m_startPaused;
            QPointer<PlaybackController> safeThis(this);
            provider->SearchAudio(query, 5, 0, [safeThis, expectedGen = m_playbackGeneration.load()](const std::vector<Track>& results, const std::string&) {
                if (!safeThis || expectedGen != safeThis->m_playbackGeneration.load()) return;
                for (const auto& candidate : results) {
                    if (!candidate.url.empty() && candidate.url != safeThis->m_currentPlayingUrl) {
                        Logger::Log(LogLevel::INFO, "PlaybackController: Found alternative stream URL via search: " + candidate.url);
                        safeThis->m_currentPlayingUrl = candidate.url;
                        safeThis->m_streamer.StopDownload();
                        bool shouldCrossfade = safeThis->m_crossfadeEnabled && safeThis->m_audio.IsPlaying();
                        safeThis->m_audio.ClearBuffers(shouldCrossfade, safeThis->m_currentPlayingTrack.duration);
                        safeThis->m_streamer.SetTrackDuration(safeThis->m_currentPlayingTrack.duration);
                        safeThis->m_streamer.StartDownload(candidate.url);
                        safeThis->m_audio.Resume();
                        safeThis->m_isLoadingTrack = false;
                        return;
                    }
                }
                Logger::Log(LogLevel::WARNING, "PlaybackController: No alternative URL found via search. Advancing to next track.");
                safeThis->ScheduleSkipToNext(expectedGen);
            });
            return;
        }

        Logger::Log(LogLevel::WARNING, "PlaybackController: Skipping track due to stream errors.");
        ScheduleSkipToNext(m_playbackGeneration.load());
    });
}

PlaybackController::~PlaybackController() {
    CancelPreload();
}

void PlaybackController::SetCurrentProvider(IAudioProvider* provider) {
    m_currentProvider = provider;
}

void PlaybackController::SetProviderResolver(std::function<IAudioProvider*(const std::string& source)> resolver) {
    m_providerResolver = resolver;
}

void PlaybackController::SetCrossfadeEnabled(bool enabled) {
    m_crossfadeEnabled = enabled;
}

void PlaybackController::SetSavedPosition(double pos, const std::string& trackId) {
    m_savedPosition = pos;
    m_savedPositionTrackId = trackId;
}

void PlaybackController::CancelProviderFetch() {
    if (m_activeFetchProvider) {
        m_activeFetchProvider->CancelFetchTrackUrl();
        if (m_currentProvider && m_currentProvider != m_activeFetchProvider.data()) {
            m_currentProvider->CancelFetchTrackUrl();
        }
        m_activeFetchProvider = nullptr;
    } else if (m_currentProvider) {
        m_currentProvider->CancelFetchTrackUrl();
    }
}

void PlaybackController::ClearState() {
    if (m_debounceTimer) {
        m_debounceTimer->stop();
    }
    m_playbackGeneration.fetch_add(1, std::memory_order_relaxed);
    CancelProviderFetch();
    CancelPreload();
    m_isLoadingTrack = false;
    m_startPaused = false;
    m_streamer.StopDownload();
    m_audio.ClearBuffers(false, 0);
    m_audio.Pause();
    m_preloadedTrack = Track();
    m_cachedNextUrl = "";
    m_savedPosition = 0.0;
    m_savedPositionTrackId = "";
    m_currentStreamBuffer.clear();
    m_currentStreamComplete = false;
    m_currentStreamTruncatedOrSeeked = false;
    m_hasReceivedAudioData = false;
}

void PlaybackController::CancelPlaybackAndRetries() {
    if (m_debounceTimer) {
        m_debounceTimer->stop();
    }
    m_playbackGeneration.fetch_add(1, std::memory_order_relaxed);
    CancelProviderFetch();
    CancelPreload();
    m_isLoadingTrack = false;
    m_startPaused = false;
    m_streamer.StopDownload();
    m_audio.Pause();
    m_audio.ClearBuffers(false, 0);
    m_currentStreamBuffer.clear();
    m_currentStreamComplete = false;
    m_currentStreamTruncatedOrSeeked = false;
    Logger::Log(LogLevel::INFO, "PlaybackController: Playback and retries cancelled.");
}

void PlaybackController::PausePendingLoad() {
    if (m_debounceTimer) {
        m_debounceTimer->stop();
    }
    m_playbackGeneration.fetch_add(1, std::memory_order_relaxed);
    CancelProviderFetch();
    m_isLoadingTrack = false;
    m_startPaused = false;
}

void PlaybackController::ClearPreloadedNext() {
    CancelPreload();
    m_cachedNextUrl.clear();
    m_preloadedTrack = Track();
}

void PlaybackController::ScheduleSkipToNext(int expectedGen) {
    if (expectedGen != m_playbackGeneration.load()) return;
    m_streamErrorCount = 0;
    const size_t qSize = m_playlist.GetQueueSize();
    if (qSize == 0) {
        m_skipCount = 0;
        m_isLoadingTrack = false;
        m_audio.Pause();
        return;
    }
    m_skipCount++;
    const int maxSkips = static_cast<int>(std::min<size_t>(5, std::max<size_t>(1, qSize)));
    if (m_skipCount >= maxSkips) {
        Logger::Log(LogLevel::ERROR, "PlaybackController: Reached consecutive skip limit (" + std::to_string(m_skipCount) + "). Stopping.");
        m_skipCount = 0;
        m_isLoadingTrack = false;
        m_audio.Pause();
        return;
    }
    m_isLoadingTrack = !m_startPaused;
    QPointer<PlaybackController> safeThis(this);
    QTimer::singleShot(0, this, [safeThis, expectedGen]() {
        if (!safeThis || expectedGen != safeThis->m_playbackGeneration.load()) return;
        safeThis->m_playlist.Next();
    });
}

void PlaybackController::HandleTrackFinished() {
    Logger::Log(LogLevel::INFO, "PlaybackController: Auto-switching to next track...");
    if (m_dbManager && !m_currentPlayingTrack.id.empty()) {
        float fullGain = m_audio.GetCurrentTrackCalculatedGain();
        float fullRms = m_audio.GetCurrentTrackCalculatedRms();
        if (fullRms > 0.01f) {
            std::string prevKey = m_currentPlayingTrack.GetSafeFilename();
            m_dbManager->SetTrackLoudness(prevKey, fullGain, fullRms);
        }
    }
    m_playlist.Next();
}

void PlaybackController::ApplyTrackNormalization(const Track& track) {
    std::string safeKey = track.GetSafeFilename();
    float cachedGain = 1.0f;
    float cachedRms = 0.0f;
    if (m_dbManager && m_dbManager->GetTrackLoudness(safeKey, cachedGain, cachedRms)) {
        m_audio.SetTrackPrecalculatedGain(cachedGain);
        Logger::Log(LogLevel::INFO, "PlaybackController: Applied cached loudness gain=" +
                    std::to_string(cachedGain) + " (rms=" + std::to_string(cachedRms) + ") for " + track.title);
    } else {
        m_audio.ResetTrackNormalization(safeKey);
    }
}

void PlaybackController::StartPreload(const Track& track, const std::string& url) {
    if (url.empty()) return;
    if (m_preloadReply) {
        CancelPreload();
    }
    m_preloadedAudioChunk.clear();
    m_preloadUrl = url;
    m_preloadedTrack = track;

    // Direct HTTP streams only (HLS streams are fetched in segments via NetworkStreamer)
    if (url.find(".m3u8") != std::string::npos) {
        Logger::Log(LogLevel::INFO, "PlaybackController: Next track is HLS (.m3u8), pre-buffering URL only.");
        return;
    }

    if (!m_nam) return;

    QUrl qurl(QString::fromStdString(url));
    QNetworkRequest request(qurl);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    static constexpr qint64 TARGET_PRELOAD_BYTES = 192 * 1024; // 196608 bytes (~6-8 sec audio)
    request.setRawHeader("Range", QString("bytes=0-%1").arg(TARGET_PRELOAD_BYTES - 1).toUtf8());
    QString preloadHost = qurl.host().toLower();
    if (preloadHost.contains("vk") || preloadHost.contains("okcdn")) {
        request.setRawHeader("User-Agent", VkDeviceManager::Instance().GetAudioUserAgent().toUtf8());
        request.setRawHeader("x-vk-android-client", "new");
    } else {
        request.setRawHeader("User-Agent", "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36");
    }

    m_preloadReply = m_nam->get(request);
    connect(m_preloadReply, &QNetworkReply::sslErrors, this, [this](const QList<QSslError>&) {
        if (m_preloadReply) m_preloadReply->ignoreSslErrors();
    });

    connect(m_preloadReply, &QNetworkReply::readyRead, this, [this]() {
        if (!m_preloadReply) return;
        int statusCode = m_preloadReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (statusCode != 0 && statusCode != 200 && statusCode != 206) {
            Logger::Log(LogLevel::WARNING, "PlaybackController: Preload rejected HTTP status " + std::to_string(statusCode));
            CancelPreload();
            m_cachedNextUrl.clear();
            return;
        }
        QVariant ctHeader = m_preloadReply->header(QNetworkRequest::ContentTypeHeader);
        QString ct = ctHeader.toString().toLower();
        if (ct.contains("mpegurl") || ct.contains("m3u8")) {
            CancelPreload();
            return;
        }
        QByteArray data = m_preloadReply->readAll();
        if (data.startsWith("#EXTM3U")) {
            CancelPreload();
            return;
        }
        if (!data.isEmpty()) {
            m_preloadedAudioChunk.append(data);
        }
        if (m_preloadedAudioChunk.size() >= TARGET_PRELOAD_BYTES) {
            if (m_preloadedAudioChunk.size() > TARGET_PRELOAD_BYTES) {
                m_preloadedAudioChunk.truncate(TARGET_PRELOAD_BYTES);
            }
            Logger::Log(LogLevel::INFO, "PlaybackController: Pre-buffered " +
                        std::to_string(m_preloadedAudioChunk.size()) + " bytes for upcoming track (" +
                        m_preloadedTrack.title + ")");
            if (m_preloadReply) {
                m_preloadReply->disconnect();
                m_preloadReply->abort();
                m_preloadReply->deleteLater();
                m_preloadReply = nullptr;
            }
        }
    });

    connect(m_preloadReply, &QNetworkReply::finished, this, [this]() {
        if (!m_preloadReply) return;
        if (m_preloadReply->error() != QNetworkReply::NoError &&
            m_preloadReply->error() != QNetworkReply::OperationCanceledError) {
            Logger::Log(LogLevel::WARNING, "PlaybackController: Preload request error: " +
                        m_preloadReply->errorString().toStdString());
            m_preloadedAudioChunk.clear();
            m_cachedNextUrl.clear();
            m_preloadUrl.clear();
        } else {
            Logger::Log(LogLevel::INFO, "PlaybackController: Preload completed with " +
                        std::to_string(m_preloadedAudioChunk.size()) + " bytes.");
        }
        if (m_preloadReply) {
            m_preloadReply->deleteLater();
            m_preloadReply = nullptr;
        }
    });
}

void PlaybackController::CancelPreload() {
    if (m_preloadReply) {
        m_preloadReply->disconnect();
        m_preloadReply->abort();
        m_preloadReply->deleteLater();
        m_preloadReply = nullptr;
    }
    m_preloadedAudioChunk.clear();
    m_preloadUrl.clear();
}

void PlaybackController::HandleTrackNearEnd() {
    Track nextTrack = m_playlist.PeekNextTrack();
    if (nextTrack.id.empty()) return;

    if (m_preloadedTrack.id == nextTrack.id && (!m_cachedNextUrl.empty() || m_preloadReply != nullptr || !m_preloadedAudioChunk.isEmpty())) {
        return;
    }

    QString localPath = PathManager::GetDownloadFilePath(nextTrack.GetSafeFilename(), "mp3");
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetDownloadFilePath(nextTrack.GetSafeFilename(), "aac");
    }
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(nextTrack.GetSafeFilename()) + ".mp3";
    }
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(nextTrack.GetSafeFilename()) + ".aac";
    }
    if (QFile::exists(localPath)) {
        CancelPreload();
        m_cachedNextUrl.clear();
        m_preloadedTrack = nextTrack;
        Logger::Log(LogLevel::INFO, "PlaybackController: Next track is local file -> " + nextTrack.title);
        return;
    }

    IAudioProvider* provider = (m_providerResolver && !nextTrack.source.empty()) ? m_providerResolver(nextTrack.source) : m_currentProvider;
    if (!provider) return;

    CancelPreload();
    m_cachedNextUrl.clear();
    m_preloadedTrack = nextTrack;

    QPointer<PlaybackController> safeThis(this);
    provider->FetchTrackUrl(nextTrack.id, [safeThis, nextTrack](const std::string& freshUrl, bool isNetworkError) {
        if (!safeThis) return;
        if (safeThis->m_preloadedTrack.id != nextTrack.id) return;
        if (!isNetworkError && !freshUrl.empty()) {
            safeThis->m_cachedNextUrl = freshUrl;
            Logger::Log(LogLevel::INFO, "PlaybackController: Next track URL pre-fetched successfully from " + nextTrack.source);
            safeThis->StartPreload(nextTrack, freshUrl);
        }
    });
}

void PlaybackController::AttemptPlay(const Track& track, int attempt) {
    int currentGen = (attempt == 1) ? ++m_playbackGeneration : m_playbackGeneration.load();

    if (m_debounceTimer) {
        m_debounceTimer->stop();
    }

    if (attempt == 1) {
        if (m_dbManager && !m_currentPlayingTrack.id.empty()) {
            float fullGain = m_audio.GetCurrentTrackCalculatedGain();
            float fullRms = m_audio.GetCurrentTrackCalculatedRms();
            if (fullRms > 0.01f) {
                std::string prevKey = m_currentPlayingTrack.GetSafeFilename();
                m_dbManager->SetTrackLoudness(prevKey, fullGain, fullRms);
            }
        }
        m_currentPlayingTrack = Track();
        m_currentPlayingUrl = "";

        if (m_savedPositionTrackId != track.id) {
            m_savedPosition = 0.0;
            m_savedPositionTrackId = "";
        }

        if (!m_preloadedTrack.id.empty() && m_preloadedTrack.id != track.id) {
            CancelPreload();
            m_cachedNextUrl.clear();
            m_preloadedTrack = Track();
        }
    }

    QString localPath = PathManager::GetDownloadFilePath(track.GetSafeFilename(), "mp3");
    bool isFromAudioCache = false;
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetDownloadFilePath(track.GetSafeFilename(), "aac");
    }
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(track.GetSafeFilename()) + ".mp3";
        if (QFile::exists(localPath)) isFromAudioCache = true;
    }
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(track.GetSafeFilename()) + ".aac";
        if (QFile::exists(localPath)) isFromAudioCache = true;
    }
    bool isDownloaded = QFile::exists(localPath);

    // 0. RAM-кэш предыдущего трека i-1 (мгновенный возврат без сетевых запросов)
    if (attempt == 1 && !m_prevTrack.id.empty() && track.id == m_prevTrack.id && !m_prevTrackData.isEmpty()) {
        CancelProviderFetch();
        CancelPreload();
        m_isLoadingTrack = false;
        m_skipCount = 0;
        m_currentPlayingTrack = track;
        m_currentStreamTrack = Track();
        m_currentStreamBuffer.clear();
        m_currentStreamComplete = false;
        m_currentStreamTruncatedOrSeeked = true;
        m_streamer.StopDownload();
        ApplyTrackNormalization(track);
        bool shouldCrossfade = m_crossfadeEnabled && m_audio.IsPlaying();
        m_audio.ClearBuffers(shouldCrossfade, track.duration);
        m_audio.PushNetworkData(reinterpret_cast<const uint8_t*>(m_prevTrackData.constData()), m_prevTrackData.size());
        m_audio.SetNetworkStreamFinished();
        m_audio.Resume();
        return;
    }

    // Сохраняем текущий полностью скачанный поток в качестве трека i-1 перед переключением
    if (m_currentStreamComplete && !m_currentStreamTruncatedOrSeeked &&
        !m_currentStreamTrack.id.empty() && !m_currentStreamBuffer.isEmpty()) {
        m_prevTrack = m_currentStreamTrack;
        m_prevTrackData = std::move(m_currentStreamBuffer);
        m_currentStreamBuffer.clear();
    } else if (!m_currentStreamTrack.id.empty() && m_prevTrack.id == m_currentStreamTrack.id) {
        m_prevTrack = Track();
        m_prevTrackData.clear();
    }
    m_currentStreamTrack = track;
    m_currentStreamBuffer.clear();
    m_currentStreamComplete = false;
    m_currentStreamTruncatedOrSeeked = false;
    m_hasReceivedAudioData = false;

    // 1. Локальный трек (скачан на диск) - играть немедленно без дебаунса
    if (isDownloaded) {
        CancelProviderFetch();
        CancelPreload();
        m_isLoadingTrack = false;
        m_streamer.StopDownload();
        ApplyTrackNormalization(track);
        bool shouldCrossfade = m_crossfadeEnabled && m_audio.IsPlaying();
        if (m_audio.PlayStream("", track.duration, shouldCrossfade, track.GetSafeFilename())) {
            m_skipCount = 0;
            m_currentPlayingTrack = track;
            if (isFromAudioCache) {
                PathManager::TouchFile(localPath);
            }
            if (m_savedPosition > 0.0 && m_savedPositionTrackId == track.id) {
                m_audio.SetPositionSeconds(m_savedPosition);
                m_savedPosition = 0.0;
                m_savedPositionTrackId = "";
            }

            if (m_startPaused) { m_audio.Pause(); m_startPaused = false; }
        } else {
            QFile localFile(localPath);
            if (localFile.open(QIODevice::ReadOnly) && localFile.size() > 64 && localFile.size() <= 64 * 1024 * 1024) {
                QByteArray rawBytes = localFile.readAll();
                if (!rawBytes.isEmpty()) {
                    m_skipCount = 0;
                    m_currentPlayingTrack = track;
                    if (isFromAudioCache) {
                        PathManager::TouchFile(localPath);
                    }
                    m_audio.ClearBuffers(shouldCrossfade, track.duration);
                    m_audio.PushNetworkData(reinterpret_cast<const uint8_t*>(rawBytes.constData()), rawBytes.size());
                    m_audio.SetNetworkStreamFinished();
                    m_audio.Resume();
                    if (m_startPaused) { m_audio.Pause(); m_startPaused = false; }
                    return;
                }
            }
            if (isFromAudioCache) {
                QFile::remove(localPath);
            }
            ScheduleSkipToNext(currentGen);
        }
        return;
    }

    // 2. Предзагруженный сетевой URL / чанк - играть немедленно без дебаунса
    if (attempt == 1 && (!m_cachedNextUrl.empty() || !m_preloadUrl.empty()) && m_preloadedTrack.id == track.id) {
        CancelProviderFetch();
        m_isLoadingTrack = false;
        std::string urlToPlay = !m_cachedNextUrl.empty() ? m_cachedNextUrl : m_preloadUrl;
        m_cachedNextUrl.clear();
        m_preloadUrl.clear();
        m_preloadedTrack = Track();
        m_skipCount = 0;

        if (m_preloadReply) {
            m_preloadReply->disconnect();
            m_preloadReply->abort();
            m_preloadReply->deleteLater();
            m_preloadReply = nullptr;
        }

        m_currentPlayingTrack = track;
        m_currentPlayingUrl = urlToPlay;

        m_streamer.StopDownload();
        ApplyTrackNormalization(track);
        bool shouldCrossfade = m_crossfadeEnabled && m_audio.IsPlaying();
        m_audio.ClearBuffers(shouldCrossfade, track.duration);
        m_streamer.SetTrackDuration(track.duration);

        bool isHls = (urlToPlay.find(".m3u8") != std::string::npos);
        if (!isHls && !m_preloadedAudioChunk.isEmpty()) {
            qint64 chunkSize = m_preloadedAudioChunk.size();
            Logger::Log(LogLevel::INFO, "PlaybackController: Instant play using pre-buffered audio chunk (" +
                        std::to_string(chunkSize) + " bytes)");
            m_audio.PushNetworkData(reinterpret_cast<const uint8_t*>(m_preloadedAudioChunk.constData()), chunkSize);
            m_currentStreamBuffer.append(m_preloadedAudioChunk);
            m_preloadedAudioChunk.clear();
            m_audio.Resume();
            m_streamer.StartDownloadWithOffset(urlToPlay, chunkSize);
        } else {
            m_preloadedAudioChunk.clear();
            m_streamer.StartDownload(urlToPlay);
            m_audio.Resume();
        }
        MaybeCacheTrack(track, urlToPlay);

        if (m_savedPosition > 0.0 && m_savedPositionTrackId == track.id) {
            m_audio.SetPositionSeconds(m_savedPosition);
            m_savedPosition = 0.0;
            m_savedPositionTrackId = "";
        }

        if (m_startPaused) { m_audio.Pause(); m_startPaused = false; }
        return;
    }

    // 3. Сетевой трек (ссылка еще не получена)
    // Мгновенно отменяем предыдущий запрос ссылки и останавливаем скачивание.
    // Если трек уже играл и кроссфейд включен, запускаем мягкое затухание (fade-out) текущего звука.
    CancelProviderFetch();
    m_streamer.StopDownload();
    bool shouldCrossfade = m_crossfadeEnabled && m_audio.IsPlaying();
    if (shouldCrossfade) {
        m_audio.ClearBuffers(true, track.duration);
    } else {
        m_audio.Pause();
        m_audio.ClearBuffers(false, track.duration);
    }

    if (attempt == 1) {
        Logger::Log(LogLevel::INFO, "[Загрузка] " + track.artist + " - " + track.title + "...");
        m_isLoadingTrack = !m_startPaused;
        m_pendingTrack = track;
        m_pendingGen = currentGen;
        m_debounceTimer->start(180); // 180ms debounce
    } else {
        m_isLoadingTrack = !m_startPaused;
        ExecuteAttemptPlay(track, attempt, currentGen);
    }
}

void PlaybackController::ExecuteAttemptPlay(const Track& track, int attempt, int expectedGen) {
    if (expectedGen != m_playbackGeneration.load()) {
        return;
    }

    IAudioProvider* provider = (m_providerResolver && !track.source.empty()) ? m_providerResolver(track.source) : m_currentProvider;
    if (!provider) {
        ScheduleSkipToNext(expectedGen);
        return;
    }

    QPointer<PlaybackController> safeThis(this);
    auto executePlay = [safeThis, track, attempt, expectedGen](const std::string& freshUrl, bool isNetworkError) {
        if (!safeThis) return;
        if (expectedGen != safeThis->m_playbackGeneration.load()) return;

        if (!isNetworkError && freshUrl.empty()) {
            Logger::Log(LogLevel::WARNING, "Track is restricted or token invalid. Skipping...");
            safeThis->ScheduleSkipToNext(expectedGen);
            return;
        }

        if (!freshUrl.empty()) {
            safeThis->m_skipCount = 0;
            safeThis->m_currentPlayingTrack = track;
            safeThis->m_currentPlayingUrl = freshUrl;
            safeThis->m_streamer.StopDownload();
            safeThis->ApplyTrackNormalization(track);
            bool shouldCrossfade = safeThis->m_crossfadeEnabled && safeThis->m_audio.IsPlaying();
            safeThis->m_audio.ClearBuffers(shouldCrossfade, track.duration);
            safeThis->m_streamer.SetTrackDuration(track.duration);
            safeThis->m_streamer.StartDownload(freshUrl);
            safeThis->m_audio.Resume();
            safeThis->m_isLoadingTrack = false;
            safeThis->MaybeCacheTrack(track, freshUrl);

            if (safeThis->m_savedPosition > 0.0 && safeThis->m_savedPositionTrackId == track.id) {
                double posToSeek = safeThis->m_savedPosition;
                safeThis->m_savedPosition = 0.0;
                safeThis->m_savedPositionTrackId = "";

                safeThis->m_audio.SetPositionSeconds(posToSeek);
            }

            if (safeThis->m_startPaused) {
                safeThis->m_audio.Pause();
                safeThis->m_startPaused = false;
            }
            return;
        }

        if (attempt < 3) {
            Logger::Log(LogLevel::INFO, "Retrying stream in 2 seconds...");
            QTimer::singleShot(2000, safeThis.data(), [safeThis, track, attempt, expectedGen]() {
                if (safeThis && safeThis->m_playbackGeneration.load() == expectedGen) {
                    safeThis->ExecuteAttemptPlay(track, attempt + 1, expectedGen);
                }
            });
        } else {
            safeThis->ScheduleSkipToNext(expectedGen);
        }
    };

    m_activeFetchProvider = provider;
    provider->FetchTrackUrl(track.id, executePlay);
}

void PlaybackController::MaybeCacheTrack(const Track& track, const std::string& url) {
    if (!m_downloader || !m_configService || !m_configService->GetAudioDiskCacheEnabled()) {
        return;
    }
    if (track.id.empty() || url.empty()) {
        return;
    }
    QString cacheDir = PathManager::GetAudioCacheDir();
    QString mp3Path = cacheDir + "/" + QString::fromStdString(track.GetSafeFilename()) + ".mp3";
    QString aacPath = cacheDir + "/" + QString::fromStdString(track.GetSafeFilename()) + ".aac";
    if (QFile::exists(mp3Path) || QFile::exists(aacPath)) {
        return;
    }
    int maxMb = m_configService->GetAudioDiskCacheMaxMb();
    Logger::Log(LogLevel::INFO, "PlaybackController: Caching track to disk -> " + track.title);
    m_downloader->Download(track, url, cacheDir, [cacheDir, maxMb](bool success) {
        if (!success) return;
        QThreadPool::globalInstance()->start([cacheDir, maxMb]() {
            PathManager::EnforceCacheLimit(cacheDir, maxMb);
        });
    });
}