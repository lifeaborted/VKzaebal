#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantList>
#include <QTimer>
#include <QStorageInfo>
#include <memory>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include "models/Track.h"

#if defined(Q_OS_ANDROID)
#include <QJniObject>
#endif

class ApplicationCore;
class AudioCaptureService;

namespace ui::android {

class TrackListModel;

class AndroidPlayerBridge : public QObject {
    Q_OBJECT

    Q_PROPERTY(bool isPlaying READ isPlaying NOTIFY isPlayingChanged)
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY positionChanged)
    Q_PROPERTY(qint64 durationMs READ durationMs NOTIFY durationChanged)
    Q_PROPERTY(QString formattedPosition READ formattedPosition NOTIFY positionChanged)
    Q_PROPERTY(QString formattedDuration READ formattedDuration NOTIFY durationChanged)
    Q_PROPERTY(float volume READ volume WRITE setVolume NOTIFY volumeChanged)
    Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY currentTrackChanged)
    Q_PROPERTY(QString currentArtist READ currentArtist NOTIFY currentTrackChanged)
    Q_PROPERTY(QString currentCoverUrl READ currentCoverUrl NOTIFY currentTrackChanged)
    Q_PROPERTY(QString currentSource READ currentSource NOTIFY currentSourceChanged)
    Q_PROPERTY(QString currentTrackSource READ currentTrackSource NOTIFY currentTrackChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY statusMessageChanged)
    Q_PROPERTY(bool isSearching READ isSearching NOTIFY isSearchingChanged)
    Q_PROPERTY(QStringList availableSources READ availableSources CONSTANT)
    Q_PROPERTY(int activeTabIndex READ activeTabIndex WRITE setActiveTabIndex NOTIFY activeTabIndexChanged)
    Q_PROPERTY(bool isShuffle READ isShuffle WRITE setShuffle NOTIFY shuffleChanged)
    Q_PROPERTY(int repeatMode READ repeatMode WRITE setRepeatMode NOTIFY repeatModeChanged)
    Q_PROPERTY(QString currentLyrics READ currentLyrics NOTIFY currentLyricsChanged)
    Q_PROPERTY(QStringList customPlaylists READ customPlaylists NOTIFY customPlaylistsChanged)
    Q_PROPERTY(QString fullLogs READ fullLogs NOTIFY logsUpdated)
    Q_PROPERTY(bool isCurrentFavorite READ isCurrentFavorite NOTIFY currentTrackChanged)
    Q_PROPERTY(QVariantList upNextTracks READ upNextTracks NOTIFY upNextChanged)
    Q_PROPERTY(QVariantList recommendedTracks READ recommendedTracks NOTIFY recommendedTracksChanged)
    Q_PROPERTY(QVariantList recommendedMixes READ recommendedMixes NOTIFY recommendedMixesChanged)
    Q_PROPERTY(bool isWaveActive READ isWaveActive NOTIFY waveStateChanged)
    Q_PROPERTY(QString waveMood READ waveMood WRITE setWaveMood NOTIFY waveStateChanged)
    Q_PROPERTY(bool isLoadingRecommendations READ isLoadingRecommendations NOTIFY recommendationsLoadingChanged)

    // Loudness Normalization properties
    Q_PROPERTY(bool isNormalizationEnabled READ isNormalizationEnabled WRITE setNormalizationEnabled NOTIFY normalizationChanged)

    // Crossfade properties
    Q_PROPERTY(bool isCrossfade READ isCrossfade WRITE setCrossfade NOTIFY crossfadeChanged)
    Q_PROPERTY(int crossfadeDuration READ crossfadeDuration WRITE setCrossfadeDuration NOTIFY crossfadeDurationChanged)

    // Haptic properties
    Q_PROPERTY(bool isHapticEnabled READ isHapticEnabled WRITE setHapticEnabled NOTIFY hapticEnabledChanged)

    // Audio Cache properties
    Q_PROPERTY(bool isAudioCacheEnabled READ isAudioCacheEnabled WRITE setAudioCacheEnabled NOTIFY audioCacheChanged)
    Q_PROPERTY(int audioCacheMaxMb READ audioCacheMaxMb WRITE setAudioCacheMaxMb NOTIFY audioCacheChanged)
    Q_PROPERTY(int audioCacheLimitMb READ audioCacheLimitMb WRITE setAudioCacheLimitMb NOTIFY audioCacheChanged)
    Q_PROPERTY(int audioCacheUsedMb READ audioCacheUsedMb NOTIFY audioCacheChanged)

    // Storage & Cache Info properties
    Q_PROPERTY(QString availableDiskSpaceFormatted READ availableDiskSpaceFormatted NOTIFY storageInfoChanged)
    Q_PROPERTY(QString totalDiskSpaceFormatted READ totalDiskSpaceFormatted NOTIFY storageInfoChanged)
    Q_PROPERTY(double storageUsagePercent READ storageUsagePercent NOTIFY storageInfoChanged)
    Q_PROPERTY(double coversCacheSizeMb READ coversCacheSizeMb NOTIFY cacheStatsChanged)
    Q_PROPERTY(double audioCacheSizeMb READ audioCacheSizeMb NOTIFY cacheStatsChanged)
    Q_PROPERTY(int coversCacheLimitMb READ coversCacheLimitMb WRITE setCoversCacheLimitMb NOTIFY coversCacheLimitChanged)

    // Shazam properties
    Q_PROPERTY(bool isShazamRecognizing READ isShazamRecognizing NOTIFY shazamStateChanged)
    Q_PROPERTY(QString shazamStatus READ shazamStatus NOTIFY shazamStateChanged)
    Q_PROPERTY(QString shazamResultTitle READ shazamResultTitle NOTIFY shazamStateChanged)
    Q_PROPERTY(QString shazamResultArtist READ shazamResultArtist NOTIFY shazamStateChanged)

    // Authorization properties
    Q_PROPERTY(bool isAuthorized READ isAuthorized NOTIFY isAuthorizedChanged)
    Q_PROPERTY(QString authStep READ authStep NOTIFY authStepChanged)
    Q_PROPERTY(QString authStatusMessage READ authStatusMessage NOTIFY authStatusMessageChanged)
    Q_PROPERTY(QString authMethod READ authMethod NOTIFY authStepChanged)
    Q_PROPERTY(QString authPhoneMask READ authPhoneMask NOTIFY authStepChanged)
    Q_PROPERTY(QString authCaptchaImg READ authCaptchaImg NOTIFY authStepChanged)
    Q_PROPERTY(QString authError READ authError NOTIFY authStepChanged)
    Q_PROPERTY(bool isAuthDialogOpen READ isAuthDialogOpen WRITE setAuthDialogOpen NOTIFY authDialogOpenChanged)

    // WebView Auth properties
    Q_PROPERTY(bool isWebViewAuthOpen READ isWebViewAuthOpen WRITE setWebViewAuthOpen NOTIFY webViewAuthOpenChanged)
    Q_PROPERTY(QString webViewAuthUrl READ webViewAuthUrl NOTIFY webViewAuthUrlChanged)
    Q_PROPERTY(QString webViewAuthService READ webViewAuthService NOTIFY webViewAuthServiceChanged)
    Q_PROPERTY(QString searchSource READ searchSource WRITE setSearchSource NOTIFY searchSourceChanged)
    Q_PROPERTY(QStringList searchHistory READ searchHistory NOTIFY searchHistoryChanged)
    Q_PROPERTY(bool canLoadMore READ canLoadMore NOTIFY canLoadMoreChanged)
    Q_PROPERTY(bool isLoadingMore READ isLoadingMore NOTIFY isLoadingMoreChanged)

    // Equalizer properties
    Q_PROPERTY(bool isEqualizerEnabled READ isEqualizerEnabled WRITE setEqualizerEnabled NOTIFY equalizerChanged)
    Q_PROPERTY(QString equalizerPreset READ equalizerPreset WRITE setEqualizerPreset NOTIFY equalizerChanged)

    // Theme properties
    Q_PROPERTY(QString themeBaseColor READ themeBaseColor WRITE setThemeBaseColor NOTIFY themeChanged)
    Q_PROPERTY(QString themeSurfaceColor READ themeSurfaceColor WRITE setThemeSurfaceColor NOTIFY themeChanged)
    Q_PROPERTY(QString themeGlassColor READ themeGlassColor WRITE setThemeGlassColor NOTIFY themeChanged)
    Q_PROPERTY(QString themeAccentColor READ themeAccentColor WRITE setThemeAccentColor NOTIFY themeChanged)
    Q_PROPERTY(bool isSourceReactiveAccent READ isSourceReactiveAccent WRITE setSourceReactiveAccent NOTIFY sourceReactiveAccentChanged)
    Q_PROPERTY(bool isAmbientGlowEnabled READ isAmbientGlowEnabled WRITE setAmbientGlowEnabled NOTIFY themeChanged)

    // Per-Source Auth properties
    Q_PROPERTY(bool isVkAuthorized READ isVkAuthorized NOTIFY sourceAuthChanged)
    Q_PROPERTY(bool isSoundCloudAuthorized READ isSoundCloudAuthorized NOTIFY sourceAuthChanged)
    Q_PROPERTY(bool isYandexAuthorized READ isYandexAuthorized NOTIFY sourceAuthChanged)
    Q_PROPERTY(bool isYouTubeAuthorized READ isYouTubeAuthorized NOTIFY sourceAuthChanged)
    Q_PROPERTY(bool isSpotifyAuthorized READ isSpotifyAuthorized NOTIFY sourceAuthChanged)

    // Onboarding properties
    Q_PROPERTY(bool isOnboardingCompleted READ isOnboardingCompleted WRITE setOnboardingCompleted NOTIFY onboardingCompletedChanged)

    // Custom Default Cover properties
    Q_PROPERTY(QString customDefaultCoverUrl READ customDefaultCoverUrl NOTIFY customDefaultCoverChanged)

public:
    explicit AndroidPlayerBridge(ApplicationCore& core, TrackListModel& trackModel, QObject* parent = nullptr);
    ~AndroidPlayerBridge() override;

    Q_INVOKABLE QString themeBaseColor() const;
    Q_INVOKABLE void setThemeBaseColor(const QString& color);
    Q_INVOKABLE QString themeSurfaceColor() const;
    Q_INVOKABLE void setThemeSurfaceColor(const QString& color);
    Q_INVOKABLE QString themeGlassColor() const;
    Q_INVOKABLE void setThemeGlassColor(const QString& color);
    Q_INVOKABLE QString themeAccentColor() const;
    Q_INVOKABLE void setThemeAccentColor(const QString& color);
    Q_INVOKABLE bool isSourceReactiveAccent() const;
    Q_INVOKABLE void setSourceReactiveAccent(bool enabled);
    Q_INVOKABLE bool isAmbientGlowEnabled() const;
    Q_INVOKABLE void setAmbientGlowEnabled(bool enabled);
    Q_INVOKABLE void resetObsidianThemeDefaults();
    Q_INVOKABLE QString getSourceColor(const QString& source) const;

    // Onboarding
    Q_INVOKABLE bool isOnboardingCompleted() const;
    Q_INVOKABLE void setOnboardingCompleted(bool completed);
    Q_INVOKABLE void completeOnboarding();

    bool isVkAuthorized() const { return m_isVkAuthorized; }
    bool isSoundCloudAuthorized() const { return m_isSoundCloudAuthorized; }
    bool isYandexAuthorized() const { return m_isYandexAuthorized; }
    bool isYouTubeAuthorized() const { return m_isYouTubeAuthorized; }
    bool isSpotifyAuthorized() const { return m_isSpotifyAuthorized; }

    Q_INVOKABLE bool isSourceAuthorized(const QString& source) const;
    Q_INVOKABLE void refreshAllSourceAuth();

    bool isPlaying() const { return m_isPlaying; }
    qint64 positionMs() const { return m_positionMs; }
    qint64 durationMs() const { return m_durationMs; }
    QString formattedPosition() const;
    QString formattedDuration() const;
    float volume() const { return m_volume; }
    QString currentTitle() const { return m_currentTitle; }
    QString currentArtist() const { return m_currentArtist; }
    QString currentCoverUrl() const { return m_currentCoverUrl; }
    QString currentSource() const { return m_currentSource; }
    QString currentTrackSource() const { return m_currentTrackSource.isEmpty() ? m_currentSource : m_currentTrackSource; }
    QString statusMessage() const { return m_statusMessage; }
    bool isSearching() const { return m_isSearching; }
    bool canLoadMore() const { return m_canLoadMore; }
    bool isLoadingMore() const { return m_isLoadingMore; }
    QStringList availableSources() const;
    int activeTabIndex() const { return m_activeTabIndex; }

    // Auth getters
    bool isAuthorized() const { return m_isAuthorized; }
    QString authStep() const { return m_authStep; }
    QString authStatusMessage() const { return m_authStatusMessage; }
    QString authMethod() const { return m_authMethod; }
    QString authPhoneMask() const { return m_authPhoneMask; }
    QString authCaptchaImg() const { return m_authCaptchaImg; }
    QString authError() const { return m_authError; }
    bool isAuthDialogOpen() const { return m_isAuthDialogOpen; }

    // WebView Auth getters
    bool isWebViewAuthOpen() const { return m_isWebViewAuthOpen; }
    QString webViewAuthUrl() const { return m_webViewAuthUrl; }
    QString webViewAuthService() const { return m_webViewAuthService; }
    QString searchSource() const { return m_searchSource; }
    QStringList searchHistory() const { return m_searchHistory; }

    // Shuffle & Logs getters
    bool isShuffle() const;
    QString fullLogs() const;
    int repeatMode() const;
    QString currentLyrics() const { return m_currentLyrics; }
    QStringList customPlaylists() const;
    bool isCurrentFavorite() const;

    // Loudness Normalization getter
    bool isNormalizationEnabled() const;

    // Crossfade getters
    bool isCrossfade() const;
    int crossfadeDuration() const;

    // Haptic getters
    bool isHapticEnabled() const { return m_isHapticEnabled; }

    // Audio Cache getters
    bool isAudioCacheEnabled() const;
    int audioCacheMaxMb() const;
    int audioCacheLimitMb() const { return audioCacheMaxMb(); }
    int audioCacheUsedMb() const;

    // Storage & Cache Info getters
    QString availableDiskSpaceFormatted() const { return m_availableDiskSpaceFormatted; }
    QString totalDiskSpaceFormatted() const { return m_totalDiskSpaceFormatted; }
    double storageUsagePercent() const { return m_storageUsagePercent; }
    double coversCacheSizeMb() const { return m_coversCacheSizeMb; }
    double audioCacheSizeMb() const { return m_audioCacheSizeMb; }
    int coversCacheLimitMb() const;

    // Shazam getters
    bool isShazamRecognizing() const { return m_isShazamRecognizing; }
    QString shazamStatus() const { return m_shazamStatus; }
    QString shazamResultTitle() const { return m_shazamResultTitle; }
    QString shazamResultArtist() const { return m_shazamResultArtist; }

    // Equalizer getters
    bool isEqualizerEnabled() const;
    QString equalizerPreset() const;

    // Callbacks from AndroidUiController
    void UpdateCurrentTrack(const Track& track);
    void SetStatus(const QString& msg);
    void OnAudioFetched(const std::vector<Track>& tracks);
    void OnFinishedFetching();
    void handleNotificationDismiss();

public slots:
    void setActiveTabIndex(int index);
    void setAuthDialogOpen(bool open);
    void setWebViewAuthOpen(bool open);
    void setSearchSource(const QString& src);
    void setNormalizationEnabled(bool enabled);
    void setCrossfade(bool enabled);
    void setCrossfadeDuration(int seconds);
    void setAudioCacheEnabled(bool enabled);
    void setAudioCacheMaxMb(int mb);
    void play();
    void pause();
    void stop();
    void togglePlay();
    void seek(qint64 positionMs);
    void setVolume(float v);
    void nextTrack();
    void prevTrack();
    void search(const QString& query, bool saveToHistory = true);
    Q_INVOKABLE void loadMoreSearchResults();
    void addSearchHistory(const QString& query);
    void clearSearchHistory();
    void removeSearchHistoryItem(int index);
    void playTrackAtIndex(int index);
    void switchSource(const QString& sourceName);
    void loadMyTracks();

    // Shuffle & Repeat slots
    void toggleShuffle();
    void setShuffle(bool enable);
    void toggleRepeat();
    void setRepeatMode(int mode);

    // Lyrics & Offline download slots
    void fetchLyrics();
    void downloadTrack(int index);
    void downloadCurrentTrack();
    void deleteDownloadedTrack(int index);
    void toggleCurrentFavorite();

    // Custom Playlists slots
    void createPlaylist(const QString& name);
    void deletePlaylist(const QString& name);
    void addTrackToPlaylist(const QString& playlistName, int trackIndex);
    void playCustomPlaylist(const QString& name);
    void removeTrackFromQueue(int index);
    void exportPlaylistTxt();

    // Logs slots
    void clearLogs();
    void refreshLogs();
    void copyLogsToClipboard();

    // Favorites slots
    void addTrackToFavorites(int index);
    void removeTrackFromFavorites(int index);

    // WebView Auth slots
    void startWebViewAuth(const QString& service = "");
    void closeWebViewAuth();
    void onWebViewUrlChanged(const QString& url);
    void onScTokenIntercepted(const QString& token);
    void onYtAuthIntercepted(const QString& cookies);
    Q_INVOKABLE QString getWebViewCookies(const QString& url);
    Q_INVOKABLE void playRecommendedTrack(const QString& title, const QString& artist, const QString& source, const QString& coverUrl = "");
    Q_INVOKABLE void openAlbum(const QString& albumTitle, const QString& artist, const QString& source);
    Q_INVOKABLE void minimizeApp();

    // Native Auth slots
    void startVkLogin(const QString& login, const QString& password = "");
    void submitVkPassword(const QString& password);
    void submitVkCode(const QString& code);
    void submitVkCaptcha(const QString& captchaKey);
    void saveToken(const QString& service, const QString& token, const QString& secret = "");
    void logout(const QString& service = "");
    void checkCurrentSourceAuth();
    void openAuthDialog();
    void closeAuthDialog();
    void cancelAuth();

    // Shazam slots
    void startShazamRecognition();
    void resetShazam();

    // Storage & Cache slots / invokables
    Q_INVOKABLE void refreshStorageInfo();
    Q_INVOKABLE void clearCoversCache();
    Q_INVOKABLE void clearAudioCache();
    Q_INVOKABLE void setCoversCacheLimitMb(int mb);
    Q_INVOKABLE void setAudioCacheLimitMb(int mb);

    // Equalizer slots
    void setEqualizerEnabled(bool enabled);
    void setEqualizerPreset(const QString& preset);
    Q_INVOKABLE float getEqualizerBand(int band) const;
    Q_INVOKABLE void setEqualizerBand(int band, float gainDb);
    Q_INVOKABLE void resetEqualizer();
    Q_INVOKABLE QVariantList getEqualizerBands() const;
    Q_INVOKABLE void applyPreset(const QString& presetName);

    // Sorting & Queue slots
    Q_INVOKABLE void sortTracks(const QString& mode);
    Q_INVOKABLE void shuffleTracks();
    Q_INVOKABLE void openFavoritesForSource(const QString& source);
    Q_INVOKABLE void addTrackToQueue(int index);
    Q_INVOKABLE bool isTrackInQueue(int index) const;
    Q_INVOKABLE QString getTrackSource(int index) const;
    Q_INVOKABLE QVariantList upNextTracks() const;
    Q_INVOKABLE void playQueueTrack(int queueIndex);
    Q_INVOKABLE void removeQueueTrack(int queueIndex);
    Q_INVOKABLE void clearUpNextQueue();
    Q_INVOKABLE void fetchRecommendations();
    Q_INVOKABLE void refreshHomeRecommendations(const QString& sourceFilter = "");
    Q_INVOKABLE void startMyWave(const QString& sourceFilter = "", const QString& mood = "");
    Q_INVOKABLE void toggleMyWave(const QString& sourceFilter = "");
    Q_INVOKABLE void setWaveMood(const QString& mood);
    Q_INVOKABLE void startTrackRadio(int index);
    Q_INVOKABLE void startCurrentTrackRadio();
    Q_INVOKABLE void startRecommendedTrackRadio(int recIndex);
    Q_INVOKABLE void openRecommendedMix(int mixIndex);
    Q_INVOKABLE void playRecommendedTrackAt(int recIndex);
    Q_INVOKABLE void toggleRecommendedFavorite(int recIndex);
    Q_INVOKABLE void addRecommendedTrackToQueue(int recIndex);
    Q_INVOKABLE void downloadRecommendedTrack(int recIndex);
    Q_INVOKABLE void addRecommendedTrackToPlaylist(const QString& playlistName, int recIndex);
    Q_INVOKABLE void playCustomTrack(const QVariantMap& trackMap);
    QVariantList recommendedTracks() const { return m_recommendedTracks; }
    QVariantList recommendedMixes() const { return m_recommendedMixes; }
    bool isWaveActive() const { return m_isWaveActive; }
    QString waveMood() const { return m_waveMood; }
    bool isLoadingRecommendations() const { return m_isLoadingRecommendations; }
    Q_INVOKABLE void refreshQueue();

    // Network Playlist Import
    Q_INVOKABLE void importNetworkPlaylist(const QString& url);

    // Cover Cache
    Q_INVOKABLE QString getCoverUrl(const QString& remoteUrl, bool isThumbnail = false);

    // Custom Default Cover
    QString customDefaultCoverUrl() const;
    Q_INVOKABLE void pickCustomDefaultCover();
    Q_INVOKABLE void setCustomDefaultCoverUrlFromQml(const QString& fileUrl);
    Q_INVOKABLE void resetCustomDefaultCover();

    // Audio Becoming Noisy Receiver (Auto-pause on headphone disconnect)
    Q_INVOKABLE void registerNoisyReceiver();
    Q_INVOKABLE void unregisterNoisyReceiver();

    // Haptic Feedback
    void setHapticEnabled(bool enabled);
    Q_INVOKABLE void triggerHaptic(int type = 0);

    // Backward-compatible alias
    void loginVk(const QString& login, const QString& password, const QString& code2fa = "");

signals:
    void isPlayingChanged(bool isPlaying);
    void trackPlaybackRequested();
    void positionChanged(qint64 positionMs);
    void durationChanged(qint64 durationMs);
    void volumeChanged(float volume);
    void currentTrackChanged();
    void currentSourceChanged(const QString& source);
    void statusMessageChanged(const QString& msg);
    void isSearchingChanged(bool searching);
    void activeTabIndexChanged(int index);

    // Auth signals
    void isAuthorizedChanged(bool authorized);
    void authStepChanged(const QString& step);
    void authStatusMessageChanged(const QString& msg);
    void authDialogOpenChanged(bool open);
    void authRequired(const QString& source);
    void authSuccess(const QString& source);

    // WebView Auth signals
    void webViewAuthOpenChanged(bool open);
    void webViewAuthUrlChanged(const QString& url);
    void webViewAuthServiceChanged(const QString& service);
    void searchSourceChanged(const QString& src);
    void searchHistoryChanged();
    void canLoadMoreChanged(bool canLoadMore);
    void isLoadingMoreChanged(bool isLoadingMore);

    // Shuffle & Logs signals
    void shuffleChanged(bool shuffle);
    void repeatModeChanged(int mode);
    void currentLyricsChanged();
    void customPlaylistsChanged();
    void logsUpdated();
    void newLogLine(const QString& line);
    void upNextChanged();
    void recommendedTracksChanged();
    void recommendedMixesChanged();
    void waveStateChanged();
    void recommendationsLoadingChanged();

    // Crossfade, Cache & Shazam signals
    void normalizationChanged(bool enabled);
    void crossfadeChanged(bool enabled);
    void crossfadeDurationChanged(int seconds);
    void hapticEnabledChanged(bool enabled);
    void audioCacheChanged();
    void storageInfoChanged();
    void cacheStatsChanged();
    void coversCacheLimitChanged();
    void shazamStateChanged();
    void equalizerChanged();
    void themeChanged();
    void sourceReactiveAccentChanged(bool enabled);
    void sourceAuthChanged();
    void onboardingCompletedChanged(bool completed);
    void customDefaultCoverChanged();
    void openCustomCoverPickerRequested();

private slots:
    void pollAudioState();

private:
    void addLogLine(const QString& line);
    void beginShazamCaptureAndRecognize();
    mutable std::mutex m_logMutex;
    std::deque<QString> m_logLines;
    bool m_isShuffleCached{false};
    int m_repeatModeCached{1};
    QString m_currentLyrics{""};
    bool m_isHapticEnabled{true};
    bool m_isOnboardingCompleted{false};

    ApplicationCore& m_core;
    TrackListModel& m_trackModel;
    QTimer* m_pollTimer{nullptr};
    bool m_isAppActive{true};
    bool m_uiDirtyWhileBackground{false};
    bool m_logsDirtyWhileBackground{false};
    bool m_restoreMiniPlayerWhileBackground{false};
    bool m_needsReloadOnPlay{false};
    bool m_statusDirtyWhileBackground{false};

    bool m_isPlaying{false};
    qint64 m_positionMs{0};
    qint64 m_durationMs{0};
    float m_volume{1.0f};

    QString m_currentTitle{"Не играет"};
    QString m_currentArtist{""};
    QString m_currentCoverUrl{""};
    QString m_currentRemoteCoverUrl{""};
    QString m_currentSource{"VK"};
    QString m_currentTrackSource{""};
    QString m_statusMessage{""};
    bool m_isSearching{false};
    int m_activeTabIndex{0}; // 0 = Мои треки, 1 = Поиск

    // Auth state
    bool m_isAuthorized{false};
    bool m_isVkAuthorized{false};
    bool m_isSoundCloudAuthorized{false};
    bool m_isYandexAuthorized{false};
    bool m_isYouTubeAuthorized{false};
    bool m_isSpotifyAuthorized{false};
    QString m_authStep{"idle"}; // "idle", "authenticating", "need_password", "need_code", "need_captcha", "success", "error"
    QString m_authStatusMessage{""};
    QString m_authMethod{""};
    QString m_authPhoneMask{""};
    QString m_authCaptchaImg{""};
    QString m_authCaptchaSid{""};
    QString m_authError{""};
    bool m_isAuthDialogOpen{false};

    // WebView Auth state
    bool m_isWebViewAuthOpen{false};
    QString m_webViewAuthUrl{""};
    QString m_webViewAuthService{""};
    QString m_searchSource{"All"};
    QVariantList m_recommendedTracks;
    QVariantList m_recommendedMixes;
    std::vector<Track> m_recommendedTrackObjects;
    std::vector<RecommendedMix> m_recommendedMixObjects;
    bool m_isWaveActive{false};
    bool m_isViewingFavorites{false};
    bool m_isRefillingWave{false};
    QString m_waveSource{"All"};
    QString m_waveMood{"default"};
    std::string m_waveSeedTrackId;
    std::unordered_set<std::string> m_wavePlayedIds;
    bool m_isLoadingRecommendations{false};
    int m_recFetchGen{0};

    std::unordered_set<std::string> m_favoriteOpsInFlight;
    std::unordered_map<std::string, std::string> m_origToResolvedFavId;
    std::unordered_map<std::string, std::string> m_resolvedToOrigFavId;

    bool isTrackInLibraryHelper(const Track& t) const;
    void syncFavoritesFlagsOnTracks(std::vector<Track>& tracks) const;
    void addTrackObjectToFavorites(const Track& track);
    void removeTrackObjectFromFavorites(const Track& track);
    void rebuildRecommendedVariantLists();
    void maybeRefillWaveQueue();

    std::vector<Track> m_myTracks;
    std::string m_lastSearchQuery;
    QStringList m_searchHistory;
    int m_searchOffset{0};
    bool m_canLoadMore{false};
    bool m_isLoadingMore{false};
    std::string m_activeSearchQuery;
    std::string m_activeSearchScope;

    // Shazam state
    bool m_isShazamRecognizing{false};
    QString m_shazamStatus{"Нажмите кнопку для распознавания трека"};
    QString m_shazamResultTitle{""};
    QString m_shazamResultArtist{""};
    std::unique_ptr<AudioCaptureService> m_audioCapture;

    // Async tasks & caching
    void loadTracksForSourceAsync(const QString& sourceName, bool isSwitchSource);
    void updateCustomPlaylistsCache();
    void updateAudioCacheUsedMb();
    void initMediaNotification();
    void updateMediaNotification();
    void dismissMediaNotification();
    bool isEffectivelyPlaying() const;
    int m_currentSearchGen{0};
    int m_loadTracksGen{0};
    uint64_t m_modelOrderRevision{0};
    uint64_t m_syncedQueueRevision{0};
    QStringList m_customPlaylistsCached;
    int m_audioCacheUsedMbCached{0};
    QString m_availableDiskSpaceFormatted{"0 B"};
    QString m_totalDiskSpaceFormatted{"0 B"};
    double m_storageUsagePercent{0.0};
    double m_coversCacheSizeMb{0.0};
    double m_audioCacheSizeMb{0.0};
    std::unordered_map<std::string, std::vector<Track>> m_sourceCache;
};

} // namespace ui::android
