#pragma once
#include <QObject>
#include <QTimer>
#include <QByteArray>
#include <QPointer>
#include <atomic>
#include <string>
#include <functional>
#include "models/Track.h"

class IAudioEngine;
class PlaylistManager;
class IAudioProvider;
class NetworkStreamer;
class QNetworkAccessManager;
class QNetworkReply;

class PlaybackController : public QObject {
    Q_OBJECT
public:
    PlaybackController(IAudioEngine& audio, PlaylistManager& playlist, NetworkStreamer& streamer, QNetworkAccessManager* nam = nullptr, QObject* parent = nullptr);
    ~PlaybackController() override;

    void SetCurrentProvider(IAudioProvider* provider);
    void SetProviderResolver(std::function<IAudioProvider*(const std::string& source)> resolver);
    void SetCrossfadeEnabled(bool enabled);
    void SetSavedPosition(double pos, const std::string& trackId = "");
    void SetStartPaused(bool paused) { m_startPaused = paused; }
    bool IsLoadingTrack() const { return m_isLoadingTrack && !m_startPaused; }
    void PausePendingLoad();
    void SetDownloader(class TrackDownloader* dl, class ConfigurationService* cfg) {
        m_downloader = dl;
        m_configService = cfg;
    }
    void SetDatabaseManager(class DatabaseManager* db) {
        m_dbManager = db;
    }

    void AttemptPlay(const Track& track, int attempt = 1);
    void HandleTrackFinished();
    void HandleTrackNearEnd();
    void ClearState();
    void CancelPlaybackAndRetries();
    void ClearPreloadedNext();

    const QByteArray& GetPreloadedAudioChunk() const { return m_preloadedAudioChunk; }

private:
    void ExecuteAttemptPlay(const Track& track, int attempt, int expectedGen);
    void ScheduleSkipToNext(int expectedGen);
    void CancelProviderFetch();
    void StartPreload(const Track& track, const std::string& url);
    void CancelPreload();
    void MaybeCacheTrack(const Track& track, const std::string& url);
    void ApplyTrackNormalization(const Track& track);

    IAudioEngine& m_audio;
    PlaylistManager& m_playlist;
    NetworkStreamer& m_streamer;
    QPointer<QNetworkAccessManager> m_nam;
    IAudioProvider* m_currentProvider = nullptr;
    QPointer<IAudioProvider> m_activeFetchProvider;
    std::function<IAudioProvider*(const std::string& source)> m_providerResolver;
    class TrackDownloader* m_downloader = nullptr;
    class ConfigurationService* m_configService = nullptr;
    class DatabaseManager* m_dbManager = nullptr;

    bool m_crossfadeEnabled = false;
    double m_savedPosition = 0.0;
    std::string m_savedPositionTrackId = "";

    int m_skipCount = 0;
    int m_streamErrorCount = 0;
    std::atomic<int> m_playbackGeneration{0};

    Track m_preloadedTrack;
    std::string m_cachedNextUrl = "";
    QByteArray m_preloadedAudioChunk;
    QPointer<QNetworkReply> m_preloadReply;
    std::string m_preloadUrl = "";

    Track m_currentPlayingTrack;
    std::string m_currentPlayingUrl;

    // RAM cache for Track i-1
    QByteArray m_prevTrackData;
    Track m_prevTrack;
    QByteArray m_currentStreamBuffer;
    Track m_currentStreamTrack;
    bool m_currentStreamComplete = false;
    bool m_currentStreamTruncatedOrSeeked = false;
    bool m_hasReceivedAudioData = false;

    bool m_startPaused = false;
    bool m_isLoadingTrack = false;

    QTimer* m_debounceTimer = nullptr;
    Track m_pendingTrack;
    int m_pendingGen = 0;
};