#include "AndroidPlayerBridge.h"
#include "TrackListModel.h"
#include "core/ApplicationCore.h"
#include "core/audio/IAudioEngine.h"
#include "core/playlist/PlaylistManager.h"
#include "core/auth/router/SourceRouter.h"
#include "core/auth/oauth/OAuthManager.h"
#include "core/audio/playback/PlaybackController.h"
#include "core/api/vk/VkAuthService.h"
#include "core/api/vk/VkClient.h"
#include "core/api/yandex/YandexClient.h"
#include "core/api/soundcloud/SoundCloudClient.h"
#include "core/api/youtube/YouTubeClient.h"
#include "core/api/spotify/SpotifyClient.h"
#include "utils/logger/Logger.h"
#include "services/database/DatabaseManager.h"
#include "core/lyrics/LyricsFetcher.h"
#include "services/downloader/TrackDownloader.h"
#include "core/api/IAudioProvider.h"
#include "utils/path/PathManager.h"
#include "services/config/ConfigurationService.h"
#include "core/shazam/AudioCaptureService.h"
#include "core/shazam/ShazamFFI.h"
#include "services/cache/CoverCacheService.h"

#include <algorithm>
#include <random>
#include <unordered_set>
#include <cstdio>
#include <QMetaObject>
#include <QGuiApplication>
#include <QClipboard>
#include <QTime>
#include <QFile>
#include <QDir>
#include <QDirIterator>
#include <QStorageInfo>
#include <QStandardPaths>
#include <QSet>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <QThreadPool>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QTimer>
#include <QSettings>
#include <QUrl>
#include <QPointer>
#include <QImage>
#include <QImageReader>
#include <QDateTime>
#include <QPermissions>

#if defined(Q_OS_ANDROID)
#include <atomic>
#include <QJniObject>
#include <QJniEnvironment>
#include <QtCore/qnativeinterface.h>

static std::mutex s_mediaSessionBridgeMutex;
static QPointer<ui::android::AndroidPlayerBridge> s_activeMediaBridge;
static std::atomic<uint64_t> s_mediaNotifGeneration{0};
#endif

namespace ui::android {

AndroidPlayerBridge::AndroidPlayerBridge(ApplicationCore& core, TrackListModel& trackModel, QObject* parent)
    : QObject(parent)
    , m_core(core)
    , m_trackModel(trackModel) {

    m_pollTimer = new QTimer(this);
    m_pollTimer->setInterval(250);
    connect(m_pollTimer, &QTimer::timeout, this, &AndroidPlayerBridge::pollAudioState);
    if (auto* guiApp = qobject_cast<QGuiApplication*>(QCoreApplication::instance())) {
        m_isAppActive = (guiApp->applicationState() == Qt::ApplicationActive);
        connect(guiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            const bool active = (state == Qt::ApplicationActive);
            if (m_isAppActive == active) return;
            m_isAppActive = active;
            if (!active) {
                if (m_pollTimer) {
                    m_pollTimer->setInterval(1000);
                    if (!m_pollTimer->isActive()) m_pollTimer->start();
                }
                return;
            }
            if (m_pollTimer) {
                m_pollTimer->setInterval(250);
                if (!m_pollTimer->isActive()) m_pollTimer->start();
            }
            pollAudioState();

            const Track cur = m_core.GetPlaylist().GetCurrentTrack();
            int matchedIdx = -1;
            if (!cur.id.empty()) {
                const auto& tracks = m_trackModel.GetTracks();
                for (size_t i = 0; i < tracks.size(); ++i) {
                    if (tracks[i].id == cur.id && (cur.source.empty() || tracks[i].source == cur.source)) {
                        matchedIdx = static_cast<int>(i);
                        break;
                    }
                }
            }
            m_trackModel.SetPlayingIndex(matchedIdx);

            if (m_restoreMiniPlayerWhileBackground) {
                m_restoreMiniPlayerWhileBackground = false;
                emit trackPlaybackRequested();
            }
            if (m_logsDirtyWhileBackground) {
                m_logsDirtyWhileBackground = false;
                emit logsUpdated();
            }
            if (m_uiDirtyWhileBackground) {
                m_uiDirtyWhileBackground = false;
                emit isPlayingChanged(m_isPlaying);
                emit currentTrackChanged();
                emit durationChanged(m_durationMs);
                emit positionChanged(m_positionMs);
                emit currentLyricsChanged();
                emit upNextChanged();
                if (!m_recommendedTrackObjects.empty()) {
                    rebuildRecommendedVariantLists();
                    emit recommendedTracksChanged();
                }
                if (!m_recommendedMixObjects.empty()) {
                    emit recommendedMixesChanged();
                }
            }
            if (m_statusDirtyWhileBackground) {
                m_statusDirtyWhileBackground = false;
                emit statusMessageChanged(m_statusMessage);
            }
        });
    }
    m_pollTimer->setInterval(m_isAppActive ? 250 : 1000);
    m_pollTimer->start();

    m_volume = m_core.GetAudio().GetVolume();
    m_isShuffleCached = m_core.GetPlaylist().IsShuffle();
    m_repeatModeCached = m_core.GetPlaylist().GetRepeatMode();

    m_audioCapture = std::make_unique<AudioCaptureService>();
    if (m_core.GetConfigService()) {
        m_core.GetAudio().SetCrossfadeEnabled(m_core.GetConfigService()->GetCrossfadeEnabled());
        m_core.GetAudio().SetCrossfadeDurationMs(m_core.GetConfigService()->GetCrossfadeDurationMs());
        m_core.GetPlaybackCtrl().SetCrossfadeEnabled(m_core.GetConfigService()->GetCrossfadeEnabled());
        m_core.GetAudio().SetNormalizationEnabled(m_core.GetConfigService()->GetLoudnessNormalizationEnabled());
        m_isHapticEnabled = m_core.GetConfigService()->GetHapticFeedbackEnabled();
        m_isOnboardingCompleted = m_core.GetConfigService()->GetOnboardingCompleted();
        std::string savedSrc = m_core.GetConfigService()->GetActiveSource();
        if (!savedSrc.empty()) {
            m_currentSource = QString::fromStdString(savedSrc);
        }
    }

    {
        QSettings historySettings(PathManager::GetConfigPath(), QSettings::IniFormat);
        m_searchHistory = historySettings.value("Search/history").toStringList();
    }

    connect(&services::cache::CoverCacheService::Instance(), &services::cache::CoverCacheService::CoverCached,
            this, [this](const QString& remoteUrl, const QString& localFileUrl) {
        if (!m_currentRemoteCoverUrl.isEmpty() && m_currentRemoteCoverUrl == remoteUrl) {
            m_currentCoverUrl = localFileUrl;
            updateMediaNotification();
            if (m_isAppActive) {
                emit currentTrackChanged();
            } else {
                m_uiDirtyWhileBackground = true;
            }
        }
        std::string rStd = remoteUrl.toStdString();
        bool recDirty = false;
        for (const auto& t : m_recommendedTrackObjects) {
            if (t.GetDisplayCoverUrl(false) == rStd || t.GetDisplayCoverUrl(true) == rStd) {
                recDirty = true;
                break;
            }
        }
        bool mixDirty = false;
        for (const auto& m : m_recommendedMixObjects) {
            if (m.coverUrl == rStd) {
                mixDirty = true;
                break;
            }
        }
        if (recDirty || mixDirty) {
            rebuildRecommendedVariantLists();
            if (m_isAppActive) {
                if (recDirty) emit recommendedTracksChanged();
                if (mixDirty) emit recommendedMixesChanged();
            } else {
                m_uiDirtyWhileBackground = true;
            }
        }
    });

    // Hook up real-time in-app logging
    QPointer<AndroidPlayerBridge> safeLogThis(this);
    Logger::SetLogCallback([safeLogThis](LogLevel level, const std::string& message) {
        if (!safeLogThis) return;
        QString levelStr;
        switch (level) {
            case LogLevel::DEBUG:   levelStr = "DEBUG"; break;
            case LogLevel::INFO:    levelStr = "INFO"; break;
            case LogLevel::WARNING: levelStr = "WARN"; break;
            case LogLevel::ERROR:   levelStr = "ERROR"; break;
        }
        QString timeStr = QTime::currentTime().toString("hh:mm:ss");
        QString line = QString("[%1] [%2] %3").arg(timeStr, levelStr, QString::fromStdString(message));

        QMetaObject::invokeMethod(safeLogThis, [safeLogThis, line]() {
            if (safeLogThis) safeLogThis->addLogLine(line);
        }, Qt::QueuedConnection);
    });

    // Wire native VK authentication service
    auto* vkAuth = m_core.GetRouter().GetVkAuthService();
    if (vkAuth) {
        connect(vkAuth, &VkAuthService::StatusChanged, this, [this](const QString& status) {
            m_authStatusMessage = status;
            emit authStatusMessageChanged(status);
        });
        connect(vkAuth, &VkAuthService::PasswordRequired, this, [this](const QString& /*sid*/) {
            m_authStep = "need_password";
            m_authStatusMessage = "Введите пароль от вашей учетной записи VK";
            emit authStepChanged(m_authStep);
            emit authStatusMessageChanged(m_authStatusMessage);
            openAuthDialog();
        });
        connect(vkAuth, &VkAuthService::CodeRequired, this, [this](const QString& method, const QString& /*sid*/, const QString& mask) {
            m_authStep = "need_code";
            m_authMethod = method;
            m_authPhoneMask = mask;
            QString msg = "Введите код подтверждения";
            if (!mask.isEmpty()) msg += " (" + mask + ")";
            m_authStatusMessage = msg;
            emit authStepChanged(m_authStep);
            emit authStatusMessageChanged(m_authStatusMessage);
            openAuthDialog();
        });
        connect(vkAuth, &VkAuthService::CaptchaRequired, this, [this](const QString& /*redirectUri*/, const QString& captchaImg, const QString& captchaSid) {
            m_authStep = "need_captcha";
            m_authCaptchaImg = captchaImg;
            m_authCaptchaSid = captchaSid;
            m_authStatusMessage = "Введите символы с картинки (капча)";
            emit authStepChanged(m_authStep);
            emit authStatusMessageChanged(m_authStatusMessage);
            openAuthDialog();
        });
        connect(vkAuth, &VkAuthService::AuthSuccess, this, [this](const std::string& /*token*/, const std::string& /*secret*/, int /*userId*/) {
            m_authStep = "success";
            m_authError.clear();
            m_isAuthorized = true;
            m_authStatusMessage = "Вход в VK успешно выполнен!";
            emit isAuthorizedChanged(true);
            emit authStepChanged(m_authStep);
            emit authStatusMessageChanged(m_authStatusMessage);
            emit authSuccess("VK");
            SetStatus("Авторизация VK успешна!");
            if (m_currentSource.toLower() == "vk") {
                loadMyTracks();
            }
            refreshHomeRecommendations(m_currentSource);
        });
        connect(vkAuth, &VkAuthService::AuthError, this, [this](const QString& err) {
            m_authStep = "error";
            m_authError = err;
            m_authStatusMessage = err;
            emit authStepChanged(m_authStep);
            emit authStatusMessageChanged(m_authStatusMessage);
            SetStatus("Ошибка VK: " + err);
        });
    }

    // Listen to router auth signals
    connect(&m_core.GetRouter(), &SourceRouter::SourceAuthRequired, this, [this](const std::string& src) {
        refreshAllSourceAuth();
        QString s = QString::fromStdString(src).toLower();
        if (s == m_currentSource.toLower()) {
            m_isAuthorized = false;
            emit isAuthorizedChanged(false);
            emit authRequired(QString::fromStdString(src));
        }
    });

    connect(&m_core.GetRouter(), &SourceRouter::SourceAuthSuccess, this, [this](const std::string& src) {
        refreshAllSourceAuth();
        QString s = QString::fromStdString(src).toLower();
        if (s == m_currentSource.toLower()) {
            m_isAuthorized = true;
            emit isAuthorizedChanged(true);
            emit authSuccess(QString::fromStdString(src));
        }
        if (m_isWebViewAuthOpen && (s == m_webViewAuthService.toLower() || s == m_currentSource.toLower())) {
            closeWebViewAuth();
            loadMyTracks();
        }
        refreshHomeRecommendations(m_currentSource);
    });

    connect(&m_core.GetRouter(), &SourceRouter::WebViewAuthRequested, this, [this](const QString& service, const QString& url) {
        m_webViewAuthService = service;
        m_webViewAuthUrl = url;
        emit webViewAuthServiceChanged(service);
        emit webViewAuthUrlChanged(url);
        closeAuthDialog();
        setWebViewAuthOpen(true);
    });

    // Initialize custom playlists synchronously on main thread
    updateCustomPlaylistsCache();
    if (m_core.GetConfigService()) {
        int savedCoverLimit = m_core.GetConfigService()->GetCoversCacheMaxMb();
        if (savedCoverLimit > 0) {
            services::cache::CoverCacheService::Instance().SetMaxCacheMb(savedCoverLimit);
        }
    }
    updateAudioCacheUsedMb();
    refreshStorageInfo();

    // Pre-load cached tracks from SQLite for instant, non-blocking startup
    loadTracksForSourceAsync(m_currentSource, false);

    // Check initial auth states for all sources
    refreshAllSourceAuth();
    checkCurrentSourceAuth();

    m_searchSource = m_currentSource.startsWith("Custom:") ? QStringLiteral("All") : m_currentSource;
    QTimer::singleShot(900, this, [this]() {
        refreshHomeRecommendations(m_currentSource);
    });

    initMediaNotification();
}


AndroidPlayerBridge::~AndroidPlayerBridge() {
    Logger::SetLogCallback(nullptr);
#if defined(Q_OS_ANDROID)
    s_mediaNotifGeneration.fetch_add(1, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(s_mediaSessionBridgeMutex);
        s_activeMediaBridge = nullptr;
    }
#endif
    dismissMediaNotification();
#if defined(Q_OS_ANDROID)
    try {
        QJniEnvironment env;
        if (env.isValid()) {
            QJniObject::callStaticMethod<void>(
                "com/vkaudioplayer/MediaNotificationManager",
                "release",
                "()V"
            );
            if (env->ExceptionCheck()) env->ExceptionClear();
        }
    } catch (...) {}
#endif
}

void AndroidPlayerBridge::addLogLine(const QString& line) {
    {
        std::lock_guard<std::mutex> lock(m_logMutex);
        m_logLines.push_back(line);
        if (m_logLines.size() > 500) {
            m_logLines.pop_front();
        }
    }
    if (m_isAppActive) {
        emit logsUpdated();
        emit newLogLine(line);
    } else {
        m_logsDirtyWhileBackground = true;
    }
}

QString AndroidPlayerBridge::fullLogs() const {
    std::lock_guard<std::mutex> lock(m_logMutex);
    QString result;
    for (const auto& line : m_logLines) {
        result += line + "\n";
    }
    return result;
}

void AndroidPlayerBridge::clearLogs() {
    {
        std::lock_guard<std::mutex> lock(m_logMutex);
        m_logLines.clear();
    }
    emit logsUpdated();
    SetStatus("Журнал логов очищен");
}

void AndroidPlayerBridge::refreshLogs() {
    emit logsUpdated();
}

void AndroidPlayerBridge::copyLogsToClipboard() {
    QClipboard* cb = QGuiApplication::clipboard();
    if (cb) {
        cb->setText(fullLogs());
        SetStatus("Логи скопированы в буфер обмена");
    }
}

bool AndroidPlayerBridge::isShuffle() const {
    return m_core.GetPlaylist().IsShuffle();
}

void AndroidPlayerBridge::toggleShuffle() {
    setShuffle(!isShuffle());
}

void AndroidPlayerBridge::setShuffle(bool enable) {
    if (m_core.GetPlaylist().IsShuffle() != enable) {
        m_core.GetPlaylist().SetShuffle(enable);
        m_isShuffleCached = enable;
        emit shuffleChanged(enable);
        if (m_core.GetConfigService()) {
            m_core.GetConfigService()->SetShuffle(enable);
        }
        SetStatus(enable ? "Режим: Шафл (случайный порядок)" : "Режим: По очереди (по порядку)");
        m_core.GetDbManager().SaveQueue(m_core.GetPlaylist().GetQueueTracks(), m_currentSource.toStdString(), enable);

        if (m_activeTabIndex == 0) {
            if (enable) {
                m_trackModel.SetTracks(m_core.GetPlaylist().GetQueueTracks());
            } else {
                m_trackModel.SetTracks(m_core.GetPlaylist().GetAllTracks());
            }
            const auto& cur = m_core.GetPlaylist().GetCurrentTrack();
            if (!cur.id.empty()) {
                UpdateCurrentTrack(cur);
            }
        }
    }
}

int AndroidPlayerBridge::repeatMode() const {
    return m_core.GetPlaylist().GetRepeatMode();
}

void AndroidPlayerBridge::toggleRepeat() {
    m_core.GetPlaylist().ToggleRepeat();
    int mode = repeatMode();
    m_repeatModeCached = mode;
    emit repeatModeChanged(mode);
    if (mode == 1) SetStatus("Режим повтора: один трек");
    else if (mode == 2) SetStatus("Режим повтора: все треки");
    else SetStatus("Режим повтора: выключен");
}

void AndroidPlayerBridge::setRepeatMode(int mode) {
    if (m_core.GetPlaylist().GetRepeatMode() != mode) {
        m_core.GetPlaylist().SetRepeatMode(mode);
        m_repeatModeCached = mode;
        emit repeatModeChanged(mode);
    }
}

void AndroidPlayerBridge::fetchLyrics() {
    Track cur = m_core.GetPlaylist().GetCurrentTrack();
    if (cur.title.empty()) {
        SetStatus("Сейчас никакой трек не играет");
        return;
    }
    if (!cur.lyrics.empty()) {
        m_currentLyrics = QString::fromStdString(cur.lyrics);
        emit currentLyricsChanged();
        SetStatus("Текст песни получен из кэша");
        return;
    }
    SetStatus(QString("Поиск текста: %1 - %2...").arg(QString::fromStdString(cur.artist), QString::fromStdString(cur.title)));
    m_core.GetLyricsFetcher().FetchLyrics(cur.artist, cur.title, [this, cur](const std::string& lyrics) {
        QMetaObject::invokeMethod(this, [this, cur, lyrics]() {
            if (!lyrics.empty()) {
                m_currentLyrics = QString::fromStdString(lyrics);
                emit currentLyricsChanged();
                m_core.GetDbManager().UpdateTrackLyrics(cur.id, lyrics);
                SetStatus("Текст песни успешно получен");
            } else {
                m_currentLyrics = "Текст для этого трека не найден.";
                emit currentLyricsChanged();
                SetStatus("Текст песни не найден");
            }
        }, Qt::QueuedConnection);
    });
}

bool AndroidPlayerBridge::isCurrentFavorite() const {
    Track cur = m_core.GetPlaylist().GetCurrentTrack();
    if (cur.title.empty() && cur.id.empty()) return false;
    return cur.isLibrary || isTrackInLibraryHelper(cur);
}

void AndroidPlayerBridge::toggleCurrentFavorite() {
    Track cur = m_core.GetPlaylist().GetCurrentTrack();
    if (cur.title.empty() && cur.id.empty()) return;
    if (isCurrentFavorite()) {
        removeTrackObjectFromFavorites(cur);
    } else {
        addTrackObjectToFavorites(cur);
    }
}

void AndroidPlayerBridge::downloadCurrentTrack() {
    Track cur = m_core.GetPlaylist().GetCurrentTrack();
    if (cur.title.empty()) {
        SetStatus("Сейчас никакой трек не играет");
        return;
    }
    if (!m_core.GetRouter().GetOrCreateProvider(cur.source)) {
        SetStatus("Провайдер недоступен для скачивания");
        return;
    }
    IAudioProvider* prov = m_core.GetRouter().GetOrCreateProvider(cur.source);
    SetStatus(QString("Получение ссылки для скачивания: %1...").arg(QString::fromStdString(cur.title)));

    prov->FetchTrackUrl(cur.id, [this, cur](const std::string& url, bool err) {
        QMetaObject::invokeMethod(this, [this, cur, url, err]() {
            if (!err && !url.empty()) {
                m_core.GetDownloader().Download(cur, url);
                SetStatus(QString("Скачивание начато: %1 - %2").arg(QString::fromStdString(cur.artist), QString::fromStdString(cur.title)));
            } else {
                SetStatus("Не удалось получить ссылку для скачивания");
            }
        }, Qt::QueuedConnection);
    });
}

void AndroidPlayerBridge::downloadTrack(int index) {
    const Track* tPtr = m_trackModel.GetTrackAt(index);
    if (!tPtr) return;
    Track track = *tPtr;

    if (!m_core.GetRouter().GetOrCreateProvider(track.source)) {
        SetStatus("Провайдер недоступен для скачивания");
        return;
    }
    IAudioProvider* prov = m_core.GetRouter().GetOrCreateProvider(track.source);
    SetStatus(QString("Получение ссылки для скачивания: %1...").arg(QString::fromStdString(track.title)));

    prov->FetchTrackUrl(track.id, [this, track](const std::string& url, bool err) {
        QMetaObject::invokeMethod(this, [this, track, url, err]() {
            if (!err && !url.empty()) {
                m_core.GetDownloader().Download(track, url);
                SetStatus(QString("Скачивание начато: %1 - %2").arg(QString::fromStdString(track.artist), QString::fromStdString(track.title)));
            } else {
                SetStatus("Не удалось получить ссылку для скачивания");
            }
        }, Qt::QueuedConnection);
    });
}

void AndroidPlayerBridge::deleteDownloadedTrack(int index) {
    const Track* tPtr = m_trackModel.GetTrackAt(index);
    if (!tPtr) return;
    Track track = *tPtr;
    QString mp3 = PathManager::GetDownloadFilePath(track.GetSafeFilename(), "mp3");
    QString aac = PathManager::GetDownloadFilePath(track.GetSafeFilename(), "aac");
    bool removed = false;
    if (QFile::exists(mp3)) removed = QFile::remove(mp3);
    if (QFile::exists(aac)) removed = QFile::remove(aac);
    if (removed) {
        SetStatus(QString("Файл трека удален: %1").arg(QString::fromStdString(track.title)));
        if (m_currentSource == "Offline") {
            loadMyTracks();
        }
    } else {
        SetStatus("Локальный файл трека не найден");
    }
}

QStringList AndroidPlayerBridge::customPlaylists() const {
    return m_customPlaylistsCached;
}

void AndroidPlayerBridge::updateCustomPlaylistsCache() {
    QStringList res;
    for (const auto& pl : m_core.GetDbManager().GetPlaylists()) {
        res.push_back(QString::fromStdString(pl.name));
    }
    m_customPlaylistsCached = res;
    emit customPlaylistsChanged();
}

void AndroidPlayerBridge::createPlaylist(const QString& name) {
    QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return;
    bool ok = m_core.GetDbManager().CreatePlaylist(trimmed.toStdString());
    if (ok) {
        updateCustomPlaylistsCache();
        SetStatus(QString("Плейлист \"%1\" создан").arg(trimmed));
    } else {
        SetStatus("Не удалось создать плейлист");
    }
}

void AndroidPlayerBridge::deletePlaylist(const QString& name) {
    QString trimmed = name.trimmed();
    if (trimmed.isEmpty()) return;
    int plId = -1;
    m_core.GetDbManager().LoadPlaylistTracksByName(trimmed.toStdString(), plId);
    bool ok = (plId != -1 && m_core.GetDbManager().DeletePlaylist(plId));
    if (ok) {
        m_sourceCache.erase("Custom:" + trimmed.toStdString());
        updateCustomPlaylistsCache();
        SetStatus(QString("Плейлист \"%1\" удален").arg(trimmed));
        if (m_currentSource == "Custom:" + trimmed) {
            switchSource("VK");
        }
    }
}


void AndroidPlayerBridge::addTrackToPlaylist(const QString& playlistName, int trackIndex) {
    Track track;
    if (trackIndex >= 0) {
        const Track* tPtr = m_trackModel.GetTrackAt(trackIndex);
        if (!tPtr) return;
        track = *tPtr;
    } else {
        track = m_core.GetPlaylist().GetCurrentTrack();
        if (track.id.empty()) return;
    }
    m_core.GetDbManager().SaveTracks({track}, track.isLibrary, 0, false);
    int plId = -1;
    m_core.GetDbManager().LoadPlaylistTracksByName(playlistName.toStdString(), plId);
    if (plId != -1) {
        if (m_core.GetDbManager().AddTrackToPlaylist(plId, track.id)) {
            m_sourceCache.erase("Custom:" + playlistName.trimmed().toStdString());
            SetStatus(QString("Трек \"%1\" добавлен в \"%2\"").arg(QString::fromStdString(track.title), playlistName));
        } else {
            SetStatus("Трек уже находится в этом плейлисте");
        }
    }
}

void AndroidPlayerBridge::playCustomPlaylist(const QString& name) {
    QString norm = "Custom:" + name.trimmed();
    m_isViewingFavorites = false;
    if (m_currentSource != norm) {
        switchSource(norm);
    } else {
        loadTracksForSourceAsync(norm, false);
    }
}

void AndroidPlayerBridge::removeTrackFromQueue(int index) {
    const Track* tPtr = m_trackModel.GetTrackAt(index);
    if (!tPtr || tPtr->id.empty()) return;
    if (m_core.GetPlaylist().RemoveUpcomingTrackById(tPtr->id)) {
        m_core.GetPlaybackCtrl().ClearPreloadedNext();
        SetStatus("Трек удален из очереди");
        emit upNextChanged();
    }
}

void AndroidPlayerBridge::exportPlaylistTxt() {
    m_core.GetDbManager().ExportQueueToTxt(m_core.GetPlaylist().GetQueueTracks(), "playlist.txt", m_core.GetPlaylist().IsShuffle());
    QString path = PathManager::GetPlaylistExportPath("playlist.txt");
    SetStatus(QString("Плейлист экспортирован в %1").arg(path));
}

QString AndroidPlayerBridge::formattedPosition() const {
    qint64 totalSec = m_positionMs / 1000;
    qint64 m = totalSec / 60;
    qint64 s = totalSec % 60;
    return QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

QString AndroidPlayerBridge::formattedDuration() const {
    qint64 totalSec = m_durationMs / 1000;
    qint64 m = totalSec / 60;
    qint64 s = totalSec % 60;
    return QString("%1:%2").arg(m).arg(s, 2, 10, QChar('0'));
}

QStringList AndroidPlayerBridge::availableSources() const {
    return {"VK", "YouTube", "SoundCloud", "Yandex", "Spotify", "Offline"};
}

void AndroidPlayerBridge::setActiveTabIndex(int index) {
    if (m_activeTabIndex != index) {
        m_activeTabIndex = index;
        emit activeTabIndexChanged(index);
    }
}

void AndroidPlayerBridge::UpdateCurrentTrack(const Track& track) {
    m_needsReloadOnPlay = false;
    m_currentTitle = QString::fromStdString(track.title);
    m_currentArtist = QString::fromStdString(track.artist);
    m_currentRemoteCoverUrl = QString::fromStdString(track.GetDisplayCoverUrl(true));
    m_currentCoverUrl = services::cache::CoverCacheService::Instance().GetCoverUrl(m_currentRemoteCoverUrl, false);
    m_currentTrackSource = QString::fromStdString(track.source);
    m_durationMs = static_cast<qint64>(track.duration) * 1000;
    m_currentLyrics = QString::fromStdString(track.lyrics);
    m_positionMs = 0;

    const bool effectivelyPlaying = isEffectivelyPlaying();
    const bool playingChanged = (m_isPlaying != effectivelyPlaying);
    m_isPlaying = effectivelyPlaying;

    // Асинхронное обновление системного уведомления во избежание фризов UI-потока
    // (снимок метаданных снимается по значению на главном потоке внутри updateMediaNotification)
    updateMediaNotification();

    if (m_isWaveActive && !track.id.empty()) {
        m_wavePlayedIds.insert(track.id);
        m_core.GetRouter().SendWaveFeedback(track.source, "trackStarted", track.id, 0);
        maybeRefillWaveQueue();
    }

    if (!m_isAppActive) {
        m_uiDirtyWhileBackground = true;
        if (effectivelyPlaying) {
            m_restoreMiniPlayerWhileBackground = true;
        }
        return;
    }

    emit currentTrackChanged();
    emit durationChanged(m_durationMs);
    emit positionChanged(0);
    emit currentLyricsChanged();
    emit upNextChanged();
    if (playingChanged) {
        emit isPlayingChanged(m_isPlaying);
    }
    if (effectivelyPlaying) {
        emit trackPlaybackRequested();
    }

    if (!m_recommendedTrackObjects.empty()) {
        rebuildRecommendedVariantLists();
        emit recommendedTracksChanged();
    }

    // Мгновенная установка индекса играющего трека строго по id + source
    int matchedIdx = -1;
    if (!track.id.empty()) {
        const auto& tracks = m_trackModel.GetTracks();
        for (size_t i = 0; i < tracks.size(); ++i) {
            if (tracks[i].id == track.id && (track.source.empty() || tracks[i].source == track.source)) {
                matchedIdx = static_cast<int>(i);
                break;
            }
        }
    }
    m_trackModel.SetPlayingIndex(matchedIdx);
}

void AndroidPlayerBridge::SetStatus(const QString& msg) {
    if (m_statusMessage != msg) {
        m_statusMessage = msg;
        if (m_isAppActive) {
            emit statusMessageChanged(msg);
        } else {
            m_statusDirtyWhileBackground = true;
        }
    }
}

void AndroidPlayerBridge::OnAudioFetched(const std::vector<Track>& /*tracks*/) {
    if (m_currentSource == "Offline" || m_currentSource.startsWith("Custom:")) return;
    std::vector<Track> freshLib = (m_currentSource == "All")
        ? m_core.GetDbManager().LoadAllSourcesTracks()
        : m_core.GetDbManager().LoadTracks(m_currentSource.toStdString());
    for (auto& t : freshLib) t.isLibrary = true;
    m_myTracks = std::move(freshLib);
    m_sourceCache[m_currentSource.toStdString()] = m_myTracks;
    m_sourceCache.erase("All");
    if (m_isViewingFavorites) {
        m_trackModel.SetTracks(m_myTracks);
    }
}

void AndroidPlayerBridge::OnFinishedFetching() {
    if (m_currentSource != "Offline" && !m_currentSource.startsWith("Custom:")) {
        std::vector<Track> freshLib = (m_currentSource == "All")
            ? m_core.GetDbManager().LoadAllSourcesTracks()
            : m_core.GetDbManager().LoadTracks(m_currentSource.toStdString());
        for (auto& t : freshLib) t.isLibrary = true;
        m_myTracks = std::move(freshLib);
        m_sourceCache[m_currentSource.toStdString()] = m_myTracks;
        m_sourceCache.erase("All");
        if (m_isViewingFavorites) {
            m_trackModel.SetTracks(m_myTracks);
        }
    }
    SetStatus("Загрузка треков завершена");
}

bool AndroidPlayerBridge::isEffectivelyPlaying() const {
    return m_core.GetAudio().IsPlaying() || m_core.GetPlaybackCtrl().IsLoadingTrack();
}

void AndroidPlayerBridge::play() {
    if (m_needsReloadOnPlay) {
        m_needsReloadOnPlay = false;
        Track cur = m_core.GetPlaylist().GetCurrentTrack();
        if (!cur.id.empty()) {
            m_core.GetPlaybackCtrl().SetStartPaused(false);
            m_core.GetPlaybackCtrl().AttemptPlay(cur);
        } else {
            m_core.GetAudio().Resume();
        }
    } else {
        m_core.GetPlaybackCtrl().SetStartPaused(false);
        m_core.GetAudio().Resume();
    }
    const bool changed = !m_isPlaying;
    m_isPlaying = true;
    updateMediaNotification();
    if (m_isAppActive) {
        if (changed) emit isPlayingChanged(true);
        emit trackPlaybackRequested();
    } else {
        m_uiDirtyWhileBackground = true;
        m_restoreMiniPlayerWhileBackground = true;
    }
}

void AndroidPlayerBridge::pause() {
    const bool wasLoading = m_core.GetPlaybackCtrl().IsLoadingTrack();
    if (wasLoading) {
        m_core.GetPlaybackCtrl().PausePendingLoad();
        m_needsReloadOnPlay = true;
    }
    m_core.GetAudio().Pause();
    if (m_isPlaying) {
        m_isPlaying = false;
        updateMediaNotification();
        if (m_isAppActive) {
            emit isPlayingChanged(false);
        } else {
            m_uiDirtyWhileBackground = true;
        }
    }
}

void AndroidPlayerBridge::stop() {
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Stop requested");
    m_core.GetPlaybackCtrl().CancelPlaybackAndRetries();
    m_needsReloadOnPlay = true;
    m_positionMs = 0;
    if (m_isAppActive) {
        emit positionChanged(0);
    } else {
        m_uiDirtyWhileBackground = true;
    }
    if (m_isPlaying) {
        m_isPlaying = false;
        if (m_isAppActive) {
            emit isPlayingChanged(false);
        } else {
            m_uiDirtyWhileBackground = true;
        }
    }
    dismissMediaNotification();
}

void AndroidPlayerBridge::handleNotificationDismiss() {
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Media notification dismissed by user");
#if defined(Q_OS_ANDROID)
    s_mediaNotifGeneration.fetch_add(1, std::memory_order_acq_rel);
#endif
    m_core.GetPlaybackCtrl().CancelPlaybackAndRetries();
    m_needsReloadOnPlay = true;
    m_positionMs = 0;
    const bool wasPlaying = m_isPlaying;
    m_isPlaying = false;
    if (m_isAppActive) {
        emit positionChanged(0);
        if (wasPlaying) {
            emit isPlayingChanged(false);
        }
    } else {
        m_uiDirtyWhileBackground = true;
    }
}

void AndroidPlayerBridge::togglePlay() {
    if (isEffectivelyPlaying()) {
        pause();
    } else {
        play();
    }
}

void AndroidPlayerBridge::seek(qint64 positionMs) {
    double sec = static_cast<double>(positionMs) / 1000.0;
    m_core.GetAudio().SetPositionSeconds(sec);
    m_positionMs = positionMs;
    emit positionChanged(m_positionMs);
    updateMediaNotification();
}

void AndroidPlayerBridge::setVolume(float v) {
    float clamped = std::clamp(v, 0.0f, 1.0f);
    if (std::abs(m_volume - clamped) > 0.001f) {
        m_volume = clamped;
        m_core.GetAudio().SetVolume(m_volume);
        emit volumeChanged(m_volume);
    }
}

void AndroidPlayerBridge::nextTrack() {
    m_core.GetPlaylist().Next();
}

void AndroidPlayerBridge::prevTrack() {
    m_core.GetPlaylist().Previous();
}

void AndroidPlayerBridge::addSearchHistory(const QString& query) {
    QString q = query.trimmed();
    if (q.isEmpty()) return;

    m_searchHistory.removeAll(q);
    m_searchHistory.prepend(q);
    while (m_searchHistory.size() > 20) {
        m_searchHistory.removeLast();
    }

    QSettings historySettings(PathManager::GetConfigPath(), QSettings::IniFormat);
    historySettings.setValue("Search/history", m_searchHistory);
    historySettings.sync();
    emit searchHistoryChanged();
}

void AndroidPlayerBridge::clearSearchHistory() {
    m_searchHistory.clear();
    QSettings historySettings(PathManager::GetConfigPath(), QSettings::IniFormat);
    historySettings.remove("Search/history");
    historySettings.sync();
    emit searchHistoryChanged();
}

void AndroidPlayerBridge::removeSearchHistoryItem(int index) {
    if (index >= 0 && index < m_searchHistory.size()) {
        m_searchHistory.removeAt(index);
        QSettings historySettings(PathManager::GetConfigPath(), QSettings::IniFormat);
        historySettings.setValue("Search/history", m_searchHistory);
        historySettings.sync();
        emit searchHistoryChanged();
    }
}

void AndroidPlayerBridge::search(const QString& query, bool saveToHistory) {
    QString q = query.trimmed();
    if (q.isEmpty()) return;

    m_isViewingFavorites = false;
    ++m_currentSearchGen;
    if (saveToHistory) {
        addSearchHistory(q);
    }

    m_isSearching = true;
    emit isSearchingChanged(true);

    m_searchOffset = 0;
    m_canLoadMore = false;
    emit canLoadMoreChanged(false);
    m_isLoadingMore = false;
    emit isLoadingMoreChanged(false);

    m_activeTabIndex = 1; // Переключаемся на вкладку результатов поиска
    emit activeTabIndexChanged(1);

    std::string searchScope = m_searchSource.toStdString();
    if (searchScope.empty()) searchScope = "All";

    m_activeSearchQuery = q.toStdString();
    m_activeSearchScope = searchScope;

    QString sLower = m_searchSource.trimmed().toLower();
    if (sLower == "offline" || sLower == "скачанные" || sLower == "скачанное") {
        m_canLoadMore = false;
        emit canLoadMoreChanged(false);
        m_isLoadingMore = false;
        emit isLoadingMoreChanged(false);
        m_activeSearchQuery.clear();
        m_activeSearchScope.clear();
        SetStatus(QString("Локальный поиск в скачанном \"%1\"...").arg(q));
        auto allOffline = m_core.GetDbManager().LoadTracks("Offline");
        auto allLib = m_core.GetDbManager().LoadAllSourcesTracks();
        QSet<QString> downloadedFiles;
        auto scanDir = [&](const QString& dirPath) {
            if (dirPath.isEmpty()) return;
            QDir dir(dirPath);
            if (dir.exists()) {
                const auto entries = dir.entryList(QDir::Files | QDir::NoDotAndDotDot);
                for (const auto& f : entries) {
                    downloadedFiles.insert(f.toLower());
                }
            }
        };
        scanDir(PathManager::GetDownloadsDir());
        QString custom = PathManager::GetCustomDownloadsDir();
        if (!custom.isEmpty()) scanDir(custom);

        std::vector<Track> offlineResults;
        std::unordered_set<std::string> seenIds;
        QString qLower = q.toLower();
        auto checkAndAdd = [&](Track t) {
            if (seenIds.find(t.id) != seenIds.end()) return;
            QString safeBase = QString::fromStdString(t.GetSafeFilename()).toLower();
            bool isDownloaded = downloadedFiles.contains(safeBase + ".mp3") ||
                                downloadedFiles.contains(safeBase + ".aac");
            if (isDownloaded) {
                QString artist = QString::fromStdString(t.artist).toLower();
                QString title = QString::fromStdString(t.title).toLower();
                if (artist.contains(qLower) || title.contains(qLower)) {
                    seenIds.insert(t.id);
                    t.isLibrary = true;
                    offlineResults.push_back(t);
                }
            }
        };

        for (const auto& t : allOffline) checkAndAdd(t);
        for (const auto& t : allLib) checkAndAdd(t);

        m_isSearching = false;
        emit isSearchingChanged(false);
        m_trackModel.SetTracks(offlineResults);
        SetStatus(QString("Найдено в скачанном: %1 треков").arg(offlineResults.size()));
        return;
    }

    SetStatus(QString("Поиск \"%1\" (%2)...").arg(q, QString::fromStdString(searchScope)));

    int gen = ++m_currentSearchGen;
    QPointer<AndroidPlayerBridge> safeThis(this);

    // 1. Быстрый поиск в локальной базе данных SQLite (на главном потоке)
    std::vector<Track> libraryMatches;
    auto allLibraryTracks = (searchScope == "All") ?
        m_core.GetDbManager().LoadAllSourcesTracks() :
        m_core.GetDbManager().LoadTracks(searchScope);

    std::unordered_set<std::string> libraryIds;
    QString qLower = q.toLower();
    for (auto& t : allLibraryTracks) {
        libraryIds.insert(t.id);
        t.isLibrary = true;
        QString artist = QString::fromStdString(t.artist).toLower();
        QString title = QString::fromStdString(t.title).toLower();
        if (artist.contains(qLower) || title.contains(qLower)) {
            libraryMatches.push_back(t);
        }
    }

    // Мгновенно отображаем найденные в медиатеке треки
    if (!libraryMatches.empty()) {
        m_trackModel.SetTracks(libraryMatches);
    }

    // 2. Сетевой поиск через роутер
    m_core.GetRouter().Search(searchScope, q.toStdString(), 50, 0,
        [safeThis, q, libraryMatches, libraryIds, gen](const std::vector<Track>& onlineTracks, const std::string& error) {

                    QMetaObject::invokeMethod(safeThis, [safeThis, q, libraryMatches, libraryIds, onlineTracks, error, gen]() {
                        if (!safeThis || safeThis->m_currentSearchGen != gen) return;

                        safeThis->m_isSearching = false;
                        emit safeThis->isSearchingChanged(false);

                        std::vector<Track> combinedResults = libraryMatches;
                        std::unordered_set<std::string> seenIds;
                        for (const auto& t : combinedResults) {
                            seenIds.insert(t.id);
                        }

                        for (auto t : onlineTracks) {
                            if (seenIds.find(t.id) != seenIds.end()) {
                                continue;
                            }
                            seenIds.insert(t.id);
                            t.isLibrary = (libraryIds.find(t.id) != libraryIds.end());
                            combinedResults.push_back(t);
                        }
                        safeThis->syncFavoritesFlagsOnTracks(combinedResults);

                        if (!error.empty() && combinedResults.empty()) {
                            safeThis->SetStatus(QString("Ошибка поиска: %1").arg(QString::fromStdString(error)));
                            safeThis->m_canLoadMore = false;
                            emit safeThis->canLoadMoreChanged(false);
                        } else {
                            safeThis->SetStatus(QString("Найдено: %1 в медиатеке, %2 в сети")
                                .arg(libraryMatches.size())
                                .arg(combinedResults.size() - libraryMatches.size()));
                            safeThis->m_trackModel.SetTracks(combinedResults);

                            safeThis->m_canLoadMore = (onlineTracks.size() >= 50);
                            emit safeThis->canLoadMoreChanged(safeThis->m_canLoadMore);
                        }
                    }, Qt::QueuedConnection);
                });
}

void AndroidPlayerBridge::loadMoreSearchResults() {
    if (!m_canLoadMore || m_isLoadingMore || m_activeSearchQuery.empty()) {
        return;
    }

    m_isLoadingMore = true;
    emit isLoadingMoreChanged(true);

    int nextOffset = m_searchOffset + 50;
    int gen = m_currentSearchGen;
    std::string query = m_activeSearchQuery;
    std::string scope = m_activeSearchScope;
    QPointer<AndroidPlayerBridge> safeThis(this);

    m_core.GetRouter().Search(scope, query, 50, nextOffset,
        [safeThis, gen, nextOffset](const std::vector<Track>& incomingTracks, const std::string& error) {
            QMetaObject::invokeMethod(safeThis, [safeThis, gen, nextOffset, incomingTracks, error]() {
                if (!safeThis || safeThis->m_currentSearchGen != gen) return;

                safeThis->m_isLoadingMore = false;
                emit safeThis->isLoadingMoreChanged(false);

                if (incomingTracks.empty()) {
                    safeThis->m_canLoadMore = false;
                    emit safeThis->canLoadMoreChanged(false);
                    return;
                }

                // Deduplicate incoming tracks against current tracks in m_trackModel
                const auto& currentTracks = safeThis->m_trackModel.GetTracks();
                std::unordered_set<std::string> seenIds;
                seenIds.reserve(currentTracks.size() + incomingTracks.size());
                for (const auto& t : currentTracks) {
                    seenIds.insert(t.id);
                }

                std::unordered_set<std::string> libraryIds;
                auto allLib = safeThis->m_core.GetDbManager().LoadAllSourcesTracks();
                for (const auto& t : allLib) {
                    libraryIds.insert(t.id);
                }

                std::vector<Track> uniqueTracks;
                uniqueTracks.reserve(incomingTracks.size());
                for (auto t : incomingTracks) {
                    if (seenIds.find(t.id) != seenIds.end()) {
                        continue;
                    }
                    seenIds.insert(t.id);
                    t.isLibrary = (libraryIds.find(t.id) != libraryIds.end());
                    uniqueTracks.push_back(t);
                }

                if (!uniqueTracks.empty()) {
                    safeThis->syncFavoritesFlagsOnTracks(uniqueTracks);
                    safeThis->m_trackModel.AppendTracks(uniqueTracks);
                }

                safeThis->m_searchOffset = nextOffset;

                if (incomingTracks.size() < 50) {
                    safeThis->m_canLoadMore = false;
                    emit safeThis->canLoadMoreChanged(false);
                } else {
                    safeThis->m_canLoadMore = true;
                    emit safeThis->canLoadMoreChanged(true);
                }
            }, Qt::QueuedConnection);
        });
}

void AndroidPlayerBridge::playTrackAtIndex(int index) {
    const auto& currentTracks = m_trackModel.GetTracks();
    if (index < 0 || index >= static_cast<int>(currentTracks.size())) {
        Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Track at index " + std::to_string(index) + " out of bounds!");
        return;
    }

    if (m_isWaveActive) {
        m_isWaveActive = false;
        emit waveStateChanged();
    }

    const Track& track = currentTracks[index];
    if (m_activeTabIndex == 1 && !m_activeSearchQuery.empty()) {
        addSearchHistory(QString::fromStdString(m_activeSearchQuery));
    }
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Playing track at index " + std::to_string(index) + ": " + track.title);

    m_core.GetPlaybackCtrl().SetStartPaused(false);

    // Синхронизация очереди воспроизведения с текущим отображаемым списком треков
    auto queueTracks = m_core.GetPlaylist().GetAllTracks();
    bool needsSync = (queueTracks.size() != currentTracks.size()) || (m_modelOrderRevision != m_syncedQueueRevision);
    if (!needsSync && index < static_cast<int>(queueTracks.size())) {
        if (queueTracks[index].id != track.id) {
            needsSync = true;
        }
    }
    if (needsSync) {
        m_core.GetPlaylist().SetIsLibraryQueue(m_isViewingFavorites);
        m_core.SetQueueSource(m_isViewingFavorites ? m_currentSource.toStdString() : "");
        m_core.GetPlaylist().SetTracks(currentTracks);
        m_syncedQueueRevision = m_modelOrderRevision;
    }

    m_trackModel.SetPlayingIndex(index);
    m_core.GetPlaylist().JumpTo(index);
}

void AndroidPlayerBridge::loadTracksForSourceAsync(const QString& sourceName, bool isSwitchSource) {
    std::string key = sourceName.toStdString();
    std::vector<Track> cached;

    if (sourceName != "Offline" && m_sourceCache.find(key) != m_sourceCache.end() && !m_sourceCache[key].empty()) {
        cached = m_sourceCache[key];
    } else if (sourceName == "Offline") {
        auto allTracks = m_core.GetDbManager().LoadTracks("Offline");
        QSet<QString> downloadedFiles;
        auto scanDir = [&](const QString& dirPath) {
            if (dirPath.isEmpty()) return;
            QDir dir(dirPath);
            if (dir.exists()) {
                const auto entries = dir.entryList(QDir::Files | QDir::NoDotAndDotDot);
                for (const auto& f : entries) {
                    downloadedFiles.insert(f.toLower());
                }
            }
        };
        scanDir(PathManager::GetDownloadsDir());
        QString custom = PathManager::GetCustomDownloadsDir();
        if (!custom.isEmpty()) scanDir(custom);

        for (const auto& t : allTracks) {
            QString safeBase = QString::fromStdString(t.GetSafeFilename()).toLower();
            if (downloadedFiles.contains(safeBase + ".mp3") ||
                downloadedFiles.contains(safeBase + ".aac")) {
                cached.push_back(t);
            }
        }
    } else if (sourceName == "All" || sourceName == "Все" || sourceName == "Все источники") {
        cached = m_core.GetDbManager().LoadAllSourcesTracks();
        if (!cached.empty()) {
            m_sourceCache["All"] = cached;
        }
    } else if (sourceName.startsWith("Custom:")) {
        std::string plName = sourceName.mid(7).toStdString();
        int plId = -1;
        cached = m_core.GetDbManager().LoadPlaylistTracksByName(plName, plId);
        if (!cached.empty()) {
            m_sourceCache[key] = cached;
        }
    } else {
        cached = m_core.GetDbManager().LoadTracks(sourceName.toStdString());
        if (!cached.empty()) {
            m_sourceCache[key] = cached;
        }
    }

    if (!sourceName.startsWith("Custom:")) {
        for (auto& t : cached) {
            t.isLibrary = true;
        }
    }

    const bool hasActivePlayback = m_isPlaying || m_isWaveActive || m_core.GetPlaylist().HasCurrentTrack();
    const bool shouldUpdateModel = sourceName.startsWith("Custom:") || (m_activeTabIndex != 1);
    if (!cached.empty()) {
        m_myTracks = cached;
        if (shouldUpdateModel) {
            m_trackModel.SetTracks(m_myTracks);
            if (!hasActivePlayback) {
                m_core.SetQueueSource(sourceName.toStdString());
                m_core.GetPlaylist().SetTracks(m_myTracks);
            }
        }
        SetStatus(QString("Загружено из кэша: %1 треков").arg(cached.size()));
    } else {
        m_myTracks.clear();
        if (shouldUpdateModel) {
            m_trackModel.ClearTracks();
            if (!hasActivePlayback) {
                m_core.GetPlaylist().Clear();
            }
        }
        if (sourceName == "Offline") {
            SetStatus("Оффлайн: нет скачанных треков");
        }
    }

    if (isSwitchSource) {
        m_core.GetRouter().SwitchSource(sourceName.toStdString());
        checkCurrentSourceAuth();
    }
}

void AndroidPlayerBridge::switchSource(const QString& sourceName) {
    QString s = sourceName.trimmed();
    if (s.isEmpty()) return;

    QString lower = s.toLower();
    QString norm = "VK";
    if (lower == "vk") norm = "VK";
    else if (lower == "yandex") norm = "Yandex";
    else if (lower == "soundcloud" || lower == "sc") norm = "SoundCloud";
    else if (lower == "youtube" || lower == "yt") norm = "YouTube";
    else if (lower == "spotify") norm = "Spotify";
    else if (lower == "offline") norm = "Offline";
    else if (lower == "all" || lower == "все") norm = "All";
    else if (s.startsWith("Custom:", Qt::CaseInsensitive)) norm = "Custom:" + s.mid(7).trimmed();
    else norm = s;

    if (!norm.startsWith("Custom:") && m_searchSource != norm) {
        m_searchSource = norm;
        emit searchSourceChanged(m_searchSource);
    }

    if (m_currentSource != norm) {
        m_currentSource = norm;
        if (m_core.GetConfigService()) {
            m_core.GetConfigService()->SetActiveSource(norm.toStdString());
        }
        emit currentSourceChanged(m_currentSource);
        SetStatus(QString("Переключение на источник: %1").arg(norm));
        loadTracksForSourceAsync(norm, true);
        if (!norm.startsWith("Custom:")) {
            refreshHomeRecommendations(norm);
        }
    }
}

void AndroidPlayerBridge::loadMyTracks() {
    setActiveTabIndex(0);
    SetStatus(QString("Загрузка треков из %1...").arg(m_currentSource));
    loadTracksForSourceAsync(m_currentSource, false);
    m_core.GetRouter().SwitchSource(m_currentSource.toStdString());
    checkCurrentSourceAuth();
}

static std::string NormMetaKey(const Track& t) {
    QString s = QString::fromStdString(t.source).trimmed().toLower();
    QString a = QString::fromStdString(t.artist).trimmed().toLower();
    QString ti = QString::fromStdString(t.title).trimmed().toLower();
    if (a.isEmpty() && ti.isEmpty()) return {};
    return (s + "|" + a + "|" + ti).toStdString();
}

static std::string StripAccessKey(const std::string& id) {
    auto p = id.find('|');
    return (p == std::string::npos) ? id : id.substr(0, p);
}

bool AndroidPlayerBridge::isTrackInLibraryHelper(const Track& t) const {
    if (t.isLibrary) return true;
    std::string baseId = StripAccessKey(t.id);
    std::string mappedId;
    if (auto it = m_origToResolvedFavId.find(t.id); it != m_origToResolvedFavId.end()) {
        mappedId = it->second;
    }
    std::string meta = NormMetaKey(t);
    auto checkVec = [&](const std::vector<Track>& vec) {
        for (const auto& item : vec) {
            if (!t.id.empty() && (item.id == t.id || StripAccessKey(item.id) == baseId)) return true;
            if (!mappedId.empty() && item.id == mappedId) return true;
            if (!meta.empty() && NormMetaKey(item) == meta) return true;
        }
        return false;
    };
    if (checkVec(m_myTracks)) return true;
    if (auto scIt = m_sourceCache.find(t.source); scIt != m_sourceCache.end() && checkVec(scIt->second)) return true;
    return false;
}

void AndroidPlayerBridge::syncFavoritesFlagsOnTracks(std::vector<Track>& tracks) const {
    if (tracks.empty()) return;
    auto allLib = m_core.GetDbManager().LoadAllSourcesTracks();
    std::unordered_set<std::string> libIds;
    std::unordered_set<std::string> libMeta;
    libIds.reserve(allLib.size() * 2 + 16);
    libMeta.reserve(allLib.size() + 16);
    for (const auto& lt : allLib) {
        if (!lt.id.empty()) {
            libIds.insert(lt.source + ":" + lt.id);
            libIds.insert(lt.source + ":" + StripAccessKey(lt.id));
        }
        std::string mk = NormMetaKey(lt);
        if (!mk.empty()) libMeta.insert(mk);
    }
    for (auto& t : tracks) {
        bool inLib = false;
        if (!t.id.empty()) {
            if (libIds.count(t.source + ":" + t.id) || libIds.count(t.source + ":" + StripAccessKey(t.id))) {
                inLib = true;
            } else if (auto it = m_origToResolvedFavId.find(t.id); it != m_origToResolvedFavId.end()) {
                if (libIds.count(t.source + ":" + it->second)) inLib = true;
            }
        }
        if (!inLib) {
            std::string mk = NormMetaKey(t);
            if (!mk.empty() && libMeta.count(mk)) inLib = true;
        }
        t.isLibrary = inLib;
    }
}

void AndroidPlayerBridge::addTrackObjectToFavorites(const Track& rawTrack) {
    if (rawTrack.id.empty() && rawTrack.title.empty()) return;
    std::string opKey = "add:" + rawTrack.source + ":" + (rawTrack.id.empty() ? NormMetaKey(rawTrack) : rawTrack.id);
    if (m_favoriteOpsInFlight.count(opKey)) return;

    if (isTrackInLibraryHelper(rawTrack)) {
        m_core.GetPlaylist().UpdateTrackLibraryStatus(rawTrack.id, true);
        m_trackModel.UpdateTrackLibraryStatus(rawTrack.id, true);
        emit currentTrackChanged();
        SetStatus("Трек уже в «Избранном»");
        return;
    }

    m_favoriteOpsInFlight.insert(opKey);
    m_core.GetPlaylist().UpdateTrackLibraryStatus(rawTrack.id, true);
    m_trackModel.UpdateTrackLibraryStatus(rawTrack.id, true);
    for (auto& rt : m_recommendedTrackObjects) {
        if (rt.id == rawTrack.id) rt.isLibrary = true;
    }
    if (!m_recommendedTrackObjects.empty()) {
        rebuildRecommendedVariantLists();
        emit recommendedTracksChanged();
    }
    emit currentTrackChanged();

    QPointer<AndroidPlayerBridge> safeThis(this);
    m_core.GetRouter().AddTrackToFavoritesWithId(rawTrack,
        [safeThis, rawTrack, opKey](bool success, const std::string& err, const std::string& resolvedId) {
            QMetaObject::invokeMethod(safeThis, [safeThis, rawTrack, opKey, success, resolvedId, err]() {
                if (!safeThis) return;
                safeThis->m_favoriteOpsInFlight.erase(opKey);
                if (success) {
                    std::string finalId = resolvedId.empty() ? rawTrack.id : resolvedId;
                    Track updated = rawTrack;
                    updated.id = finalId;
                    updated.isLibrary = true;
                    if (!rawTrack.id.empty() && finalId != rawTrack.id) {
                        safeThis->m_origToResolvedFavId[rawTrack.id] = finalId;
                        safeThis->m_resolvedToOrigFavId[finalId] = rawTrack.id;
                        safeThis->m_core.GetDbManager().SetTrackIsLibrary(rawTrack.id, false);
                    }
                    safeThis->m_core.GetDbManager().SaveTracks({updated}, true);
                    safeThis->m_core.GetPlaylist().UpdateTrackLibraryStatus(rawTrack.id, true, finalId);
                    safeThis->m_trackModel.UpdateTrackLibraryStatus(rawTrack.id, true, finalId);

                    auto upsertFront = [&](std::vector<Track>& vec) {
                        std::erase_if(vec, [&](const Track& x) {
                            return x.id == finalId || (!rawTrack.id.empty() && x.id == rawTrack.id);
                        });
                        vec.insert(vec.begin(), updated);
                    };
                    if (safeThis->m_currentSource == "All" ||
                        safeThis->m_currentSource.compare(QString::fromStdString(updated.source), Qt::CaseInsensitive) == 0) {
                        upsertFront(safeThis->m_myTracks);
                    }
                    if (!updated.source.empty()) {
                        upsertFront(safeThis->m_sourceCache[updated.source]);
                    }
                    safeThis->m_sourceCache.erase("All");

                    for (auto& rt : safeThis->m_recommendedTrackObjects) {
                        if (rt.id == rawTrack.id || rt.id == finalId) {
                            rt.id = finalId;
                            rt.isLibrary = true;
                        }
                    }
                    if (!safeThis->m_recommendedTrackObjects.empty()) {
                        safeThis->rebuildRecommendedVariantLists();
                        emit safeThis->recommendedTracksChanged();
                    }
                    emit safeThis->currentTrackChanged();
                    safeThis->SetStatus("Добавлено в «Избранное»");
                } else {
                    safeThis->m_core.GetPlaylist().UpdateTrackLibraryStatus(rawTrack.id, false);
                    safeThis->m_trackModel.UpdateTrackLibraryStatus(rawTrack.id, false);
                    for (auto& rt : safeThis->m_recommendedTrackObjects) {
                        if (rt.id == rawTrack.id) rt.isLibrary = false;
                    }
                    if (!safeThis->m_recommendedTrackObjects.empty()) {
                        safeThis->rebuildRecommendedVariantLists();
                        emit safeThis->recommendedTracksChanged();
                    }
                    emit safeThis->currentTrackChanged();
                    safeThis->SetStatus(QString("Не удалось добавить трек: %1").arg(QString::fromStdString(err)));
                }
            }, Qt::QueuedConnection);
        });
}

void AndroidPlayerBridge::removeTrackObjectFromFavorites(const Track& rawTrack) {
    if (rawTrack.id.empty() && rawTrack.title.empty()) return;
    std::string opKey = "rm:" + rawTrack.source + ":" + (rawTrack.id.empty() ? NormMetaKey(rawTrack) : rawTrack.id);
    if (m_favoriteOpsInFlight.count(opKey)) return;

    Track targetTrack = rawTrack;
    if (auto it = m_origToResolvedFavId.find(rawTrack.id); it != m_origToResolvedFavId.end()) {
        targetTrack.id = it->second;
    } else if (!rawTrack.source.empty()) {
        std::string mk = NormMetaKey(rawTrack);
        auto dbTracks = m_core.GetDbManager().LoadTracks(rawTrack.source);
        for (const auto& dt : dbTracks) {
            if (dt.id == rawTrack.id || (!mk.empty() && NormMetaKey(dt) == mk && !dt.id.empty() && dt.id[0] != '-')) {
                targetTrack.id = dt.id;
                break;
            }
        }
    }

    m_favoriteOpsInFlight.insert(opKey);
    m_core.GetPlaylist().UpdateTrackLibraryStatus(rawTrack.id, false, targetTrack.id);
    m_trackModel.UpdateTrackLibraryStatus(rawTrack.id, false);
    if (targetTrack.id != rawTrack.id) m_trackModel.UpdateTrackLibraryStatus(targetTrack.id, false);
    for (auto& rt : m_recommendedTrackObjects) {
        if (rt.id == rawTrack.id || rt.id == targetTrack.id) rt.isLibrary = false;
    }
    if (!m_recommendedTrackObjects.empty()) {
        rebuildRecommendedVariantLists();
        emit recommendedTracksChanged();
    }
    emit currentTrackChanged();

    QPointer<AndroidPlayerBridge> safeThis(this);
    m_core.GetRouter().RemoveTrackFromFavorites(targetTrack,
        [safeThis, rawTrack, targetTrack, opKey](bool success, const std::string& err) {
            QMetaObject::invokeMethod(safeThis, [safeThis, rawTrack, targetTrack, opKey, success, err]() {
                if (!safeThis) return;
                safeThis->m_favoriteOpsInFlight.erase(opKey);
                if (success) {
                    std::unordered_set<std::string> idsToClear;
                    if (!rawTrack.id.empty()) idsToClear.insert(rawTrack.id);
                    if (!targetTrack.id.empty()) idsToClear.insert(targetTrack.id);
                    if (auto rev = safeThis->m_resolvedToOrigFavId.find(targetTrack.id); rev != safeThis->m_resolvedToOrigFavId.end()) {
                        idsToClear.insert(rev->second);
                        safeThis->m_origToResolvedFavId.erase(rev->second);
                        safeThis->m_resolvedToOrigFavId.erase(rev);
                    }
                    safeThis->m_origToResolvedFavId.erase(rawTrack.id);

                    for (const auto& cid : idsToClear) {
                        safeThis->m_core.GetDbManager().SetTrackIsLibrary(cid, false);
                        safeThis->m_trackModel.UpdateTrackLibraryStatus(cid, false);
                        safeThis->m_core.GetPlaylist().UpdateTrackLibraryStatus(cid, false);
                    }
                    std::erase_if(safeThis->m_myTracks, [&](const Track& x) { return idsToClear.count(x.id) > 0; });
                    if (!rawTrack.source.empty()) {
                        if (auto it = safeThis->m_sourceCache.find(rawTrack.source); it != safeThis->m_sourceCache.end()) {
                            std::erase_if(it->second, [&](const Track& x) { return idsToClear.count(x.id) > 0; });
                        }
                    }
                    safeThis->m_sourceCache.erase("All");
                    for (auto& rt : safeThis->m_recommendedTrackObjects) {
                        if (idsToClear.count(rt.id) > 0) rt.isLibrary = false;
                    }
                    if (!safeThis->m_recommendedTrackObjects.empty()) {
                        safeThis->rebuildRecommendedVariantLists();
                        emit safeThis->recommendedTracksChanged();
                    }
                    emit safeThis->currentTrackChanged();
                    safeThis->SetStatus("Удалено из «Избранного»");
                } else {
                    safeThis->m_core.GetPlaylist().UpdateTrackLibraryStatus(rawTrack.id, true);
                    safeThis->m_trackModel.UpdateTrackLibraryStatus(rawTrack.id, true);
                    emit safeThis->currentTrackChanged();
                    safeThis->SetStatus(QString("Не удалось удалить: %1").arg(QString::fromStdString(err)));
                }
            }, Qt::QueuedConnection);
        });
}

void AndroidPlayerBridge::addTrackToFavorites(int index) {
    const Track* trackPtr = m_trackModel.GetTrackAt(index);
    if (!trackPtr) return;
    addTrackObjectToFavorites(*trackPtr);
}

void AndroidPlayerBridge::removeTrackFromFavorites(int index) {
    const Track* trackPtr = m_trackModel.GetTrackAt(index);
    if (!trackPtr) return;
    removeTrackObjectFromFavorites(*trackPtr);
}

void AndroidPlayerBridge::setWebViewAuthOpen(bool open) {
    if (!open) {
        m_core.GetRouter().FinishAuthFlow();
    }
    if (m_isWebViewAuthOpen != open) {
        m_isWebViewAuthOpen = open;
        emit webViewAuthOpenChanged(open);
    }
}

void AndroidPlayerBridge::setSearchSource(const QString& src) {
    QString trimmed = src.trimmed();
    if (trimmed.isEmpty()) return;
    switchSource(trimmed);
}

void AndroidPlayerBridge::startWebViewAuth(const QString& service) {
    QString targetService = service.trimmed();
    if (targetService.isEmpty()) targetService = m_currentSource;

    QString lower = targetService.toLower();
    QString norm = "Yandex";
    if (lower == "yandex") norm = "Yandex";
    else if (lower == "soundcloud" || lower == "sc") norm = "SoundCloud";
    else if (lower == "youtube" || lower == "yt") norm = "YouTube";
    else if (lower == "spotify") norm = "Spotify";

    m_webViewAuthService = norm;
    emit webViewAuthServiceChanged(norm);

    m_core.GetRouter().SetCurrentAuthService(norm);

    QString url = "";
    if (norm == "Yandex") {
        url = "https://oauth.yandex.ru/authorize?response_type=token&client_id=23cabbbdc6cd418abb4b39c32c41195d";
    } else if (norm == "SoundCloud") {
        url = "https://soundcloud.com/signin";
    } else if (norm == "YouTube") {
        url = "https://accounts.google.com/ServiceLogin?service=youtube&continue=https%3A%2F%2Fmusic.youtube.com%2F";
    } else if (norm == "Spotify") {
        auto* sp = m_core.GetRouter().GetSpotifyClient();
        if (sp) {
            QString clientId = "23cabbbdc6cd418abb4b39c32c41195d";
            url = QString::fromStdString(sp->StartAuthPkce(clientId));
        }
        if (url.isEmpty()) {
            url = "https://accounts.spotify.com/authorize";
        }
    }

    m_webViewAuthUrl = url;
    emit webViewAuthUrlChanged(url);

    closeAuthDialog();
    setWebViewAuthOpen(true);
}

void AndroidPlayerBridge::closeWebViewAuth() {
    setWebViewAuthOpen(false);
    m_core.GetRouter().FinishAuthFlow();
}

void AndroidPlayerBridge::onWebViewUrlChanged(const QString& url) {
    if (url.isEmpty()) return;
    auto* authManager = m_core.GetRouter().GetAuthManager();
    if (authManager) {
        authManager->onUrlIntercepted(url);
    }
}

void AndroidPlayerBridge::onScTokenIntercepted(const QString& token) {
    if (token.isEmpty()) return;
    QString cleanToken = token;
    if (cleanToken.startsWith('"') && cleanToken.endsWith('"')) {
        cleanToken = cleanToken.mid(1, cleanToken.length() - 2);
    }
    std::string tokenStd = cleanToken.toStdString();
    auto* oauth = m_core.GetRouter().GetAuthManager();
    if (oauth) {
        oauth->SaveToken(tokenStd, "SoundCloud");
    }
    auto* sc = m_core.GetRouter().GetSoundCloudClient();
    if (sc) {
        sc->SetAccessToken(tokenStd);
        sc->InitializeWithToken();
    }
    closeWebViewAuth();
    refreshAllSourceAuth();
    emit authSuccess("SoundCloud");
    SetStatus("SoundCloud: вход выполнен!");
    switchSource("SoundCloud");
}

void AndroidPlayerBridge::onYtAuthIntercepted(const QString& cookies) {
    if (cookies.isEmpty()) return;
    std::string cookieStd = cookies.toStdString();
    auto* oauth = m_core.GetRouter().GetAuthManager();
    if (oauth) {
        oauth->SaveToken(cookieStd, "YouTube");
    }
    auto* yt = m_core.GetRouter().GetYouTubeClient();
    if (yt) {
        yt->SetAccessToken(cookieStd);
        yt->FetchAllUserAudio(0, 100);
    }
    closeWebViewAuth();
    refreshAllSourceAuth();
    emit authSuccess("YouTube");
    SetStatus("YouTube Music: вход выполнен!");
    switchSource("YouTube");
}

void AndroidPlayerBridge::setAuthDialogOpen(bool open) {
    if (m_isAuthDialogOpen != open) {
        m_isAuthDialogOpen = open;
        emit authDialogOpenChanged(open);
    }
}

void AndroidPlayerBridge::openAuthDialog() {
    setAuthDialogOpen(true);
}

void AndroidPlayerBridge::closeAuthDialog() {
    setAuthDialogOpen(false);
}

void AndroidPlayerBridge::cancelAuth() {
    m_authStep = "idle";
    m_authError.clear();
    m_authStatusMessage.clear();
    emit authStepChanged(m_authStep);
    closeAuthDialog();
    m_core.GetRouter().FinishAuthFlow();
}

void AndroidPlayerBridge::startVkLogin(const QString& login, const QString& password) {
    VkAuthService* auth = m_core.GetRouter().GetVkAuthService();
    if (!auth) {
        m_authStep = "error";
        m_authError = "Служба авторизации VK недоступна";
        emit authStepChanged(m_authStep);
        return;
    }
    m_authStep = "authenticating";
    m_authError.clear();
    m_authStatusMessage = "Подключение к серверам VK...";
    emit authStepChanged(m_authStep);
    emit authStatusMessageChanged(m_authStatusMessage);
    SetStatus("Проверка учетной записи VK...");
    auth->StartLogin(login, password);
}

void AndroidPlayerBridge::submitVkPassword(const QString& password) {
    VkAuthService* auth = m_core.GetRouter().GetVkAuthService();
    if (auth) {
        m_authStep = "authenticating";
        m_authStatusMessage = "Проверка пароля...";
        emit authStepChanged(m_authStep);
        emit authStatusMessageChanged(m_authStatusMessage);
        auth->SubmitPassword(password);
    }
}

void AndroidPlayerBridge::submitVkCode(const QString& code) {
    VkAuthService* auth = m_core.GetRouter().GetVkAuthService();
    if (auth) {
        m_authStep = "authenticating";
        m_authStatusMessage = "Проверка кода...";
        emit authStepChanged(m_authStep);
        emit authStatusMessageChanged(m_authStatusMessage);
        auth->SubmitCode(code);
    }
}

void AndroidPlayerBridge::submitVkCaptcha(const QString& captchaKey) {
    VkAuthService* auth = m_core.GetRouter().GetVkAuthService();
    if (auth) {
        m_authStep = "authenticating";
        m_authStatusMessage = "Отправка капчи...";
        emit authStepChanged(m_authStep);
        emit authStatusMessageChanged(m_authStatusMessage);
        auth->SubmitCaptchaKey(captchaKey);
    }
}

void AndroidPlayerBridge::loginVk(const QString& login, const QString& password, const QString& code2fa) {
    startVkLogin(login, password);
    if (!code2fa.isEmpty()) {
        submitVkCode(code2fa);
    }
}

void AndroidPlayerBridge::saveToken(const QString& service, const QString& token, const QString& secret) {
    QString svc = service.trimmed();
    if (svc.isEmpty()) svc = m_currentSource;
    QString lowerSvc = svc.toLower();
    std::string tokenStd = token.trimmed().toStdString();
    std::string secretStd = secret.trimmed().toStdString();

    if (tokenStd.empty()) {
        m_authStep = "error";
        m_authError = "Токен не может быть пустым";
        emit authStepChanged(m_authStep);
        return;
    }

    OAuthManager* oauth = m_core.GetRouter().GetAuthManager();
    if (!oauth) return;

    if (lowerSvc == "vk") {
        oauth->SaveToken(tokenStd, "VK");
        if (!secretStd.empty()) {
            oauth->SaveSecret(secretStd, "VK");
        }
        auto* vk = m_core.GetRouter().GetVkClient();
        if (vk) {
            vk->SetAccessToken(tokenStd);
            if (!secretStd.empty()) vk->SetSecret(secretStd);
            QPointer<AndroidPlayerBridge> safeThis(this);
            vk->ValidateToken([safeThis, vk](bool ok, bool isNetworkError) {
                QMetaObject::invokeMethod(safeThis, [safeThis, vk, ok, isNetworkError]() {
                    if (!safeThis) return;
                    if (ok) {
                        safeThis->m_isAuthorized = true;
                        safeThis->m_authStep = "success";
                        safeThis->m_authStatusMessage = "Токен VK сохранен и проверен!";
                        emit safeThis->isAuthorizedChanged(true);
                        emit safeThis->authStepChanged(safeThis->m_authStep);
                        emit safeThis->authStatusMessageChanged(safeThis->m_authStatusMessage);
                        emit safeThis->authSuccess("VK");
                        vk->FetchAllUserAudio(0, 200);
                        safeThis->SetStatus("Токен VK сохранен и подтвержден!");
                    } else if (isNetworkError) {
                        safeThis->m_authStep = "error";
                        safeThis->m_authError = "Ошибка сети при проверке токена VK";
                        emit safeThis->authStepChanged(safeThis->m_authStep);
                    } else {
                        safeThis->m_authStep = "error";
                        safeThis->m_authError = "Введенный токен VK недействителен";
                        emit safeThis->authStepChanged(safeThis->m_authStep);
                    }
                }, Qt::QueuedConnection);
            });
        }
    } else if (lowerSvc == "yandex") {
        oauth->SaveToken(tokenStd, "Yandex");
        oauth->ClearSavedUserId("Yandex");
        auto* ya = m_core.GetRouter().GetYandexClient();
        if (ya) {
            ya->SetAccessToken(tokenStd);
            ya->SetUserId("");
            ya->FetchAllUserAudio(0, 200);
        }
        m_isAuthorized = true;
        m_authStep = "success";
        m_authStatusMessage = "Токен Яндекс Музыки сохранен!";
        emit isAuthorizedChanged(true);
        emit authStepChanged(m_authStep);
        emit authStatusMessageChanged(m_authStatusMessage);
        emit authSuccess("Yandex");
        SetStatus("Токен Яндекс Музыки сохранен!");
    } else if (lowerSvc == "soundcloud" || lowerSvc == "sc") {
        oauth->SaveToken(tokenStd, "SoundCloud");
        auto* sc = m_core.GetRouter().GetSoundCloudClient();
        if (sc) {
            sc->SetAccessToken(tokenStd);
            sc->InitializeWithToken();
        }
        m_isAuthorized = true;
        m_authStep = "success";
        m_authStatusMessage = "Токен SoundCloud сохранен!";
        emit isAuthorizedChanged(true);
        emit authStepChanged(m_authStep);
        emit authStatusMessageChanged(m_authStatusMessage);
        emit authSuccess("SoundCloud");
        SetStatus("Токен SoundCloud сохранен!");
    } else if (lowerSvc == "youtube" || lowerSvc == "yt") {
        oauth->SaveToken(tokenStd, "YouTube");
        auto* yt = m_core.GetRouter().GetYouTubeClient();
        if (yt) {
            yt->SetAccessToken(tokenStd);
            yt->FetchAllUserAudio(0, 100);
        }
        m_isAuthorized = true;
        m_authStep = "success";
        m_authStatusMessage = "Куки YouTube Music сохранены!";
        emit isAuthorizedChanged(true);
        emit authStepChanged(m_authStep);
        emit authStatusMessageChanged(m_authStatusMessage);
        emit authSuccess("YouTube");
        SetStatus("Куки YouTube Music сохранены!");
    } else if (lowerSvc == "spotify") {
        oauth->SaveToken(tokenStd, "Spotify");
        auto* sp = m_core.GetRouter().GetSpotifyClient();
        if (sp) {
            sp->SetAccessToken(tokenStd);
            sp->FetchAllUserAudio(0, 50);
        }
        m_isAuthorized = true;
        m_authStep = "success";
        emit isAuthorizedChanged(true);
        emit authStepChanged(m_authStep);
        emit authSuccess("Spotify");
    }
    refreshAllSourceAuth();
}

void AndroidPlayerBridge::logout(const QString& service) {
    QString svc = service.trimmed().isEmpty() ? m_currentSource : service.trimmed();
    QString lowerSvc = svc.toLower();
    std::string canonicalSvc;
    if (lowerSvc == "vk") canonicalSvc = "VK";
    else if (lowerSvc == "spotify") canonicalSvc = "Spotify";
    else if (lowerSvc == "sc" || lowerSvc == "soundcloud") canonicalSvc = "SoundCloud";
    else if (lowerSvc == "yandex") canonicalSvc = "Yandex";
    else if (lowerSvc == "youtube" || lowerSvc == "yt") canonicalSvc = "YouTube";
    else if (lowerSvc == "all") canonicalSvc = "all";
    else canonicalSvc = svc.toStdString();

    std::vector<std::string> servicesToClear;
    if (canonicalSvc == "all") {
        servicesToClear = {"VK", "Spotify", "SoundCloud", "Yandex", "YouTube"};
    } else {
        servicesToClear = {canonicalSvc};
    }

    m_core.GetRouter().Logout(canonicalSvc);

    for (const auto& s : servicesToClear) {
        m_core.GetDbManager().ClearTracksForSource(s);
        m_core.GetDbManager().ClearSourceSession(s);
        m_sourceCache.erase(s);
    }
    m_sourceCache.erase("All");

#if defined(Q_OS_ANDROID)
    try {
        QJniObject cookieManager = QJniObject::callStaticObjectMethod(
            "android/webkit/CookieManager",
            "getInstance",
            "()Landroid/webkit/CookieManager;"
        );
        if (cookieManager.isValid()) {
            cookieManager.callMethod<void>(
                "removeAllCookies",
                "(Landroid/webkit/ValueCallback;)V",
                static_cast<jobject>(nullptr)
            );
            cookieManager.callMethod<void>("flush", "()V");
        }
        QJniEnvironment env;
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: JNI exception clearing WebView cookies");
        }
    } catch (...) {
        Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Exception clearing WebView cookies via JNI");
    }
#endif

    auto matchesClearedService = [&servicesToClear](const std::string& src) {
        for (const auto& s : servicesToClear) {
            if (QString::compare(QString::fromStdString(src), QString::fromStdString(s), Qt::CaseInsensitive) == 0) {
                return true;
            }
        }
        return false;
    };

    if (Track curTrack = m_core.GetPlaylist().GetCurrentTrack(); !curTrack.id.empty() && matchesClearedService(curTrack.source)) {
        m_core.GetPlaybackCtrl().ClearState();
        m_core.GetAudio().Pause();
        m_isPlaying = false;
        emit isPlayingChanged(false);
        m_core.GetPlaylist().Clear();
        emit currentTrackChanged();
        emit upNextChanged();
    }

    bool isCurrentAffected = (canonicalSvc == "all") ||
                             (QString::compare(m_currentSource, QString::fromStdString(canonicalSvc), Qt::CaseInsensitive) == 0);
    bool isCurrentAll = (m_currentSource.compare("All", Qt::CaseInsensitive) == 0);

    if (isCurrentAffected) {
        m_isAuthorized = false;
        emit isAuthorizedChanged(false);
        m_myTracks.clear();
        m_trackModel.ClearTracks();
    } else if (isCurrentAll) {
        std::erase_if(m_myTracks, [&matchesClearedService](const Track& t) {
            return matchesClearedService(t.source);
        });
        if (m_activeTabIndex != 1 || !m_isSearching) {
            m_trackModel.SetTracks(m_myTracks);
        }
    }

    m_authStep = "idle";
    m_authStatusMessage = "Вы вышли из учетной записи " + svc;
    emit authStepChanged(m_authStep);
    emit authStatusMessageChanged(m_authStatusMessage);

    refreshAllSourceAuth();
    if (isCurrentAffected || isCurrentAll) {
        refreshHomeRecommendations(m_currentSource);
    }
    SetStatus(QString("Выход из %1 выполнен").arg(svc));
}

void AndroidPlayerBridge::refreshAllSourceAuth() {
    auto checkAuth = [this](const std::string& src, bool* field) {
        m_core.GetRouter().CheckSourceAuthorized(src, [this, src, field](bool isAuth) {
            QMetaObject::invokeMethod(this, [this, src, field, isAuth]() {
                if (*field != isAuth) {
                    *field = isAuth;
                    emit sourceAuthChanged();
                }
                if (QString::compare(m_currentSource, QString::fromStdString(src), Qt::CaseInsensitive) == 0 && m_isAuthorized != isAuth) {
                    m_isAuthorized = isAuth;
                    emit isAuthorizedChanged(isAuth);
                }
            }, Qt::QueuedConnection);
        });
    };

    checkAuth("VK", &m_isVkAuthorized);
    checkAuth("SoundCloud", &m_isSoundCloudAuthorized);
    checkAuth("Yandex", &m_isYandexAuthorized);
    checkAuth("YouTube", &m_isYouTubeAuthorized);
    checkAuth("Spotify", &m_isSpotifyAuthorized);
}

bool AndroidPlayerBridge::isSourceAuthorized(const QString& source) const {
    QString s = source.trimmed().toLower();
    if (s.isEmpty() || s == "all" || s == "offline" || s.startsWith("custom:") || s == "все" || s == "все источники" || s == "скачанные") {
        return true;
    }
    if (s == "vk") return m_isVkAuthorized;
    if (s == "soundcloud" || s == "sc") return m_isSoundCloudAuthorized;
    if (s == "yandex") return m_isYandexAuthorized;
    if (s == "youtube" || s == "yt") return m_isYouTubeAuthorized;
    if (s == "spotify") return m_isSpotifyAuthorized;
    return false;
}

QString AndroidPlayerBridge::themeBaseColor() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetThemeBaseColor();
    }
    return "#0B0C10";
}

void AndroidPlayerBridge::setThemeBaseColor(const QString& color) {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetThemeBaseColor(color);
        emit themeChanged();
    }
}

QString AndroidPlayerBridge::themeSurfaceColor() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetThemeSurfaceColor();
    }
    return "#15171E";
}

void AndroidPlayerBridge::setThemeSurfaceColor(const QString& color) {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetThemeSurfaceColor(color);
        emit themeChanged();
    }
}

QString AndroidPlayerBridge::themeGlassColor() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetThemeGlassColor();
    }
    return "#181A22";
}

void AndroidPlayerBridge::setThemeGlassColor(const QString& color) {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetThemeGlassColor(color);
        emit themeChanged();
    }
}

QString AndroidPlayerBridge::themeAccentColor() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetThemeAccentColor();
    }
    return "#47B881";
}

void AndroidPlayerBridge::setThemeAccentColor(const QString& color) {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetThemeAccentColor(color);
        emit themeChanged();
    }
}

bool AndroidPlayerBridge::isSourceReactiveAccent() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetSourceReactiveAccentEnabled();
    }
    return false;
}

void AndroidPlayerBridge::setSourceReactiveAccent(bool enabled) {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetSourceReactiveAccentEnabled(enabled);
        emit sourceReactiveAccentChanged(enabled);
        emit themeChanged();
    }
}

bool AndroidPlayerBridge::isAmbientGlowEnabled() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetAmbientGlowEnabled();
    }
    return true;
}

void AndroidPlayerBridge::setAmbientGlowEnabled(bool enabled) {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetAmbientGlowEnabled(enabled);
        emit themeChanged();
    }
}

void AndroidPlayerBridge::resetObsidianThemeDefaults() {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetThemeBaseColor("#0B0C10");
        m_core.GetConfigService()->SetThemeSurfaceColor("#15171E");
        m_core.GetConfigService()->SetThemeGlassColor("#181A22");
        m_core.GetConfigService()->SetThemeAccentColor("#47B881");
        m_core.GetConfigService()->SetSourceReactiveAccentEnabled(false);
        m_core.GetConfigService()->SetAmbientGlowEnabled(true);
        emit sourceReactiveAccentChanged(false);
        emit themeChanged();
    }
}

QString AndroidPlayerBridge::getSourceColor(const QString& source) const {
    if (source.compare("VK", Qt::CaseInsensitive) == 0 || source.compare("VKontakte", Qt::CaseInsensitive) == 0) {
        return "#2787F5";
    } else if (source.compare("YouTube", Qt::CaseInsensitive) == 0) {
        return "#FF3333";
    } else if (source.compare("SoundCloud", Qt::CaseInsensitive) == 0) {
        return "#FF5500";
    } else if (source.compare("Yandex", Qt::CaseInsensitive) == 0) {
        return "#FFCC00";
    } else if (source.compare("Spotify", Qt::CaseInsensitive) == 0) {
        return "#1DB954";
    }
    return themeAccentColor();
}

void AndroidPlayerBridge::checkCurrentSourceAuth() {
    if (m_currentSource == "Offline" || m_currentSource.startsWith("Custom:")) {
        if (!m_isAuthorized) {
            m_isAuthorized = true;
            emit isAuthorizedChanged(true);
        }
        return;
    }
    m_core.GetRouter().CheckSourceAuthorized(m_currentSource.toStdString(), [this](bool auth) {
        QMetaObject::invokeMethod(this, [this, auth]() {
            if (m_isAuthorized != auth) {
                m_isAuthorized = auth;
                emit isAuthorizedChanged(auth);
            }
        }, Qt::QueuedConnection);
    });
}


void AndroidPlayerBridge::pollAudioState() {
    const bool playing = isEffectivelyPlaying();
    if (m_isPlaying != playing) {
        m_isPlaying = playing;
        updateMediaNotification();
        if (m_isAppActive) {
            emit isPlayingChanged(playing);
        } else {
            m_uiDirtyWhileBackground = true;
        }
    }

    double posSec = m_core.GetAudio().GetPositionSeconds();
    qint64 posMs = static_cast<qint64>(posSec * 1000.0);
    double lenSec = m_core.GetAudio().GetLengthSeconds();

    if (!m_isAppActive) {
        if (std::abs(m_positionMs - posMs) >= 200) {
            m_positionMs = posMs;
            m_uiDirtyWhileBackground = true;
        }
        if (lenSec > 0.0) {
            qint64 durMs = static_cast<qint64>(lenSec * 1000.0);
            if (m_durationMs != durMs) {
                m_durationMs = durMs;
                m_uiDirtyWhileBackground = true;
            }
        }
        return;
    }

    if (std::abs(m_positionMs - posMs) >= 200) {
        m_positionMs = posMs;
        emit positionChanged(m_positionMs);
    }

    if (lenSec > 0.0) {
        qint64 durMs = static_cast<qint64>(lenSec * 1000.0);
        if (m_durationMs != durMs) {
            m_durationMs = durMs;
            emit durationChanged(m_durationMs);
        }
    }

    bool shuf = m_core.GetPlaylist().IsShuffle();
    if (m_isShuffleCached != shuf) {
        m_isShuffleCached = shuf;
        emit shuffleChanged(shuf);
    }

    int rep = m_core.GetPlaylist().GetRepeatMode();
    if (m_repeatModeCached != rep) {
        m_repeatModeCached = rep;
        emit repeatModeChanged(rep);
    }
}

// =========================================================================
// Crossfade Implementation
// =========================================================================

bool AndroidPlayerBridge::isNormalizationEnabled() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetLoudnessNormalizationEnabled();
    }
    return m_core.GetAudio().IsNormalizationEnabled();
}

void AndroidPlayerBridge::setNormalizationEnabled(bool enabled) {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetLoudnessNormalizationEnabled(enabled);
    }
    m_core.GetAudio().SetNormalizationEnabled(enabled);
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: setNormalizationEnabled -> " + std::string(enabled ? "ON" : "OFF"));
    emit normalizationChanged(enabled);
}

bool AndroidPlayerBridge::isCrossfade() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetCrossfadeEnabled();
    }
    return false;
}

void AndroidPlayerBridge::setCrossfade(bool enabled) {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetCrossfadeEnabled(enabled);
    }
    m_core.GetAudio().SetCrossfadeEnabled(enabled);
    m_core.GetPlaybackCtrl().SetCrossfadeEnabled(enabled);
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: setCrossfade -> " + std::string(enabled ? "ON" : "OFF"));
    emit crossfadeChanged(enabled);
}

int AndroidPlayerBridge::crossfadeDuration() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetCrossfadeDurationMs() / 1000;
    }
    return 3;
}

void AndroidPlayerBridge::setCrossfadeDuration(int seconds) {
    int clamped = std::clamp(seconds, 0, 10);
    int ms = clamped * 1000;
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetCrossfadeDurationMs(ms);
    }
    m_core.GetAudio().SetCrossfadeDurationMs(ms);
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: setCrossfadeDuration -> " + std::to_string(clamped) + "s");
    emit crossfadeDurationChanged(clamped);
}

void AndroidPlayerBridge::setHapticEnabled(bool enabled) {
    if (m_isHapticEnabled == enabled) return;
    m_isHapticEnabled = enabled;
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetHapticFeedbackEnabled(enabled);
    }
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: setHapticEnabled -> " + std::string(enabled ? "ON" : "OFF"));
    emit hapticEnabledChanged(enabled);
}

bool AndroidPlayerBridge::isOnboardingCompleted() const {
    return m_isOnboardingCompleted;
}

void AndroidPlayerBridge::setOnboardingCompleted(bool completed) {
    if (m_isOnboardingCompleted == completed) return;
    m_isOnboardingCompleted = completed;
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetOnboardingCompleted(completed);
    }
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: setOnboardingCompleted -> " + std::string(completed ? "true" : "false"));
    emit onboardingCompletedChanged(completed);
}

void AndroidPlayerBridge::completeOnboarding() {
    setOnboardingCompleted(true);
}

void AndroidPlayerBridge::triggerHaptic(int type) {
    if (!m_isHapticEnabled) {
        return;
    }
#if defined(Q_OS_ANDROID)
    // 3 = KEYBOARD_TAP (crisp subtle feedback for click/tap)
    // 0 = LONG_PRESS
    // 1 = VIRTUAL_KEY
    int feedbackConstant = 3;
    if (type == 1) {
        feedbackConstant = 0; // LONG_PRESS
    } else if (type == 2) {
        feedbackConstant = 1; // VIRTUAL_KEY
    } else if (type >= 3) {
        feedbackConstant = type;
    } else {
        feedbackConstant = 3; // Default KEYBOARD_TAP
    }

    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([feedbackConstant]() {
        try {
            if (!QNativeInterface::QAndroidApplication::isActivityContext()) {
                return;
            }
            QJniObject activity(QNativeInterface::QAndroidApplication::context().object());
            if (!activity.isValid()) {
                return;
            }
            QJniObject window = activity.callObjectMethod("getWindow", "()Landroid/view/Window;");
            if (!window.isValid()) {
                return;
            }
            QJniObject decorView = window.callObjectMethod("getDecorView", "()Landroid/view/View;");
            if (!decorView.isValid()) {
                return;
            }
            // FLAG_IGNORE_VIEW_SETTING = 1 to guarantee tactile feel on Qt views
            jboolean ok = decorView.callMethod<jboolean>("performHapticFeedback", "(II)Z", feedbackConstant, 1);
            if (!ok) {
                decorView.callMethod<jboolean>("performHapticFeedback", "(I)Z", feedbackConstant);
            }
        } catch (...) {
            Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Exception calling performHapticFeedback");
        }
    });
#else
    Q_UNUSED(type);
#endif
}

// =========================================================================
// Audio Cache Implementation
// =========================================================================

bool AndroidPlayerBridge::isAudioCacheEnabled() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetAudioDiskCacheEnabled();
    }
    return false;
}

void AndroidPlayerBridge::setAudioCacheEnabled(bool enabled) {
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetAudioDiskCacheEnabled(enabled);
        emit audioCacheChanged();
    }
}

int AndroidPlayerBridge::audioCacheMaxMb() const {
    if (m_core.GetConfigService()) {
        return m_core.GetConfigService()->GetAudioDiskCacheMaxMb();
    }
    return 300;
}

void AndroidPlayerBridge::setAudioCacheMaxMb(int mb) {
    int clamped = std::clamp(mb, 50, 5000);
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetAudioDiskCacheMaxMb(clamped);
        QPointer<AndroidPlayerBridge> safeThis(this);
        QThreadPool::globalInstance()->start([safeThis, clamped]() {
            PathManager::EnforceCacheLimit(PathManager::GetAudioCacheDir(), clamped);
            if (safeThis) {
                QMetaObject::invokeMethod(safeThis, [safeThis]() {
                    if (safeThis) safeThis->refreshStorageInfo();
                }, Qt::QueuedConnection);
            }
        });
        emit audioCacheChanged();
    }
}


int AndroidPlayerBridge::audioCacheUsedMb() const {
    return m_audioCacheUsedMbCached;
}

void AndroidPlayerBridge::updateAudioCacheUsedMb() {
    refreshStorageInfo();
}

void AndroidPlayerBridge::refreshStorageInfo() {
    QPointer<AndroidPlayerBridge> safeThis(this);
    QThreadPool::globalInstance()->start([safeThis]() {
        if (!safeThis) return;

        QString path = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (path.isEmpty() || !QDir(path).exists()) {
            path = PathManager::GetAppDataDir();
        }

        QStorageInfo storage(path);
        if (!storage.isValid() || !storage.isReady()) {
            storage = QStorageInfo::root();
        }

        qint64 totalBytes = 0;
        qint64 availableBytes = 0;
        if (storage.isValid() && storage.isReady()) {
            totalBytes = storage.bytesTotal();
            availableBytes = storage.bytesAvailable();
        }

        qint64 usedBytes = (totalBytes > availableBytes) ? (totalBytes - availableBytes) : 0;
        double usagePercent = 0.0;
        if (totalBytes > 0) {
            usagePercent = (static_cast<double>(usedBytes) / static_cast<double>(totalBytes)) * 100.0;
            usagePercent = std::round(usagePercent * 10.0) / 10.0;
        }

        auto formatBytes = [](qint64 bytes) -> QString {
            if (bytes <= 0) return QStringLiteral("0 B");
            constexpr double kKiB = 1024.0;
            constexpr double kMiB = kKiB * 1024.0;
            constexpr double kGiB = kMiB * 1024.0;
            constexpr double kTiB = kGiB * 1024.0;

            if (bytes >= kTiB) {
                return QString::number(bytes / kTiB, 'f', 1) + QStringLiteral(" TB");
            }
            if (bytes >= kGiB) {
                return QString::number(bytes / kGiB, 'f', 1) + QStringLiteral(" GB");
            }
            if (bytes >= kMiB) {
                return QString::number(bytes / kMiB, 'f', 1) + QStringLiteral(" MB");
            }
            if (bytes >= kKiB) {
                return QString::number(bytes / kKiB, 'f', 1) + QStringLiteral(" KB");
            }
            return QString::number(bytes) + QStringLiteral(" B");
        };

        QString availableStr = formatBytes(availableBytes);
        QString totalStr = formatBytes(totalBytes);

        qint64 coversBytes = PathManager::GetDirectorySizeBytes(PathManager::GetCoversDir());
        qint64 audioBytes = PathManager::GetDirectorySizeBytes(PathManager::GetAudioCacheDir());

        double coversMb = static_cast<double>(coversBytes) / (1024.0 * 1024.0);
        double audioMb = static_cast<double>(audioBytes) / (1024.0 * 1024.0);

        coversMb = std::round(coversMb * 10.0) / 10.0;
        audioMb = std::round(audioMb * 10.0) / 10.0;

        QMetaObject::invokeMethod(safeThis, [safeThis, availableStr, totalStr, usagePercent, coversMb, audioMb]() {
            if (!safeThis) return;
            safeThis->m_availableDiskSpaceFormatted = availableStr;
            safeThis->m_totalDiskSpaceFormatted = totalStr;
            safeThis->m_storageUsagePercent = usagePercent;
            safeThis->m_coversCacheSizeMb = coversMb;
            safeThis->m_audioCacheSizeMb = audioMb;
            safeThis->m_audioCacheUsedMbCached = static_cast<int>(std::round(audioMb));

            emit safeThis->storageInfoChanged();
            emit safeThis->cacheStatsChanged();
            emit safeThis->audioCacheChanged();
        }, Qt::QueuedConnection);
    });
}

void AndroidPlayerBridge::clearCoversCache() {
    services::cache::CoverCacheService::Instance().ClearMemoryCache();
    QPointer<AndroidPlayerBridge> safeThis(this);
    QThreadPool::globalInstance()->start([safeThis]() {
        services::cache::CoverCacheService::ClearDiskCache();
        if (safeThis) {
            QMetaObject::invokeMethod(safeThis, [safeThis]() {
                if (!safeThis) return;
                safeThis->refreshStorageInfo();
                safeThis->SetStatus("Кэш обложек очищен");
            }, Qt::QueuedConnection);
        }
    });
}

void AndroidPlayerBridge::clearAudioCache() {
    QPointer<AndroidPlayerBridge> safeThis(this);
    QThreadPool::globalInstance()->start([safeThis]() {
        QString cacheDir = PathManager::GetAudioCacheDir();
        QDir dir(cacheDir);
        if (dir.exists()) {
            QFileInfoList list = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
            for (const QFileInfo& fi : list) {
                if (fi.fileName() == ".nomedia") continue;
                QFile::remove(fi.absoluteFilePath());
            }
        }
        if (safeThis) {
            QMetaObject::invokeMethod(safeThis, [safeThis]() {
                if (!safeThis) return;
                safeThis->refreshStorageInfo();
                safeThis->SetStatus("Аудио-кэш очищен");
            }, Qt::QueuedConnection);
        }
    });
}

int AndroidPlayerBridge::coversCacheLimitMb() const {
    return services::cache::CoverCacheService::Instance().GetMaxCacheMb();
}

void AndroidPlayerBridge::setCoversCacheLimitMb(int mb) {
    int clamped = std::clamp(mb, 20, 200);
    services::cache::CoverCacheService::Instance().SetMaxCacheMb(clamped);
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetCoversCacheMaxMb(clamped);
    }
    emit coversCacheLimitChanged();
    QPointer<AndroidPlayerBridge> safeThis(this);
    QThreadPool::globalInstance()->start([safeThis, clamped]() {
        PathManager::EnforceCacheLimit(PathManager::GetCoversDir(), clamped);
        if (safeThis) {
            QMetaObject::invokeMethod(safeThis, [safeThis]() {
                if (safeThis) safeThis->refreshStorageInfo();
            }, Qt::QueuedConnection);
        }
    });
}

void AndroidPlayerBridge::setAudioCacheLimitMb(int mb) {
    setAudioCacheMaxMb(mb);
}

// =========================================================================
// Shazam Recognition Implementation
// =========================================================================

void AndroidPlayerBridge::startShazamRecognition() {
    if (m_isShazamRecognizing) return;

    m_isShazamRecognizing = true;
    m_shazamResultTitle.clear();
    m_shazamResultArtist.clear();

#if defined(Q_OS_ANDROID)
    QMicrophonePermission micPermission;
    Qt::PermissionStatus status = QCoreApplication::instance()->checkPermission(micPermission);
    if (status == Qt::PermissionStatus::Granted) {
        beginShazamCaptureAndRecognize();
    } else if (status == Qt::PermissionStatus::Undetermined) {
        m_shazamStatus = "Запрос доступа к микрофону...";
        emit shazamStateChanged();
        QPointer<AndroidPlayerBridge> safeThis(this);
        QCoreApplication::instance()->requestPermission(micPermission, this, [safeThis](const QPermission& perm) {
            if (!safeThis) return;
            if (perm.status() == Qt::PermissionStatus::Granted) {
                safeThis->beginShazamCaptureAndRecognize();
            } else {
                safeThis->m_isShazamRecognizing = false;
                safeThis->m_shazamStatus = "Нет доступа к микрофону. Разрешите доступ в настройках.";
                emit safeThis->shazamStateChanged();
            }
        });
    } else {
        m_isShazamRecognizing = false;
        m_shazamStatus = "Нет доступа к микрофону. Разрешите доступ в настройках.";
        emit shazamStateChanged();
    }
#else
    beginShazamCaptureAndRecognize();
#endif
}

void AndroidPlayerBridge::beginShazamCaptureAndRecognize() {
    m_shazamStatus = "Слушаю аудио (запись звука)...";
    emit shazamStateChanged();

    std::string recordPath = m_audioCapture ? m_audioCapture->GetDefaultRecordPath()
                                            : (PathManager::GetTempDir() + "/shazam_mic_record.wav").toStdString();
    QPointer<AndroidPlayerBridge> safeThis(this);
    QThreadPool::globalInstance()->start([safeThis, recordPath]() {
        AudioCaptureService localCapture;
        bool ok = localCapture.RecordToFile(recordPath, 7);

        if (!safeThis) {
            QFile::remove(QString::fromStdString(recordPath));
            return;
        }

        if (!ok) {
            QMetaObject::invokeMethod(safeThis, [safeThis]() {
                if (!safeThis) return;
                safeThis->m_isShazamRecognizing = false;
                safeThis->m_shazamStatus = "Ошибка захвата звука с микрофона.";
                emit safeThis->shazamStateChanged();
            }, Qt::QueuedConnection);
            return;
        }

        QMetaObject::invokeMethod(safeThis, [safeThis]() {
            if (!safeThis) return;
            safeThis->m_shazamStatus = "Формирование отпечатка (DSP)...";
            emit safeThis->shazamStateChanged();
        }, Qt::QueuedConnection);

        char* raw_base64 = generate_shazam_signature(recordPath.c_str());
        QFile::remove(QString::fromStdString(recordPath));

        if (!safeThis) {
            if (raw_base64) free_shazam_string(raw_base64);
            return;
        }

        if (!raw_base64) {
            QMetaObject::invokeMethod(safeThis, [safeThis]() {
                if (!safeThis) return;
                safeThis->m_isShazamRecognizing = false;
                safeThis->m_shazamStatus = "Ошибка: не удалось сформировать отпечаток трека.";
                emit safeThis->shazamStateChanged();
            }, Qt::QueuedConnection);
            return;
        }

        QString base64Sig = QString::fromUtf8(raw_base64);
        free_shazam_string(raw_base64);

        QMetaObject::invokeMethod(safeThis, [safeThis, base64Sig = std::move(base64Sig)]() {
            if (!safeThis) return;
            safeThis->m_shazamStatus = "Поиск трека в базе Shazam...";
            emit safeThis->shazamStateChanged();

            QJsonObject sigObj{ {"uri", base64Sig}, {"samplems", 12000} };
            QJsonObject rootObj{ {"signature", sigObj} };
            QByteArray jsonPayload = QJsonDocument(rootObj).toJson(QJsonDocument::Compact);

            QNetworkAccessManager* mgr = safeThis->m_core.GetNetworkManager();
            if (!mgr) {
                safeThis->m_isShazamRecognizing = false;
                safeThis->m_shazamStatus = "Ошибка: сетевой менеджер недоступен.";
                emit safeThis->shazamStateChanged();
                return;
            }

            QString uuid = QUuid::createUuid().toString(QUuid::WithoutBraces);
            QUrl url("https://amp.shazam.com/discovery/v5/ru/RU/android/-/tag/" + uuid + "/" + uuid);

            QNetworkRequest request(url);
            request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
            request.setRawHeader("User-Agent", "Shazam Android/13.7.0");

            QNetworkReply* reply = mgr->post(request, jsonPayload);
            connect(reply, &QNetworkReply::finished, safeThis.data(), [safeThis, reply]() {
                reply->deleteLater();
                if (!safeThis) return;
                safeThis->m_isShazamRecognizing = false;
                if (reply->error() == QNetworkReply::NoError) {
                    QJsonObject obj = QJsonDocument::fromJson(reply->readAll()).object();
                    QJsonObject trackObj = obj["track"].toObject();
                    if (trackObj.isEmpty()) {
                        safeThis->m_shazamStatus = "Трек не распознан. Возможно, его нет в базе Shazam.";
                    } else {
                        safeThis->m_shazamResultTitle = trackObj["title"].toString();
                        safeThis->m_shazamResultArtist = trackObj["subtitle"].toString();
                        safeThis->m_shazamStatus = "Успешно распознано!";
                    }
                } else {
                    safeThis->m_shazamStatus = "Ошибка связи с Shazam: " + reply->errorString();
                }
                emit safeThis->shazamStateChanged();
            });
        }, Qt::QueuedConnection);
    });
}

void AndroidPlayerBridge::resetShazam() {
    m_isShazamRecognizing = false;
    m_shazamStatus = "Нажмите кнопку для распознавания трека";
    m_shazamResultTitle.clear();
    m_shazamResultArtist.clear();
    emit shazamStateChanged();
}

QString AndroidPlayerBridge::getCoverUrl(const QString& remoteUrl, bool isThumbnail) {
    return services::cache::CoverCacheService::Instance().GetCoverUrl(remoteUrl, isThumbnail);
}

// -----------------------------------------------------------------------------
// Пользовательская обложка по умолчанию (Custom Default Cover)
// -----------------------------------------------------------------------------
QString AndroidPlayerBridge::customDefaultCoverUrl() const {
    QString path;
    if (m_core.GetConfigService()) {
        path = m_core.GetConfigService()->GetCustomDefaultCoverPath();
    } else {
        ConfigurationService config;
        path = config.GetCustomDefaultCoverPath();
    }
    if (!path.isEmpty() && QFile::exists(path)) {
        return QUrl::fromLocalFile(path).toString();
    }
    return QString();
}

void AndroidPlayerBridge::pickCustomDefaultCover() {
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Opening custom default cover picker.");
#if defined(Q_OS_ANDROID)
    try {
        QJniEnvironment env;
        if (env.isValid()) {
            QJniObject context(QNativeInterface::QAndroidApplication::context().object());
            jclass pickerClass = env.findClass("com/vkaudioplayer/CoverPickerActivity");
            if (context.isValid() && pickerClass != nullptr) {
                QJniObject intent(
                    "android/content/Intent",
                    "(Landroid/content/Context;Ljava/lang/Class;)V",
                    context.object(),
                    pickerClass
                );
                if (intent.isValid()) {
                    if (!QNativeInterface::QAndroidApplication::isActivityContext()) {
                        intent.callObjectMethod("addFlags", "(I)Landroid/content/Intent;", static_cast<jint>(0x10000000));
                    }
                    context.callMethod<void>("startActivity", "(Landroid/content/Intent;)V", intent.object());
                    if (!env->ExceptionCheck()) {
                        return;
                    }
                    env->ExceptionClear();
                    Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: CoverPickerActivity launch raised JNI exception, falling back to Qt FileDialog.");
                }
            } else if (env->ExceptionCheck()) {
                env->ExceptionClear();
            }
        }
    } catch (...) {
        Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: CoverPickerActivity launch failed, falling back to Qt FileDialog.");
    }
#endif
    emit openCustomCoverPickerRequested();
}

void AndroidPlayerBridge::setCustomDefaultCoverUrlFromQml(const QString& fileUrl) {
    if (fileUrl.isEmpty()) {
        return;
    }

    QImage img;
    if (fileUrl.startsWith("content://")) {
        QFile file(fileUrl);
        if (file.open(QIODevice::ReadOnly)) {
            QImageReader reader(&file);
            reader.setAutoTransform(true);
            img = reader.read();
        }
    } else {
        QString localPath = fileUrl;
        if (localPath.startsWith("file://")) {
            localPath = QUrl(localPath).toLocalFile();
        }
        QImageReader reader(localPath);
        reader.setAutoTransform(true);
        img = reader.read();
    }

    if (img.isNull()) {
        Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Failed to load selected image: " + fileUrl.toStdString());
        emit statusMessageChanged("Не удалось загрузить выбранное изображение");
        return;
    }

    QImage scaled = img.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    QString destDir = PathManager::GetCacheDir();
    QDir().mkpath(destDir);

    QString oldPath;
    if (m_core.GetConfigService()) {
        oldPath = m_core.GetConfigService()->GetCustomDefaultCoverPath();
    } else {
        ConfigurationService config;
        oldPath = config.GetCustomDefaultCoverPath();
    }
    if (!oldPath.isEmpty() && QFile::exists(oldPath)) {
        QFile::remove(oldPath);
    }

    QString destPath = destDir + QString("/default_cover_%1.png").arg(QDateTime::currentMSecsSinceEpoch());

    if (scaled.save(destPath, "PNG")) {
        if (m_core.GetConfigService()) {
            m_core.GetConfigService()->SetCustomDefaultCoverPath(destPath);
        } else {
            ConfigurationService config;
            config.SetCustomDefaultCoverPath(destPath);
        }
        emit customDefaultCoverChanged();

        if (m_currentRemoteCoverUrl.isEmpty()) {
            m_currentCoverUrl = QUrl::fromLocalFile(destPath).toString();
            emit currentTrackChanged();
            updateMediaNotification();
        }

        if (m_trackModel.rowCount() > 0) {
            emit m_trackModel.dataChanged(
                m_trackModel.index(0),
                m_trackModel.index(m_trackModel.rowCount() - 1),
                {TrackListModel::CoverUrlRole, TrackListModel::ThumbnailUrlRole}
            );
        }

        Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Custom default cover updated: " + destPath.toStdString());
        emit statusMessageChanged("Обложка по умолчанию обновлена");
    } else {
        Logger::Log(LogLevel::ERROR, "AndroidPlayerBridge: Failed to save custom default cover to: " + destPath.toStdString());
        emit statusMessageChanged("Не удалось сохранить выбранную обложку");
    }
}

void AndroidPlayerBridge::resetCustomDefaultCover() {
    QString path;
    if (m_core.GetConfigService()) {
        path = m_core.GetConfigService()->GetCustomDefaultCoverPath();
    } else {
        ConfigurationService config;
        path = config.GetCustomDefaultCoverPath();
    }
    if (path.isEmpty()) {
        path = PathManager::GetCacheDir() + "/default_cover.png";
    }
    if (QFile::exists(path)) {
        QFile::remove(path);
    }
    if (m_core.GetConfigService()) {
        m_core.GetConfigService()->SetCustomDefaultCoverPath("");
    } else {
        ConfigurationService config;
        config.SetCustomDefaultCoverPath("");
    }
    emit customDefaultCoverChanged();

    if (m_currentRemoteCoverUrl.isEmpty()) {
        m_currentCoverUrl = "";
        emit currentTrackChanged();
        updateMediaNotification();
    }

    if (m_trackModel.rowCount() > 0) {
        emit m_trackModel.dataChanged(
            m_trackModel.index(0),
            m_trackModel.index(m_trackModel.rowCount() - 1),
            {TrackListModel::CoverUrlRole, TrackListModel::ThumbnailUrlRole}
        );
    }

    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Custom default cover reset");
}

// -----------------------------------------------------------------------------
// Эквалайзер (DSP 10-полосный Biquad)
// -----------------------------------------------------------------------------
bool AndroidPlayerBridge::isEqualizerEnabled() const {
    return m_core.GetAudio().IsEqualizerEnabled();
}

QString AndroidPlayerBridge::equalizerPreset() const {
    return QString::fromStdString(m_core.GetAudio().GetEqualizerPreset());
}

void AndroidPlayerBridge::setEqualizerEnabled(bool enabled) {
    m_core.GetAudio().SetEqualizerEnabled(enabled);
    emit equalizerChanged();
}

void AndroidPlayerBridge::setEqualizerPreset(const QString& preset) {
    m_core.GetAudio().SetEqualizerPreset(preset.toStdString());
    emit equalizerChanged();
}

float AndroidPlayerBridge::getEqualizerBand(int band) const {
    return m_core.GetAudio().GetEqualizerBandGain(band);
}

void AndroidPlayerBridge::setEqualizerBand(int band, float gainDb) {
    m_core.GetAudio().SetEqualizerEnabled(true);
    m_core.GetAudio().SetEqualizerBandGain(band, gainDb);
    m_core.GetAudio().SetEqualizerPreset("Custom");
    emit equalizerChanged();
}

void AndroidPlayerBridge::resetEqualizer() {
    std::vector<float> zeros(10, 0.0f);
    m_core.GetAudio().SetEqualizerBands(zeros);
    m_core.GetAudio().SetEqualizerPreset("Flat");
    emit equalizerChanged();
    SetStatus("Эквалайзер сброшен в 0 dB");
}

QVariantList AndroidPlayerBridge::getEqualizerBands() const {
    QVariantList list;
    auto bands = m_core.GetAudio().GetEqualizerBands();
    for (float b : bands) {
        list.append(b);
    }
    return list;
}

void AndroidPlayerBridge::applyPreset(const QString& presetName) {
    std::string p = presetName.toStdString();
    std::vector<float> gains(10, 0.0f);
    if (presetName == "Bass Boost") {
        gains = {6.0f, 5.0f, 3.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    } else if (presetName == "Rock") {
        gains = {5.0f, 3.0f, 1.0f, -1.0f, -2.0f, 0.0f, 2.0f, 4.0f, 5.0f, 6.0f};
    } else if (presetName == "Vocal Boost") {
        gains = {-2.0f, -1.0f, 0.0f, 2.0f, 4.0f, 4.0f, 2.0f, 1.0f, 0.0f, -1.0f};
    } else if (presetName == "Electronic") {
        gains = {5.0f, 4.0f, 2.0f, 0.0f, -2.0f, 1.0f, 0.0f, 2.0f, 4.0f, 5.0f};
    } else if (presetName == "Classical") {
        gains = {4.0f, 3.0f, 2.0f, 1.0f, -1.0f, -1.0f, 0.0f, 2.0f, 3.0f, 4.0f};
    }
    m_core.GetAudio().SetEqualizerEnabled(true);
    m_core.GetAudio().SetEqualizerBands(gains);
    m_core.GetAudio().SetEqualizerPreset(p);
    emit equalizerChanged();
    SetStatus(QString("Применен пресет эквалайзера: %1").arg(presetName));
}

// -----------------------------------------------------------------------------
// Сортировка и Очередь
// -----------------------------------------------------------------------------
void AndroidPlayerBridge::sortTracks(const QString& mode) {
    m_trackModel.Sort(mode);
    m_modelOrderRevision++;
    QString label = "По дате добавления";
    if (mode == "date-desc") label = "По дате (новые)";
    else if (mode == "date-asc") label = "По дате (старые)";
    else if (mode == "title-asc") label = "По названию (А → Я)";
    else if (mode == "artist-asc") label = "По исполнителю (А → Я)";
    SetStatus(QString("Список отсортирован: %1").arg(label));
}

void AndroidPlayerBridge::shuffleTracks() {
    m_isViewingFavorites = false;
    m_trackModel.Shuffle();
    m_modelOrderRevision++;
    const auto& shuffled = m_trackModel.GetTracks();
    if (!shuffled.empty()) {
        m_core.GetPlaylist().SetIsLibraryQueue(false);
        m_core.SetQueueSource("");
        m_core.GetPlaylist().SetTracks(shuffled);
        m_syncedQueueRevision = m_modelOrderRevision;
        m_core.GetPlaylist().SetShuffle(false);
        playTrackAtIndex(0);
    }
    SetStatus("Список перемешан и запущен");
}

void AndroidPlayerBridge::openFavoritesForSource(const QString& source) {
    QString norm = source.trimmed();
    if (norm.isEmpty()) norm = "All";

    ++m_currentSearchGen;
    m_canLoadMore = false;
    emit canLoadMoreChanged(false);
    m_isViewingFavorites = true;
    std::string key = norm.toStdString();
    std::vector<Track> tracks;

    const QString prevSource = m_currentSource;
    if (norm == "All" || norm == "Все" || norm == "Все источники") {
        tracks = m_core.GetDbManager().LoadAllSourcesTracks();
        m_currentSource = "All";
        if (!tracks.empty()) {
            m_sourceCache["All"] = tracks;
        }
    } else if (norm == "Offline" || norm == "Скачанные") {
        auto allTracks = m_core.GetDbManager().LoadTracks("Offline");
        QSet<QString> downloadedFiles;
        auto scanDir = [&](const QString& dirPath) {
            if (dirPath.isEmpty()) return;
            QDir dir(dirPath);
            if (dir.exists()) {
                const auto entries = dir.entryList(QDir::Files | QDir::NoDotAndDotDot);
                for (const auto& f : entries) {
                    downloadedFiles.insert(f.toLower());
                }
            }
        };
        scanDir(PathManager::GetDownloadsDir());
        QString custom = PathManager::GetCustomDownloadsDir();
        if (!custom.isEmpty()) scanDir(custom);

        for (const auto& t : allTracks) {
            QString safeBase = QString::fromStdString(t.GetSafeFilename()).toLower();
            if (downloadedFiles.contains(safeBase + ".mp3") ||
                downloadedFiles.contains(safeBase + ".aac")) {
                tracks.push_back(t);
            }
        }
        m_currentSource = "Offline";
    } else {
        tracks = m_core.GetDbManager().LoadTracks(norm.toStdString());
        m_currentSource = norm;
        if (!tracks.empty()) {
            m_sourceCache[key] = tracks;
        }
    }

    for (auto& t : tracks) {
        t.isLibrary = true;
    }

    m_myTracks = tracks;
    m_trackModel.SetTracks(m_myTracks);

    const Track cur = m_core.GetPlaylist().GetCurrentTrack();
    if (!cur.id.empty()) {
        for (size_t i = 0; i < m_myTracks.size(); ++i) {
            if (m_myTracks[i].id == cur.id) {
                m_trackModel.SetPlayingIndex(static_cast<int>(i));
                break;
            }
        }
    }

    if (!m_isPlaying && !m_core.GetPlaylist().HasCurrentTrack()) {
        m_core.GetPlaylist().SetIsLibraryQueue(true);
        m_core.SetQueueSource(m_currentSource.toStdString());
        m_core.GetPlaylist().SetTracks(m_myTracks);
    }
    if (prevSource != m_currentSource) {
        if (!m_currentSource.startsWith("Custom:") && m_searchSource != m_currentSource) {
            m_searchSource = m_currentSource;
            emit searchSourceChanged(m_searchSource);
        }
        emit currentSourceChanged(m_currentSource);
    }
    SetStatus(QString("Избранное (%1): %2 треков").arg(norm).arg(tracks.size()));
}

void AndroidPlayerBridge::addTrackToQueue(int index) {
    if (index < 0) {
        Track cur = m_core.GetPlaylist().GetCurrentTrack();
        if (cur.id.empty()) return;
        m_core.GetPlaylist().AddTrack(cur);
        SetStatus(QString("Трек добавлен в очередь: %1").arg(QString::fromStdString(cur.title)));
        emit upNextChanged();
        return;
    }
    const Track* tPtr = m_trackModel.GetTrackAt(index);
    if (!tPtr) return;
    m_core.GetPlaylist().AddTrack(*tPtr);
    SetStatus(QString("Трек добавлен в очередь: %1").arg(QString::fromStdString(tPtr->title)));
    emit upNextChanged();
}

bool AndroidPlayerBridge::isTrackInQueue(int index) const {
    const Track* tPtr = m_trackModel.GetTrackAt(index);
    if (!tPtr || tPtr->id.empty()) return false;
    return m_core.GetPlaylist().HasUpcomingTrackById(tPtr->id);
}

QVariantList AndroidPlayerBridge::upNextTracks() const {
    QVariantList list;
    auto queue = m_core.GetPlaylist().GetQueueTracks();
    int currentIdx = m_core.GetPlaylist().GetCurrentQueueIndex();

    if (currentIdx < 0 || currentIdx >= static_cast<int>(queue.size())) {
        return list;
    }

    int maxCount = std::min(static_cast<int>(queue.size()), currentIdx + 1 + 50);
    list.reserve(maxCount - (currentIdx + 1));

    for (int i = currentIdx + 1; i < maxCount; ++i) {
        const auto& t = queue[i];
        QVariantMap map;
        map["title"] = QString::fromStdString(t.title);
        map["artist"] = QString::fromStdString(t.artist);
        map["duration"] = QString::fromStdString(t.GetFormattedDuration());
        map["durationStr"] = QString::fromStdString(t.GetFormattedDuration());
        map["durationSec"] = t.duration;
        map["source"] = QString::fromStdString(t.source);
        map["coverUrl"] = services::cache::CoverCacheService::Instance().GetCoverUrl(
            QString::fromStdString(t.GetDisplayCoverUrl(false)), true);
        map["queueIndex"] = i;
        list.append(map);
    }
    return list;
}

void AndroidPlayerBridge::playQueueTrack(int queueIndex) {
    m_core.GetPlaylist().JumpToQueueIndex(queueIndex);
    emit upNextChanged();
}

void AndroidPlayerBridge::removeQueueTrack(int queueIndex) {
    m_core.GetPlaylist().RemoveQueueTrack(queueIndex);
    emit upNextChanged();
    SetStatus("Трек удален из очереди");
}

void AndroidPlayerBridge::clearUpNextQueue() {
    m_core.GetPlaylist().TruncateQueueAfterCurrent();
    m_core.GetPlaybackCtrl().ClearPreloadedNext();
    if (m_isWaveActive) {
        m_isWaveActive = false;
        emit waveStateChanged();
    }
    emit upNextChanged();
    SetStatus("Очередь воспроизведения очищена");
}

void AndroidPlayerBridge::fetchRecommendations() {
    refreshHomeRecommendations(m_currentSource);
}

void AndroidPlayerBridge::rebuildRecommendedVariantLists() {
    QVariantList mixList;
    mixList.reserve(static_cast<int>(m_recommendedMixObjects.size()));
    for (const auto& mix : m_recommendedMixObjects) {
        QVariantMap m;
        m["id"] = QString::fromStdString(mix.id);
        m["title"] = QString::fromStdString(mix.title);
        m["subtitle"] = QString::fromStdString(mix.subtitle);
        m["artist"] = QString::fromStdString(mix.subtitle);
        QString src = QString::fromStdString(mix.source);
        m["source"] = src;
        QString rawCover = QString::fromStdString(mix.coverUrl);
        m["coverUrl"] = rawCover.isEmpty() ? QString() : services::cache::CoverCacheService::Instance().GetCoverUrl(rawCover, false);
        const bool isWaveMix = (mix.id.find("wave") != std::string::npos || mix.id.find("onyourwave") != std::string::npos);
        m["isWave"] = isWaveMix;
        if (src.compare("VK", Qt::CaseInsensitive) == 0) m["color"] = "#171B26";
        else if (src.compare("Yandex", Qt::CaseInsensitive) == 0) m["color"] = "#211D16";
        else if (src.compare("SoundCloud", Qt::CaseInsensitive) == 0) m["color"] = "#221916";
        else if (src.compare("YouTube", Qt::CaseInsensitive) == 0) m["color"] = "#211719";
        else m["color"] = "#181E1C";
        mixList.append(m);
    }
    m_recommendedMixes = mixList;

    Track activeTrack = m_core.GetPlaylist().GetCurrentTrack();
    QVariantList trackList;
    trackList.reserve(static_cast<int>(m_recommendedTrackObjects.size()));
    for (size_t i = 0; i < m_recommendedTrackObjects.size(); ++i) {
        const auto& t = m_recommendedTrackObjects[i];
        QVariantMap map;
        map["recIndex"] = static_cast<int>(i);
        map["id"] = QString::fromStdString(t.id);
        map["ownerId"] = QString::fromStdString(t.ownerId);
        map["title"] = QString::fromStdString(t.title);
        map["artist"] = QString::fromStdString(t.artist);
        map["duration"] = QString::fromStdString(t.GetFormattedDuration());
        map["durationStr"] = QString::fromStdString(t.GetFormattedDuration());
        map["durationSec"] = t.duration;
        map["source"] = QString::fromStdString(t.source);
        QString rawThumb = QString::fromStdString(t.GetDisplayCoverUrl(false));
        QString rawCover = QString::fromStdString(t.GetDisplayCoverUrl(true));
        map["thumbnailUrl"] = rawThumb.isEmpty() ? QString() : services::cache::CoverCacheService::Instance().GetCoverUrl(rawThumb, true);
        map["coverUrl"] = rawCover.isEmpty() ? QString() : services::cache::CoverCacheService::Instance().GetCoverUrl(rawCover, false);
        map["isLibrary"] = t.isLibrary;
        map["isPlaying"] = (!activeTrack.id.empty() && activeTrack.id == t.id);
        trackList.append(map);
    }
    m_recommendedTracks = trackList;
}

void AndroidPlayerBridge::refreshHomeRecommendations(const QString& sourceFilter) {
    QString src = sourceFilter.trimmed();
    if (src.isEmpty() || src.startsWith("Custom:")) src = m_currentSource.startsWith("Custom:") ? "All" : m_currentSource;
    if (src.isEmpty()) src = "All";

    if (src.compare("Offline", Qt::CaseInsensitive) == 0) {
        m_recommendedMixObjects.clear();
        std::vector<Track> local = m_myTracks;
        if (local.size() > 1) {
            std::random_device rd;
            std::mt19937 g(rd());
            std::shuffle(local.begin(), local.end(), g);
        }
        if (local.size() > 25) local.resize(25);
        m_recommendedTrackObjects = std::move(local);
        if (!m_recommendedTrackObjects.empty()) {
            RecommendedMix offMix;
            offMix.id = "offline_wave";
            offMix.title = "Оффлайн-микс";
            offMix.subtitle = "Случайный порядок скачанных";
            offMix.source = "Offline";
            m_recommendedMixObjects.push_back(offMix);
        }
        m_isLoadingRecommendations = false;
        emit recommendationsLoadingChanged();
        rebuildRecommendedVariantLists();
        emit recommendedMixesChanged();
        emit recommendedTracksChanged();
        return;
    }

    int gen = ++m_recFetchGen;
    if (!m_isLoadingRecommendations) {
        m_isLoadingRecommendations = true;
        emit recommendationsLoadingChanged();
    }

    QPointer<AndroidPlayerBridge> safeThis(this);
    std::string srcStd = src.toStdString();
    std::string moodStd = m_waveMood.toStdString();

    QTimer::singleShot(12000, this, [safeThis, gen]() {
        if (safeThis && safeThis->m_recFetchGen == gen && safeThis->m_isLoadingRecommendations) {
            safeThis->m_isLoadingRecommendations = false;
            emit safeThis->recommendationsLoadingChanged();
        }
    });

    m_core.GetRouter().FetchPersonalMixes(srcStd,
        [safeThis, gen](const std::vector<RecommendedMix>& mixes, const std::string& /*err*/) {
            QMetaObject::invokeMethod(safeThis, [safeThis, gen, mixes]() {
                if (!safeThis || safeThis->m_recFetchGen != gen) return;
                safeThis->m_recommendedMixObjects = mixes;
                safeThis->rebuildRecommendedVariantLists();
                emit safeThis->recommendedMixesChanged();
            }, Qt::QueuedConnection);
        });

    m_core.GetRouter().FetchRecommendations(srcStd, 30, moodStd,
        [safeThis, gen](const std::vector<Track>& tracks, const std::string& /*err*/) {
            QMetaObject::invokeMethod(safeThis, [safeThis, gen, tracks]() {
                if (!safeThis || safeThis->m_recFetchGen != gen) return;
                std::vector<Track> synced = tracks;
                safeThis->syncFavoritesFlagsOnTracks(synced);
                safeThis->m_recommendedTrackObjects = std::move(synced);
                safeThis->m_isLoadingRecommendations = false;
                emit safeThis->recommendationsLoadingChanged();
                safeThis->rebuildRecommendedVariantLists();
                emit safeThis->recommendedTracksChanged();
            }, Qt::QueuedConnection);
        });
}

void AndroidPlayerBridge::startMyWave(const QString& sourceFilter, const QString& mood) {
    QString src = sourceFilter.trimmed();
    if (src.isEmpty() || src.startsWith("Custom:")) src = m_currentSource.startsWith("Custom:") ? "All" : m_currentSource;
    if (src.isEmpty()) src = "All";

    if (!mood.trimmed().isEmpty()) {
        m_waveMood = mood.trimmed().toLower();
    }
    m_waveSource = src;
    m_waveSeedTrackId.clear();

    if (src.compare("Offline", Qt::CaseInsensitive) == 0) {
        if (!m_myTracks.empty()) {
            std::vector<Track> shuf = m_myTracks;
            std::random_device rd;
            std::mt19937 g(rd());
            std::shuffle(shuf.begin(), shuf.end(), g);
            m_isWaveActive = true;
            emit waveStateChanged();
            m_core.GetPlaybackCtrl().SetStartPaused(false);
            m_core.GetPlaylist().SetIsLibraryQueue(false);
            m_core.SetQueueSource("");
            m_core.GetPlaylist().SetTracks(shuf);
            m_core.GetPlaylist().JumpTo(0);
            SetStatus("Оффлайн-волна запущена");
        } else {
            SetStatus("Нет скачанных треков для оффлайн-волны");
        }
        return;
    }

    m_isWaveActive = true;
    m_isRefillingWave = true;
    emit waveStateChanged();
    SetStatus(QString("Настраиваем «Мою волну» (%1)...").arg(src == "All" ? "Все источники" : src));

    QPointer<AndroidPlayerBridge> safeThis(this);
    m_core.GetRouter().FetchWaveTracks(src.toStdString(), 50, m_waveMood.toStdString(), "",
        [safeThis, src](const std::vector<Track>& incoming, const std::string& err) {
            QMetaObject::invokeMethod(safeThis, [safeThis, src, incoming, err]() {
                if (!safeThis) return;
                safeThis->m_isRefillingWave = false;

                std::vector<Track> syncedIncoming = incoming;
                safeThis->syncFavoritesFlagsOnTracks(syncedIncoming);

                const QString mood = safeThis->m_waveMood;
                std::vector<Track> favPool = safeThis->m_myTracks;
                if (!favPool.empty()) {
                    std::random_device rd;
                    std::mt19937 g(rd());
                    std::shuffle(favPool.begin(), favPool.end(), g);
                }

                std::vector<Track> blended;
                std::unordered_set<std::string> seen;
                auto tryAdd = [&](const Track& t) {
                    if (t.id.empty()) return false;
                    if (safeThis->m_wavePlayedIds.count(t.id) || !seen.insert(t.id).second) return false;
                    blended.push_back(t);
                    return true;
                };

                if (mood == "discover") {
                    for (const auto& t : syncedIncoming) {
                        if (!t.isLibrary) tryAdd(t);
                    }
                    if (blended.size() < 5) {
                        for (const auto& t : syncedIncoming) tryAdd(t);
                    }
                } else if (mood == "familiar") {
                    size_t fi = 0, ri = 0;
                    while (blended.size() < 40 && (fi < favPool.size() || ri < syncedIncoming.size())) {
                        for (int k = 0; k < 2 && fi < favPool.size(); ++k, ++fi) tryAdd(favPool[fi]);
                        if (ri < syncedIncoming.size()) tryAdd(syncedIncoming[ri++]);
                    }
                } else if (mood == "recent") {
                    for (const auto& t : syncedIncoming) tryAdd(t);
                } else {
                    // "default" («По вкусу»): ~70% персональных рекомендаций + ~30% любимых треков (как в VK Микс)
                    size_t fi = 0, ri = 0;
                    while (blended.size() < 40 && (ri < syncedIncoming.size() || fi < favPool.size())) {
                        for (int k = 0; k < 2 && ri < syncedIncoming.size(); ++k, ++ri) tryAdd(syncedIncoming[ri]);
                        if (fi < favPool.size()) tryAdd(favPool[fi++]);
                        if (syncedIncoming.empty() && fi < favPool.size()) tryAdd(favPool[fi++]);
                    }
                }

                if (blended.size() < 5 && !syncedIncoming.empty()) {
                    safeThis->m_wavePlayedIds.clear();
                    for (const auto& t : syncedIncoming) {
                        if (!t.id.empty() && seen.insert(t.id).second) blended.push_back(t);
                    }
                }

                if (!blended.empty()) {
                    safeThis->m_wavePlayedIds.insert(blended[0].id);
                    safeThis->m_core.GetPlaybackCtrl().SetStartPaused(false);
                    safeThis->m_core.GetPlaylist().SetIsLibraryQueue(false);
                    safeThis->m_core.SetQueueSource("");
                    safeThis->m_core.GetPlaylist().SetShuffle(false);
                    safeThis->m_core.GetPlaylist().SetTracks(blended);
                    safeThis->m_core.GetPlaylist().JumpTo(0);
                    emit safeThis->waveStateChanged();
                    emit safeThis->upNextChanged();
                    safeThis->SetStatus(QString("Моя волна • %1 — %2")
                        .arg(QString::fromStdString(blended[0].artist), QString::fromStdString(blended[0].title)));
                } else {
                    safeThis->m_isWaveActive = false;
                    emit safeThis->waveStateChanged();
                    safeThis->SetStatus(err.empty() ? "Не удалось загрузить поток «Моей волны»"
                                                    : QString("Ошибка волны: %1").arg(QString::fromStdString(err)));
                }
            }, Qt::QueuedConnection);
        });
}

void AndroidPlayerBridge::toggleMyWave(const QString& sourceFilter) {
    QString src = sourceFilter.trimmed();
    if (src.isEmpty() || src.startsWith("Custom:")) src = m_currentSource.startsWith("Custom:") ? "All" : m_currentSource;
    if (m_isWaveActive && m_waveSource.compare(src, Qt::CaseInsensitive) == 0 && m_core.GetPlaylist().HasCurrentTrack()) {
        togglePlay();
    } else {
        startMyWave(src, m_waveMood);
    }
}

void AndroidPlayerBridge::setWaveMood(const QString& mood) {
    QString norm = mood.trimmed().isEmpty() ? "default" : mood.trimmed().toLower();
    if (m_waveMood != norm) {
        m_waveMood = norm;
        emit waveStateChanged();
        if (m_isWaveActive) {
            startMyWave(m_waveSource, m_waveMood);
        } else {
            refreshHomeRecommendations(m_currentSource);
        }
    }
}

void AndroidPlayerBridge::maybeRefillWaveQueue() {
    if (!m_isWaveActive || m_isRefillingWave || m_waveSource.compare("Offline", Qt::CaseInsensitive) == 0) return;
    int qIdx = m_core.GetPlaylist().GetCurrentQueueIndex();
    int qSize = static_cast<int>(m_core.GetPlaylist().GetQueueSize());
    if (qSize > 0 && qIdx + 5 < qSize) return;

    m_isRefillingWave = true;
    std::string seed = m_waveSeedTrackId;
    if (seed.empty()) {
        Track cur = m_core.GetPlaylist().GetCurrentTrack();
        if (!cur.id.empty()) seed = cur.id;
    }

    QPointer<AndroidPlayerBridge> safeThis(this);
    m_core.GetRouter().FetchWaveTracks(m_waveSource.toStdString(), 25, m_waveMood.toStdString(), seed,
        [safeThis](const std::vector<Track>& incoming, const std::string& /*err*/) {
            QMetaObject::invokeMethod(safeThis, [safeThis, incoming]() {
                if (!safeThis) return;
                safeThis->m_isRefillingWave = false;
                if (!safeThis->m_isWaveActive || incoming.empty()) return;

                auto curQueue = safeThis->m_core.GetPlaylist().GetQueueTracks();
                std::unordered_set<std::string> existingIds;
                for (const auto& qt : curQueue) existingIds.insert(qt.id);

                std::vector<Track> fresh;
                for (const auto& t : incoming) {
                    if (!t.id.empty() && !safeThis->m_wavePlayedIds.count(t.id) && !existingIds.count(t.id)) {
                        fresh.push_back(t);
                    }
                }
                if (fresh.size() < 3) {
                    safeThis->m_wavePlayedIds.clear();
                    fresh.clear();
                    for (const auto& t : incoming) {
                        if (!t.id.empty() && !existingIds.count(t.id)) fresh.push_back(t);
                    }
                }
                if (!fresh.empty()) {
                    safeThis->syncFavoritesFlagsOnTracks(fresh);
                    safeThis->m_core.GetPlaylist().AppendTracks(fresh);
                    emit safeThis->upNextChanged();
                }
            }, Qt::QueuedConnection);
        });
}

static void StartRadioFromSeedHelper(AndroidPlayerBridge* self, ApplicationCore& core, TrackListModel& trackModel,
                                     const Track& seedTrack, bool keepCurrentPlaying,
                                     bool& isWaveActive, bool& isRefillingWave, QString& waveSource,
                                     std::string& waveSeedTrackId, const QString& waveMood,
                                     std::unordered_set<std::string>& wavePlayedIds) {
    if (seedTrack.id.empty() && seedTrack.title.empty()) return;
    QString src = QString::fromStdString(seedTrack.source).trimmed();
    if (src.isEmpty() || src == "Offline") src = "All";

    isWaveActive = true;
    isRefillingWave = true;
    waveSource = src;
    waveSeedTrackId = seedTrack.id;
    if (!seedTrack.id.empty()) wavePlayedIds.insert(seedTrack.id);
    emit self->waveStateChanged();
    self->SetStatus(QString("Подбор волны по треку «%1»...").arg(QString::fromStdString(seedTrack.title)));

    QPointer<AndroidPlayerBridge> safeThis(self);
    core.GetRouter().FetchWaveTracks(src.toStdString(), 25, waveMood.toStdString(), seedTrack.id,
        [safeThis, &core, &trackModel, seedTrack, keepCurrentPlaying, &isRefillingWave, &isWaveActive](
            const std::vector<Track>& incoming, const std::string& /*err*/) {
            QMetaObject::invokeMethod(safeThis, [safeThis, &core, &trackModel, seedTrack, keepCurrentPlaying,
                                                 &isRefillingWave, &isWaveActive, incoming]() {
                if (!safeThis) return;
                isRefillingWave = false;
                std::vector<Track> tail;
                for (const auto& t : incoming) {
                    if (!t.id.empty() && t.id != seedTrack.id) tail.push_back(t);
                }
                if (keepCurrentPlaying && core.GetPlaylist().GetCurrentTrack().id == seedTrack.id) {
                    core.GetPlaylist().TruncateQueueAfterCurrent();
                    if (!tail.empty()) {
                        core.GetPlaylist().AppendTracks(tail);
                    }
                    emit safeThis->upNextChanged();
                    safeThis->SetStatus(QString("Волна по треку «%1» активна").arg(QString::fromStdString(seedTrack.title)));
                } else {
                    std::vector<Track> fullList;
                    fullList.reserve(1 + tail.size());
                    fullList.push_back(seedTrack);
                    fullList.insert(fullList.end(), tail.begin(), tail.end());
                    core.GetPlaybackCtrl().SetStartPaused(false);
                    core.GetPlaylist().SetIsLibraryQueue(false);
                    core.SetQueueSource("");
                    core.GetPlaylist().SetShuffle(false);
                    core.GetPlaylist().SetTracks(fullList);
                    core.GetPlaylist().JumpTo(0);
                    isWaveActive = true;
                    emit safeThis->waveStateChanged();
                    emit safeThis->upNextChanged();
                    safeThis->SetStatus(QString("Волна по треку «%1»").arg(QString::fromStdString(seedTrack.title)));
                }
            }, Qt::QueuedConnection);
        });
}

void AndroidPlayerBridge::startTrackRadio(int index) {
    const Track* tPtr = m_trackModel.GetTrackAt(index);
    if (!tPtr) return;
    Track seed = *tPtr;
    syncFavoritesFlagsOnTracks(m_recommendedTrackObjects);
    StartRadioFromSeedHelper(this, m_core, m_trackModel, seed, false,
                             m_isWaveActive, m_isRefillingWave, m_waveSource,
                             m_waveSeedTrackId, m_waveMood, m_wavePlayedIds);
}

void AndroidPlayerBridge::startCurrentTrackRadio() {
    Track cur = m_core.GetPlaylist().GetCurrentTrack();
    if (cur.id.empty() && cur.title.empty()) return;
    StartRadioFromSeedHelper(this, m_core, m_trackModel, cur, true,
                             m_isWaveActive, m_isRefillingWave, m_waveSource,
                             m_waveSeedTrackId, m_waveMood, m_wavePlayedIds);
}

void AndroidPlayerBridge::startRecommendedTrackRadio(int recIndex) {
    if (recIndex < 0 || recIndex >= static_cast<int>(m_recommendedTrackObjects.size())) return;
    Track seed = m_recommendedTrackObjects[recIndex];
    StartRadioFromSeedHelper(this, m_core, m_trackModel, seed, false,
                             m_isWaveActive, m_isRefillingWave, m_waveSource,
                             m_waveSeedTrackId, m_waveMood, m_wavePlayedIds);
}

void AndroidPlayerBridge::openRecommendedMix(int mixIndex) {
    if (mixIndex < 0 || mixIndex >= static_cast<int>(m_recommendedMixObjects.size())) return;
    const RecommendedMix mix = m_recommendedMixObjects[mixIndex];
    const bool isWaveMix = (mix.id.find("wave") != std::string::npos || mix.id.find("onyourwave") != std::string::npos);
    if (isWaveMix) {
        QString mood = m_waveMood;
        if (mix.id.find("energy") != std::string::npos) mood = "energy";
        else if (mix.id.find("calm") != std::string::npos) mood = "calm";
        else if (mix.id.find("discover") != std::string::npos) mood = "discover";
        else if (mix.id.find("wave") != std::string::npos) mood = "default";
        startMyWave(QString::fromStdString(mix.source), mood);
        return;
    }

    const int gen = ++m_currentSearchGen;
    m_canLoadMore = false;
    emit canLoadMoreChanged(false);
    m_isViewingFavorites = false;
    m_isSearching = true;
    emit isSearchingChanged(true);
    m_trackModel.ClearTracks();
    SetStatus(QString("Загрузка подборки «%1»...").arg(QString::fromStdString(mix.title)));

    QPointer<AndroidPlayerBridge> safeThis(this);
    m_core.GetRouter().FetchMixTracks(mix,
        [safeThis, mix, gen](const std::vector<Track>& tracks, const std::string& err) {
            QMetaObject::invokeMethod(safeThis, [safeThis, mix, tracks, err, gen]() {
                if (!safeThis || safeThis->m_currentSearchGen != gen) return;
                safeThis->m_isSearching = false;
                emit safeThis->isSearchingChanged(false);
                if (!tracks.empty()) {
                    std::vector<Track> synced = tracks;
                    safeThis->syncFavoritesFlagsOnTracks(synced);
                    safeThis->m_trackModel.SetTracks(synced);
                    safeThis->SetStatus(QString("«%1»: %2 треков").arg(QString::fromStdString(mix.title)).arg(synced.size()));
                } else {
                    safeThis->SetStatus(err.empty()
                        ? QString("Подборка «%1» пока пуста").arg(QString::fromStdString(mix.title))
                        : QString("Ошибка загрузки: %1").arg(QString::fromStdString(err)));
                }
            }, Qt::QueuedConnection);
        });
}

void AndroidPlayerBridge::playRecommendedTrackAt(int recIndex) {
    if (recIndex < 0 || recIndex >= static_cast<int>(m_recommendedTrackObjects.size())) return;
    if (m_isWaveActive) {
        m_isWaveActive = false;
        emit waveStateChanged();
    }
    m_core.GetPlaybackCtrl().SetStartPaused(false);
    m_core.GetPlaylist().SetIsLibraryQueue(false);
    m_core.SetQueueSource("");
    m_core.GetPlaylist().SetTracks(m_recommendedTrackObjects);
    m_core.GetPlaylist().JumpTo(recIndex);
}

void AndroidPlayerBridge::toggleRecommendedFavorite(int recIndex) {
    if (recIndex < 0 || recIndex >= static_cast<int>(m_recommendedTrackObjects.size())) return;
    Track t = m_recommendedTrackObjects[recIndex];
    if (t.isLibrary || isTrackInLibraryHelper(t)) {
        removeTrackObjectFromFavorites(t);
    } else {
        addTrackObjectToFavorites(t);
    }
}

void AndroidPlayerBridge::addRecommendedTrackToQueue(int recIndex) {
    if (recIndex < 0 || recIndex >= static_cast<int>(m_recommendedTrackObjects.size())) return;
    const Track& t = m_recommendedTrackObjects[recIndex];
    m_core.GetPlaylist().AddTrack(t);
    SetStatus(QString("Трек добавлен в очередь: %1").arg(QString::fromStdString(t.title)));
    emit upNextChanged();
}

void AndroidPlayerBridge::downloadRecommendedTrack(int recIndex) {
    if (recIndex < 0 || recIndex >= static_cast<int>(m_recommendedTrackObjects.size())) return;
    Track track = m_recommendedTrackObjects[recIndex];
    IAudioProvider* prov = m_core.GetRouter().GetOrCreateProvider(track.source);
    if (!prov) {
        SetStatus("Провайдер недоступен для скачивания");
        return;
    }
    SetStatus(QString("Получение ссылки для скачивания: %1...").arg(QString::fromStdString(track.title)));
    QPointer<AndroidPlayerBridge> safeThis(this);
    prov->FetchTrackUrl(track.id, [safeThis, track](const std::string& url, bool err) {
        QMetaObject::invokeMethod(safeThis, [safeThis, track, url, err]() {
            if (!safeThis) return;
            if (!err && !url.empty()) {
                safeThis->m_core.GetDownloader().Download(track, url);
                safeThis->SetStatus(QString("Скачивание начато: %1 - %2")
                    .arg(QString::fromStdString(track.artist), QString::fromStdString(track.title)));
            } else {
                safeThis->SetStatus("Не удалось получить ссылку для скачивания");
            }
        }, Qt::QueuedConnection);
    });
}

void AndroidPlayerBridge::addRecommendedTrackToPlaylist(const QString& playlistName, int recIndex) {
    if (recIndex < 0 || recIndex >= static_cast<int>(m_recommendedTrackObjects.size())) return;
    const Track& t = m_recommendedTrackObjects[recIndex];
    m_core.GetDbManager().SaveTracks({t}, t.isLibrary, 0, false);
    int plId = -1;
    m_core.GetDbManager().LoadPlaylistTracksByName(playlistName.toStdString(), plId);
    if (plId != -1) {
        if (m_core.GetDbManager().AddTrackToPlaylist(plId, t.id)) {
            m_sourceCache.erase("Custom:" + playlistName.trimmed().toStdString());
            SetStatus(QString("Трек «%1» добавлен в «%2»").arg(QString::fromStdString(t.title), playlistName));
        } else {
            SetStatus("Трек уже находится в этом плейлисте");
        }
    }
}

void AndroidPlayerBridge::playCustomTrack(const QVariantMap& trackMap) {
    Track t;
    t.id = trackMap.value("id").toString().toStdString();
    t.ownerId = trackMap.value("ownerId").toString().toStdString();
    t.title = trackMap.value("title").toString().toStdString();
    t.artist = trackMap.value("artist").toString().toStdString();
    t.duration = trackMap.value("durationSec", 0).toInt();
    t.source = trackMap.value("source", "SoundCloud").toString().toStdString();
    t.thumbnailUrl = trackMap.value("thumbnailUrl").toString().toStdString();
    t.coverUrl = trackMap.value("coverUrl").toString().toStdString();

    if (t.id.empty() && t.title.empty()) return;

    std::vector<Track> singleList = { t };
    m_trackModel.SetTracks(singleList);
    m_core.SetQueueSource("");
    m_core.GetPlaylist().SetTracks(singleList);
    playTrackAtIndex(0);
}

void AndroidPlayerBridge::refreshQueue() {
    emit upNextChanged();
}

// -----------------------------------------------------------------------------
// Импорт сетевого плейлиста
// -----------------------------------------------------------------------------
void AndroidPlayerBridge::importNetworkPlaylist(const QString& url) {
    QString trimmed = url.trimmed();
    if (trimmed.isEmpty()) return;
    SetStatus(QString("Импорт плейлиста: %1...").arg(trimmed));

    QString src = "VK";
    if (trimmed.contains("soundcloud.com", Qt::CaseInsensitive)) src = "SoundCloud";
    else if (trimmed.contains("music.yandex", Qt::CaseInsensitive)) src = "Yandex";
    else if (trimmed.contains("youtube.com", Qt::CaseInsensitive) || trimmed.contains("youtu.be", Qt::CaseInsensitive)) src = "YouTube";

    setSearchSource(src);
    search(trimmed);
}

QString AndroidPlayerBridge::getTrackSource(int index) const {
    const Track* tPtr = m_trackModel.GetTrackAt(index);
    if (!tPtr) return m_currentSource;
    return QString::fromStdString(tPtr->source);
}

QString AndroidPlayerBridge::getWebViewCookies(const QString& url) {
#if defined(Q_OS_ANDROID)
    try {
        QJniObject cookieManager = QJniObject::callStaticObjectMethod(
            "android/webkit/CookieManager",
            "getInstance",
            "()Landroid/webkit/CookieManager;"
        );
        if (cookieManager.isValid()) {
            QJniObject jUrl = QJniObject::fromString(url);
            QJniObject jCookies = cookieManager.callObjectMethod(
                "getCookie",
                "(Ljava/lang/String;)Ljava/lang/String;",
                jUrl.object<jstring>()
            );
            if (jCookies.isValid()) {
                QString cookies = jCookies.toString();
                return cookies;
            }
        }
    } catch (...) {
        Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Exception retrieving WebView cookies via JNI");
    }
#endif
    return QString();
}

void AndroidPlayerBridge::playRecommendedTrack(const QString& title, const QString& artist, const QString& source, const QString& coverUrl) {
    QString q = (artist.trimmed().isEmpty() ? title : artist + " " + title).trimmed();
    if (q.isEmpty()) return;

    QString src = source.trimmed();
    if (src.isEmpty() || src == "All") src = "VK";

    SetStatus(QString("Запуск трека: %1 - %2 (%3)...").arg(artist, title, src));

    QPointer<AndroidPlayerBridge> safeThis(this);
    m_core.GetRouter().Search(src.toStdString(), q.toStdString(), 15, 0,
        [safeThis, title, artist, coverUrl, src](const std::vector<Track>& tracks, const std::string& error) {
            QMetaObject::invokeMethod(safeThis, [safeThis, tracks, error, title, artist, coverUrl, src]() {
                if (!safeThis) return;
                if (!tracks.empty()) {
                    safeThis->m_trackModel.SetTracks(tracks);
                    safeThis->m_activeTabIndex = 1;
                    emit safeThis->activeTabIndexChanged(1);
                    safeThis->playTrackAtIndex(0);
                    safeThis->SetStatus(QString("Играет: %1 - %2 (%3)").arg(artist, title, src));
                } else {
                    safeThis->SetStatus(QString("Трек \"%1\" не найден в источнике %2").arg(title, src));
                }
            }, Qt::QueuedConnection);
        });
}

void AndroidPlayerBridge::openAlbum(const QString& albumTitle, const QString& artist, const QString& source) {
    QString q = (artist.trimmed().isEmpty() ? albumTitle : artist + " " + albumTitle).trimmed();
    if (q.isEmpty()) return;

    const int gen = ++m_currentSearchGen;
    m_canLoadMore = false;
    emit canLoadMoreChanged(false);
    m_isViewingFavorites = false;

    QString src = source.trimmed();
    if (src.isEmpty() || src == "All") src = "VK";

    SetStatus(QString("Поиск альбома \"%1\" (%2)...").arg(albumTitle, src));
    m_isSearching = true;
    emit isSearchingChanged(true);

    QPointer<AndroidPlayerBridge> safeThis(this);
    m_core.GetRouter().Search(src.toStdString(), q.toStdString(), 50, 0,
        [safeThis, albumTitle, artist, src, q, gen](const std::vector<Track>& tracks, const std::string& error) {
            QMetaObject::invokeMethod(safeThis, [safeThis, tracks, error, albumTitle, artist, src, q, gen]() {
                if (!safeThis || safeThis->m_currentSearchGen != gen) return;

                if (!tracks.empty()) {
                    safeThis->m_isSearching = false;
                    emit safeThis->isSearchingChanged(false);
                    std::vector<Track> synced = tracks;
                    safeThis->syncFavoritesFlagsOnTracks(synced);
                    safeThis->m_trackModel.SetTracks(synced);
                    safeThis->SetStatus(QString("Альбом \"%1\": найдено %2 треков").arg(albumTitle).arg(synced.size()));
                } else if (!artist.trimmed().isEmpty()) {
                    // Вторая попытка: поиск только по исполнителю, если точное совпадение не дало результатов
                    safeThis->m_core.GetRouter().Search(src.toStdString(), artist.trimmed().toStdString(), 30, 0,
                        [safeThis, albumTitle, artist, src, gen](const std::vector<Track>& fallbackTracks, const std::string& /*err*/) {
                            QMetaObject::invokeMethod(safeThis, [safeThis, fallbackTracks, albumTitle, artist, src, gen]() {
                                if (!safeThis || safeThis->m_currentSearchGen != gen) return;
                                safeThis->m_isSearching = false;
                                emit safeThis->isSearchingChanged(false);
                                if (!fallbackTracks.empty()) {
                                    std::vector<Track> syncedFb = fallbackTracks;
                                    safeThis->syncFavoritesFlagsOnTracks(syncedFb);
                                    safeThis->m_trackModel.SetTracks(syncedFb);
                                    safeThis->SetStatus(QString("Треки \"%1\": найдено %2 треков").arg(artist).arg(syncedFb.size()));
                                } else {
                                    safeThis->SetStatus(QString("Треки альбома \"%1\" не найдены").arg(albumTitle));
                                }
                            }, Qt::QueuedConnection);
                        });
                } else {
                    safeThis->m_isSearching = false;
                    emit safeThis->isSearchingChanged(false);
                    safeThis->SetStatus(QString("Треки альбома \"%1\" не найдены").arg(albumTitle));
                }
            }, Qt::QueuedConnection);
        });
}

void AndroidPlayerBridge::minimizeApp() {
#if defined(Q_OS_ANDROID)
    try {
        if (QNativeInterface::QAndroidApplication::isActivityContext()) {
            QJniObject activity(QNativeInterface::QAndroidApplication::context().object());
            if (activity.isValid()) {
                activity.callMethod<jboolean>("moveTaskToBack", "(Z)Z", true);
                return;
            }
        }
    } catch (...) {
        Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Exception calling moveTaskToBack");
    }
#endif
}

#if defined(Q_OS_ANDROID)
void AndroidPlayerBridge::registerNoisyReceiver() {
    // Handled in Java via MediaNotificationManager.updateNoisyReceiver()
}

void AndroidPlayerBridge::unregisterNoisyReceiver() {
    // Handled in Java via MediaNotificationManager.updateNoisyReceiver()
}

extern "C" {

JNIEXPORT void JNICALL Java_com_vkaudioplayer_MediaNotificationManager_onNativeMediaPlay(JNIEnv* /*env*/, jclass /*clazz*/) {
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Native media play received from notification/MediaSession");
    std::lock_guard<std::mutex> lock(s_mediaSessionBridgeMutex);
    if (s_activeMediaBridge) {
        QPointer<AndroidPlayerBridge> safeThis(s_activeMediaBridge);
        QMetaObject::invokeMethod(safeThis, &AndroidPlayerBridge::play, Qt::QueuedConnection);
    }
}

JNIEXPORT void JNICALL Java_com_vkaudioplayer_MediaNotificationManager_onNativeMediaPause(JNIEnv* /*env*/, jclass /*clazz*/) {
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Native media pause received from notification/MediaSession");
    std::lock_guard<std::mutex> lock(s_mediaSessionBridgeMutex);
    if (s_activeMediaBridge) {
        QPointer<AndroidPlayerBridge> safeThis(s_activeMediaBridge);
        QMetaObject::invokeMethod(safeThis, &AndroidPlayerBridge::pause, Qt::QueuedConnection);
    }
}

JNIEXPORT void JNICALL Java_com_vkaudioplayer_MediaNotificationManager_onNativeMediaNext(JNIEnv* /*env*/, jclass /*clazz*/) {
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Native media next received from notification/MediaSession");
    std::lock_guard<std::mutex> lock(s_mediaSessionBridgeMutex);
    if (s_activeMediaBridge) {
        QPointer<AndroidPlayerBridge> safeThis(s_activeMediaBridge);
        QMetaObject::invokeMethod(safeThis, &AndroidPlayerBridge::nextTrack, Qt::QueuedConnection);
    }
}

JNIEXPORT void JNICALL Java_com_vkaudioplayer_MediaNotificationManager_onNativeMediaPrev(JNIEnv* /*env*/, jclass /*clazz*/) {
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Native media prev received from notification/MediaSession");
    std::lock_guard<std::mutex> lock(s_mediaSessionBridgeMutex);
    if (s_activeMediaBridge) {
        QPointer<AndroidPlayerBridge> safeThis(s_activeMediaBridge);
        QMetaObject::invokeMethod(safeThis, &AndroidPlayerBridge::prevTrack, Qt::QueuedConnection);
    }
}

JNIEXPORT void JNICALL Java_com_vkaudioplayer_MediaNotificationManager_onNativeMediaDismiss(JNIEnv* /*env*/, jclass /*clazz*/) {
    Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Native media dismiss received from notification");
    std::lock_guard<std::mutex> lock(s_mediaSessionBridgeMutex);
    if (s_activeMediaBridge) {
        QPointer<AndroidPlayerBridge> safeThis(s_activeMediaBridge);
        QMetaObject::invokeMethod(safeThis, &AndroidPlayerBridge::handleNotificationDismiss, Qt::QueuedConnection);
    }
}

JNIEXPORT void JNICALL Java_com_vkaudioplayer_CoverPickerActivity_onNativeCoverPicked(JNIEnv* env, jclass /*clazz*/, jstring jPath) {
    if (!env || !jPath) return;
    const char* chars = env->GetStringUTFChars(jPath, nullptr);
    QString pickedPath = chars ? QString::fromUtf8(chars) : QString();
    if (chars) env->ReleaseStringUTFChars(jPath, chars);
    if (pickedPath.isEmpty()) return;

    std::lock_guard<std::mutex> lock(s_mediaSessionBridgeMutex);
    if (s_activeMediaBridge) {
        QPointer<AndroidPlayerBridge> safeThis(s_activeMediaBridge);
        QMetaObject::invokeMethod(safeThis, [safeThis, pickedPath]() {
            if (safeThis) {
                safeThis->setCustomDefaultCoverUrlFromQml(pickedPath);
            }
        }, Qt::QueuedConnection);
    }
}

} // extern "C"

void AndroidPlayerBridge::initMediaNotification() {
    try {
        QJniEnvironment env;
        if (!env.isValid()) {
            Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Failed to acquire JNI environment for media notification");
            return;
        }

        QJniObject context = QNativeInterface::QAndroidApplication::context();
        if (!context.isValid()) {
            Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Android context is invalid for media notification");
            return;
        }

        {
            std::lock_guard<std::mutex> lock(s_mediaSessionBridgeMutex);
            s_activeMediaBridge = this;
        }

        QJniObject::callStaticMethod<void>(
            "com/vkaudioplayer/MediaNotificationManager",
            "init",
            "(Landroid/content/Context;)V",
            context.object<jobject>()
        );

        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }
        Logger::Log(LogLevel::INFO, "AndroidPlayerBridge: Successfully initialized MediaNotificationManager");
    } catch (...) {
        Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Exception initializing media notification");
    }
}

void AndroidPlayerBridge::updateMediaNotification() {
    QString title = m_currentTitle;
    QString artist = m_currentArtist;
    QString coverLocalPath = m_currentCoverUrl;
    if (coverLocalPath.startsWith("file://")) {
        coverLocalPath = QUrl(coverLocalPath).toLocalFile();
    }
    bool isPlaying = m_isPlaying;
    qint64 durationMs = m_durationMs;
    qint64 positionMs = m_positionMs;
    uint64_t gen = s_mediaNotifGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;

    QThreadPool::globalInstance()->start([title, artist, coverLocalPath, isPlaying, durationMs, positionMs, gen]() {
        if (s_mediaNotifGeneration.load(std::memory_order_acquire) != gen) {
            return;
        }
        try {
            QJniEnvironment env;
            if (!env.isValid()) return;

            QJniObject context = QNativeInterface::QAndroidApplication::context();
            if (!context.isValid()) return;

            QJniObject jTitle = QJniObject::fromString(title);
            QJniObject jArtist = QJniObject::fromString(artist);
            QJniObject jCover = QJniObject::fromString(coverLocalPath);

            QJniObject::callStaticMethod<void>(
                "com/vkaudioplayer/MediaNotificationManager",
                "updatePlayback",
                "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;ZJJLjava/lang/String;)V",
                context.object<jobject>(),
                jTitle.object<jstring>(),
                jArtist.object<jstring>(),
                static_cast<jboolean>(isPlaying),
                static_cast<jlong>(durationMs),
                static_cast<jlong>(positionMs),
                jCover.object<jstring>()
            );

            if (env->ExceptionCheck()) {
                env->ExceptionClear();
            }
        } catch (...) {
            Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Exception updating media notification");
        }
    });
}

void AndroidPlayerBridge::dismissMediaNotification() {
    s_mediaNotifGeneration.fetch_add(1, std::memory_order_release);
    try {
        QJniEnvironment env;
        if (!env.isValid()) return;

        QJniObject::callStaticMethod<void>(
            "com/vkaudioplayer/MediaNotificationManager",
            "dismiss",
            "()V"
        );

        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        }
    } catch (...) {
        Logger::Log(LogLevel::WARNING, "AndroidPlayerBridge: Exception dismissing media notification");
    }
}
#else
void AndroidPlayerBridge::registerNoisyReceiver() {}
void AndroidPlayerBridge::unregisterNoisyReceiver() {}
void AndroidPlayerBridge::initMediaNotification() {}
void AndroidPlayerBridge::updateMediaNotification() {}
void AndroidPlayerBridge::dismissMediaNotification() {}
#endif

} // namespace ui::android
