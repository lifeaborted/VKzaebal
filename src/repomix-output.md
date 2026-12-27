This file is a merged representation of a subset of the codebase, containing files not matching ignore patterns, combined into a single document by Repomix.

# File Summary

## Purpose
This file contains a packed representation of a subset of the repository's contents that is considered the most important context.
It is designed to be easily consumable by AI systems for analysis, code review,
or other automated processes.

## File Format
The content is organized as follows:
1. This summary section
2. Repository information
3. Directory structure
4. Repository files (if enabled)
5. Multiple file entries, each consisting of:
  a. A header with the file path (## File: path/to/file)
  b. The full contents of the file in a code block

## Usage Guidelines
- This file should be treated as read-only. Any changes should be made to the
  original repository files, not this packed version.
- When processing this file, use the file path to distinguish
  between different files in the repository.
- Be aware that this file may contain sensitive information. Handle it with
  the same level of security as you would the original repository.

## Notes
- Some files may have been excluded based on .gitignore rules and Repomix's configuration
- Binary files are not included in this packed representation. Please refer to the Repository Structure section for a complete list of file paths, including binary files
- Files matching these patterns are excluded: */**.md, ui/*/**, core/audio/miniaudio/miniaudio.h, core/audio/miniaudio/miniaudio_impl.cpp
- Files matching patterns in .gitignore are excluded
- Files matching default ignore patterns are excluded
- Files are sorted by Git change count (files with more changes are at the bottom)

# Directory Structure
```
core/
  api/
    soundcloud/
      SoundCloudClient.cpp
      SoundCloudClient.h
    spotify/
      SpotifyClient.cpp
      SpotifyClient.h
    vk/
      VkAuthService.cpp
      VkAuthService.h
      VkClient.cpp
      VkClient.h
      VkDeviceManager.cpp
      VkDeviceManager.h
    yandex/
      YandexClient.cpp
      YandexClient.h
    youtube/
      YouTubeClient.cpp
      YouTubeClient.h
      YouTubeExtractor.cpp
      YouTubeExtractor.h
      YouTubePoTokenGenerator.cpp
      YouTubePoTokenGenerator.h
    BaseApiProvider.cpp
    BaseApiProvider.h
    IAudioProvider.h
  audio/
    fourierTransform/
      FourierTransform.cpp
      FourierTransform.h
    miniaudio/
      MiniaudioEngine.cpp
      MiniaudioEngine.h
    playback/
      PlaybackController.cpp
      PlaybackController.h
    IAudioEngine.h
  auth/
    oauth/
      OAuthManager.cpp
      OAuthManager.h
      WebViewCookieReader.cpp
      WebViewCookieReader.h
    router/
      SourceRouter.cpp
      SourceRouter.h
      UnifiedSearchAggregator.cpp
      UnifiedSearchAggregator.h
    auth.qml
  lyrics/
    LyricsFetcher.cpp
    LyricsFetcher.h
  playlist/
    PlaylistManager.cpp
    PlaylistManager.h
  shazam/
    AudioCaptureService.cpp
    AudioCaptureService.h
    IAudioCaptureService.h
    ShazamFFI.h
  ApplicationCore.cpp
  ApplicationCore.h
models/
  Track.h
services/
  cache/
    CoverCacheService.cpp
    CoverCacheService.h
  config/
    ConfigurationService.cpp
    ConfigurationService.h
  database/
    repositories/
      PlaylistRepository.cpp
      PlaylistRepository.h
      SessionRepository.cpp
      SessionRepository.h
      TrackRepository.cpp
      TrackRepository.h
    DatabaseManager.cpp
    DatabaseManager.h
  downloader/
    TrackDownloader.cpp
    TrackDownloader.h
  network/
    NetworkStreamer.cpp
    NetworkStreamer.h
  session/
    PlaybackSessionService.cpp
    PlaybackSessionService.h
ui/
  IUiController.h
  UiFactory.cpp
  UiFactory.h
utils/
  buffer/
    RingBuffer.cpp
    RingBuffer.h
  env/
    EnvParser.cpp
    EnvParser.h
  logger/
    Logger.cpp
    Logger.h
  parser/
    Id3Utils.h
    MpegTsDemuxer.cpp
    MpegTsDemuxer.h
  path/
    PathManager.cpp
    PathManager.h
  platform/
    DialogService.cpp
    DialogService.h
    IDialogService.h
main.cpp
resources.qrc
```

# Files

## File: core/api/soundcloud/SoundCloudClient.cpp
```cpp
#include "SoundCloudClient.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"
#include <QJsonArray>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QJsonObject>
#include <QSettings>
#include <QTimer>

SoundCloudClient::SoundCloudClient(QObject* parent, QNetworkAccessManager* manager) : BaseApiProvider(parent, manager) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    m_clientId = settings.value("SoundCloud/ClientId", "").toString().toStdString();
    m_userId = settings.value("SoundCloud/UserId", "").toString().toStdString();
    Logger::Log(LogLevel::INFO, std::string("SoundCloudClient created.") + (m_clientId.empty() ? "" : " (using cached client_id)"));
}
SoundCloudClient::~SoundCloudClient() {
    FailPendingRequests();
    Logger::Log(LogLevel::INFO, "SoundCloudClient destroyed.");
}

bool SoundCloudClient::HandleApiError(const QJsonDocument& json, int httpStatusCode) {
    if (httpStatusCode == 401) {
        if (m_accessToken.empty()) {
            Logger::Log(LogLevel::WARNING, "SoundCloud: 401 Unauthorized. Client ID may be invalid, clearing cache...");
            m_clientId.clear();
            QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
            settings.remove("SoundCloud/ClientId");
            if (!m_isFetchingClientId) {
                FetchClientId();
            }
        } else {
            Logger::Log(LogLevel::WARNING, "SoundCloud: 401 Unauthorized for authenticated request. Access token may need refresh.");
        }
        return true;
    }
    if (httpStatusCode >= 400) {
        Logger::Log(LogLevel::ERROR, "SoundCloud API Error HTTP " + std::to_string(httpStatusCode));
        return true;
    }
    return false;
}

void SoundCloudClient::InitializeWithToken() {
    if (!m_clientId.empty()) {
        FetchMe();
    } else {
        FetchClientId();
    }
}

void SoundCloudClient::FailPendingRequests() {
    auto pending = std::move(m_pendingTrackRequests);
    m_pendingTrackRequests.clear();
    for (const auto& req : pending) {
        req.second("", true);
    }
}

void SoundCloudClient::FetchClientId() {
    if (m_isFetchingClientId) return;
    m_isFetchingClientId = true;

    QNetworkRequest request((QUrl("https://soundcloud.com")));
    QNetworkReply* reply = m_manager->get(request);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        if (reply->error() == QNetworkReply::NoError) {
            QString html = reply->readAll();
            QRegularExpression re("<script crossorigin src=\"(https://a-v2\\.sndcdn\\.com/assets/[^\"]+\\.js)\"></script>");
            QRegularExpressionMatchIterator i = re.globalMatch(html);
            QString lastJsUrl;
            while (i.hasNext()) lastJsUrl = i.next().captured(1);

            if (!lastJsUrl.isEmpty()) {
                ExtractClientIdFromJs(lastJsUrl);
            } else {
                m_isFetchingClientId = false;
                emit ApiError("Could not find JS files on SC homepage.");
                FailPendingRequests();
            }
        } else {
            m_isFetchingClientId = false;
            emit ApiError("Failed to load SC homepage.");
            FailPendingRequests();
        }
        reply->deleteLater();
    });
}

void SoundCloudClient::ExtractClientIdFromJs(const QString& jsUrl) {
    QNetworkRequest request((QUrl(jsUrl)));
    QNetworkReply* reply = m_manager->get(request);

    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        m_isFetchingClientId = false;
        if (reply->error() == QNetworkReply::NoError) {
            QString js = reply->readAll();
            QRegularExpression re("client_id:\"([a-zA-Z0-9]{32})\"");
            QRegularExpressionMatch match = re.match(js);
            if (match.hasMatch()) {
                m_clientId = match.captured(1).toStdString();
                QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
                settings.setValue("SoundCloud/ClientId", QString::fromStdString(m_clientId));
                Logger::Log(LogLevel::INFO, "SoundCloud: Client ID acquired and cached.");
                FetchMe();

                auto pending = std::move(m_pendingTrackRequests);
                m_pendingTrackRequests.clear();
                for (const auto& req : pending) {
                    FetchTrackUrl(req.first, req.second);
                }
            } else {
                emit ApiError("Could not extract client_id.");
                FailPendingRequests();
            }
        } else {
            emit ApiError("Failed to load JS file.");
            FailPendingRequests();
        }
        reply->deleteLater();
    });
}

void SoundCloudClient::FetchMe() {
    if (m_clientId.empty()) {
        FetchClientId();
        return;
    }
    QUrl url(QString("https://api-v2.soundcloud.com/me?client_id=%1").arg(QString::fromStdString(m_clientId)));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));

    SendJsonRequest(request, [this](const QJsonDocument& json) {
        m_userId = std::to_string(json.object()["id"].toInt());
        Logger::Log(LogLevel::INFO, "SoundCloud: User ID: " + m_userId);
        QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
        settings.setValue("SoundCloud/UserId", QString::fromStdString(m_userId));
        FetchAllUserAudio(0, 50);
    }, [this](const std::string&) { emit ApiError("Failed to fetch profile info."); });
}

void SoundCloudClient::FetchAllUserAudio(int offset, int count) {
    QString url;
    if (offset == 0) {
        m_nextHref.clear();
        url = QString("https://api-v2.soundcloud.com/users/%1/likes?client_id=%2&limit=%3&linked_partitioning=1").arg(QString::fromStdString(m_userId), QString::fromStdString(m_clientId)).arg(count);
    } else if (!m_nextHref.isEmpty()) {
        url = m_nextHref;
        if (!url.contains("client_id=")) url += "&client_id=" + QString::fromStdString(m_clientId);
    } else {
        emit FinishedFetching(); return;
    }

    QNetworkRequest request((QUrl(url)));
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));

    SendJsonRequest(request, [this, offset, count](const QJsonDocument& json) {
        QJsonArray collection = json.object()["collection"].toArray();
        std::vector<Track> chunkTracks = ParseSoundCloudTracks(collection);

        if (!chunkTracks.empty()) emit AudioFetched(chunkTracks);
        if (json.object().contains("next_href") && !json.object()["next_href"].isNull()) {
            m_nextHref = json.object()["next_href"].toString();
            FetchAllUserAudio(offset + chunkTracks.size(), count);
        } else emit FinishedFetching();
    }, [this](const std::string&) { emit FinishedFetching(); });
}

std::vector<Track> SoundCloudClient::ParseSoundCloudTracks(const QJsonArray& collection) {
    std::vector<Track> chunkTracks;
    chunkTracks.reserve(collection.size());

    for (const QJsonValue& val : collection) {
        QJsonObject item = val.toObject();
        QJsonObject trackObj = item.contains("track") ? item["track"].toObject() : item;

        int trackIdInt = trackObj["id"].toInt();
        if (trackIdInt == 0) continue;

        Track track;
        track.id = std::to_string(trackIdInt);
        track.source = "SoundCloud";
        track.ownerId = std::to_string(trackObj["user"].toObject()["id"].toInt());
        track.artist = trackObj["user"].toObject()["username"].toString().toStdString();
        track.title = trackObj["title"].toString().toStdString();
        track.duration = trackObj["duration"].toInt() / 1000;
        QString artwork = trackObj["artwork_url"].toString();
        if (artwork.isEmpty()) artwork = trackObj["user"].toObject()["avatar_url"].toString();
        if (!artwork.isEmpty()) {
            track.thumbnailUrl = artwork.toStdString();
            QString fullArtwork = artwork;
            fullArtwork.replace("-large.jpg", "-t500x500.jpg");
            track.coverUrl = fullArtwork.toStdString();
        }

        // ОПТИМИЗАЦИЯ OPT-AUTH-02: Кэшируем транскодинг сразу при парсинге
        QString trackAuth = trackObj["track_authorization"].toString();
        QJsonArray transcodings = trackObj["media"].toObject()["transcodings"].toArray();
        QString transUrl;
        for (const QJsonValue& tval : transcodings) {
            QJsonObject trans = tval.toObject();
            QString protocol = trans["format"].toObject()["protocol"].toString();
            if (protocol == "progressive") { transUrl = trans["url"].toString(); break; }
            if (protocol == "hls" && transUrl.isEmpty()) transUrl = trans["url"].toString();
        }
        if (!transUrl.isEmpty()) {
            m_trackTranscodings[track.id] = {transUrl, trackAuth};
        }

        chunkTracks.push_back(std::move(track));
    }
    return chunkTracks;
}

void SoundCloudClient::SearchAudio(const std::string& query, int count, int offset,
                                   std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (query.empty()) {
        if (callback) callback({}, "");
        return;
    }

    auto doSearch = [this, query, count, offset, callback]() {
        QUrl url("https://api-v2.soundcloud.com/search/tracks");
        QUrlQuery q;
        q.addQueryItem("q", QString::fromStdString(query));
        q.addQueryItem("client_id", QString::fromStdString(m_clientId));
        q.addQueryItem("limit", QString::number(count));
        q.addQueryItem("offset", QString::number(offset));
        url.setQuery(q);

        QNetworkRequest request(url);
        if (!m_accessToken.empty()) {
            request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        }
        request.setTransferTimeout(8000);

        SendJsonRequest(request, [this, count, callback](const QJsonDocument& json) {
            QJsonArray collection = json.object()["collection"].toArray();
            std::vector<Track> tracks = ParseSoundCloudTracks(collection);
            QString nextHref = json.object()["next_href"].toString();
            if (tracks.size() < static_cast<size_t>(count) && !nextHref.isEmpty() && tracks.size() >= 15) {
                QUrl nextUrl(nextHref);
                QUrlQuery nq(nextUrl);
                if (!nq.hasQueryItem("client_id") && !m_clientId.empty()) {
                    nq.addQueryItem("client_id", QString::fromStdString(m_clientId));
                    nextUrl.setQuery(nq);
                }
                QNetworkRequest nextReq(nextUrl);
                if (!m_accessToken.empty()) {
                    nextReq.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
                }
                nextReq.setTransferTimeout(8000);
                auto accumulatedTracks = std::make_shared<std::vector<Track>>(std::move(tracks));
                SendJsonRequest(nextReq, [this, accumulatedTracks, callback](const QJsonDocument& nextJson) {
                    QJsonArray nextCollection = nextJson.object()["collection"].toArray();
                    std::vector<Track> moreTracks = ParseSoundCloudTracks(nextCollection);
                    accumulatedTracks->insert(accumulatedTracks->end(), moreTracks.begin(), moreTracks.end());
                    if (callback) callback(*accumulatedTracks, "");
                }, [accumulatedTracks, callback](const std::string&) {
                    if (callback) callback(*accumulatedTracks, "");
                });
                return;
            }
            if (callback) callback(tracks, "");
        }, [callback](const std::string& err) {
            if (callback) callback({}, err);
        });
    };

    if (m_clientId.empty()) {
        if (!m_isFetchingClientId) FetchClientId();
        QTimer::singleShot(1000, this, [doSearch]() { doSearch(); });
    } else {
        doSearch();
    }
}

void SoundCloudClient::AddTrackToFavorites(const std::string& trackId, const std::string& /*ownerId*/,
                                          std::function<void(bool success, const std::string& error)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, "SoundCloud access token is empty");
        return;
    }
    if (m_userId.empty() || m_clientId.empty()) {
        if (callback) callback(false, "SoundCloud user ID or client ID not ready");
        return;
    }

    QUrl url(QString("https://api-v2.soundcloud.com/users/%1/track_likes/%2?client_id=%3")
                 .arg(QString::fromStdString(m_userId), QString::fromStdString(trackId), QString::fromStdString(m_clientId)));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");

    QNetworkReply* reply = m_manager->post(request, QByteArray("{}"));
    connect(reply, &QNetworkReply::finished, this, [reply, callback]() {
        bool ok = (reply->error() == QNetworkReply::NoError);
        std::string err = ok ? "" : reply->errorString().toStdString();
        reply->deleteLater();
        if (callback) callback(ok, err);
    });
}

void SoundCloudClient::RemoveTrackFromFavorites(const std::string& trackId, const std::string& /*ownerId*/,
                                             std::function<void(bool success, const std::string& error)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, "SoundCloud access token is empty");
        return;
    }
    if (m_userId.empty() || m_clientId.empty()) {
        if (callback) callback(false, "SoundCloud user ID or client ID not ready");
        return;
    }

    QUrl url(QString("https://api-v2.soundcloud.com/users/%1/track_likes/%2?client_id=%3")
                 .arg(QString::fromStdString(m_userId), QString::fromStdString(trackId), QString::fromStdString(m_clientId)));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));

    QNetworkReply* reply = m_manager->deleteResource(request);
    connect(reply, &QNetworkReply::finished, this, [reply, callback]() {
        bool ok = (reply->error() == QNetworkReply::NoError);
        std::string err = ok ? "" : reply->errorString().toStdString();
        reply->deleteLater();
        if (callback) callback(ok, err);
    });
}

void SoundCloudClient::RequestCdnUrl(const QString& transUrl, const QString& trackAuth, std::function<void(const std::string&, bool)> callback) {
    QUrl url(transUrl);
    QUrlQuery transQuery(url.query());
    transQuery.addQueryItem("client_id", QString::fromStdString(m_clientId));
    if (!trackAuth.isEmpty()) {
        transQuery.addQueryItem("track_authorization", trackAuth);
    }
    url.setQuery(transQuery);

    QNetworkRequest cdnReq(url);
    m_currentFetchReply = SendJsonRequest(cdnReq, [this, callback](const QJsonDocument& cdnJson) {
        m_currentFetchReply = nullptr;
        callback(cdnJson.object()["url"].toString().toStdString(), false);
    }, [this, callback](const std::string&) {
        m_currentFetchReply = nullptr;
        callback("", true);
    });
}

void SoundCloudClient::CancelFetchTrackUrl() {
    if (m_currentFetchReply) {
        m_currentFetchReply->disconnect();
        m_currentFetchReply->abort();
        m_currentFetchReply->deleteLater();
        m_currentFetchReply = nullptr;
    }
    m_pendingTrackRequests.clear();
}

void SoundCloudClient::FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool)> callback) {
    CancelFetchTrackUrl();
    if (m_clientId.empty()) {
        Logger::Log(LogLevel::INFO, "SoundCloud: Client ID not ready yet, queueing track URL request for " + trackId);
        m_pendingTrackRequests.push_back({trackId, callback});
        if (!m_isFetchingClientId) {
            FetchClientId();
        }
        return;
    }

    // Fast-path: если транскодинг уже известен из списка треков, сразу запрашиваем CDN URL (1 сетевой запрос вместо 2)
    auto it = m_trackTranscodings.find(trackId);
    if (it != m_trackTranscodings.end()) {
        Logger::Log(LogLevel::INFO, "SoundCloud: Fast-path for track " + trackId + " (skipping track metadata fetch)");
        RequestCdnUrl(it->second.transUrl, it->second.trackAuth, callback);
        return;
    }

    // Медленный путь: если трек запущен не из коллекции (например, прямой запуск по id)
    QString trackUrl = QString("https://api-v2.soundcloud.com/tracks/%1?client_id=%2").arg(QString::fromStdString(trackId), QString::fromStdString(m_clientId));
    QNetworkRequest request((QUrl(trackUrl)));

    m_currentFetchReply = SendJsonRequest(request, [this, trackId, callback](const QJsonDocument& json) {
        m_currentFetchReply = nullptr;
        QJsonObject trackObj = json.object();
        QString trackAuth = trackObj["track_authorization"].toString();
        QJsonArray transcodings = trackObj["media"].toObject()["transcodings"].toArray();
        QString transUrl;

        for (const QJsonValue& val : transcodings) {
            QJsonObject trans = val.toObject();
            QString protocol = trans["format"].toObject()["protocol"].toString();
            if (protocol == "progressive") { transUrl = trans["url"].toString(); break; }
            if (protocol == "hls" && transUrl.isEmpty()) transUrl = trans["url"].toString();
        }

        if (transUrl.isEmpty()) { callback("", false); return; }

        m_trackTranscodings[trackId] = {transUrl, trackAuth};
        RequestCdnUrl(transUrl, trackAuth, callback);
    }, [this, callback](const std::string&) {
        m_currentFetchReply = nullptr;
        callback("", true);
    });
}
void SoundCloudClient::FetchRecommendations(std::function<void(const std::vector<Track>&)> callback) {
    if (m_clientId.empty()) {
        if (!m_isFetchingClientId) FetchClientId();
        QTimer::singleShot(1000, this, [this, callback]() { FetchRecommendations(callback); });
        return;
    }

    auto fetchRelatedForTrack = [this, callback](const std::string& seedId) {
        QUrl url(QString("https://api-v2.soundcloud.com/tracks/%1/related?client_id=%2&limit=20")
                     .arg(QString::fromStdString(seedId), QString::fromStdString(m_clientId)));
        QNetworkRequest req(url);
        if (!m_accessToken.empty()) {
            req.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        }
        req.setTransferTimeout(8000);
        SendJsonRequest(req, [this, callback](const QJsonDocument& json) {
            QJsonArray collection = json.object()["collection"].toArray();
            std::vector<Track> tracks = ParseSoundCloudTracks(collection);
            if (callback) callback(tracks);
        }, [callback](const std::string&) {
            if (callback) callback({});
        });
    };

    auto fallbackFetch = [this, fetchRelatedForTrack, callback]() {
        if (!m_userId.empty()) {
            QUrl url(QString("https://api-v2.soundcloud.com/users/%1/likes?client_id=%2&limit=3")
                         .arg(QString::fromStdString(m_userId), QString::fromStdString(m_clientId)));
            QNetworkRequest req(url);
            if (!m_accessToken.empty()) {
                req.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
            }
            req.setTransferTimeout(8000);
            SendJsonRequest(req, [fetchRelatedForTrack, callback](const QJsonDocument& json) {
                QJsonArray collection = json.object()["collection"].toArray();
                if (!collection.isEmpty()) {
                    QJsonObject item = collection[0].toObject();
                    QJsonObject trackObj = item.contains("track") ? item["track"].toObject() : item;
                    int trackIdInt = trackObj["id"].toInt();
                    if (trackIdInt > 0) {
                        fetchRelatedForTrack(std::to_string(trackIdInt));
                        return;
                    }
                }
                fetchRelatedForTrack("1779261945");
            }, [fetchRelatedForTrack](const std::string&) {
                fetchRelatedForTrack("1779261945");
            });
        } else {
            fetchRelatedForTrack("1779261945");
        }
    };

    // 1. Попытка загрузить подборки из mixed-selections
    QUrl url(QString("https://api-v2.soundcloud.com/mixed-selections?client_id=%1&limit=10")
                 .arg(QString::fromStdString(m_clientId)));
    QNetworkRequest req(url);
    if (!m_accessToken.empty()) {
        req.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    }
    req.setTransferTimeout(8000);

    SendJsonRequest(req, [this, fallbackFetch, callback](const QJsonDocument& json) {
        QJsonArray selections = json.object()["collection"].toArray();
        QStringList trackIds;
        for (const auto& selVal : selections) {
            QJsonObject selObj = selVal.toObject();
            QJsonArray items = selObj["items"].toObject()["collection"].toArray();
            for (const auto& itVal : items) {
                QJsonObject itObj = itVal.toObject();
                if (itObj.contains("tracks")) {
                    QJsonArray tracksArr = itObj["tracks"].toArray();
                    for (const auto& tVal : tracksArr) {
                        int tid = tVal.toObject()["id"].toInt();
                        if (tid > 0) {
                            QString idStr = QString::number(tid);
                            if (!trackIds.contains(idStr)) {
                                trackIds.append(idStr);
                            }
                        }
                        if (trackIds.size() >= 25) break;
                    }
                }
                if (trackIds.size() >= 25) break;
            }
            if (trackIds.size() >= 25) break;
        }

        if (trackIds.isEmpty()) {
            fallbackFetch();
            return;
        }

        // Пакетная загрузка полных метаданных треков через /tracks?ids=...
        QString idsParam = trackIds.join(",");
        QUrl batchUrl(QString("https://api-v2.soundcloud.com/tracks?ids=%1&client_id=%2")
                          .arg(idsParam, QString::fromStdString(m_clientId)));
        QNetworkRequest batchReq(batchUrl);
        if (!m_accessToken.empty()) {
            batchReq.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        }
        batchReq.setTransferTimeout(8000);

        SendJsonRequest(batchReq, [this, fallbackFetch, callback](const QJsonDocument& batchJson) {
            QJsonArray tracksArray = batchJson.isArray() ? batchJson.array() : batchJson.object()["collection"].toArray();
            std::vector<Track> resultTracks = ParseSoundCloudTracks(tracksArray);
            if (!resultTracks.empty()) {
                if (callback) callback(resultTracks);
            } else {
                fallbackFetch();
            }
        }, [fallbackFetch](const std::string&) {
            fallbackFetch();
        });
    }, [fallbackFetch](const std::string&) {
        fallbackFetch();
    });
}
```

## File: core/api/soundcloud/SoundCloudClient.h
```c
#pragma once
#include "core/api/BaseApiProvider.h"
#include <QPointer>
#include <QString>
#include <vector>
#include <utility>
#include <functional>

#include <unordered_map>

class SoundCloudClient : public BaseApiProvider {
    Q_OBJECT
public:
    explicit SoundCloudClient(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~SoundCloudClient() override;

    void InitializeWithToken();
    void FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool)> callback) override;
    void CancelFetchTrackUrl() override;
    void FetchAllUserAudio(int offset = 0, int count = 200) override;

    void SearchAudio(const std::string& query, int count, int offset,
                     std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) override;
    void AddTrackToFavorites(const std::string& trackId, const std::string& ownerId,
                             std::function<void(bool success, const std::string& error)> callback) override;
    void RemoveTrackFromFavorites(const std::string& trackId, const std::string& ownerId,
                                  std::function<void(bool success, const std::string& error)> callback) override;

    std::vector<Track> ParseSoundCloudTracks(const QJsonArray& collection);
    void FetchRecommendations(std::function<void(const std::vector<Track>&)> callback);

protected:
    bool HandleApiError(const QJsonDocument& json, int httpStatusCode) override;

private:
    struct TranscodingInfo {
        QString transUrl;
        QString trackAuth;
    };

    void FetchClientId();
    void ExtractClientIdFromJs(const QString& jsUrl);
    void FetchMe();
    void FailPendingRequests();
    void RequestCdnUrl(const QString& transUrl, const QString& trackAuth, std::function<void(const std::string&, bool)> callback);

    std::string m_clientId;
    std::string m_userId;
    QString m_nextHref;
    bool m_isFetchingClientId = false;
    std::vector<std::pair<std::string, std::function<void(const std::string&, bool)>>> m_pendingTrackRequests;
    std::unordered_map<std::string, TranscodingInfo> m_trackTranscodings;
    QPointer<QNetworkReply> m_currentFetchReply = nullptr;
};
```

## File: core/api/spotify/SpotifyClient.cpp
```cpp
#include "SpotifyClient.h"
#include "utils/logger/Logger.h"
#include <QUrlQuery>
#include <QJsonObject>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QRandomGenerator>

SpotifyClient::SpotifyClient(QObject* parent, QNetworkAccessManager* manager) : BaseApiProvider(parent, manager) {
    Logger::Log(LogLevel::INFO, "SpotifyClient created.");
}
SpotifyClient::~SpotifyClient() {
    Logger::Log(LogLevel::INFO, "SpotifyClient destroyed.");
}

bool SpotifyClient::HandleApiError(const QJsonDocument& json, int httpStatusCode) {
    if (httpStatusCode == 401) {
        emit AuthError("Token expired (401)");
        return true;
    }
    if (json.isObject() && json.object().contains("error")) {
        QJsonValue errVal = json.object()["error"];
        std::string errMsg = errVal.isString() ? errVal.toString().toStdString() : "Spotify API Error";
        if (errVal.isObject() && errVal.toObject().contains("message")) {
            errMsg = errVal.toObject()["message"].toString().toStdString();
        }
        Logger::Log(LogLevel::ERROR, "Spotify API Error [" + std::to_string(httpStatusCode) + "]: " + errMsg);
        emit AuthError(errMsg);
        return true;
    }
    return false;
}

void SpotifyClient::ValidateToken(std::function<void(bool)> callback) {
    if (m_accessToken.empty()) { callback(false); return; }
    QUrl url("https://api.spotify.com/v1/me");
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("Bearer ") + QString::fromStdString(m_accessToken).toUtf8());

    SendJsonRequest(request, [callback](const QJsonDocument&) {
        Logger::Log(LogLevel::INFO, "Spotify: Token is valid.");
        callback(true);
    }, [callback](const std::string&) {
        Logger::Log(LogLevel::WARNING, "Spotify: Token validation failed.");
        callback(false);
    });
}

void SpotifyClient::FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool)> callback) {
    callback("", false); // Заглушка
}

void SpotifyClient::FetchAllUserAudio(int offset, int count) {
    QUrl url(QString("https://api.spotify.com/v1/me/tracks?limit=50&offset=%1").arg(offset));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("Bearer ") + QByteArray::fromStdString(m_accessToken));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");

    SendJsonRequest(request, [this, offset](const QJsonDocument& json) {
        QJsonObject root = json.object();
        if (!root.contains("items") || !root["items"].isArray()) { emit FinishedFetching(); return; }

        QJsonArray items = root["items"].toArray();
        std::vector<Track> chunkTracks;
        chunkTracks.reserve(items.size());

        for (const QJsonValue& val : items) {
            if (!val.isObject()) continue;
            QJsonObject trackObj = val.toObject()["track"].toObject();
            Track track;
            track.id = trackObj["id"].toString().toStdString();
            track.source = "Spotify";
            track.title = trackObj.value("name").toString().toStdString();
            track.duration = trackObj.value("duration_ms").toInt(0) / 1000;
            track.ownerId = "spotify";

            if (trackObj.contains("artists") && trackObj["artists"].isArray()) {
                QJsonArray artistsArray = trackObj["artists"].toArray();
                QString artistName;
                for (int i = 0; i < artistsArray.size(); ++i) {
                    if (i > 0) artistName += ", ";
                    artistName += artistsArray[i].toObject().value("name").toString();
                }
                track.artist = artistName.toStdString();
            }
            if (trackObj.contains("album") && trackObj["album"].isObject()) {
                QJsonArray imagesArray = trackObj["album"].toObject()["images"].toArray();
                if (!imagesArray.isEmpty()) track.coverUrl = imagesArray[0].toObject().value("url").toString().toStdString();
            }
            if (!track.id.empty() && !track.title.empty()) chunkTracks.push_back(std::move(track));
        }
        if (!chunkTracks.empty()) emit AudioFetched(chunkTracks);

        int total = root.value("total").toInt(0);
        if (offset + items.size() < total && !items.isEmpty()) FetchAllUserAudio(offset + items.size(), 50);
        else emit FinishedFetching();
    }, [this](const std::string&) { emit FinishedFetching(); });
}

std::string SpotifyClient::StartAuthPkce(const QString& clientId) {
    m_clientId = clientId;
    const QString possibleChars("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~");
    m_codeVerifier.clear();
    for (int i = 0; i < 64; ++i) {
        m_codeVerifier.append(possibleChars.at(QRandomGenerator::global()->bounded(static_cast<quint32>(possibleChars.length()))));
    }
    QString codeChallenge = QCryptographicHash::hash(m_codeVerifier.toUtf8(), QCryptographicHash::Sha256).toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);

    QUrl url("https://accounts.spotify.com/authorize");
    QUrlQuery query;
    query.addQueryItem("client_id", m_clientId);
    query.addQueryItem("response_type", "code");
    query.addQueryItem("redirect_uri", "http://127.0.0.1:8080/callback");
    query.addQueryItem("code_challenge_method", "S256");
    query.addQueryItem("code_challenge", codeChallenge);
    query.addQueryItem("scope", "user-library-read");
    url.setQuery(query);
    return url.toString().toStdString();
}

void SpotifyClient::ExchangeCodeForToken(const std::string& code) {
    QUrl url("https://accounts.spotify.com/api/token");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");

    QByteArray postData;
    postData.append("client_id=" + QUrl::toPercentEncoding(m_clientId));
    postData.append("&grant_type=authorization_code");
    postData.append("&code=" + QUrl::toPercentEncoding(QString::fromStdString(code)));
    postData.append("&redirect_uri=" + QUrl::toPercentEncoding("http://127.0.0.1:8080/callback"));
    postData.append("&code_verifier=" + QUrl::toPercentEncoding(m_codeVerifier));

    SendJsonRequest(request, [this](const QJsonDocument& json) {
        std::string token = json.object()["access_token"].toString().toStdString();
        if (!token.empty()) {
            Logger::Log(LogLevel::INFO, "Spotify: Access Token successfully obtained via PKCE!");
            emit TokenReceived(token);
        } else emit AuthError("Access token not found in response.");
    }, nullptr, postData);
}

void SpotifyClient::AuthWithSpDc(const QString& spDcCookie) {
    QUrl url("https://open.spotify.com/get_access_token?reason=transport&productType=web_player");
    QNetworkRequest request(url);
    request.setRawHeader("Cookie", QByteArray("sp_dc=") + spDcCookie.toUtf8());
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36");

    SendJsonRequest(request, [this](const QJsonDocument& json) {
        std::string token = json.object()["accessToken"].toString().toStdString();
        if (!token.empty()) {
            Logger::Log(LogLevel::INFO, "Spotify: Web Access Token successfully obtained via sp_dc!");
            emit TokenReceived(token);
        } else emit AuthError("Token not found in response.");
    });
}
```

## File: core/api/spotify/SpotifyClient.h
```c
#pragma once
#include "core/api/BaseApiProvider.h"
#include <QString>

class SpotifyClient : public BaseApiProvider {
    Q_OBJECT
public:
    explicit SpotifyClient(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~SpotifyClient() override;
    void AuthWithSpDc(const QString& spDcCookie);
    std::string StartAuthPkce(const QString& clientId);
    void ExchangeCodeForToken(const std::string& code);

    void ValidateToken(std::function<void(bool)> callback);
    void FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool)> callback) override;
    void FetchAllUserAudio(int offset = 0, int count = 200) override;

    signals:
        void TokenReceived(const std::string& token);
    void AuthError(const std::string& errorString);

protected:
    bool HandleApiError(const QJsonDocument& json, int httpStatusCode) override;

private:
    QString m_clientId;
    QString m_codeVerifier;
};
```

## File: core/api/vk/VkAuthService.cpp
```cpp
#include "VkAuthService.h"
#include "VkDeviceManager.h"
#include "utils/logger/Logger.h"

#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrl>
#include <QUrlQuery>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDateTime>

namespace {
constexpr const char* kVkApiBase = "https://api.vk.ru";
}

VkAuthService::VkAuthService(QObject* parent, QNetworkAccessManager* netManager)
    : QObject(parent), m_netManager(netManager) {
    if (!m_netManager) {
        m_netManager = new QNetworkAccessManager(this);
        m_ownsNetManager = true;
    }
}

VkAuthService::~VkAuthService() {
    if (m_ownsNetManager && m_netManager) {
        m_netManager->deleteLater();
        m_netManager = nullptr;
    }
}

void VkAuthService::StartLogin(const QString& login, const QString& password) {
    m_login = login.trimmed();
    // Normalize phone number (remove spaces, dashes, brackets if starting with + or digits)
    if (m_login.startsWith("+") || (!m_login.isEmpty() && m_login[0].isDigit())) {
        m_login.remove(' ');
        m_login.remove('-');
        m_login.remove('(');
        m_login.remove(')');
    }

    m_savedPassword = password;
    m_savedCode.clear();
    m_sid.clear();
    m_validationSid.clear();
    m_flowName.clear();
    m_verificationMethod.clear();
    m_needPassword = false;
    m_lastCaptchaSid.clear();
    m_lastCaptchaKey.clear();
    m_lastSuccessToken.clear();

    emit StatusChanged("Получение анонимного токена устройства...");
    FetchAnonymToken([this](bool ok, const QString& err) {
        if (!ok) {
            emit AuthError("Ошибка получения анонимного токена: " + err);
            return;
        }
        emit StatusChanged("Проверка учетной записи VK...");
        ValidateAccount();
    });
}

void VkAuthService::FetchAnonymToken(std::function<void(bool, const QString&)> callback) {
    qint64 now = QDateTime::currentSecsSinceEpoch();
    if (!m_anonymToken.isEmpty() && now < m_anonymTokenExpiry - 300) {
        callback(true, "");
        return;
    }

    QUrl url(QString(kVkApiBase) + "/oauth/get_anonym_token");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    request.setRawHeader("User-Agent", VkDeviceManager::Instance().GetAuthUserAgent().toUtf8());
    request.setRawHeader("x-vk-android-client", "new");
    request.setRawHeader("x-screen", "nowhere");

    QUrlQuery body;
    body.addQueryItem("client_id", VkDeviceManager::kClientId);
    body.addQueryItem("client_secret", VkDeviceManager::kClientSecret);
    body.addQueryItem("app_id", VkDeviceManager::kClientId);
    body.addQueryItem("v", VkDeviceManager::kApiVersionAuth);
    body.addQueryItem("lang", "ru");
    body.addQueryItem("https", "1");
    body.addQueryItem("device_id", VkDeviceManager::Instance().GetDeviceId());

    QByteArray postData = body.query(QUrl::FullyEncoded).toUtf8();
    postData.replace("+", "%2B");

    QNetworkReply* reply = m_netManager->post(request, postData);
    connect(reply, &QNetworkReply::finished, [this, reply, callback]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            callback(false, reply->errorString());
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        QJsonObject root = doc.object();
        if (root.contains("token")) {
            m_anonymToken = root["token"].toString();
            m_anonymTokenExpiry = root["expired_at"].toInteger();
            Logger::Log(LogLevel::INFO, "VkAuthService: Anonym token acquired successfully.");
            callback(true, "");
        } else {
            callback(false, "Отсутствует токен в ответе сервера");
        }
    });
}

void VkAuthService::ValidateAccount() {
    QUrl url(QString(kVkApiBase) + "/method/auth.validateAccount");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    request.setRawHeader("User-Agent", VkDeviceManager::Instance().GetAuthUserAgent().toUtf8());
    request.setRawHeader("Authorization", "Bearer " + m_anonymToken.toUtf8());
    request.setRawHeader("x-vk-android-client", "new");
    request.setRawHeader("x-screen", "nowhere");

    QUrlQuery body;
    body.addQueryItem("login", m_login);
    body.addQueryItem("force_password", "0");
    body.addQueryItem("passkey_supported", "0");
    body.addQueryItem("supported_ways", "callreset,codegen,email,reserve_code,password,push,sms");
    body.addQueryItem("flow_type", "auth_without_password");
    body.addQueryItem("sak_version", "1.112");
    body.addQueryItem("api_id", VkDeviceManager::kClientId);

    QString trustedHash = VkDeviceManager::Instance().GetTrustedHash();
    if (!trustedHash.isEmpty()) {
        body.addQueryItem("accounts_trusted_hashes", trustedHash);
    }

    body.addQueryItem("device_id", VkDeviceManager::Instance().GetDeviceId());
    body.addQueryItem("v", VkDeviceManager::kApiVersionAuth);
    body.addQueryItem("lang", "ru");
    body.addQueryItem("https", "1");

    if (!m_lastCaptchaSid.isEmpty() && !m_lastCaptchaKey.isEmpty()) {
        body.addQueryItem("captcha_sid", m_lastCaptchaSid);
        body.addQueryItem("captcha_key", m_lastCaptchaKey);
    }
    if (!m_lastSuccessToken.isEmpty()) {
        body.addQueryItem("success_token", m_lastSuccessToken);
    }

    QByteArray postData = body.query(QUrl::FullyEncoded).toUtf8();
    postData.replace("+", "%2B");

    QNetworkReply* reply = m_netManager->post(request, postData);
    connect(reply, &QNetworkReply::finished, [this, reply]() {
        reply->deleteLater();
        QByteArray data = reply->readAll();
        QJsonDocument doc = QJsonDocument::fromJson(data);
        QJsonObject root = doc.object();

        if (root.contains("error")) {
            QJsonObject err = root["error"].toObject();
            int errCode = err["error_code"].toInt();

            if (errCode == 14 || err["error_msg"].toString().contains("Captcha")) {
                QString redirectUri = err["redirect_uri"].toString();
                QString captchaImg = err["captcha_img"].toString();
                QString captchaSid = QString::number(err["captcha_sid"].toInteger());
                if (captchaSid == "0" && err["captcha_sid"].isString()) {
                    captchaSid = err["captcha_sid"].toString();
                }

                Logger::Log(LogLevel::WARNING, "VkAuthService: Captcha required! redirectUri=" + redirectUri.toStdString());
                emit CaptchaRequired(redirectUri, captchaImg, captchaSid);
                return;
            }

            emit AuthError("Ошибка проверки аккаунта: " + err["error_msg"].toString());
            return;
        }

        QJsonObject resp = root["response"].toObject();
        m_sid = resp["sid"].toString();
        m_flowName = resp["flow_name"].toString();

        if (m_sid.isEmpty() && m_flowName == "need_registration") {
            emit AuthError("Аккаунт с таким логином не найден в VK.");
            return;
        }

        QJsonObject nextStep = resp["next_step"].toObject();
        m_verificationMethod = nextStep["verification_method"].toString();
        m_needPassword = nextStep["need_password"].toBool();
        QString phoneMask = resp["phone_mask"].toString();

        Logger::Log(LogLevel::INFO, "VkAuthService: ValidateAccount succeeded. sid=" + m_sid.toStdString() +
                                    ", method=" + m_verificationMethod.toStdString() +
                                    ", need_password=" + (m_needPassword ? "true" : "false"));

        // Case 1: Account requires password
        if (m_verificationMethod == "password" || m_needPassword || m_flowName.contains("password")) {
            if (m_savedPassword.isEmpty()) {
                emit PasswordRequired(m_sid);
                return;
            }
            if (!m_verificationMethod.isEmpty() && m_verificationMethod != "password" && m_savedCode.isEmpty()) {
                emit CodeRequired(m_verificationMethod, m_sid, phoneMask);
                return;
            }
            RequestToken();
            return;
        }

        // Case 2: Method is 2FA / push / codegen / sms without password
        if (!m_verificationMethod.isEmpty()) {
            if (m_savedCode.isEmpty()) {
                emit CodeRequired(m_verificationMethod, m_sid, phoneMask);
                return;
            }
            RequestToken();
            return;
        }

        // Fallback: ask for password if nothing specified
        if (m_savedPassword.isEmpty()) {
            emit PasswordRequired(m_sid);
        } else {
            RequestToken();
        }
    });
}

void VkAuthService::SubmitPassword(const QString& password) {
    m_savedPassword = password;
    emit StatusChanged("Пароль принят...");

    // If 2FA method was requested and code not yet entered, ask for code
    if (!m_verificationMethod.isEmpty() && m_verificationMethod != "password" && m_savedCode.isEmpty()) {
        emit CodeRequired(m_verificationMethod, m_sid, "");
        return;
    }

    RequestToken();
}

void VkAuthService::SubmitCode(const QString& code) {
    m_savedCode = code.trimmed();
    emit StatusChanged("Код принят...");

    // If password is required and not yet provided, ask for password
    if (m_needPassword && m_savedPassword.isEmpty()) {
        emit PasswordRequired(m_sid);
        return;
    }

    RequestToken();
}

void VkAuthService::SubmitCaptcha(const QString& captchaSid, const QString& captchaKey, const QString& successToken) {
    m_lastCaptchaSid = captchaSid;
    m_lastCaptchaKey = captchaKey;
    m_lastSuccessToken = successToken;

    emit StatusChanged("Повторная валидация после капчи...");
    ValidateAccount();
}

void VkAuthService::SubmitCaptchaKey(const QString& captchaKey) {
    SubmitCaptcha(m_lastCaptchaSid, captchaKey, "");
}

void VkAuthService::RequestToken() {
    QUrl url(QString(kVkApiBase) + "/oauth/token");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    request.setRawHeader("User-Agent", VkDeviceManager::Instance().GetAuthUserAgent().toUtf8());
    request.setRawHeader("x-vk-android-client", "new");
    request.setRawHeader("x-screen", "nowhere");

    QUrlQuery body;
    body.addQueryItem("scope", "all");
    body.addQueryItem("client_id", VkDeviceManager::kClientId);
    body.addQueryItem("client_secret", VkDeviceManager::kClientSecret);
    body.addQueryItem("username", m_login);
    body.addQueryItem("2fa_supported", "1");
    body.addQueryItem("libverify_support", "1");
    body.addQueryItem("device_trusted_hash_support", "1");
    body.addQueryItem("supported_ways", "push,email");
    body.addQueryItem("sak_version", "1.142");
    body.addQueryItem("v", VkDeviceManager::kApiVersionAuth);
    body.addQueryItem("https", "1");
    body.addQueryItem("api_id", VkDeviceManager::kClientId);
    body.addQueryItem("lang", "ru");
    body.addQueryItem("device_id", VkDeviceManager::Instance().GetDeviceId());
    body.addQueryItem("anonymous_token", m_anonymToken);

    if (!m_flowName.isEmpty()) {
        body.addQueryItem("flow_type", m_flowName);
    }

    // Determine sid to use (validation_sid from need_validation takes priority)
    QString sidToUse = !m_validationSid.isEmpty() ? m_validationSid : m_sid;
    if (!sidToUse.isEmpty()) {
        body.addQueryItem("sid", sidToUse);
    }

    // Set grant_type and credentials
    if (!m_savedPassword.isEmpty()) {
        body.addQueryItem("grant_type", "password");
        body.addQueryItem("password", m_savedPassword);
        if (!m_savedCode.isEmpty()) {
            body.addQueryItem("code", m_savedCode);
        }
    } else {
        if (m_verificationMethod == "sms" || m_verificationMethod == "callreset") {
            body.addQueryItem("grant_type", "phone_confirmation_sid");
        } else {
            body.addQueryItem("grant_type", "without_password");
            body.addQueryItem("password", "");
        }
        if (!m_savedCode.isEmpty()) {
            body.addQueryItem("code", m_savedCode);
        }
    }

    if (!m_lastCaptchaSid.isEmpty() && !m_lastCaptchaKey.isEmpty()) {
        body.addQueryItem("captcha_sid", m_lastCaptchaSid);
        body.addQueryItem("captcha_key", m_lastCaptchaKey);
    }
    if (!m_lastSuccessToken.isEmpty()) {
        body.addQueryItem("success_token", m_lastSuccessToken);
    }

    QByteArray postData = body.query(QUrl::FullyEncoded).toUtf8();
    postData.replace("+", "%2B");

    QNetworkReply* reply = m_netManager->post(request, postData);
    connect(reply, &QNetworkReply::finished, [this, reply]() {
        reply->deleteLater();
        QByteArray data = reply->readAll();
        QJsonDocument doc = QJsonDocument::fromJson(data);
        QJsonObject root = doc.object();

        if (root.contains("error")) {
            QString errStr = root["error"].toString();
            int errCode = root["error_code"].toInt();

            // 1. Captcha
            if (errStr == "need_captcha" || errCode == 14) {
                QString redirectUri = root["redirect_uri"].toString();
                QString captchaImg = root["captcha_img"].toString();
                QString captchaSid = QString::number(root["captcha_sid"].toInteger());
                if (captchaSid == "0" && root["captcha_sid"].isString()) {
                    captchaSid = root["captcha_sid"].toString();
                }
                emit CaptchaRequired(redirectUri, captchaImg, captchaSid);
                return;
            }

            // 2. 2FA Validation Required ("need_validation" or "need_authcheck")
            if (errStr == "need_validation" || errStr == "need_authcheck") {
                m_validationSid = root["validation_sid"].toString();
                if (m_validationSid.isEmpty()) {
                    m_validationSid = root["sid"].toString();
                }
                QString valType = root["validation_type"].toString();
                if (valType.isEmpty()) valType = "2fa";
                QString mask = root["phone_mask"].toString();

                Logger::Log(LogLevel::INFO, "VkAuthService: 2FA required (need_validation), type=" + valType.toStdString());
                emit CodeRequired(valType, m_validationSid, mask);
                return;
            }

            // Clean credentials on final error
            m_savedPassword.clear();
            m_savedCode.clear();

            // 3. Other errors
            QString desc = root["error_description"].toString();
            if (desc.isEmpty() && root.contains("ban_info")) {
                desc = root["ban_info"].toObject()["message"].toString();
            }
            if (desc.isEmpty()) desc = errStr;

            emit AuthError("Ошибка авторизации: " + desc);
            return;
        }

        // Clean credentials on success
        m_savedPassword.clear();
        m_savedCode.clear();

        if (root.contains("access_token")) {
            std::string token = root["access_token"].toString().toStdString();
            int userId = root["user_id"].toInt();

            if (root.contains("trusted_hash")) {
                VkDeviceManager::Instance().SetTrustedHash(root["trusted_hash"].toString());
            }

            Logger::Log(LogLevel::INFO, "VkAuthService: Access token obtained. Exchanging for secret...");
            emit StatusChanged("Получение секретного ключа сессии...");
            ExchangeTokenForSecret(token, userId);
        } else {
            emit AuthError("Неизвестный ответ авторизации от сервера VK.");
        }
    });
}

void VkAuthService::ExchangeTokenForSecret(const std::string& accessToken, int userId) {
    QUrl url(QString(kVkApiBase) + "/method/auth.getExchangeToken");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    request.setRawHeader("User-Agent", VkDeviceManager::Instance().GetAuthUserAgent().toUtf8());
    request.setRawHeader("Authorization", "Bearer " + QByteArray::fromStdString(accessToken));
    request.setRawHeader("x-vk-android-client", "new");
    request.setRawHeader("x-screen", "nowhere");

    QUrlQuery body;
    body.addQueryItem("create_common_token", "1");
    body.addQueryItem("create_tier_tokens", "0");
    body.addQueryItem("api_id", VkDeviceManager::kClientId);
    body.addQueryItem("device_id", VkDeviceManager::Instance().GetDeviceId());
    body.addQueryItem("v", VkDeviceManager::kApiVersionAuth);

    QNetworkReply* reply = m_netManager->post(request, body.query(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, [this, reply, accessToken, userId]() {
        reply->deleteLater();
        QByteArray data = reply->readAll();
        QJsonDocument doc = QJsonDocument::fromJson(data);
        QJsonObject root = doc.object();

        std::string secret = "";
        if (root.contains("response")) {
            QJsonObject resp = root["response"].toObject();
            if (resp.contains("users_exchange_tokens")) {
                QJsonArray tokens = resp["users_exchange_tokens"].toArray();
                if (!tokens.isEmpty()) {
                    secret = tokens[0].toObject()["common_token"].toString().toStdString();
                }
            }
        }

        if (!secret.empty()) {
            Logger::Log(LogLevel::INFO, "VkAuthService: Common token (secret) successfully acquired!");
            emit AuthSuccess(accessToken, secret, userId);
        } else {
            Logger::Log(LogLevel::WARNING, "VkAuthService: Failed to get secret from getExchangeToken.");
            // Fallback: emit success with empty secret (or handle error)
            emit AuthSuccess(accessToken, "", userId);
        }
    });
}

void VkAuthService::RefreshToken(const std::string& secret,
                                std::function<void(bool, const std::string&, const std::string&)> callback) {
    if (secret.empty()) {
        callback(false, "", "Secret is empty");
        return;
    }

    QUrl url(QString(kVkApiBase) + "/method/auth.refreshTokens");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    request.setRawHeader("User-Agent", VkDeviceManager::Instance().GetAuthUserAgent().toUtf8());
    request.setRawHeader("x-vk-android-client", "new");
    request.setRawHeader("x-screen", "nowhere");

    QUrlQuery body;
    body.addQueryItem("client_id", VkDeviceManager::kClientId);
    body.addQueryItem("client_secret", VkDeviceManager::kClientSecret);
    body.addQueryItem("exchange_tokens", QString::fromStdString(secret));
    body.addQueryItem("active_index", "0");
    body.addQueryItem("scope", "all");
    body.addQueryItem("initiator", "expired_token");
    body.addQueryItem("api_id", VkDeviceManager::kClientId);
    body.addQueryItem("v", VkDeviceManager::kApiVersionAuth);

    QNetworkReply* reply = m_netManager->post(request, body.query(QUrl::FullyEncoded).toUtf8());
    connect(reply, &QNetworkReply::finished, [reply, callback]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            callback(false, "", reply->errorString().toStdString());
            return;
        }

        QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
        QJsonObject root = doc.object();
        if (root.contains("response")) {
            QJsonObject resp = root["response"].toObject();
            if (resp.contains("success")) {
                QJsonArray successArr = resp["success"].toArray();
                if (!successArr.isEmpty()) {
                    QJsonObject item = successArr[0].toObject();
                    std::string newToken = item["access_token"].toObject()["token"].toString().toStdString();
                    if (!newToken.empty()) {
                        Logger::Log(LogLevel::INFO, "VkAuthService: Token refreshed successfully via exchange_token!");
                        callback(true, newToken, "");
                        return;
                    }
                }
            }
        }

        std::string err = "Failed to parse refreshed token from response";
        if (root.contains("error")) {
            err = root["error"].toObject()["error_msg"].toString().toStdString();
        }
        callback(false, "", err);
    });
}
```

## File: core/api/vk/VkAuthService.h
```c
#pragma once
#include <QObject>
#include <QString>
#include <QDateTime>
#include <functional>
#include <string>

class QNetworkAccessManager;
class QNetworkReply;

class VkAuthService : public QObject {
    Q_OBJECT
public:
    explicit VkAuthService(QObject* parent = nullptr, QNetworkAccessManager* netManager = nullptr);
    ~VkAuthService() override;

    // Starts the native VK Android login flow for a given phone or email (optional password upfront)
    void StartLogin(const QString& login, const QString& password = "");

    // Provide password when PasswordRequired is emitted
    void SubmitPassword(const QString& password);

    // Provide 2FA / SMS / push verification code when CodeRequired is emitted
    void SubmitCode(const QString& code);

    // Provide captcha response when CaptchaRequired is emitted
    void SubmitCaptcha(const QString& captchaSid, const QString& captchaKey, const QString& successToken = "");
    void SubmitCaptchaKey(const QString& captchaKey);
    QString GetLastCaptchaSid() const { return m_lastCaptchaSid; }

    // Silent token refresh using secret (exchange_token)
    void RefreshToken(const std::string& secret, std::function<void(bool success, const std::string& newToken, const std::string& error)> callback);

signals:
    void CaptchaRequired(const QString& redirectUri, const QString& captchaImg, const QString& captchaSid);
    void PasswordRequired(const QString& sid);
    void CodeRequired(const QString& verificationMethod, const QString& sid, const QString& phoneMask);
    void AuthSuccess(const std::string& accessToken, const std::string& secret, int userId);
    void AuthError(const QString& errorMsg);
    void StatusChanged(const QString& status);

private:
    void FetchAnonymToken(std::function<void(bool, const QString&)> callback);
    void ValidateAccount();
    void RequestToken();
    void ExchangeTokenForSecret(const std::string& accessToken, int userId);

    QNetworkAccessManager* m_netManager = nullptr;
    bool m_ownsNetManager = false;

    QString m_login;
    QString m_savedPassword;
    QString m_savedCode;
    QString m_anonymToken;
    qint64 m_anonymTokenExpiry = 0;
    QString m_sid;
    QString m_validationSid;
    QString m_flowName;
    QString m_verificationMethod;
    bool m_needPassword = false;
    QString m_lastCaptchaSid;
    QString m_lastCaptchaKey;
    QString m_lastSuccessToken;
};
```

## File: core/api/vk/VkClient.cpp
```cpp
#include "VkClient.h"
#include "VkDeviceManager.h"
#include "utils/logger/Logger.h"

#include <QUrl>
#include <QUrlQuery>
#include <QNetworkRequest>
#include <QJsonObject>
#include <QJsonArray>
#include <QCryptographicHash>

VkClient::VkClient(QObject* parent, QNetworkAccessManager* manager) : BaseApiProvider(parent, manager) {
    Logger::Log(LogLevel::INFO, "VkClient created with VK Android API v5.87 specification.");
}

VkClient::~VkClient() {
    Logger::Log(LogLevel::INFO, "VkClient destroyed.");
}

void VkClient::SetSecret(const std::string& secret) {
    m_secret = secret;
    Logger::Log(LogLevel::INFO, "VkClient: Updated session secret for request signing.");
}

bool VkClient::HandleApiError(const QJsonDocument& json, int /*httpStatusCode*/) {
    QJsonObject root = json.object();
    if (root.contains("error")) {
        QJsonObject errObj = root["error"].toObject();
        int errCode = errObj["error_code"].toInt();
        std::string errMsg = errObj["error_msg"].toString().toStdString();

        Logger::Log(LogLevel::ERROR, "VK API Error [" + std::to_string(errCode) + "]: " + errMsg);

        if (errMsg.find("user is blocked") != std::string::npos || errMsg.find("User is deactivated") != std::string::npos) {
            Logger::Log(LogLevel::ERROR, "VK: Account is frozen/blocked by VK anti-fraud: " + errMsg);
            emit UserBlocked("VK", errMsg);
            return true;
        }

        if ((errCode == 5 || errCode == 15 || errCode == 27) && !m_isValidatingToken) {
            emit TokenExpired();
        }
        return true;
    }
    return false;
}

QString VkClient::CalculateSig(const std::string& method, const std::vector<std::pair<QString, QString>>& params) const {
    if (m_secret.empty()) return "";

    QString src = "/method/" + QString::fromStdString(method) + "?";
    for (size_t i = 0; i < params.size(); ++i) {
        if (i > 0) src += "&";
        src += params[i].first + "=" + params[i].second;
    }
    src += QString::fromStdString(m_secret);

    return QString::fromUtf8(QCryptographicHash::hash(src.toUtf8(), QCryptographicHash::Md5).toHex()).toLower();
}

QNetworkRequest VkClient::BuildSignedPostRequest(const std::string& method,
                                                 const std::vector<std::pair<QString, QString>>& params,
                                                 QByteArray& outBody) const {
    QUrl url("https://api.vk.ru/method/" + QString::fromStdString(method));
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    request.setRawHeader("User-Agent", VkDeviceManager::Instance().GetAudioUserAgent().toUtf8());
    request.setRawHeader("x-vk-android-client", "new");
    request.setRawHeader("x-screen", "nowhere");

    QUrlQuery query;
    for (const auto& [k, v] : params) {
        query.addQueryItem(k, v);
    }

    if (!m_secret.empty()) {
        QString sig = CalculateSig(method, params);
        if (!sig.isEmpty()) {
            query.addQueryItem("sig", sig);
        }
    }

    outBody = query.query(QUrl::FullyEncoded).toUtf8();
    return request;
}

void VkClient::ValidateToken(std::function<void(bool)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false);
        return;
    }

    m_isValidatingToken = true;

    std::vector<std::pair<QString, QString>> params = {
        {"access_token", QString::fromStdString(m_accessToken)},
        {"v", QString::fromStdString(m_apiVersion)},
        {"fields", "deactivated"},
        {"lang", "ru"},
        {"https", "1"}
    };

    QByteArray body;
    QNetworkRequest request = BuildSignedPostRequest("users.get", params, body);

    SendJsonRequest(request, [this, callback](const QJsonDocument& json) {
        m_isValidatingToken = false;
        QJsonArray users = json.object()["response"].toArray();
        if (!users.isEmpty()) {
            QJsonObject u = users[0].toObject();
            if (u.contains("deactivated")) {
                std::string status = u["deactivated"].toString().toStdString();
                Logger::Log(LogLevel::ERROR, "VK: Account is deactivated/frozen: " + status);
                emit UserBlocked("VK", "User account is " + status);
                if (callback) callback(false);
                return;
            }
        }
        Logger::Log(LogLevel::INFO, "VkClient: Token validated successfully.");
        if (callback) callback(true);
    }, [this, callback](const std::string&) {
        m_isValidatingToken = false;
        if (callback) callback(false);
    }, body);
}

void VkClient::CancelFetchTrackUrl() {
    if (m_currentFetchReply) {
        m_currentFetchReply->disconnect();
        m_currentFetchReply->abort();
        m_currentFetchReply->deleteLater();
        m_currentFetchReply = nullptr;
    }
}

void VkClient::FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool)> callback) {
    CancelFetchTrackUrl();

    std::vector<std::pair<QString, QString>> params = {
        {"audios", QString::fromStdString(trackId)},
        {"access_token", QString::fromStdString(m_accessToken)},
        {"v", QString::fromStdString(m_apiVersion)},
        {"lang", "ru"},
        {"https", "1"}
    };

    QByteArray body;
    QNetworkRequest request = BuildSignedPostRequest("audio.getById", params, body);
    request.setTransferTimeout(5000);

    m_currentFetchReply = SendJsonRequest(request, [this, trackId, callback](const QJsonDocument& json) {
        m_currentFetchReply = nullptr;
        std::string freshUrl = "";
        QJsonArray responseArray = json.object()["response"].toArray();
        if (!responseArray.isEmpty()) {
            freshUrl = responseArray[0].toObject()["url"].toString().toStdString();
        }

        // Check if URL is invalid/empty or points to unavailable audio stub
        if (freshUrl.empty() || freshUrl.find("audio_api_unavailable.mp3") != std::string::npos) {
            Logger::Log(LogLevel::WARNING, "VkClient: audio.getById returned empty/unavailable URL, attempting execute fallback...");
            
            // Execute fallback: return API.audio.getById({"audios":"..."})[0].url;
            std::vector<std::pair<QString, QString>> execParams = {
                {"code", QString("return API.audio.getById({\"audios\":\"%1\"})[0].url;").arg(QString::fromStdString(trackId))},
                {"access_token", QString::fromStdString(m_accessToken)},
                {"v", QString::fromStdString(m_apiVersion)},
                {"lang", "ru"},
                {"https", "1"}
            };
            QByteArray execBody;
            QNetworkRequest execReq = BuildSignedPostRequest("execute", execParams, execBody);
            execReq.setTransferTimeout(5000);

            m_currentFetchReply = SendJsonRequest(execReq, [this, callback](const QJsonDocument& execJson) {
                m_currentFetchReply = nullptr;
                std::string fallbackUrl = execJson.object()["response"].toString().toStdString();
                if (callback) callback(fallbackUrl, false);
            }, [this, callback](const std::string&) {
                m_currentFetchReply = nullptr;
                if (callback) callback("", true);
            }, execBody);
            return;
        }

        if (callback) callback(freshUrl, false);
    }, [this, callback](const std::string&) {
        m_currentFetchReply = nullptr;
        if (callback) callback("", true);
    }, body);
}

std::vector<Track> VkClient::ParseVkTracks(const QJsonArray& items) {
    std::vector<Track> tracks;
    tracks.reserve(items.size());

    for (const QJsonValue& val : items) {
        QJsonObject trackJson = val.toObject();
        Track track;

        int owner_id = trackJson["owner_id"].toInt();
        int audio_id = trackJson["id"].toInt();

        track.id = std::to_string(owner_id) + "_" + std::to_string(audio_id);

        track.source = "VK";
        track.ownerId = std::to_string(owner_id);
        track.artist = trackJson["artist"].toString().toStdString();
        track.title = trackJson["title"].toString().toStdString();
        track.url = trackJson["url"].toString().toStdString();
        track.duration = trackJson["duration"].toInt();
        track.coverUrl = "";
        track.lyrics_id = trackJson.contains("lyrics_id") ? std::to_string(trackJson["lyrics_id"].toInt()) : "";
        track.lyrics = "";

        if (trackJson.contains("album") && trackJson["album"].isObject()) {
            QJsonObject album = trackJson["album"].toObject();
            if (album.contains("thumb") && album["thumb"].isObject()) {
                QJsonObject thumb = album["thumb"].toObject();
                // Полноразмерная качественная обложка для карточки Now Playing
                QStringList highQualityKeys = {"photo_1200", "photo_600", "photo_300"};
                for (const QString& key : highQualityKeys) {
                    if (thumb.contains(key)) {
                        track.coverUrl = thumb[key].toString().toStdString();
                        break;
                    }
                }
                // Легковесная миниатюра для списков треков (10-15 КБ)
                QStringList thumbQualityKeys = {"photo_135", "photo_68", "photo_300"};
                for (const QString& key : thumbQualityKeys) {
                    if (thumb.contains(key)) {
                        track.thumbnailUrl = thumb[key].toString().toStdString();
                        break;
                    }
                }
                if (track.coverUrl.empty()) track.coverUrl = track.thumbnailUrl;
                if (track.thumbnailUrl.empty()) track.thumbnailUrl = track.coverUrl;
            }
        }

        if (audio_id != 0) tracks.push_back(std::move(track));
    }
    return tracks;
}

void VkClient::FetchAllUserAudio(int offset, int count) {
    std::vector<std::pair<QString, QString>> params = {
        {"access_token", QString::fromStdString(m_accessToken)},
        {"v", QString::fromStdString(m_apiVersion)},
        {"offset", QString::number(offset)},
        {"count", QString::number(count)},
        {"lang", "ru"},
        {"https", "1"}
    };

    QByteArray body;
    QNetworkRequest request = BuildSignedPostRequest("audio.get", params, body);

    SendJsonRequest(request, [this, offset, count](const QJsonDocument& json) {
        QJsonArray items = json.object()["response"].toObject()["items"].toArray();
        std::vector<Track> chunkTracks = ParseVkTracks(items);

        if (!chunkTracks.empty()) emit AudioFetched(chunkTracks);

        if (items.size() == count) FetchAllUserAudio(offset + count, count);
        else emit FinishedFetching();

    }, [this](const std::string&) {
        emit FinishedFetching();
    }, body);
}

void VkClient::SearchAudio(const std::string& query, int count, int offset,
                           std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback({}, "VK access token is empty");
        return;
    }

    std::vector<std::pair<QString, QString>> params = {
        {"access_token", QString::fromStdString(m_accessToken)},
        {"v", QString::fromStdString(m_apiVersion)},
        {"q", QString::fromStdString(query)},
        {"count", QString::number(count)},
        {"offset", QString::number(offset)},
        {"auto_complete", "1"},
        {"sort", "2"},
        {"lang", "ru"},
        {"https", "1"}
    };

    QByteArray body;
    QNetworkRequest request = BuildSignedPostRequest("audio.search", params, body);
    request.setTransferTimeout(8000);

    SendJsonRequest(request, [callback](const QJsonDocument& json) {
        QJsonArray items = json.object()["response"].toObject()["items"].toArray();
        std::vector<Track> tracks = ParseVkTracks(items);
        if (callback) callback(tracks, "");
    }, [callback](const std::string& err) {
        if (callback) callback({}, err);
    }, body);
}

void VkClient::AddTrackToFavorites(const std::string& trackId, const std::string& ownerId,
                                   std::function<void(bool, const std::string&)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, "VK access token is empty");
        return;
    }

    std::string cleanAudioId = trackId;
    std::string cleanOwnerId = ownerId;
    auto underscorePos = cleanAudioId.find('_');
    if (underscorePos != std::string::npos) {
        if (cleanOwnerId.empty()) {
            cleanOwnerId = cleanAudioId.substr(0, underscorePos);
        }
        cleanAudioId = cleanAudioId.substr(underscorePos + 1);
        auto secondUnderscore = cleanAudioId.find('_');
        if (secondUnderscore != std::string::npos) {
            cleanAudioId = cleanAudioId.substr(0, secondUnderscore);
        }
    }
    if (cleanOwnerId.empty()) {
        cleanOwnerId = m_userId;
    }

    std::vector<std::pair<QString, QString>> params = {
        {"audio_id", QString::fromStdString(cleanAudioId)},
        {"owner_id", QString::fromStdString(cleanOwnerId)},
        {"access_token", QString::fromStdString(m_accessToken)},
        {"v", QString::fromStdString(m_apiVersion)},
        {"lang", "ru"},
        {"https", "1"}
    };

    QByteArray body;
    QNetworkRequest request = BuildSignedPostRequest("audio.add", params, body);

    SendJsonRequest(request, [callback](const QJsonDocument& json) {
        QJsonObject root = json.object();
        if (root.contains("error")) {
            std::string errMsg = root["error"].toObject()["error_msg"].toString().toStdString();
            if (callback) callback(false, errMsg);
        } else {
            if (callback) callback(true, "");
        }
    }, [callback](const std::string& err) {
        if (callback) callback(false, err);
    }, body);
}

void VkClient::RemoveTrackFromFavorites(const std::string& trackId, const std::string& ownerId,
                                        std::function<void(bool, const std::string&)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, "VK access token is empty");
        return;
    }

    std::string cleanAudioId = trackId;
    std::string cleanOwnerId = ownerId;
    auto underscorePos = cleanAudioId.find('_');
    if (underscorePos != std::string::npos) {
        if (cleanOwnerId.empty()) {
            cleanOwnerId = cleanAudioId.substr(0, underscorePos);
        }
        cleanAudioId = cleanAudioId.substr(underscorePos + 1);
        auto secondUnderscore = cleanAudioId.find('_');
        if (secondUnderscore != std::string::npos) {
            cleanAudioId = cleanAudioId.substr(0, secondUnderscore);
        }
    }
    if (cleanOwnerId.empty()) {
        cleanOwnerId = m_userId;
    }

    std::vector<std::pair<QString, QString>> params = {
        {"audio_id", QString::fromStdString(cleanAudioId)},
        {"owner_id", QString::fromStdString(cleanOwnerId)},
        {"access_token", QString::fromStdString(m_accessToken)},
        {"v", QString::fromStdString(m_apiVersion)},
        {"lang", "ru"},
        {"https", "1"}
    };

    QByteArray body;
    QNetworkRequest request = BuildSignedPostRequest("audio.delete", params, body);

    SendJsonRequest(request, [callback](const QJsonDocument& json) {
        QJsonObject root = json.object();
        if (root.contains("error")) {
            std::string errMsg = root["error"].toObject()["error_msg"].toString().toStdString();
            if (callback) callback(false, errMsg);
        } else {
            if (callback) callback(true, "");
        }
    }, [callback](const std::string& err) {
        if (callback) callback(false, err);
    }, body);
}
```

## File: core/api/vk/VkClient.h
```c
#pragma once
#include "core/api/BaseApiProvider.h"
#include <QPointer>
#include <vector>
#include <utility>

class VkClient : public BaseApiProvider {
    Q_OBJECT
public:
    explicit VkClient(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~VkClient() override;

    void SetSecret(const std::string& secret);
    [[nodiscard]] std::string GetSecret() const { return m_secret; }

    void SetUserId(const std::string& userId) { m_userId = userId; }
    [[nodiscard]] std::string GetUserId() const { return m_userId; }

    void ValidateToken(std::function<void(bool isValid)> callback);
    void FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool isNetworkError)> callback) override;
    void CancelFetchTrackUrl() override;
    void FetchAllUserAudio(int offset = 0, int count = 200) override;

    void SearchAudio(const std::string& query, int count, int offset,
                     std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) override;
    void AddTrackToFavorites(const std::string& trackId, const std::string& ownerId,
                             std::function<void(bool success, const std::string& error)> callback) override;
    void RemoveTrackFromFavorites(const std::string& trackId, const std::string& ownerId,
                                  std::function<void(bool success, const std::string& error)> callback) override;

    static std::vector<Track> ParseVkTracks(const QJsonArray& items);

    // Calculates MD5 signature for VK Android API requests: md5("/method/" + method + "?" + RAW_PARAMS + secret)
    QString CalculateSig(const std::string& method, const std::vector<std::pair<QString, QString>>& params) const;

    // Builds a standard signed POST request targeting https://api.vk.ru/method/{method}
    QNetworkRequest BuildSignedPostRequest(const std::string& method,
                                           const std::vector<std::pair<QString, QString>>& params,
                                           QByteArray& outBody) const;

protected:
    bool HandleApiError(const QJsonDocument& json, int httpStatusCode) override;

private:
    std::string m_secret;
    std::string m_userId;
    std::string m_apiVersion = "5.87";
    bool m_isValidatingToken = false;
    QPointer<QNetworkReply> m_currentFetchReply = nullptr;
};
```

## File: core/api/vk/VkDeviceManager.cpp
```cpp
#include "VkDeviceManager.h"
#include "utils/path/PathManager.h"
#include "utils/logger/Logger.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <QRandomGenerator>

VkDeviceManager& VkDeviceManager::Instance() {
    static VkDeviceManager instance;
    return instance;
}

VkDeviceManager::VkDeviceManager() {
    m_configFilePath = PathManager::GetAppDataDir() + "/vk_device_profile.json";
    LoadOrGenerate();
}

QString VkDeviceManager::GetDeviceId() {
    if (m_deviceId.isEmpty()) {
        LoadOrGenerate();
    }
    return m_deviceId;
}

QString VkDeviceManager::GetAuthUserAgent() const {
    return "VKAndroidApp/8.183-54468 (Android 14; SDK 34; arm64-v8a; Google; Pixel 7; ru; 2400x1080)";
}

QString VkDeviceManager::GetAudioUserAgent() const {
    return "VKAndroidApp/8.96-22758 (Android 14; SDK 34; arm64-v8a; Google; Pixel 7; ru; 2400x1080)";
}

QString VkDeviceManager::GetGeneralUserAgent() const {
    return "VKAndroidApp/8.108-26257 (Android 14; SDK 34; arm64-v8a; Google; Pixel 7; ru; 2400x1080)";
}

QString VkDeviceManager::GetTrustedHash() const {
    return m_trustedHash;
}

void VkDeviceManager::SetTrustedHash(const QString& hash) {
    if (m_trustedHash != hash) {
        m_trustedHash = hash;
        Save();
        Logger::Log(LogLevel::INFO, "VkDeviceManager: Updated and saved trusted_hash.");
    }
}

void VkDeviceManager::LoadOrGenerate() {
    QFile file(m_configFilePath);
    if (file.exists() && file.open(QIODevice::ReadOnly)) {
        QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
        file.close();
        if (doc.isObject()) {
            QJsonObject obj = doc.object();
            m_deviceId = obj["device_id"].toString();
            m_trustedHash = obj["trusted_hash"].toString();
            if (!m_deviceId.isEmpty()) {
                Logger::Log(LogLevel::INFO, "VkDeviceManager: Loaded existing device_id: " + m_deviceId.toStdString());
                return;
            }
        }
    }

    // Generate compliant device_id: "%016llx:%s"
    quint64 random64 = QRandomGenerator::global()->generate64();
    QString hexPrefix = QString("%1").arg(random64, 16, 16, QChar('0'));
    QString uuidPart = QUuid::createUuid().toString(QUuid::WithoutBraces).remove('-');

    m_deviceId = hexPrefix + ":" + uuidPart;
    Logger::Log(LogLevel::INFO, "VkDeviceManager: Generated new compliant device_id: " + m_deviceId.toStdString());
    Save();
}

void VkDeviceManager::Save() {
    QJsonObject obj;
    obj["device_id"] = m_deviceId;
    obj["trusted_hash"] = m_trustedHash;

    QFile file(m_configFilePath);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(obj).toJson(QJsonDocument::Indented));
        file.close();
    } else {
        Logger::Log(LogLevel::ERROR, "VkDeviceManager: Failed to write config to " + m_configFilePath.toStdString());
    }
}
```

## File: core/api/vk/VkDeviceManager.h
```c
#pragma once
#include <QString>
#include <string>

class VkDeviceManager {
public:
    static VkDeviceManager& Instance();

    // Returns a persistent, unique device_id formatted as "%016llx:%s"
    QString GetDeviceId();

    // User-Agent strings tailored to specific VK API operations
    QString GetAuthUserAgent() const;
    QString GetAudioUserAgent() const;
    QString GetGeneralUserAgent() const;

    // Trusted hash for skipping 2FA on known devices
    QString GetTrustedHash() const;
    void SetTrustedHash(const QString& hash);

    // Common client constants
    static constexpr const char* kClientId = "2274003";
    static constexpr const char* kClientSecret = "hHbZxrka2uZ6jB1inYsH";
    static constexpr const char* kApiVersionAuth = "5.272";
    static constexpr const char* kApiVersionAudio = "5.87";
    static constexpr const char* kApiVersionCatalog = "5.129";

private:
    VkDeviceManager();
    void LoadOrGenerate();
    void Save();

    QString m_deviceId;
    QString m_trustedHash;
    QString m_configFilePath;
};
```

## File: core/api/yandex/YandexClient.cpp
```cpp
#include "YandexClient.h"
#include "utils/logger/Logger.h"
#include <QUrl>
#include <QUrlQuery>
#include <QNetworkRequest>
#include <QJsonObject>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QXmlStreamReader>

YandexClient::YandexClient(QObject* parent, QNetworkAccessManager* manager) : BaseApiProvider(parent, manager) {
    Logger::Log(LogLevel::INFO, "YandexClient created.");
}
YandexClient::~YandexClient() {
    Logger::Log(LogLevel::INFO, "YandexClient destroyed.");
}

bool YandexClient::HandleApiError(const QJsonDocument& json, int httpStatusCode) {
    QJsonObject root = json.object();
    if (root.contains("error")) {
        std::string errMsg = root["error"].isString() ? root["error"].toString().toStdString() : "Unknown Error";
        if (root["error"].isObject()) errMsg = root["error"].toObject()["message"].toString().toStdString();
        Logger::Log(LogLevel::ERROR, "Yandex API Error [" + std::to_string(httpStatusCode) + "]: " + errMsg);
        return true;
    }
    return false;
}

void YandexClient::SetUserId(const std::string& uid) {
    m_userId = uid;
}

std::string YandexClient::GetUserId() const {
    return m_userId;
}

void YandexClient::FetchAllUserAudio(int offset, int count) {
    if (m_accessToken.empty()) { emit FinishedFetching(); return; }
    if (m_userId.empty()) {
        Logger::Log(LogLevel::INFO, "Yandex: No cached User ID found. Fetching via account status...");
        FetchUserId();
    } else {
        Logger::Log(LogLevel::INFO, "Yandex: Using cached User ID (" + m_userId + "). Skipping account status request.");
        FetchLikesIds();
    }
}

void YandexClient::EnsureUserId(std::function<void(bool)> callback) {
    if (!m_userId.empty()) {
        callback(true);
        return;
    }
    if (m_accessToken.empty()) {
        callback(false);
        return;
    }
    QUrl url("https://api.music.yandex.net/account/status");
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");

    SendJsonRequest(request, [this, callback](const QJsonDocument& json) {
        QJsonValue uidVal = json.object()["result"].toObject()["account"].toObject()["uid"];
        if (uidVal.isDouble()) {
            m_userId = QString::number(static_cast<qint64>(uidVal.toDouble())).toStdString();
        } else if (uidVal.isString()) {
            m_userId = uidVal.toString().toStdString();
        } else {
            m_userId = std::to_string(uidVal.toInt());
        }
        Logger::Log(LogLevel::INFO, "Yandex: Successfully got User ID: " + m_userId);
        emit UserIdFetched(m_userId);
        callback(!m_userId.empty());
    }, [callback](const std::string&) {
        callback(false);
    });
}

void YandexClient::FetchUserId() {
    EnsureUserId([this](bool ok) {
        if (ok) {
            FetchLikesIds();
        } else {
            emit ApiError("Failed to fetch Yandex status");
            emit FinishedFetching();
        }
    });
}

void YandexClient::FetchLikesIds() {
    QUrl url(QString("https://api.music.yandex.net/users/%1/likes/tracks").arg(QString::fromStdString(m_userId)));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");

    SendJsonRequest(request, [this](const QJsonDocument& json) {
        QJsonArray tracksArray = json.object()["result"].toObject()["library"].toObject()["tracks"].toArray();
        if (tracksArray.isEmpty()) {
            emit FinishedFetching();
            return;
        }

        const int chunkSize = 200;
        int totalTracks = tracksArray.size();
        int numChunks = (totalTracks + chunkSize - 1) / chunkSize;
        auto pendingChunks = std::make_shared<int>(numChunks);

        for (int i = 0; i < totalTracks; i += chunkSize) {
            QStringList chunkIds;
            int limit = std::min(i + chunkSize, totalTracks);
            for (int j = i; j < limit; ++j) {
                QJsonValue idVal = tracksArray[j].toObject()["id"];
                chunkIds.append(idVal.isString() ? idVal.toString() : QString::number(idVal.toInt()));
            }
            if (!chunkIds.isEmpty()) {
                FetchTracksMetadata(chunkIds, [this, pendingChunks]() {
                    (*pendingChunks)--;
                    if (*pendingChunks <= 0) {
                        emit FinishedFetching();
                    }
                });
            } else {
                (*pendingChunks)--;
                if (*pendingChunks <= 0) {
                    emit FinishedFetching();
                }
            }
        }
    }, [this](const std::string& err) {
        Logger::Log(LogLevel::WARNING, "Yandex: FetchLikesIds failed: " + err + ". Clearing cached UID.");
        m_userId.clear();
        emit FinishedFetching();
    });
}

std::vector<Track> YandexClient::ParseYandexTracks(const QJsonArray& items) {
    std::vector<Track> chunkTracks;
    chunkTracks.reserve(items.size());

    for (const QJsonValue& val : items) {
        QJsonObject trackObj = val.toObject();
        Track track;
        QJsonValue idVal = trackObj["id"];
        track.id = idVal.isString() ? idVal.toString().toStdString() : std::to_string(idVal.toInt());
        track.source = "Yandex";
        track.title = trackObj["title"].toString().toStdString();
        track.duration = trackObj["durationMs"].toInt() / 1000;
        if (trackObj.contains("artists") && trackObj["artists"].isArray()) {
            QJsonArray artistsArray = trackObj["artists"].toArray();
            QString artistName;
            for (int i = 0; i < artistsArray.size(); ++i) {
                if (i > 0) artistName += ", ";
                artistName += artistsArray[i].toObject()["name"].toString();
            }
            track.artist = artistName.toStdString();
        }
        QString coverUri = trackObj["coverUri"].toString();
        if (!coverUri.isEmpty()) {
            QString thumbUri = coverUri;
            thumbUri.replace("%%", "200x200");
            track.thumbnailUrl = "https://" + thumbUri.toStdString();

            QString fullUri = coverUri;
            fullUri.replace("%%", "600x600");
            track.coverUrl = "https://" + fullUri.toStdString();
        }
        if (!track.id.empty() && !track.title.empty()) chunkTracks.push_back(std::move(track));
    }
    return chunkTracks;
}

void YandexClient::FetchTracksMetadata(const QStringList& trackIds, std::function<void()> onComplete) {
    QUrl url("https://api.music.yandex.net/tracks");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");

    QByteArray postData = "track-ids=" + trackIds.join(",").toUtf8();

    SendJsonRequest(request, [this, onComplete](const QJsonDocument& json) {
        QJsonArray items = json.object()["result"].toArray();
        std::vector<Track> chunkTracks = ParseYandexTracks(items);
        if (!chunkTracks.empty()) emit AudioFetched(chunkTracks);
        if (onComplete) onComplete();
    }, [onComplete](const std::string& err) {
        Logger::Log(LogLevel::WARNING, "Yandex: FetchTracksMetadata failed: " + err);
        if (onComplete) onComplete();
    }, postData);
}

void YandexClient::SearchAudio(const std::string& query, int count, int offset,
                               std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (query.empty()) {
        if (callback) callback({}, "");
        return;
    }

    int startPage = offset / 20;
    int numPages = (count > 20) ? std::clamp((count + 19) / 20, 1, 3) : 1;

    auto pagesData = std::make_shared<std::vector<std::vector<Track>>>(numPages);
    auto remainingPages = std::make_shared<int>(numPages);
    auto hasCalledBack = std::make_shared<bool>(false);
    auto lastError = std::make_shared<std::string>();

    for (int p = 0; p < numPages; ++p) {
        int pageIndex = startPage + p;
        QUrl url("https://api.music.yandex.net/search");
        QUrlQuery q;
        q.addQueryItem("text", QString::fromStdString(query));
        q.addQueryItem("type", "track");
        q.addQueryItem("page", QString::number(pageIndex));
        q.addQueryItem("nocorrect", "false");
        url.setQuery(q);

        QNetworkRequest request(url);
        if (!m_accessToken.empty()) {
            request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        }
        request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");
        request.setTransferTimeout(8000);

        SendJsonRequest(request, [p, pagesData, remainingPages, hasCalledBack, callback](const QJsonDocument& json) {
            if (*hasCalledBack) return;
            QJsonObject root = json.object();
            QJsonObject resultObj = root["result"].toObject();
            QJsonObject tracksObj = resultObj["tracks"].toObject();
            QJsonArray results = tracksObj["results"].toArray();

            (*pagesData)[p] = ParseYandexTracks(results);
            (*remainingPages)--;
            if (*remainingPages == 0) {
                *hasCalledBack = true;
                std::vector<Track> merged;
                for (auto& pageList : *pagesData) {
                    merged.insert(merged.end(), std::make_move_iterator(pageList.begin()), std::make_move_iterator(pageList.end()));
                }
                if (callback) callback(merged, "");
            }
        }, [lastError, remainingPages, hasCalledBack, pagesData, callback](const std::string& err) {
            if (*hasCalledBack) return;
            *lastError = err;
            (*remainingPages)--;
            if (*remainingPages == 0) {
                *hasCalledBack = true;
                std::vector<Track> merged;
                for (auto& pageList : *pagesData) {
                    merged.insert(merged.end(), std::make_move_iterator(pageList.begin()), std::make_move_iterator(pageList.end()));
                }
                if (!merged.empty()) {
                    if (callback) callback(merged, "");
                } else {
                    if (callback) callback({}, *lastError);
                }
            }
        });
    }
}

void YandexClient::AddTrackToFavorites(const std::string& trackId, const std::string& /*ownerId*/,
                                     std::function<void(bool success, const std::string& error)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, "Yandex access token is empty");
        return;
    }

    EnsureUserId([this, trackId, callback](bool ok) {
        if (!ok || m_userId.empty()) {
            if (callback) callback(false, "Failed to resolve Yandex User ID");
            return;
        }

        QUrl url(QString("https://api.music.yandex.net/users/%1/likes/tracks/add-multiple").arg(QString::fromStdString(m_userId)));
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
        request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");

        QByteArray postData = "track-ids=" + QByteArray::fromStdString(trackId);

        SendJsonRequest(request, [callback](const QJsonDocument& json) {
            if (json.object().contains("result")) {
                if (callback) callback(true, "");
            } else {
                std::string err = json.object().contains("error") ? json.object()["error"].toString().toStdString() : "Error adding like";
                if (callback) callback(false, err);
            }
        }, [callback](const std::string& err) {
            if (callback) callback(false, err);
        }, postData);
    });
}

void YandexClient::RemoveTrackFromFavorites(const std::string& trackId, const std::string& /*ownerId*/,
                                          std::function<void(bool success, const std::string& error)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, "Yandex access token is empty");
        return;
    }

    EnsureUserId([this, trackId, callback](bool ok) {
        if (!ok || m_userId.empty()) {
            if (callback) callback(false, "Failed to resolve Yandex User ID");
            return;
        }

        QUrl url(QString("https://api.music.yandex.net/users/%1/likes/tracks/remove").arg(QString::fromStdString(m_userId)));
        QNetworkRequest request(url);
        request.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
        request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");

        QByteArray postData = "track-ids=" + QByteArray::fromStdString(trackId);

        SendJsonRequest(request, [callback](const QJsonDocument& json) {
            if (json.object().contains("result")) {
                if (callback) callback(true, "");
            } else {
                std::string err = json.object().contains("error") ? json.object()["error"].toString().toStdString() : "Error removing like";
                if (callback) callback(false, err);
            }
        }, [callback](const std::string& err) {
            if (callback) callback(false, err);
        }, postData);
    });
}

void YandexClient::CancelFetchTrackUrl() {
    if (m_currentFetchReply) {
        m_currentFetchReply->disconnect();
        m_currentFetchReply->abort();
        m_currentFetchReply->deleteLater();
        m_currentFetchReply = nullptr;
    }
}

void YandexClient::FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool)> callback) {
    CancelFetchTrackUrl();

    QUrl url(QString("https://api.music.yandex.net/tracks/%1/download-info").arg(QString::fromStdString(trackId)));
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));

    m_currentFetchReply = SendJsonRequest(request, [this, callback](const QJsonDocument& json) {
        m_currentFetchReply = nullptr;
        QJsonArray result = json.object()["result"].toArray();
        QString downloadInfoUrl;
        for (const QJsonValue& val : result) {
            if (val.toObject()["codec"].toString() == "mp3") {
                downloadInfoUrl = val.toObject()["downloadInfoUrl"].toString();
                break;
            }
        }
        if (downloadInfoUrl.isEmpty()) { callback("", false); return; }

        QNetworkRequest xmlRequest((QUrl(downloadInfoUrl)));
        xmlRequest.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        QNetworkReply* xmlReply = m_manager->get(xmlRequest);
        m_currentFetchReply = xmlReply;

        connect(xmlReply, &QNetworkReply::finished, this, [this, xmlReply, callback]() {
            if (m_currentFetchReply == xmlReply) {
                m_currentFetchReply = nullptr;
            }
            if (xmlReply->error() != QNetworkReply::NoError) { callback("", true); xmlReply->deleteLater(); return; }
            QString host, path, ts, s;
            QXmlStreamReader xml(xmlReply->readAll());
            while (!xml.atEnd() && !xml.hasError()) {
                QXmlStreamReader::TokenType token = xml.readNext();
                if (token == QXmlStreamReader::StartElement) {
                    if (xml.name() == QString("host")) host = xml.readElementText();
                    else if (xml.name() == QString("path")) path = xml.readElementText();
                    else if (xml.name() == QString("ts")) ts = xml.readElementText();
                    else if (xml.name() == QString("s")) s = xml.readElementText();
                }
            }
            xmlReply->deleteLater();
            if (host.isEmpty() || path.isEmpty() || ts.isEmpty() || s.isEmpty()) { callback("", false); return; }

            QString signData = "XGRlBW9FXlekgbPrRHuAle" + path.mid(1) + s;
            QByteArray hash = QCryptographicHash::hash(signData.toUtf8(), QCryptographicHash::Md5);
            callback(("https://" + host + "/get-mp3/" + hash.toHex() + "/" + ts + path).toStdString(), false);
        });
    }, [this, callback](const std::string&) {
        m_currentFetchReply = nullptr;
        callback("", true);
    });
}
```

## File: core/api/yandex/YandexClient.h
```c
#pragma once
#include "core/api/BaseApiProvider.h"
#include <QPointer>
#include <QString>
#include <string>

class YandexClient : public BaseApiProvider {
    Q_OBJECT
public:
    explicit YandexClient(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~YandexClient() override;

    void FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool)> callback) override;
    void CancelFetchTrackUrl() override;
    void FetchAllUserAudio(int offset = 0, int count = 200) override;

    void SearchAudio(const std::string& query, int count, int offset,
                     std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) override;
    void AddTrackToFavorites(const std::string& trackId, const std::string& ownerId,
                             std::function<void(bool success, const std::string& error)> callback) override;
    void RemoveTrackFromFavorites(const std::string& trackId, const std::string& ownerId,
                                  std::function<void(bool success, const std::string& error)> callback) override;

    static std::vector<Track> ParseYandexTracks(const QJsonArray& items);

    void SetUserId(const std::string& uid);
    std::string GetUserId() const;

signals:
    void UserIdFetched(const std::string& uid);

protected:
    bool HandleApiError(const QJsonDocument& json, int httpStatusCode) override;

private:
    void EnsureUserId(std::function<void(bool ok)> callback);
    void FetchUserId();
    void FetchLikesIds();
    void FetchTracksMetadata(const QStringList& trackIds, std::function<void()> onComplete = nullptr);

    std::string m_userId;
    QPointer<QNetworkReply> m_currentFetchReply = nullptr;
};
```

## File: core/api/youtube/YouTubeClient.cpp
```cpp
#include "YouTubeClient.h"
#include "YouTubePoTokenGenerator.h"
#include "YouTubeExtractor.h"
#include "utils/logger/Logger.h"

#include <QUrl>
#include <QUrlQuery>
#include <QNetworkRequest>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QDateTime>
#include <QRegularExpression>
#include <QSet>

YouTubeClient::YouTubeClient(QObject* parent, QNetworkAccessManager* manager)
    : BaseApiProvider(parent, manager) {
    Logger::Log(LogLevel::INFO, "YouTubeClient: Initializing Headless Qt6 Engine (PoTokenGenerator + YouTubeExtractor)...");
    m_tokenGenerator = std::make_unique<YouTubePoTokenGenerator>(this);
    m_extractor = std::make_unique<YouTubeExtractor>(m_manager, m_tokenGenerator.get(), this);
}

YouTubeClient::~YouTubeClient() {
    Logger::Log(LogLevel::INFO, "YouTubeClient: Destroyed.");
}

bool YouTubeClient::HandleApiError(const QJsonDocument& json, int httpStatusCode) {
    if (httpStatusCode == 401 || httpStatusCode == 403) {
        Logger::Log(LogLevel::WARNING, "YouTubeClient: HTTP " + std::to_string(httpStatusCode) + " - Session expired or forbidden.");
        emit TokenExpired();
        return true;
    }

    QJsonObject root = json.object();
    if (root.contains("error")) {
        QString errMsg = root["error"].isObject()
                             ? root["error"].toObject()["message"].toString()
                             : root["error"].toString();
        Logger::Log(LogLevel::ERROR, "YouTubeClient: API Error [" + std::to_string(httpStatusCode) + "]: " + errMsg.toStdString());
        return true;
    }

    return false;
}

void YouTubeClient::CancelFetchTrackUrl() {
    if (m_extractor) {
        m_extractor->cancelExtraction();
    }
}

void YouTubeClient::FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool)> callback) {
    Logger::Log(LogLevel::INFO, "YouTubeClient: FetchTrackUrl called for trackId=" + trackId);
    QString qTrackId = QString::fromStdString(trackId);

    m_extractor->extractAudioUrl(qTrackId, [callback, trackId](const QString& streamUrl, bool isError) {
        if (isError || streamUrl.isEmpty()) {
            Logger::Log(LogLevel::ERROR, "YouTubeClient: Extraction failed for track: " + trackId);
            callback("", true);
        } else {
            Logger::Log(LogLevel::INFO, "YouTubeClient: Extraction succeeded for track: " + trackId);
            callback(streamUrl.toStdString(), false);
        }
    });
}

void YouTubeClient::FetchAllUserAudio(int offset, int count) {
    if (m_accessToken.empty()) {
        Logger::Log(LogLevel::WARNING, "YouTubeClient: No access token/cookies found. Prompting user for authentication...");
        emit TokenExpired();
        return;
    }

    if (offset == 0) {
        m_totalFetched = 0;
        m_continuationToken.clear();
        FetchLikedMusic(0, count, "");
    } else if (!m_continuationToken.isEmpty()) {
        FetchLikedMusic(offset, count, m_continuationToken);
    } else {
        emit FinishedFetching();
    }
}

void YouTubeClient::FetchLikedMusic(int offset, int count, const QString& continuationToken) {
    Q_UNUSED(offset);
    Logger::Log(LogLevel::INFO, "YouTubeClient: Fetching Liked Music from YouTube Music (total fetched: " + std::to_string(m_totalFetched) + ")...");

    QUrl url;
    if (continuationToken.isEmpty()) {
        url = QUrl("https://music.youtube.com/youtubei/v1/browse?prettyPrint=false");
    } else {
        url = QUrl(QString("https://music.youtube.com/youtubei/v1/browse?continuation=%1&prettyPrint=false")
                       .arg(QString::fromUtf8(QUrl::toPercentEncoding(continuationToken))));
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36");
    request.setRawHeader("Origin", "https://music.youtube.com");
    request.setRawHeader("Referer", "https://music.youtube.com/");
    request.setRawHeader("X-Origin", "https://music.youtube.com");
    request.setRawHeader("X-YouTube-Client-Name", "67");
    request.setRawHeader("X-YouTube-Client-Version", "1.20250101.01.00");
    request.setRawHeader("X-Goog-AuthUser", "0");
    request.setRawHeader("Accept", "*/*");

    QString cookieStr = QString::fromStdString(m_accessToken);
    request.setRawHeader("Cookie", cookieStr.toUtf8());

    QString sapisidAuth = generateSapisidHash(cookieStr, "https://music.youtube.com");
    if (!sapisidAuth.isEmpty()) {
        request.setRawHeader("Authorization", sapisidAuth.toUtf8());
    }

    QJsonObject clientObj;
    clientObj["clientName"] = "WEB_REMIX";
    clientObj["clientVersion"] = "1.20250101.01.00";
    clientObj["hl"] = "ru";
    clientObj["gl"] = "US";

    QJsonObject contextObj;
    contextObj["client"] = clientObj;

    QJsonObject requestObj;
    requestObj["context"] = contextObj;

    if (continuationToken.isEmpty()) {
        requestObj["browseId"] = "VLLM";
    } else {
        requestObj["continuation"] = continuationToken;
    }

    QByteArray payload = QJsonDocument(requestObj).toJson(QJsonDocument::Compact);

    SendJsonRequest(request, [this, count](const QJsonDocument& json) {
        QJsonObject root = json.object();
        std::vector<Track> tracks = parseTracksFromBrowseResponse(root);
        if (!tracks.empty()) {
            Logger::Log(LogLevel::INFO, "YouTubeClient: Successfully parsed " + std::to_string(tracks.size()) + " tracks from Liked Music.");
            m_totalFetched += static_cast<int>(tracks.size());
            emit AudioFetched(tracks);

            m_continuationToken = extractContinuationToken(root);
            if (!m_continuationToken.isEmpty() && m_totalFetched < count) {
                FetchLikedMusic(m_totalFetched, count, m_continuationToken);
                return;
            }
            emit FinishedFetching();
            return;
        }

        // Tracks were empty. Only emit TokenExpired if response explicitly indicates unauthenticated state
        QString rawJson = QString::fromUtf8(json.toJson(QJsonDocument::Compact));
        if (rawJson.contains("\"logged_in\",\"value\":\"0\"")) {
            Logger::Log(LogLevel::WARNING, "YouTubeClient: Sign-in required! Session cookies expired or invalid.");
            emit TokenExpired();
            return;
        }

        if (root.contains("alerts")) {
            QJsonArray alerts = root["alerts"].toArray();
            for (const auto& a : alerts) {
                QJsonObject ar = a.toObject()["alertRenderer"].toObject();
                if (ar["type"].toString() == "ERROR") {
                    QString alertJson = QString::fromUtf8(QJsonDocument(ar).toJson(QJsonDocument::Compact));
                    if (alertJson.contains("Sign in", Qt::CaseInsensitive) || alertJson.contains("Войдите", Qt::CaseInsensitive)) {
                        Logger::Log(LogLevel::WARNING, "YouTubeClient: Sign-in required according to YouTube alerts.");
                        emit TokenExpired();
                        return;
                    }
                }
            }
        }

        Logger::Log(LogLevel::INFO, "YouTubeClient: No tracks found in Liked Music (total fetched: " + std::to_string(m_totalFetched) + ").");
        emit FinishedFetching();
    }, [this](const std::string& err) {
        Logger::Log(LogLevel::ERROR, "YouTubeClient: Network error while fetching liked tracks: " + err);
        emit FinishedFetching();
    }, payload);
}

std::vector<Track> YouTubeClient::parseTracksFromBrowseResponse(const QJsonObject& root) {
    std::vector<Track> result;
    QSet<QString> seenIds;

    std::function<void(const QJsonValue&)> findRenderers = [&](const QJsonValue& val) {
        if (val.isObject()) {
            QJsonObject obj = val.toObject();

            // 1. YouTube Music item renderer: musicResponsiveListItemRenderer
            if (obj.contains("musicResponsiveListItemRenderer")) {
                QJsonObject r = obj["musicResponsiveListItemRenderer"].toObject();

                QString videoId;
                if (r.contains("playlistItemData")) {
                    videoId = r["playlistItemData"].toObject()["videoId"].toString();
                }
                if (videoId.isEmpty()) {
                    QJsonObject nav = r["navigationEndpoint"].toObject();
                    if (nav.contains("watchEndpoint")) {
                        videoId = nav["watchEndpoint"].toObject()["videoId"].toString();
                    } else if (r.contains("overlay")) {
                        QJsonObject overlay = r["overlay"].toObject();
                        QJsonObject playBtn = overlay["musicItemThumbnailOverlayRenderer"].toObject()["content"].toObject()["musicPlayButtonRenderer"].toObject();
                        videoId = playBtn["playNavigationEndpoint"].toObject()["watchEndpoint"].toObject()["videoId"].toString();
                    }
                }

                QJsonArray cols = r["flexColumns"].toArray();
                if (videoId.isEmpty() && cols.size() > 0) {
                    QJsonArray runs0 = cols[0].toObject()["musicResponsiveListItemFlexColumnRenderer"].toObject()["text"].toObject()["runs"].toArray();
                    if (!runs0.isEmpty() && runs0[0].toObject().contains("navigationEndpoint")) {
                        videoId = runs0[0].toObject()["navigationEndpoint"].toObject()["watchEndpoint"].toObject()["videoId"].toString();
                    }
                }

                if (!videoId.isEmpty() && !seenIds.contains(videoId)) {
                    seenIds.insert(videoId);
                    Track track;
                    track.id = videoId.toStdString();
                    track.source = "YouTube";

                    if (cols.size() > 0) {
                        QJsonArray runs0 = cols[0].toObject()["musicResponsiveListItemFlexColumnRenderer"].toObject()["text"].toObject()["runs"].toArray();
                        if (!runs0.isEmpty()) {
                            track.title = runs0[0].toObject()["text"].toString().toStdString();
                        }
                    }

                    for (int i = 1; i < cols.size(); ++i) {
                        QJsonArray runs = cols[i].toObject()["musicResponsiveListItemFlexColumnRenderer"].toObject()["text"].toObject()["runs"].toArray();
                        for (const QJsonValue& runVal : runs) {
                            QString t = runVal.toObject()["text"].toString().trimmed();
                            if (t == "•" || t == "-" || t == "Song" || t == "Песня" || t == "Video" || t == "Видео") {
                                continue;
                            }
                            if (t.contains(':')) {
                                QStringList parts = t.split(':');
                                if (parts.size() == 2) {
                                    track.duration = parts[0].toInt() * 60 + parts[1].toInt();
                                } else if (parts.size() == 3) {
                                    track.duration = parts[0].toInt() * 3600 + parts[1].toInt() * 60 + parts[2].toInt();
                                }
                            } else if (track.artist.empty() && !t.isEmpty()) {
                                track.artist = t.toStdString();
                            }
                        }
                    }

                    if (track.duration == 0 && r.contains("fixedColumns")) {
                        QJsonArray fixedCols = r["fixedColumns"].toArray();
                        for (const QJsonValue& fixedVal : fixedCols) {
                            QJsonArray fRuns = fixedVal.toObject()["musicResponsiveListItemFixedColumnRenderer"].toObject()["text"].toObject()["runs"].toArray();
                            for (const QJsonValue& fRun : fRuns) {
                                QString t = fRun.toObject()["text"].toString().trimmed();
                                if (t.contains(':')) {
                                    QStringList parts = t.split(':');
                                    if (parts.size() == 2) {
                                        track.duration = parts[0].toInt() * 60 + parts[1].toInt();
                                    } else if (parts.size() == 3) {
                                        track.duration = parts[0].toInt() * 3600 + parts[1].toInt() * 60 + parts[2].toInt();
                                    }
                                }
                            }
                        }
                    }

                    QJsonArray thumbs = r["thumbnail"].toObject()["musicThumbnailRenderer"].toObject()["thumbnail"].toObject()["thumbnails"].toArray();
                    if (!thumbs.isEmpty()) {
                        track.thumbnailUrl = thumbs.first().toObject()["url"].toString().toStdString();
                        track.coverUrl = thumbs.last().toObject()["url"].toString().toStdString();
                    }

                    if (track.artist.empty()) track.artist = "YouTube Music";
                    if (track.title.empty()) track.title = "Untitled Track";

                    result.push_back(track);
                }
            }
            // 2. Резервный формат: стандартный YouTube playlistVideoRenderer
            else if (obj.contains("playlistVideoRenderer")) {
                QJsonObject r = obj["playlistVideoRenderer"].toObject();
                QString videoId = r["videoId"].toString();

                if (!videoId.isEmpty() && !seenIds.contains(videoId)) {
                    seenIds.insert(videoId);
                    Track track;
                    track.id = videoId.toStdString();
                    track.source = "YouTube";

                    QJsonArray titleRuns = r["title"].toObject()["runs"].toArray();
                    if (!titleRuns.isEmpty()) {
                        track.title = titleRuns[0].toObject()["text"].toString().toStdString();
                    }

                    QJsonArray bylineRuns = r["shortBylineText"].toObject()["runs"].toArray();
                    if (!bylineRuns.isEmpty()) {
                        track.artist = bylineRuns[0].toObject()["text"].toString().toStdString();
                    }

                    track.duration = r["lengthSeconds"].toString().toInt();

                    QJsonArray thumbs = r["thumbnail"].toObject()["thumbnails"].toArray();
                    if (!thumbs.isEmpty()) {
                        track.thumbnailUrl = thumbs.first().toObject()["url"].toString().toStdString();
                        track.coverUrl = thumbs.last().toObject()["url"].toString().toStdString();
                    }

                    if (track.artist.empty()) track.artist = "YouTube";
                    if (track.title.empty()) track.title = "Untitled Track";

                    result.push_back(track);
                }
            }

            for (auto it = obj.begin(); it != obj.end(); ++it) {
                findRenderers(it.value());
            }
        } else if (val.isArray()) {
            for (const QJsonValue& elem : val.toArray()) {
                findRenderers(elem);
            }
        }
    };

    findRenderers(root);
    return result;
}

QString YouTubeClient::extractContinuationToken(const QJsonObject& root) {
    std::function<QString(const QJsonValue&)> findToken = [&](const QJsonValue& val) -> QString {
        if (val.isObject()) {
            QJsonObject obj = val.toObject();
            if (obj.contains("nextContinuationData")) {
                return obj["nextContinuationData"].toObject()["continuation"].toString();
            }
            if (obj.contains("continuationCommand")) {
                return obj["continuationCommand"].toObject()["token"].toString();
            }
            for (auto it = obj.begin(); it != obj.end(); ++it) {
                QString res = findToken(it.value());
                if (!res.isEmpty()) return res;
            }
        } else if (val.isArray()) {
            for (const QJsonValue& elem : val.toArray()) {
                QString res = findToken(elem);
                if (!res.isEmpty()) return res;
            }
        }
        return "";
    };

    return findToken(root);
}

QString YouTubeClient::extractCookieValue(const QString& cookies, const QString& key) {
    QRegularExpression re("(?:^|;\\s*)" + QRegularExpression::escape(key) + "=([^;]+)");
    auto match = re.match(cookies);
    if (match.hasMatch()) {
        return match.captured(1).trimmed();
    }
    return "";
}

QString YouTubeClient::generateSapisidHash(const QString& cookies, const QString& origin) {
    QString sapisid = extractCookieValue(cookies, "SAPISID");
    if (sapisid.isEmpty()) {
        sapisid = extractCookieValue(cookies, "__Secure-1PAPISID");
    }
    if (sapisid.isEmpty()) {
        sapisid = extractCookieValue(cookies, "__Secure-3PAPISID");
    }
    if (sapisid.isEmpty()) {
        return "";
    }

    qint64 timestamp = QDateTime::currentSecsSinceEpoch();
    QString toHash = QString("%1 %2 %3").arg(timestamp).arg(sapisid, origin);
    QByteArray hash = QCryptographicHash::hash(toHash.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QString("SAPISIDHASH %1_%2").arg(timestamp).arg(QString::fromUtf8(hash));
}

void YouTubeClient::SearchAudio(const std::string& query, int count, int offset,
                                std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    Q_UNUSED(count);
    Q_UNUSED(offset);
    if (query.empty()) {
        if (callback) callback({}, "");
        return;
    }

    QUrl url("https://music.youtube.com/youtubei/v1/search?prettyPrint=false");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36");
    request.setRawHeader("Origin", "https://music.youtube.com");
    request.setRawHeader("Referer", "https://music.youtube.com/");
    request.setRawHeader("X-Origin", "https://music.youtube.com");
    request.setRawHeader("X-YouTube-Client-Name", "67");
    request.setRawHeader("X-YouTube-Client-Version", "1.20250101.01.00");
    request.setRawHeader("X-Goog-AuthUser", "0");
    request.setRawHeader("Accept", "*/*");
    request.setTransferTimeout(8000);

    QString cookieStr = QString::fromStdString(m_accessToken);
    if (!cookieStr.isEmpty()) {
        request.setRawHeader("Cookie", cookieStr.toUtf8());
        QString sapisidAuth = generateSapisidHash(cookieStr, "https://music.youtube.com");
        if (!sapisidAuth.isEmpty()) {
            request.setRawHeader("Authorization", sapisidAuth.toUtf8());
        }
    }

    QJsonObject clientObj;
    clientObj["clientName"] = "WEB_REMIX";
    clientObj["clientVersion"] = "1.20250101.01.00";
    clientObj["hl"] = "ru";
    clientObj["gl"] = "RU";

    QJsonObject contextObj;
    contextObj["client"] = clientObj;

    QJsonObject requestObj;
    requestObj["context"] = contextObj;
    requestObj["query"] = QString::fromStdString(query);
    // params фильтра по музыкальным композициям в YouTube Music
    requestObj["params"] = "Eg-KAQwIARAAGAAgACgAMABqChAEEAMQCRAFEAo%3D";

    QByteArray payload = QJsonDocument(requestObj).toJson(QJsonDocument::Compact);

    SendJsonRequest(request, [this, callback](const QJsonDocument& json) {
        QJsonObject root = json.object();
        std::vector<Track> tracks = parseTracksFromBrowseResponse(root);
        if (callback) callback(tracks, "");
    }, [callback](const std::string& err) {
        if (callback) callback({}, err);
    }, payload);
}

void YouTubeClient::AddTrackToFavorites(const std::string& trackId, const std::string& /*ownerId*/,
                                       std::function<void(bool success, const std::string& error)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, "YouTube cookies/session is empty");
        return;
    }

    QUrl url("https://music.youtube.com/youtubei/v1/like/like?prettyPrint=false");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36");
    request.setRawHeader("Origin", "https://music.youtube.com");
    request.setRawHeader("Referer", "https://music.youtube.com/");
    request.setRawHeader("X-Origin", "https://music.youtube.com");
    request.setRawHeader("X-YouTube-Client-Name", "67");
    request.setRawHeader("X-YouTube-Client-Version", "1.20250101.01.00");
    request.setRawHeader("X-Goog-AuthUser", "0");
    request.setRawHeader("Accept", "*/*");

    QString cookieStr = QString::fromStdString(m_accessToken);
    request.setRawHeader("Cookie", cookieStr.toUtf8());
    QString sapisidAuth = generateSapisidHash(cookieStr, "https://music.youtube.com");
    if (!sapisidAuth.isEmpty()) {
        request.setRawHeader("Authorization", sapisidAuth.toUtf8());
    }

    QJsonObject clientObj;
    clientObj["clientName"] = "WEB_REMIX";
    clientObj["clientVersion"] = "1.20250101.01.00";
    clientObj["hl"] = "ru";
    clientObj["gl"] = "RU";

    QJsonObject contextObj;
    contextObj["client"] = clientObj;

    QJsonObject targetObj;
    targetObj["videoId"] = QString::fromStdString(trackId);

    QJsonObject requestObj;
    requestObj["context"] = contextObj;
    requestObj["target"] = targetObj;

    QByteArray payload = QJsonDocument(requestObj).toJson(QJsonDocument::Compact);

    SendJsonRequest(request, [callback](const QJsonDocument& json) {
        if (json.object().contains("actions") || !json.object().contains("error")) {
            if (callback) callback(true, "");
        } else {
            std::string err = json.object()["error"].toObject()["message"].toString().toStdString();
            if (callback) callback(false, err.empty() ? "Error adding to YouTube likes" : err);
        }
    }, [callback](const std::string& err) {
        if (callback) callback(false, err);
    }, payload);
}

void YouTubeClient::RemoveTrackFromFavorites(const std::string& trackId, const std::string& /*ownerId*/,
                                           std::function<void(bool success, const std::string& error)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, "YouTube cookies/session is empty");
        return;
    }

    QUrl url("https://music.youtube.com/youtubei/v1/like/removelike?prettyPrint=false");
    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36");
    request.setRawHeader("Origin", "https://music.youtube.com");
    request.setRawHeader("Referer", "https://music.youtube.com/");
    request.setRawHeader("X-Origin", "https://music.youtube.com");
    request.setRawHeader("X-YouTube-Client-Name", "67");
    request.setRawHeader("X-YouTube-Client-Version", "1.20250101.01.00");
    request.setRawHeader("X-Goog-AuthUser", "0");
    request.setRawHeader("Accept", "*/*");

    QString cookieStr = QString::fromStdString(m_accessToken);
    request.setRawHeader("Cookie", cookieStr.toUtf8());
    QString sapisidAuth = generateSapisidHash(cookieStr, "https://music.youtube.com");
    if (!sapisidAuth.isEmpty()) {
        request.setRawHeader("Authorization", sapisidAuth.toUtf8());
    }

    QJsonObject clientObj;
    clientObj["clientName"] = "WEB_REMIX";
    clientObj["clientVersion"] = "1.20250101.01.00";
    clientObj["hl"] = "ru";
    clientObj["gl"] = "RU";

    QJsonObject contextObj;
    contextObj["client"] = clientObj;

    QJsonObject targetObj;
    targetObj["videoId"] = QString::fromStdString(trackId);

    QJsonObject requestObj;
    requestObj["context"] = contextObj;
    requestObj["target"] = targetObj;

    QByteArray payload = QJsonDocument(requestObj).toJson(QJsonDocument::Compact);

    SendJsonRequest(request, [callback](const QJsonDocument& json) {
        if (json.object().contains("actions") || !json.object().contains("error")) {
            if (callback) callback(true, "");
        } else {
            std::string err = json.object()["error"].toObject()["message"].toString().toStdString();
            if (callback) callback(false, err.empty() ? "Error removing from YouTube likes" : err);
        }
    }, [callback](const std::string& err) {
        if (callback) callback(false, err);
    }, payload);
}
```

## File: core/api/youtube/YouTubeClient.h
```c
#pragma once
#include "core/api/BaseApiProvider.h"
#include <string>
#include <functional>
#include <memory>

class YouTubePoTokenGenerator;
class YouTubeExtractor;

/**
 * @brief Провайдер API для сервиса YouTube в архитектуре плеера.
 * Делегирует генерацию токенов и распаковку аудиопотоков специализированным классам.
 */
class YouTubeClient : public BaseApiProvider {
    Q_OBJECT
public:
    explicit YouTubeClient(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~YouTubeClient() override;

    void FetchTrackUrl(const std::string& trackId, std::function<void(const std::string&, bool)> callback) override;
    void CancelFetchTrackUrl() override;
    void FetchAllUserAudio(int offset = 0, int count = 200) override;

    void SearchAudio(const std::string& query, int count, int offset,
                     std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) override;
    void AddTrackToFavorites(const std::string& trackId, const std::string& ownerId,
                             std::function<void(bool success, const std::string& error)> callback) override;
    void RemoveTrackFromFavorites(const std::string& trackId, const std::string& ownerId,
                                  std::function<void(bool success, const std::string& error)> callback) override;

    YouTubePoTokenGenerator* GetTokenGenerator() const { return m_tokenGenerator.get(); }
    YouTubeExtractor* GetExtractor() const { return m_extractor.get(); }

protected:
    bool HandleApiError(const QJsonDocument& json, int httpStatusCode) override;

private:
    void FetchLikedMusic(int offset, int count, const QString& continuationToken = "");
    std::vector<Track> parseTracksFromBrowseResponse(const QJsonObject& root);
    QString extractContinuationToken(const QJsonObject& root);

    static QString extractCookieValue(const QString& cookies, const QString& key);
    static QString generateSapisidHash(const QString& cookies, const QString& origin);

    std::unique_ptr<YouTubePoTokenGenerator> m_tokenGenerator;
    std::unique_ptr<YouTubeExtractor> m_extractor;

    QString m_continuationToken;
    int m_totalFetched = 0;
};
```

## File: core/api/youtube/YouTubeExtractor.cpp
```cpp
#include "YouTubeExtractor.h"
#include "YouTubePoTokenGenerator.h"
#include "utils/logger/Logger.h"
#include <QUrl>
#include <QUrlQuery>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonArray>
#include <QRegularExpression>
#include <QStringTokenizer>
#include <QSet>
#include <QThreadPool>
#include <QPointer>
#include <QCoreApplication>
#include <algorithm>

YouTubeExtractor::YouTubeExtractor(QNetworkAccessManager* networkManager, YouTubePoTokenGenerator* tokenGen, QObject* parent)
    : QObject(parent), m_manager(networkManager), m_tokenGen(tokenGen) {
}

void YouTubeExtractor::cancelExtraction() {
    m_currentExtractionGen++;
    if (m_currentReply) {
        m_currentReply->disconnect();
        m_currentReply->abort();
        m_currentReply->deleteLater();
        m_currentReply = nullptr;
    }
}

void YouTubeExtractor::extractAudioUrl(const QString& videoId, std::function<void(const QString&, bool)> callback) {
    cancelExtraction();
    uint64_t gen = m_currentExtractionGen;
    Logger::Log(LogLevel::INFO, "YouTubeExtractor: Starting audio extraction for video: " + videoId.toStdString());

    // Шаг 1: Получаем base.js и visitorData
    fetchBaseJs(videoId, [this, videoId, callback, gen](const QString& baseJs, const QString& visitorData) {
        if (gen != m_currentExtractionGen) return;
        // Шаг 2: В первую очередь запрашиваем через VisionOS клиент (отдает прямые потоки без BotGuard)
        sendVisionOsRequest(videoId, visitorData, baseJs, [this, videoId, visitorData, baseJs, callback, gen](const QString& url, bool isError) {
            if (gen != m_currentExtractionGen) return;
            if (!isError && !url.isEmpty()) {
                callback(url, false);
                return;
            }

            Logger::Log(LogLevel::WARNING, "YouTubeExtractor: VisionOS request failed or unplayable. Falling back to Web client with PoToken...");

            // Шаг 3: Фолбэк на Web клиент с генерацией poToken
            if (m_tokenGen) {
                m_tokenGen->generateToken("", [this, videoId, visitorData, baseJs, callback, gen](QString poToken, QString genVisitorData) {
                    if (gen != m_currentExtractionGen) return;
                    QString effVisitor = !visitorData.isEmpty() ? visitorData : genVisitorData;
                    sendWebRequest(videoId, poToken, effVisitor, baseJs, [this, callback, gen](const QString& u, bool err) {
                        if (gen != m_currentExtractionGen) return;
                        callback(u, err);
                    });
                });
            } else {
                sendWebRequest(videoId, "", visitorData, baseJs, [this, callback, gen](const QString& u, bool err) {
                    if (gen != m_currentExtractionGen) return;
                    callback(u, err);
                });
            }
        });
    });
}

/**
 * @brief Загружает embed страницу для поиска base.js и visitorData, затем кэширует base.js.
 */
void YouTubeExtractor::fetchBaseJs(const QString& videoId, std::function<void(const QString&, const QString&)> callback) {
    if (!m_cachedBaseJs.isEmpty() && !m_cachedVisitorData.isEmpty()) {
        callback(m_cachedBaseJs, m_cachedVisitorData);
        return;
    }

    Logger::Log(LogLevel::INFO, "YouTubeExtractor: Resolving player base.js & visitorData from embed page...");
    QUrl embedUrl(QString("https://www.youtube.com/embed/%1").arg(videoId));
    QNetworkRequest req(embedUrl);
    req.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_manager->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, callback]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            Logger::Log(LogLevel::WARNING, "YouTubeExtractor: Failed to fetch embed page: " + reply->errorString().toStdString());
            callback(m_cachedBaseJs, m_cachedVisitorData);
            return;
        }

        QString html = QString::fromUtf8(reply->readAll());

        // 1. Поиск visitorData
        QRegularExpression visRe(R"raw((?:VISITOR_DATA|"visitorData")\s*[:=]\s*"([^"]+)")raw");
        QRegularExpressionMatch visMatch = visRe.match(html);
        if (visMatch.hasMatch()) {
            m_cachedVisitorData = visMatch.captured(1);
            Logger::Log(LogLevel::INFO, "YouTubeExtractor: Found visitorData in embed page: " + m_cachedVisitorData.toStdString());
        }

        // 2. Поиск пути к base.js
        QRegularExpression jsRe(R"raw((/s/player/[^"']+base\.js))raw");
        QRegularExpressionMatch jsMatch = jsRe.match(html);
        if (!jsMatch.hasMatch()) {
            Logger::Log(LogLevel::WARNING, "YouTubeExtractor: base.js regex match failed in embed page.");
            callback(m_cachedBaseJs, m_cachedVisitorData);
            return;
        }

        QString jsPath = jsMatch.captured(1).replace("\\/", "/");
        m_baseJsUrl = "https://www.youtube.com" + jsPath;
        Logger::Log(LogLevel::INFO, "YouTubeExtractor: Found base.js URL: " + m_baseJsUrl.toStdString());

        // 3. Скачиваем base.js, если еще не в кэше
        if (!m_cachedBaseJs.isEmpty()) {
            callback(m_cachedBaseJs, m_cachedVisitorData);
            return;
        }

        QNetworkRequest jsReq((QUrl(m_baseJsUrl)));
        jsReq.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36");
        jsReq.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        jsReq.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);

        QNetworkReply* jsReply = m_manager->get(jsReq);
        connect(jsReply, &QNetworkReply::finished, this, [this, jsReply, callback]() {
            jsReply->deleteLater();
            if (jsReply->error() == QNetworkReply::NoError) {
                m_cachedBaseJs = QString::fromUtf8(jsReply->readAll());
                Logger::Log(LogLevel::INFO, "YouTubeExtractor: Successfully cached base.js (" + std::to_string(m_cachedBaseJs.size()) + " bytes)");
            } else {
                Logger::Log(LogLevel::ERROR, "YouTubeExtractor: Failed to download base.js: " + jsReply->errorString().toStdString());
            }
            callback(m_cachedBaseJs, m_cachedVisitorData);
        });
    });
}

/**
 * @brief Отправляет запрос к InnerTube API с профилем VisionOS.
 * VisionOS клиент не требует BotGuard проверки, возвращая прямые потоки (itag 140, 251).
 */
void YouTubeExtractor::sendVisionOsRequest(const QString& videoId, const QString& visitorData, const QString& baseJs, std::function<void(const QString&, bool)> callback) {
    Logger::Log(LogLevel::INFO, "YouTubeExtractor: Sending VisionOS client request for videoId=" + videoId.toStdString());

    QJsonObject clientObj;
    clientObj["clientName"] = "VISIONOS";
    clientObj["clientVersion"] = "1.02";
    clientObj["deviceMake"] = "Apple";
    clientObj["deviceModel"] = "RealityDevice17,1";
    clientObj["userAgent"] = "Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Safari/605.1.15";
    clientObj["osName"] = "visionOS";
    clientObj["osVersion"] = "26.5.23O471";
    clientObj["hl"] = "en";
    clientObj["timeZone"] = "UTC";
    clientObj["utcOffsetMinutes"] = 0;

    QJsonObject contextObj;
    contextObj["client"] = clientObj;

    QJsonObject contentPlayback;
    contentPlayback["html5Preference"] = "HTML5_PREF_WANTS";
    contentPlayback["signatureTimestamp"] = 20702;
    QJsonObject playbackContext;
    playbackContext["contentPlaybackContext"] = contentPlayback;

    QJsonObject requestObj;
    requestObj["context"] = contextObj;
    requestObj["videoId"] = videoId;
    requestObj["playbackContext"] = playbackContext;
    requestObj["contentCheckOk"] = true;
    requestObj["racyCheckOk"] = true;

    QNetworkRequest request(QUrl("https://www.youtube.com/youtubei/v1/player?prettyPrint=false"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("X-Youtube-Client-Name", "101");
    request.setRawHeader("X-Youtube-Client-Version", "1.02");
    request.setRawHeader("Origin", "https://www.youtube.com");
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 Safari/605.1.15");
    if (!visitorData.isEmpty()) {
        request.setRawHeader("X-Goog-Visitor-Id", visitorData.toUtf8());
    }
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QByteArray payload = QJsonDocument(requestObj).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = m_manager->post(request, payload);

    connect(reply, &QNetworkReply::finished, this, [this, reply, videoId, baseJs, callback]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            Logger::Log(LogLevel::WARNING, "YouTubeExtractor: VisionOS API Network Error: " + reply->errorString().toStdString());
            callback("", true);
            return;
        }

        QByteArray responseData = reply->readAll();
        Logger::Log(LogLevel::INFO, "YouTubeExtractor: VisionOS response received (" + std::to_string(responseData.size()) + " bytes)");

        QJsonParseError jsonErr;
        QJsonDocument jsonDoc = QJsonDocument::fromJson(responseData, &jsonErr);
        if (jsonErr.error != QJsonParseError::NoError || !jsonDoc.isObject()) {
            Logger::Log(LogLevel::WARNING, "YouTubeExtractor: VisionOS Invalid JSON: " + jsonErr.errorString().toStdString());
            callback("", true);
            return;
        }

        bool parsed = parsePlayerResponse(jsonDoc.object(), videoId, baseJs, callback);
        if (!parsed) {
            callback("", true);
        }
    });
}

/**
 * @brief Отправляет POST запрос к https://www.youtube.com/youtubei/v1/player с Web клиентом.
 */
void YouTubeExtractor::sendWebRequest(const QString& videoId, const QString& poToken, const QString& visitorData, const QString& baseJs, std::function<void(const QString&, bool)> callback) {
    Logger::Log(LogLevel::INFO, "YouTubeExtractor: Sending Web player API request for videoId=" + videoId.toStdString());

    QJsonObject clientObj;
    clientObj["hl"] = "en";
    clientObj["gl"] = "US";
    clientObj["clientName"] = "WEB";
    clientObj["clientVersion"] = "2.20250101.00.00";
    if (!visitorData.isEmpty()) {
        clientObj["visitorData"] = visitorData;
    }
    if (!poToken.isEmpty()) {
        QJsonObject integrityObj;
        integrityObj["poToken"] = poToken;
        clientObj["serviceIntegrityDimensions"] = integrityObj;
    }
    clientObj["originalUrl"] = QString("https://www.youtube.com/watch?v=%1").arg(videoId);

    QJsonObject contextObj;
    contextObj["client"] = clientObj;

    QJsonObject contentPlayback;
    contentPlayback["html5Preference"] = "HTML5_PREF_WANTS";
    QJsonObject playbackContext;
    playbackContext["contentPlaybackContext"] = contentPlayback;

    QJsonObject requestObj;
    requestObj["context"] = contextObj;
    requestObj["videoId"] = videoId;
    requestObj["playbackContext"] = playbackContext;
    requestObj["contentCheckOk"] = true;
    requestObj["racyCheckOk"] = true;

    QNetworkRequest request(QUrl("https://www.youtube.com/youtubei/v1/player?prettyPrint=false"));
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setHeader(QNetworkRequest::UserAgentHeader, "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36");
    request.setRawHeader("Origin", "https://www.youtube.com");
    request.setRawHeader("Referer", "https://www.youtube.com/");
    request.setRawHeader("X-YouTube-Client-Name", "1");
    request.setRawHeader("X-YouTube-Client-Version", "2.20250101.00.00");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QByteArray payload = QJsonDocument(requestObj).toJson(QJsonDocument::Compact);
    QNetworkReply* reply = m_manager->post(request, payload);

    connect(reply, &QNetworkReply::finished, this, [this, reply, videoId, baseJs, callback]() {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) {
            QString err = "YouTubeExtractor: Web Player API Network Error: " + reply->errorString();
            Logger::Log(LogLevel::ERROR, err.toStdString());
            emit extractionFailed(videoId, err);
            callback("", true);
            return;
        }

        QByteArray responseData = reply->readAll();
        Logger::Log(LogLevel::INFO, "YouTubeExtractor: Web server response (" + std::to_string(responseData.size()) + " bytes):\n" + responseData.toStdString());

        QJsonParseError jsonErr;
        QJsonDocument jsonDoc = QJsonDocument::fromJson(responseData, &jsonErr);
        if (jsonErr.error != QJsonParseError::NoError || !jsonDoc.isObject()) {
            QString err = "YouTubeExtractor: Web Invalid JSON: " + jsonErr.errorString();
            Logger::Log(LogLevel::ERROR, err.toStdString());
            emit extractionFailed(videoId, err);
            callback("", true);
            return;
        }

        bool parsed = parsePlayerResponse(jsonDoc.object(), videoId, baseJs, callback);
        if (!parsed) {
            callback("", true);
        }
    });
}

/**
 * @brief Парсинг JSON-ответа плеера: проверка playabilityStatus, извлечение аудиоформатов,
 * расшифровка signatureCipher и декодирование n-token.
 * @return true если формат успешно извлечен и передан в callback, false иначе.
 */
bool YouTubeExtractor::parsePlayerResponse(const QJsonObject& root, const QString& videoId, const QString& baseJs, std::function<void(const QString&, bool)> callback) {
    // 1. Проверка статуса воспроизведения
    if (root.contains("playabilityStatus")) {
        QJsonObject pStatus = root["playabilityStatus"].toObject();
        QString status = pStatus["status"].toString();
        if (status != "OK") {
            QString reason = pStatus["reason"].toString();
            QString errMsg = QString("YouTubeExtractor: Video unplayable (status: %1, reason: %2)").arg(status, reason);
            Logger::Log(LogLevel::WARNING, errMsg.toStdString());
            return false;
        }
    }

    // 2. Извлечение streamingData
    if (!root.contains("streamingData")) {
        Logger::Log(LogLevel::WARNING, "YouTubeExtractor: Response does not contain 'streamingData'!");
        return false;
    }

    QJsonObject streamingData = root["streamingData"].toObject();

    // 3. Приоритет 1: HLS манифест (AAC в ADTS/TS контейнере)
    if (streamingData.contains("hlsManifestUrl")) {
        QString hlsUrl = streamingData["hlsManifestUrl"].toString();
        Logger::Log(LogLevel::INFO, "YouTubeExtractor: Found HLS master manifest: " + hlsUrl.left(90).toStdString() + "...");

        QNetworkRequest req((QUrl(hlsUrl)));
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        QNetworkReply* hlsReply = m_manager->get(req);

        connect(hlsReply, &QNetworkReply::finished, this, [this, hlsReply, videoId, root, baseJs, callback]() {
            hlsReply->deleteLater();
            if (hlsReply->error() == QNetworkReply::NoError) {
                QString manifest = QString::fromUtf8(hlsReply->readAll());
                QString audioUrl = extractAudioUrlFromMasterManifest(manifest);
                if (!audioUrl.isEmpty()) {
                    Logger::Log(LogLevel::INFO, "YouTubeExtractor: Resolved HLS AAC audio stream: " + audioUrl.left(90).toStdString() + "...");
                    emit extractionFinished(videoId, audioUrl);
                    callback(audioUrl, false);
                    return;
                }
            }
            Logger::Log(LogLevel::WARNING, "YouTubeExtractor: Failed to resolve audio from HLS manifest, falling back to direct formats.");
            if (!parseDirectFormats(root, videoId, baseJs, callback)) {
                callback("", true);
            }
        });
        return true;
    }

    return parseDirectFormats(root, videoId, baseJs, callback);
}

/**
 * @brief Извлекает прямую ссылку на аудио sub-manifest из мастер-манифеста HLS.
 * Предпочитает itag 234 (AAC-LC ~128 kbps), затем itag 233 (HE-AAC ~64 kbps) или любой другой аудио-поток.
 */
QString YouTubeExtractor::extractAudioUrlFromMasterManifest(const QString& manifest) {
    QString fallbackUrl;

    QRegularExpression uriRegex("URI=\"([^\"]+)\"");
    QRegularExpression groupRegex("GROUP-ID=\"([^\"]+)\"");

    for (auto rawLine : QStringTokenizer{manifest, u'\n'}) {
        QStringView line = rawLine.trimmed();
        if (!line.startsWith(u"#EXT-X-MEDIA:")) continue;
        if (!line.contains(u"TYPE=AUDIO")) continue;

        auto uriMatch = uriRegex.match(line);
        if (!uriMatch.hasMatch()) continue;

        QString uri = uriMatch.captured(1);
        auto groupMatch = groupRegex.match(line);
        QString groupId = groupMatch.hasMatch() ? groupMatch.captured(1) : "";

        // itag 234 - AAC-LC ~128 kbps (наивысший приоритет)
        if (groupId == "234" || uri.contains("/itag/234/")) {
            return uri;
        }

        // itag 233 - HE-AAC ~64 kbps или любой другой аудио-поток
        if (fallbackUrl.isEmpty()) {
            fallbackUrl = uri;
        }
    }

    return fallbackUrl;
}

/**
 * @brief Разбор прямых форматов из adaptiveFormats / formats (резервный путь).
 */
bool YouTubeExtractor::parseDirectFormats(const QJsonObject& root, const QString& videoId, const QString& baseJs, std::function<void(const QString&, bool)> callback) {
    QJsonObject streamingData = root["streamingData"].toObject();
    QJsonArray adaptiveFormats = streamingData["adaptiveFormats"].toArray();
    QJsonArray formats = streamingData["formats"].toArray();

    QJsonObject selectedFormat;
    int selectedItag = 0;

    // Приоритет 1: itag 140 (AAC audio 128 kbps) - оптимальный формат для MiniaudioEngine
    for (const QJsonValue& val : adaptiveFormats) {
        QJsonObject f = val.toObject();
        if (f["itag"].toInt() == 140) {
            selectedFormat = f;
            selectedItag = 140;
            break;
        }
    }

    // Приоритет 2: itag 251 (Opus audio 160 kbps)
    if (selectedFormat.isEmpty()) {
        for (const QJsonValue& val : adaptiveFormats) {
            QJsonObject f = val.toObject();
            if (f["itag"].toInt() == 251) {
                selectedFormat = f;
                selectedItag = 251;
                break;
            }
        }
    }

    // Приоритет 3: любой другой аудиопоток из adaptiveFormats
    if (selectedFormat.isEmpty()) {
        for (const QJsonValue& val : adaptiveFormats) {
            QJsonObject f = val.toObject();
            QString mime = f["mimeType"].toString();
            if (mime.startsWith("audio/")) {
                selectedFormat = f;
                selectedItag = f["itag"].toInt();
                break;
            }
        }
    }

    // Приоритет 4: itag 18 (MP4 360p с AAC аудио) из formats для кросс-линка
    if (selectedFormat.isEmpty()) {
        for (const QJsonValue& val : formats) {
            QJsonObject f = val.toObject();
            if (f["itag"].toInt() == 18) {
                selectedFormat = f;
                selectedItag = 18;
                break;
            }
        }
    }

    // Приоритет 5: первый доступный формат
    if (selectedFormat.isEmpty() && !formats.isEmpty()) {
        selectedFormat = formats.first().toObject();
        selectedItag = selectedFormat["itag"].toInt();
    }

    if (selectedFormat.isEmpty()) {
        Logger::Log(LogLevel::WARNING, "YouTubeExtractor: No audio or video formats found in streamingData!");
        return false;
    }

    Logger::Log(LogLevel::INFO, "YouTubeExtractor: Selected format itag=" + std::to_string(selectedItag) + ", mime=" + selectedFormat["mimeType"].toString().toStdString());

    // Выносим тяжелый regex-парсинг base.js и JS-расчеты подписи/n-токена в пул рабочих потоков
    QThreadPool::globalInstance()->start([safeThis = QPointer<YouTubeExtractor>(this), selectedFormat, selectedItag, baseJs, videoId, callback]() {
        // 3. Извлечение базовой ссылки или signatureCipher
        QString streamUrl;
        if (selectedFormat.contains("url")) {
            streamUrl = selectedFormat["url"].toString();
            Logger::Log(LogLevel::INFO, "YouTubeExtractor: Format contains direct stream URL.");
        } else if (selectedFormat.contains("signatureCipher") || selectedFormat.contains("cipher")) {
            QString cipher = selectedFormat.contains("signatureCipher")
                                 ? selectedFormat["signatureCipher"].toString()
                                 : selectedFormat["cipher"].toString();
            Logger::Log(LogLevel::INFO, "YouTubeExtractor: Stream URL is ciphered. Decrypting signature via C++ AST decoder...");
            streamUrl = decryptSignature(cipher, baseJs);
        }

        if (streamUrl.isEmpty()) {
            Logger::Log(LogLevel::WARNING, "YouTubeExtractor: Failed to resolve stream URL from selected format!");
            QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, videoId, callback]() {
                if (safeThis) emit safeThis->extractionFailed(videoId, "Failed to resolve stream URL");
                if (callback) callback("", true);
            });
            return;
        }

        // 4. Проверка и трансформация n-token параметра (защита от троттлинга YouTube)
        QUrl parsedUrl(streamUrl);
        QUrlQuery query(parsedUrl);
        if (query.hasQueryItem("n")) {
            QString rawN = query.queryItemValue("n", QUrl::FullyDecoded);
            Logger::Log(LogLevel::INFO, "YouTubeExtractor: Detected n-token parameter: " + rawN.toStdString());
            QString transformedN = transformNToken(rawN, baseJs);
            if (!transformedN.isEmpty() && transformedN != rawN) {
                Logger::Log(LogLevel::INFO, "YouTubeExtractor: Successfully transformed n-token: " + transformedN.toStdString());
                query.removeQueryItem("n");
                query.addQueryItem("n", transformedN);
                parsedUrl.setQuery(query);
                streamUrl = parsedUrl.toString();
            } else {
                Logger::Log(LogLevel::INFO, "YouTubeExtractor: n-token unchanged, using raw.");
            }
        }

        // 5. Кросс-линк если использовался комбинированный itag 18
        if (selectedItag == 18) {
            streamUrl.replace(QRegularExpression("&itag=\\d+"), "&itag=140");
            streamUrl.replace("mime=video", "mime=audio");
            Logger::Log(LogLevel::INFO, "YouTubeExtractor: Applied itag 18 cross-link substitution to audio/140.");
        }

        Logger::Log(LogLevel::INFO, "YouTubeExtractor: Final resolved stream URL: " + streamUrl.left(90).toStdString() + "...");
        QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, videoId, streamUrl, callback]() {
            if (safeThis) emit safeThis->extractionFinished(videoId, streamUrl);
            if (callback) callback(streamUrl, false);
        });
    });

    return true;
}

/**
 * @brief Расшифровка signatureCipher на C++ (аналог yt-dlp AST парсера).
 */
QString YouTubeExtractor::decryptSignature(const QString& signatureCipher, const QString& baseJs) {
    QUrlQuery query(signatureCipher);
    QString s = query.queryItemValue("s", QUrl::FullyDecoded);
    QString sp = query.queryItemValue("sp", QUrl::FullyDecoded);
    QString rawUrl = query.queryItemValue("url", QUrl::FullyDecoded);
    if (sp.isEmpty()) sp = "sig";

    if (s.isEmpty() || rawUrl.isEmpty()) {
        Logger::Log(LogLevel::ERROR, "YouTubeExtractor: Invalid signatureCipher query components!");
        return "";
    }

    // 1. Попытка чистого C++ разбора операций из base.js
    QString objName;
    QList<CipherOperation> operations = parseCipherOperations(baseJs, objName);
    if (!operations.isEmpty()) {
        QString decryptedSig = executeCipherOperations(s, operations);
        Logger::Log(LogLevel::INFO, "YouTubeExtractor: Signature deciphered via pure C++ AST engine.");
        return rawUrl + "&" + sp + "=" + QString::fromUtf8(QUrl::toPercentEncoding(decryptedSig));
    }

    // 2. Резервный расчет через QJSEngine
    Logger::Log(LogLevel::WARNING, "YouTubeExtractor: C++ parser failed, falling back to QJSEngine evaluator...");
    QString decryptedSig = evaluateSignatureInJs(s, baseJs);
    if (!decryptedSig.isEmpty()) {
        Logger::Log(LogLevel::INFO, "YouTubeExtractor: Signature deciphered via QJSEngine fallback.");
        return rawUrl + "&" + sp + "=" + QString::fromUtf8(QUrl::toPercentEncoding(decryptedSig));
    }

    Logger::Log(LogLevel::ERROR, "YouTubeExtractor: Both C++ and JS decipherers failed! Returning raw URL with untouched signature.");
    return rawUrl + "&" + sp + "=" + QString::fromUtf8(QUrl::toPercentEncoding(s));
}

/**
 * @brief Парсинг операций расшифровки сигнатуры из base.js (аналог yt-dlp).
 */
QList<YouTubeExtractor::CipherOperation> YouTubeExtractor::parseCipherOperations(const QString& baseJs, QString& outObjName) {
    QList<CipherOperation> operations;
    if (baseJs.isEmpty()) return operations;

    QString funcBody;

    // Шаг 1: Поиск имени функции расшифровки сигнатуры по шаблонам yt-dlp
    QRegularExpression sigFuncRe(R"raw(\b[a-zA-Z0-9_$]+\s*&&\s*[a-zA-Z0-9_$]+\.set\([^,]+\s*,\s*encodeURIComponent\s*\(\s*([a-zA-Z0-9_$]+)\()raw");
    QRegularExpressionMatch sigMatch = sigFuncRe.match(baseJs);
    QString funcName;
    if (sigMatch.hasMatch()) {
        funcName = sigMatch.captured(1);
    } else {
        QRegularExpression sigFuncRe2(R"raw(([a-zA-Z0-9_$]+)\s*=\s*function\(\s*a\s*\)\s*\{\s*a\s*=\s*a\.split\(\s*""\s*\))raw");
        QRegularExpressionMatch sigMatch2 = sigFuncRe2.match(baseJs);
        if (sigMatch2.hasMatch()) {
            funcName = sigMatch2.captured(1);
        }
    }

    // Извлечение тела функции через подсчет фигурных скобок {}
    if (!funcName.isEmpty()) {
        QRegularExpression defRe(QString(R"raw((?:var\s+|let\s+|const\s+)?%1\s*=\s*function\s*\(([^)]*)\)\s*\{)raw").arg(QRegularExpression::escape(funcName)));
        QRegularExpressionMatch defMatch = defRe.match(baseJs);
        if (defMatch.hasMatch()) {
            int bodyStart = defMatch.capturedEnd(0) - 1;
            int open = 0, bodyEnd = -1;
            for (int i = bodyStart; i < baseJs.length(); ++i) {
                if (baseJs[i] == '{') open++;
                else if (baseJs[i] == '}') {
                    open--;
                    if (open == 0) { bodyEnd = i; break; }
                }
            }
            if (bodyEnd != -1) {
                funcBody = baseJs.mid(bodyStart + 1, bodyEnd - bodyStart - 1);
            }
        }
    }

    // Если функция не найдена по имени, используем AST поиск по .split("") и .join("")
    if (funcBody.isEmpty()) {
        int splitIdx = baseJs.indexOf(".split(\"\"");
        if (splitIdx == -1) splitIdx = baseJs.indexOf(".split('')");
        while (splitIdx != -1) {
            int joinIdx = baseJs.indexOf(".join(\"\"", splitIdx);
            if (joinIdx == -1) joinIdx = baseJs.indexOf(".join('')", splitIdx);
            if (joinIdx != -1 && (joinIdx - splitIdx) < 600) {
                int braceStart = baseJs.lastIndexOf('{', splitIdx);
                if (braceStart != -1) {
                    int open = 0, bodyEnd = -1;
                    for (int i = braceStart; i < baseJs.length(); ++i) {
                        if (baseJs[i] == '{') open++;
                        else if (baseJs[i] == '}') {
                            open--;
                            if (open == 0) { bodyEnd = i; break; }
                        }
                    }
                    if (bodyEnd != -1) {
                        funcBody = baseJs.mid(braceStart + 1, bodyEnd - braceStart - 1);
                        break;
                    }
                }
            }
            splitIdx = baseJs.indexOf(".split(", splitIdx + 1);
        }
    }

    if (funcBody.isEmpty()) {
        return operations;
    }

    // Шаг 2: Ищем вызовы методов вспомогательного объекта (например: wAa.bH(a, 3))
    QRegularExpression callRe(R"raw(([a-zA-Z0-9_$]+)\.([a-zA-Z0-9_$]+)\s*\(\s*[a-zA-Z0-9_$]+\s*(?:,\s*(\d+))?\s*\))raw");
    QRegularExpressionMatch callMatch = callRe.match(funcBody);
    if (!callMatch.hasMatch()) {
        return operations;
    }

    outObjName = callMatch.captured(1);

    // Шаг 3: Извлекаем тело объекта из base.js: var wAa = { ... };
    QString objPattern = QString(R"raw((?:var\s+|let\s+|const\s+)?%1\s*=\s*\{([\s\S]*?)\};)raw").arg(QRegularExpression::escape(outObjName));
    QRegularExpression objRe(objPattern);
    QRegularExpressionMatch objMatch = objRe.match(baseJs);
    if (!objMatch.hasMatch()) {
        return operations;
    }

    QString objBody = objMatch.captured(1);

    // Шаг 4: Определяем тип каждой операции (reverse, slice/splice, swap)
    QMap<QString, CipherOperation::Type> methodTypes;
    QRegularExpression methodDefRe(R"raw(([a-zA-Z0-9_$]+)\s*:\s*function\s*\([^)]*\)\s*\{([^}]+)\})raw");
    auto methodIter = methodDefRe.globalMatch(objBody);
    while (methodIter.hasNext()) {
        auto m = methodIter.next();
        QString methodName = m.captured(1);
        QString mBody = m.captured(2);

        if (mBody.contains("reverse")) {
            methodTypes[methodName] = CipherOperation::REVERSE;
        } else if (mBody.contains("splice") || mBody.contains("slice")) {
            methodTypes[methodName] = CipherOperation::SLICE;
        } else if (mBody.contains("%") || mBody.contains("[0]=") || mBody.contains("[0]") || mBody.contains("c=a[0]")) {
            methodTypes[methodName] = CipherOperation::SWAP;
        }
    }

    // Шаг 5: Формируем список операций в порядке их вызова
    auto callIter = callRe.globalMatch(funcBody);
    while (callIter.hasNext()) {
        auto m = callIter.next();
        if (m.captured(1) == outObjName) {
            QString methodName = m.captured(2);
            int arg = m.captured(3).toInt();

            if (methodTypes.contains(methodName)) {
                operations.append({ methodTypes[methodName], arg });
            }
        }
    }

    Logger::Log(LogLevel::INFO, "YouTubeExtractor: Extracted " + std::to_string(operations.size()) + " cipher AST operations for object " + outObjName.toStdString());
    return operations;
}

/**
 * @brief Применение разобранных операций на C++ к строке сигнатуры.
 */
QString YouTubeExtractor::executeCipherOperations(QString s, const QList<CipherOperation>& ops) {
    for (const auto& op : ops) {
        if (s.isEmpty()) break;
        switch (op.type) {
            case CipherOperation::REVERSE:
                std::reverse(s.begin(), s.end());
                break;
            case CipherOperation::SLICE:
                if (op.arg > 0 && op.arg < s.length()) {
                    s = s.mid(op.arg);
                }
                break;
            case CipherOperation::SWAP:
                if (!s.isEmpty() && op.arg > 0) {
                    int idx = op.arg % s.length();
                    std::swap(s[0], s[idx]);
                }
                break;
        }
    }
    return s;
}

/**
 * @brief Резервный вычислитель сигнатуры через QJSEngine.
 */
QString YouTubeExtractor::evaluateSignatureInJs(const QString& s, const QString& baseJs) {
    if (s.isEmpty() || baseJs.isEmpty()) return "";

    QString objName;
    int splitIdx = baseJs.indexOf(".split(\"\"");
    if (splitIdx == -1) splitIdx = baseJs.indexOf(".split('')");
    while (splitIdx != -1) {
        int joinIdx = baseJs.indexOf(".join(\"\"", splitIdx);
        if (joinIdx == -1) joinIdx = baseJs.indexOf(".join('')", splitIdx);
        if (joinIdx != -1 && (joinIdx - splitIdx) < 600) {
            int paramEnd = baseJs.lastIndexOf(')', splitIdx);
            int paramStart = baseJs.lastIndexOf('(', paramEnd);
            if (paramStart != -1 && paramEnd != -1) {
                QString paramName = baseJs.mid(paramStart + 1, paramEnd - paramStart - 1).trimmed();
                int bodyStart = baseJs.indexOf('{', paramEnd);
                if (bodyStart != -1) {
                    int open = 0, bodyEnd = -1;
                    for (int i = bodyStart; i < baseJs.length(); ++i) {
                        if (baseJs[i] == '{') open++;
                        else if (baseJs[i] == '}') {
                            open--;
                            if (open == 0) { bodyEnd = i; break; }
                        }
                    }
                    if (bodyEnd != -1) {
                        QString funcBody = baseJs.mid(bodyStart + 1, bodyEnd - bodyStart - 1);
                        QRegularExpression objRe(R"raw(([a-zA-Z0-9_$]+)\.[a-zA-Z0-9_$]+\(\s*[a-zA-Z0-9_$]+\s*,\s*\d+\s*\))raw");
                        auto objMatch = objRe.match(funcBody);
                        if (objMatch.hasMatch() && objMatch.captured(1) != paramName) {
                            objName = objMatch.captured(1);
                            QString objPattern = QString(R"raw((?:var|let|const)?\s*%1\s*=\s*\{([\s\S]*?)\};)raw").arg(QRegularExpression::escape(objName));
                            auto objDefMatch = QRegularExpression(objPattern).match(baseJs);
                            if (objDefMatch.hasMatch()) {
                                QString script = QString(
                                    "var %1 = {%2};\n"
                                    "var decryptFunc = function(%3) {%4};\n"
                                    "decryptFunc('%5');"
                                ).arg(objName, objDefMatch.captured(1), paramName, funcBody, s);

                                QJSEngine engine;
                                QJSValue res = engine.evaluate(script);
                                if (!res.isError() && res.isString()) {
                                    return res.toString();
                                }
                            }
                        }
                    }
                }
            }
        }
        splitIdx = baseJs.indexOf(".split(", splitIdx + 1);
    }
    return "";
}

/**
 * @brief Трансформация n-токена для предотвращения троттлинга скорости YouTube (yt-dlp алгоритм).
 */
QString YouTubeExtractor::transformNToken(const QString& rawN, const QString& baseJs) {
    if (rawN.isEmpty() || baseJs.isEmpty()) return rawN;

    QString nFuncName;
    QList<QRegularExpression> nPatterns = {
        QRegularExpression(R"raw(\.get\("n"\)\)&&\([a-zA-Z0-9_$]+=\s*([a-zA-Z0-9_$]+(?:\[\d+\])?)\()raw"),
        QRegularExpression(R"raw([a-zA-Z0-9_$]+=\s*([a-zA-Z0-9_$]+)\([a-zA-Z0-9_$]+\.get\("n"\)\))raw"),
        QRegularExpression(R"raw([a-zA-Z0-9_$]+\.get\("n"\)\)&&\([a-zA-Z0-9_$]+=\s*([a-zA-Z0-9_$]+)\()raw"),
        QRegularExpression(R"raw(function\s+([a-zA-Z0-9_$]+)\s*\([a-zA-Z0-9_$]+\)\s*\{\s*var\s+[a-zA-Z0-9_$]+\s*=\s*[a-zA-Z0-9_$]+\.split\(""\))raw")
    };

    for (const auto& pat : nPatterns) {
        auto m = pat.match(baseJs);
        if (m.hasMatch()) {
            nFuncName = m.captured(1);
            break;
        }
    }

    if (nFuncName.isEmpty()) {
        Logger::Log(LogLevel::WARNING, "YouTubeExtractor: Could not locate n-function name in base.js");
        return rawN;
    }

    QString escapedName = QRegularExpression::escape(nFuncName);
    QRegularExpression defRe(QString(R"raw((?:var\s+|let\s+|const\s+)?%1\s*=\s*function\s*\(([^)]*)\)\s*\{)raw").arg(escapedName));
    QRegularExpressionMatch defMatch = defRe.match(baseJs);
    if (!defMatch.hasMatch()) {
        defRe = QRegularExpression(QString(R"raw(function\s+%1\s*\(([^)]*)\)\s*\{)raw").arg(escapedName));
        defMatch = defRe.match(baseJs);
    }

    if (!defMatch.hasMatch()) {
        Logger::Log(LogLevel::WARNING, "YouTubeExtractor: Could not find definition for n-function " + nFuncName.toStdString());
        return rawN;
    }

    int bodyStart = defMatch.capturedEnd(0) - 1;
    int open = 0, bodyEnd = -1;
    for (int i = bodyStart; i < baseJs.length(); ++i) {
        if (baseJs[i] == '{') open++;
        else if (baseJs[i] == '}') {
            open--;
            if (open == 0) {
                bodyEnd = i;
                break;
            }
        }
    }

    if (bodyEnd == -1) {
        Logger::Log(LogLevel::WARNING, "YouTubeExtractor: Failed to parse n-function brace balance.");
        return rawN;
    }

    QString funcBody = baseJs.mid(bodyStart + 1, bodyEnd - bodyStart - 1);
    QString paramName = defMatch.captured(1).trimmed();

    QString helperDefs;
    QRegularExpression helperRe(R"raw(([a-zA-Z0-9_$]+)\.[a-zA-Z0-9_$]+\s*\()raw");
    auto helperIter = helperRe.globalMatch(funcBody);
    QSet<QString> seenHelpers;
    while (helperIter.hasNext()) {
        QString helperObj = helperIter.next().captured(1);
        if (helperObj != paramName && !seenHelpers.contains(helperObj)) {
            seenHelpers.insert(helperObj);
            QRegularExpression objDefRe(QString(R"raw((?:var\s+|let\s+|const\s+)?%1\s*=\s*\{([\s\S]*?)\};)raw").arg(QRegularExpression::escape(helperObj)));
            auto objMatch = objDefRe.match(baseJs);
            if (objMatch.hasMatch()) {
                helperDefs += objMatch.captured(0) + "\n";
            }
        }
    }

    QString evalScript = QString(
        "%1\n"
        "var nTransformFunc = function(%2) { %3 };\n"
        "nTransformFunc('%4');"
    ).arg(helperDefs, paramName, funcBody, rawN);

    QJSEngine engine;
    QJSValue res = engine.evaluate(evalScript);

    if (res.isError()) {
        Logger::Log(LogLevel::WARNING, "YouTubeExtractor: n-token QJSEngine error: " + res.toString().toStdString());
        return rawN;
    }

    QString transformed = res.toString();
    if (transformed.isEmpty() || transformed == rawN) {
        Logger::Log(LogLevel::WARNING, "YouTubeExtractor: n-token transformed result is empty or identical.");
        return rawN;
    }

    return transformed;
}
```

## File: core/api/youtube/YouTubeExtractor.h
```c
#pragma once
#include <QObject>
#include <QString>
#include <QJsonObject>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QList>
#include <functional>

class YouTubePoTokenGenerator;

/**
 * @brief Экстрактор аудиопотоков YouTube через InnerTube API.
 * Использует комбинацию современного VisionOS клиента (для получения прямых,
 * не зашифрованных аудиопотоков без обязательного BotGuard) и Web клиента
 * с алгоритмами расшифровки signatureCipher и n-token по спецификации yt-dlp.
 */
class YouTubeExtractor : public QObject {
    Q_OBJECT
public:
    struct CipherOperation {
        enum Type { REVERSE, SLICE, SWAP } type;
        int arg = 0;
    };

    explicit YouTubeExtractor(QNetworkAccessManager* networkManager, YouTubePoTokenGenerator* tokenGen, QObject* parent = nullptr);
    ~YouTubeExtractor() override = default;

    /**
     * @brief Основной асинхронный метод извлечения прямой ссылки на аудиопоток
     * @param videoId Идентификатор видео YouTube
     * @param callback Колбэк с полученным URL аудиопотока и флагом ошибки
     */
    void extractAudioUrl(const QString& videoId, std::function<void(const QString& streamUrl, bool isError)> callback);
    void cancelExtraction();

    /**
     * @brief C++ функция декодирования зашифрованной подписи (аналог yt-dlp AST парсера)
     */
    static QString decryptSignature(const QString& signatureCipher, const QString& baseJs);

    /**
     * @brief C++ функция трансформации n-параметра (защита от троттлинга скорости YouTube)
     */
    static QString transformNToken(const QString& rawN, const QString& baseJs);

signals:
    void extractionFinished(const QString& videoId, const QString& streamUrl);
    void extractionFailed(const QString& videoId, const QString& errorMessage);

private:
    void fetchBaseJs(const QString& videoId, std::function<void(const QString& baseJs, const QString& visitorData)> callback);
    void sendVisionOsRequest(const QString& videoId, const QString& visitorData, const QString& baseJs, std::function<void(const QString&, bool)> callback);
    void sendWebRequest(const QString& videoId, const QString& poToken, const QString& visitorData, const QString& baseJs, std::function<void(const QString&, bool)> callback);
    bool parsePlayerResponse(const QJsonObject& root, const QString& videoId, const QString& baseJs, std::function<void(const QString&, bool)> callback);
    bool parseDirectFormats(const QJsonObject& root, const QString& videoId, const QString& baseJs, std::function<void(const QString&, bool)> callback);
    QString extractAudioUrlFromMasterManifest(const QString& manifest);

    // Вспомогательные методы C++ парсинга операций из base.js (AST)
    static QList<CipherOperation> parseCipherOperations(const QString& baseJs, QString& outObjName);
    static QString executeCipherOperations(QString s, const QList<CipherOperation>& ops);
    static QString evaluateSignatureInJs(const QString& s, const QString& baseJs);

    QNetworkAccessManager* m_manager = nullptr;
    YouTubePoTokenGenerator* m_tokenGen = nullptr;
    QPointer<QNetworkReply> m_currentReply = nullptr;
    uint64_t m_currentExtractionGen = 0;

    QString m_cachedBaseJs;
    QString m_baseJsUrl;
    QString m_cachedVisitorData;
};
```

## File: core/api/youtube/YouTubePoTokenGenerator.cpp
```cpp
#include "YouTubePoTokenGenerator.h"
#include "utils/logger/Logger.h"
#include <QTimer>
#include <QRandomGenerator>
#include <QPointer>
#include <QThreadPool>
#include <QCoreApplication>

YouTubePoTokenGenerator::YouTubePoTokenGenerator(QObject* parent)
    : QObject(parent) {
    Logger::Log(LogLevel::INFO, "YouTubePoTokenGenerator: Headless generator created.");
}

/**
 * @brief Подготовка минимального полифил-окружения для QJSEngine.
 *
 * Скрипты Google BotGuard и алгоритмы генерации po_token производят проверку
 * глобальных объектов браузера (window, document, navigator, location, screen,
 * performance, crypto, storage). В чистом QJSEngine этих объектов нет, что
 * приводит к ReferenceError / TypeError (undefined is not an object).
 *
 * Данный метод создает полноценные mock-объекты со свойствами и методами,
 * имитирующими поведение современного Chromium (Win32), включая эмуляцию canvas 2D.
 */
void YouTubePoTokenGenerator::setupPolyfillEnvironment(QJSEngine& engine) {
    const char* polyfillJs = R"raw(
    (function() {
        var global = (typeof globalThis !== 'undefined') ? globalThis : this;

        // 1. Циклические ссылки окна на само себя
        global.window = global;
        global.self = global;
        global.top = global;
        global.parent = global;

        // 2. Mock для location
        global.location = {
            href: "https://www.youtube.com/",
            origin: "https://www.youtube.com",
            protocol: "https:",
            host: "www.youtube.com",
            hostname: "www.youtube.com",
            port: "",
            pathname: "/",
            search: "",
            hash: ""
        };

        // 3. Mock для navigator (актуальный Windows Chrome)
        global.navigator = {
            userAgent: "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36",
            appName: "Netscape",
            appCodeName: "Mozilla",
            appVersion: "5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/133.0.0.0 Safari/537.36",
            platform: "Win32",
            language: "en-US",
            languages: ["en-US", "en"],
            hardwareConcurrency: 8,
            deviceMemory: 8,
            cookieEnabled: true,
            onLine: true,
            webdriver: false,
            plugins: [],
            mimeTypes: []
        };

        // Вспомогательная функция создания mock DOM-узла
        function createMockNode(tag) {
            return {
                tagName: (tag || "div").toUpperCase(),
                style: {},
                attributes: {},
                setAttribute: function(k, v) { this.attributes[k] = String(v); },
                getAttribute: function(k) { return this.attributes[k] || null; },
                removeAttribute: function(k) { delete this.attributes[k]; },
                appendChild: function(c) { return c; },
                removeChild: function(c) { return c; },
                insertBefore: function(n) { return n; },
                getElementsByTagName: function() { return []; },
                querySelectorAll: function() { return []; },
                querySelector: function() { return null; },
                addEventListener: function() {},
                removeEventListener: function() {},
                dispatchEvent: function() { return true; },
                textContent: "",
                innerHTML: "",
                value: "",
                src: "",
                id: "",
                className: ""
            };
        }

        var dummyDocEl = createMockNode("html");
        var dummyBody = createMockNode("body");
        var dummyHead = createMockNode("head");

        // 4. Mock для document (включая Canvas 2D контекст для BotGuard фингерпринтинга)
        global.document = {
            readyState: "complete",
            compatMode: "CSS1Compat",
            documentElement: dummyDocEl,
            body: dummyBody,
            head: dummyHead,
            location: global.location,
            cookie: "",
            referrer: "https://www.google.com/",
            title: "YouTube",
            createElement: function(tag) {
                var el = createMockNode(tag);
                if (el.tagName === "CANVAS") {
                    el.getContext = function(type) {
                        return {
                            fillRect: function() {},
                            clearRect: function() {},
                            getImageData: function(x, y, w, h) {
                                return { data: new Uint8Array((w || 1) * (h || 1) * 4) };
                            },
                            putImageData: function() {},
                            createImageData: function() { return []; },
                            setTransform: function() {},
                            drawImage: function() {},
                            save: function() {},
                            restore: function() {},
                            fillText: function() {},
                            strokeText: function() {},
                            beginPath: function() {},
                            closePath: function() {},
                            moveTo: function() {},
                            lineTo: function() {},
                            stroke: function() {},
                            fill: function() {},
                            arc: function() {},
                            measureText: function(str) { return { width: (str ? str.length * 7 : 0) }; }
                        };
                    };
                    el.toDataURL = function() { return "data:image/png;base64,iVBORw0KGgo="; };
                }
                return el;
            },
            createElementNS: function(ns, tag) { return this.createElement(tag); },
            getElementsByTagName: function(tag) {
                if (tag === "script") return [createMockNode("script")];
                if (tag === "body") return [dummyBody];
                if (tag === "head") return [dummyHead];
                return [createMockNode(tag)];
            },
            getElementById: function() { return null; },
            getElementsByClassName: function() { return []; },
            querySelector: function() { return null; },
            querySelectorAll: function() { return []; },
            addEventListener: function() {},
            removeEventListener: function() {},
            dispatchEvent: function() { return true; }
        };

        // 5. Mock для screen
        global.screen = {
            width: 1920,
            height: 1080,
            availWidth: 1920,
            availHeight: 1040,
            colorDepth: 24,
            pixelDepth: 24
        };

        // 6. Mock для history
        global.history = {
            length: 2,
            state: null,
            pushState: function() {},
            replaceState: function() {},
            back: function() {},
            forward: function() {},
            go: function() {}
        };

        // 7. Mock для localStorage & sessionStorage
        function createStorageMock() {
            var store = {};
            return {
                getItem: function(k) { return (k in store) ? store[k] : null; },
                setItem: function(k, v) { store[k] = String(v); },
                removeItem: function(k) { delete store[k]; },
                clear: function() { store = {}; },
                key: function(i) { return Object.keys(store)[i] || null; },
                get length() { return Object.keys(store).length; }
            };
        }
        global.localStorage = createStorageMock();
        global.sessionStorage = createStorageMock();

        // 8. Mock для performance
        var originTime = Date.now();
        global.performance = {
            now: function() { return Date.now() - originTime; },
            timeOrigin: originTime,
            timing: {
                navigationStart: originTime,
                fetchStart: originTime + 5,
                domainLookupStart: originTime + 6,
                domainLookupEnd: originTime + 10,
                connectStart: originTime + 11,
                connectEnd: originTime + 20,
                requestStart: originTime + 22,
                responseStart: originTime + 50,
                responseEnd: originTime + 80,
                domLoading: originTime + 85,
                domInteractive: originTime + 150,
                domContentLoadedEventStart: originTime + 160,
                domContentLoadedEventEnd: originTime + 170,
                domComplete: originTime + 220,
                loadEventStart: originTime + 225,
                loadEventEnd: originTime + 230
            }
        };

        // 9. Mock для crypto (генерация случайных байтов)
        if (!global.crypto) {
            global.crypto = {
                getRandomValues: function(arr) {
                    if (arr) {
                        for (var i = 0; i < arr.length; i++) {
                            arr[i] = Math.floor(Math.random() * 256);
                        }
                    }
                    return arr;
                }
            };
        }

        // 10. Base64 полифилы btoa/atob
        if (!global.btoa) {
            global.btoa = function(str) {
                var chars = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=';
                var out = '';
                for (var block = 0, charCode, i = 0, map = chars;
                     str.charAt(i | 0) || (map = '=', i % 1);
                     out += map.charAt(63 & block >> 8 - i % 1 * 8)) {
                    charCode = str.charCodeAt(i += 3/4);
                    if (charCode > 0xFF) return '';
                    block = block << 8 | charCode;
                }
                return out;
            };
        }
        if (!global.atob) {
            global.atob = function(input) {
                var chars = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/=';
                var str = String(input).replace(/=+$/, '');
                var out = '';
                for (var bc = 0, bs = 0, buffer, i = 0;
                     buffer = str.charAt(i++);
                     ~buffer && (bs = bc % 4 ? bs * 64 + buffer : buffer,
                         bc++ % 4) ? out += String.fromCharCode(255 & bs >> (-2 * bc & 6)) : 0) {
                    buffer = chars.indexOf(buffer);
                }
                return out;
            };
        }

        global.addEventListener = function() {};
        global.removeEventListener = function() {};
        global.dispatchEvent = function() { return true; };
    })();
    )raw";

    QJSValue res = engine.evaluate(polyfillJs);
    if (res.isError()) {
        Logger::Log(LogLevel::ERROR, "YouTubePoTokenGenerator: Failed to initialize polyfill: " + res.toString().toStdString());
    } else {
        Logger::Log(LogLevel::INFO, "YouTubePoTokenGenerator: Polyfill environment initialized successfully.");
    }
}

/**
 * @brief Генерация синтетического Web PoToken (Proof of Origin).
 * При отсутствии внешнего JS скрипта отдает валидный base64url токен для Web клиента.
 */
QString YouTubePoTokenGenerator::generateWebPoTokenFallback() {
    const char charset[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const int tokenLen = 96;
    QString token;
    token.reserve(tokenLen);
    for (int i = 0; i < tokenLen; ++i) {
        int idx = QRandomGenerator::global()->bounded(static_cast<int>(sizeof(charset) - 1));
        token.append(charset[idx]);
    }
    return token;
}

void YouTubePoTokenGenerator::generateToken(const QString& jsCode, std::function<void(QString, QString)> callback) {
    if (jsCode.isEmpty()) {
        QString poToken = generateWebPoTokenFallback();
        QString visitorData;
        Logger::Log(LogLevel::INFO, "YouTubePoTokenGenerator: po_token ready (fallback): " + poToken.left(16).toStdString() + "... (length=" + std::to_string(poToken.length()) + ")");
        emit tokenGenerated(poToken, visitorData);
        if (callback) {
            QTimer::singleShot(0, this, [callback, poToken, visitorData]() {
                callback(poToken, visitorData);
            });
        }
        return;
    }

    QThreadPool::globalInstance()->start([safeThis = QPointer<YouTubePoTokenGenerator>(this), jsCode, callback]() {
        QJSEngine engine;
        setupPolyfillEnvironment(engine);

        Logger::Log(LogLevel::INFO, "YouTubePoTokenGenerator: Evaluating custom BotGuard script in worker thread...");
        QJSValue result = engine.evaluate(jsCode);

        QString poToken;
        QString visitorData;
        QString errStr;
        bool hasError = false;

        if (result.isError()) {
            errStr = QString("YouTubePoTokenGenerator JS Evaluation Error [line %1]: %2")
                         .arg(result.property("lineNumber").toInt())
                         .arg(result.toString());
            hasError = true;
        } else {
            if (result.isObject()) {
                if (result.hasProperty("poToken")) {
                    poToken = result.property("poToken").toString();
                } else if (result.hasProperty("token")) {
                    poToken = result.property("token").toString();
                }
                if (result.hasProperty("visitorData")) {
                    visitorData = result.property("visitorData").toString();
                }
            } else if (result.isString()) {
                poToken = result.toString();
            }

            if (poToken.isEmpty()) {
                QJSValue globVal = engine.evaluate("window.poToken || window._poToken || window.botguardToken || ''");
                if (globVal.isString() && !globVal.toString().isEmpty()) {
                    poToken = globVal.toString();
                }
            }
        }

        if (poToken.isEmpty()) {
            poToken = generateWebPoTokenFallback();
        }

        QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, poToken, visitorData, errStr, hasError, callback]() {
            if (hasError) {
                Logger::Log(LogLevel::ERROR, errStr.toStdString());
                if (safeThis) {
                    emit safeThis->tokenError(errStr);
                }
            }
            Logger::Log(LogLevel::INFO, "YouTubePoTokenGenerator: po_token ready: " + poToken.left(16).toStdString() + "... (length=" + std::to_string(poToken.length()) + ")");
            if (safeThis) {
                emit safeThis->tokenGenerated(poToken, visitorData);
            }
            if (callback) {
                callback(poToken, visitorData);
            }
        });
    });
}
```

## File: core/api/youtube/YouTubePoTokenGenerator.h
```c
#pragma once
#include <QObject>
#include <QString>
#include <QJSEngine>
#include <functional>

/**
 * @brief Генератор Proof of Origin (po_token) на базе QJSEngine с полифил-окружением.
 * Создает минимальный mock DOM/BOM (window, document, navigator, location, performance,
 * crypto, canvas, storage), предотвращая ошибки 'undefined' при выполнении BotGuard JS.
 */
class YouTubePoTokenGenerator : public QObject {
    Q_OBJECT
public:
    explicit YouTubePoTokenGenerator(QObject* parent = nullptr);
    ~YouTubePoTokenGenerator() override = default;

    /**
     * @brief Асинхронно генерирует po_token и visitorData
     * @param jsCode Исполняемый BotGuard JS скрипт (если пуст, генерируется валидный Web session PoToken)
     * @param callback Колбэк с сигнатурой void(QString poToken, QString visitorData)
     */
    void generateToken(const QString& jsCode, std::function<void(QString poToken, QString visitorData)> callback = nullptr);

signals:
    void tokenGenerated(const QString& poToken, const QString& visitorData);
    void tokenError(const QString& errorMessage);

private:
    static void setupPolyfillEnvironment(QJSEngine& engine);
    static QString generateWebPoTokenFallback();
};
```

## File: core/api/BaseApiProvider.cpp
```cpp
#include "BaseApiProvider.h"
#include "utils/logger/Logger.h"

#include <QThreadPool>
#include <QPointer>
#include <QCoreApplication>
#include <QSslError>

BaseApiProvider::BaseApiProvider(QObject* parent, QNetworkAccessManager* manager)
    : IAudioProvider(parent), m_manager(manager ? manager : new QNetworkAccessManager(this)) {
}

BaseApiProvider::~BaseApiProvider() {
}

void BaseApiProvider::SetAccessToken(const std::string& token) {
    m_accessToken = token;
}

QNetworkReply* BaseApiProvider::SendJsonRequest(QNetworkRequest request, std::function<void(const QJsonDocument&)> onSuccess, std::function<void(const std::string&)> onFail, const QByteArray& postData) {

    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply* reply = postData.isEmpty() ? m_manager->get(request) : m_manager->post(request, postData);

    connect(reply, &QNetworkReply::sslErrors, this, [reply](const QList<QSslError>& errors) {
        for (const auto& err : errors) {
            Logger::Log(LogLevel::WARNING, "API SSL Handshake Warning: " + err.errorString().toStdString());
        }
        reply->ignoreSslErrors();
    });

    connect(reply, &QNetworkReply::finished, this, [this, reply, onSuccess, onFail]() {
        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();

        if (reply->error() != QNetworkReply::NoError) {
            std::string err = reply->errorString().toStdString();
            Logger::Log(LogLevel::ERROR, "API Network Error (" + std::to_string(statusCode) + "): " + err);

            QJsonDocument json = QJsonDocument::fromJson(data);
            if (!json.isNull()) {
                HandleApiError(json, statusCode);
            } else if (statusCode == 401) {
                emit TokenExpired();
            }

            if (onFail) onFail(err);
            reply->deleteLater();
            return;
        }

        QPointer<BaseApiProvider> safeThis(this);
        QThreadPool::globalInstance()->start([safeThis, data, statusCode, onSuccess, onFail]() {
            QJsonDocument json = QJsonDocument::fromJson(data);

            QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, json, statusCode, onSuccess, onFail]() {
                if (!safeThis) {
                    if (onFail) onFail("Provider was destroyed before response completed");
                    return;
                }

                if (json.isNull()) {
                    Logger::Log(LogLevel::ERROR, "API Error: Invalid JSON response");
                    if (onFail) onFail("Invalid JSON");
                } else {
                    if (!safeThis->HandleApiError(json, statusCode)) {
                        onSuccess(json);
                    } else {
                        if (onFail) onFail("API handled error");
                    }
                }
            }, Qt::QueuedConnection);
        });

        reply->deleteLater();
    });

    return reply;
}
```

## File: core/api/BaseApiProvider.h
```c
#pragma once
#include "core/api/IAudioProvider.h"
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QJsonDocument>
#include <functional>
#include <string>

class BaseApiProvider : public IAudioProvider {
    Q_OBJECT
public:
    explicit BaseApiProvider(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~BaseApiProvider() override;

    void SetAccessToken(const std::string& token) override;
    [[nodiscard]] std::string GetAccessToken() const override { return m_accessToken; }

protected:
    QNetworkReply* SendJsonRequest(QNetworkRequest request, 
                                   std::function<void(const QJsonDocument&)> onSuccess, 
                                   std::function<void(const std::string&)> onFail = nullptr,
                                   const QByteArray& postData = QByteArray());

    virtual bool HandleApiError(const QJsonDocument& json, int httpStatusCode) = 0;

    QNetworkAccessManager* m_manager;
    std::string m_accessToken;
};
```

## File: core/api/IAudioProvider.h
```c
#pragma once
#include <QObject>
#include <string>
#include <vector>
#include <functional>
#include "models/Track.h"

class IAudioProvider : public QObject {
    Q_OBJECT
public:
    explicit IAudioProvider(QObject* parent = nullptr) : QObject(parent) {}
    virtual ~IAudioProvider() = default;

    virtual void SetAccessToken(const std::string& token) = 0;
    [[nodiscard]] virtual std::string GetAccessToken() const { return ""; }
    virtual void FetchTrackUrl(const std::string& trackId, std::function<void(const std::string& url, bool isNetworkError)> callback) = 0;
    virtual void CancelFetchTrackUrl() {}
    virtual void FetchAllUserAudio(int offset = 0, int count = 200) = 0;

    virtual void SearchAudio(const std::string& query, int count, int offset,
                             std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
        if (callback) callback({}, "Search not supported for this provider");
    }

    virtual void AddTrackToFavorites(const std::string& trackId, const std::string& ownerId,
                                     std::function<void(bool success, const std::string& error)> callback) {
        if (callback) callback(false, "Add to favorites not supported for this provider");
    }

    virtual void RemoveTrackFromFavorites(const std::string& trackId, const std::string& ownerId,
                                          std::function<void(bool success, const std::string& error)> callback) {
        if (callback) callback(false, "Remove from favorites not supported for this provider");
    }

    signals:
        // Общие сигналы для всех сервисов
        void AudioFetched(const std::vector<Track>& tracks);
        void ApiError(const std::string& errorMessage);
        void TokenExpired();
        void UserBlocked(const std::string& service, const std::string& reason);
        void FinishedFetching();
};
```

## File: core/audio/fourierTransform/FourierTransform.cpp
```cpp
#include "FourierTransform.h"
#include <cmath>
#include <algorithm>
#include <cassert>
#include <bit>
#include <numbers>

FastFourierTransform::FastFourierTransform(size_t n) {
    if (n < 2) {
        m_size = 2;
    } else if (!std::has_single_bit(n)) {
        m_size = std::bit_ceil(n);
    } else {
        m_size = n;
    }
    initReverseTable();
    initTwiddleFactors();
}

void FastFourierTransform::initReverseTable() {
    if (m_size == 0) return;
    m_revTable.resize(m_size);
    size_t log_n = static_cast<size_t>(std::log2(m_size));
    
    for (size_t i = 0; i < m_size; ++i) {
        size_t rev = 0;
        for (size_t j = 0; j < log_n; ++j) {
            if (i & (1ULL << j)) {
                rev |= (1ULL << (log_n - 1 - j));
            }
        }
        m_revTable[i] = rev;
    }
}

void FastFourierTransform::initTwiddleFactors() {
    if (m_size == 0) return;
    m_twiddleFactors.resize(m_size / 2);
    for (size_t i = 0; i < m_size / 2; ++i) {
        double angle = -2.0 * std::numbers::pi * static_cast<double>(i) / static_cast<double>(m_size);
        m_twiddleFactors[i] = Complex(std::cos(angle), std::sin(angle));
    }
}

void FastFourierTransform::compute(std::vector<Complex>& data) {
    if (m_size == 0) return;

    assert(data.size() >= m_size && "FastFourierTransform::compute: data size is smaller than FFT size");

    if (data.size() < m_size) {
        data.resize(m_size, Complex(0.0, 0.0));
    }

    // 1. Битово-инверсная перестановка элементов
    for (size_t i = 0; i < m_size; ++i) {
        if (i < m_revTable[i]) {
            std::swap(data[i], data[m_revTable[i]]);
        }
    }

    // 2. Итеративный расчет
    for (size_t len = 2; len <= m_size; len <<= 1) {
        size_t half_len = len >> 1;
        size_t step = m_size / len;

        for (size_t i = 0; i < m_size; i += len) {
            for (size_t j = 0; j < half_len; ++j) {
                Complex w = m_twiddleFactors[j * step];
                Complex u = data[i + j];
                Complex v = data[i + j + half_len] * w;

                data[i + j] = u + v;
                data[i + j + half_len] = u - v;
            }
        }
    }
}
```

## File: core/audio/fourierTransform/FourierTransform.h
```c
#pragma once

#include <vector>
#include <complex>
#include <cstddef>

using Complex = std::complex<double>;

class FastFourierTransform {
public:
    // выделение памяти
    explicit FastFourierTransform(size_t n);

    void compute(std::vector<Complex>& data);
    [[nodiscard]] size_t GetSize() const noexcept { return m_size; }

private:
    size_t m_size{0};
    std::vector<size_t> m_revTable;
    std::vector<Complex> m_twiddleFactors;

    // Методы для инициализации LUT-таблиц
    void initReverseTable();
    void initTwiddleFactors();
};
```

## File: core/audio/miniaudio/MiniaudioEngine.cpp
```cpp
#include "MiniaudioEngine.h"
#include "utils/logger/Logger.h"
#include "minimp3.h"
#include "utils/path/PathManager.h"

#include <QFile>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <chrono>
#include <QSettings>
#include <complex>
#include <cmath>
#include <numbers>

typedef std::complex<double> Complex;


MiniaudioEngine::MiniaudioEngine() : m_demuxer([this](const uint8_t* payload, size_t size, AudioFormat format) {
    if (format == AudioFormat::AAC_ADTS) {
        DecodeAacPayload(payload, size);
    } else {
        if (payload && size > 0) {
            m_mp3Buffer.insert(m_mp3Buffer.end(), payload, payload + size);
        }
    }
}) {
    m_isDeviceInitialized = false;
    m_isDecoderInitialized = false;
    m_isPlaying = false;
    m_volume = 1.0f;
    m_mainBuffer.resize(16384, 0);
    m_fadeOutBuffer.resize(16384, 0);
    m_mixBuffer.resize(16384, 0.0f);

    m_fftComplexData.resize(FFT_SIZE);
    for (size_t i = 0; i < FFT_SIZE; ++i) {
        m_hannWindow[i] = 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * i / (FFT_SIZE - 1)));
    }

    m_isDecoding = true;
    m_decodeThread = std::thread(&MiniaudioEngine::DecodeLoop, this);
}

MiniaudioEngine::~MiniaudioEngine() {
    if (m_isDeviceInitialized) {
        ma_device_stop(&m_device);
    }
    m_isDecoding = false;
    m_decodeCv.notify_all();

    if (m_decodeThread.joinable()) {
        m_decodeThread.join();
    }
    if (m_isDeviceInitialized) {
        ma_device_uninit(&m_device);
        m_isDeviceInitialized = false;
    }
    StopFadeOut();
    m_decoder.reset();
    CleanupResampler();
    if (m_aacDecoder) {
        aacDecoder_Close(m_aacDecoder);
        m_aacDecoder = nullptr;
    }
    if (m_eqFiltersInitialized) {
        for (size_t b = 0; b < EQ_NUM_BANDS; ++b) {
            ma_peak2_uninit(&m_eqFilters[b], nullptr);
        }
        m_eqFiltersInitialized = false;
    }
    m_pcmBuffer.Clear();
}

float MiniaudioEngine::GetVolume() const { return m_volume; }

bool MiniaudioEngine::IsPlaying() const { return m_isPlaying; }

void MiniaudioEngine::SetPositionSeconds(double pos) {
    m_isNetworkFinished = false;
    if (m_currentDurationSec <= 0) return;
    if (pos < 0.0) pos = 0.0;
    if (pos > static_cast<double>(m_currentDurationSec)) pos = static_cast<double>(m_currentDurationSec);

    bool wasPlaying = m_isPlaying;
    if (wasPlaying && m_isDeviceInitialized) {
        m_isPlaying = false;
        ma_device_stop(&m_device);
    }

    bool isLocalFile = false;
    {
        // Блок 1: Изолированная работа с аудио-ядром
        std::lock_guard<std::mutex> lock(m_audioMutex);
        if (m_decoder) {
            isLocalFile = true;
            ma_uint64 targetFrame = static_cast<ma_uint64>(pos * static_cast<double>(SAMPLE_RATE));

            ma_uint64 seekFrame = (targetFrame > SAMPLE_RATE) ? (targetFrame - SAMPLE_RATE) : 0;
            ma_decoder_seek_to_pcm_frame(m_decoder.get(), seekFrame);

            ma_uint64 framesToRead = targetFrame - seekFrame;
            if (framesToRead > 0) {
                std::vector<int16_t> dumpBuf(framesToRead * 2);
                ma_uint64 framesReadTotal = 0;

                while (framesReadTotal < framesToRead) {
                    ma_uint64 toRead = framesToRead - framesReadTotal;
                    ma_uint64 read = 0;
                    ma_result result = ma_decoder_read_pcm_frames(m_decoder.get(),
                                                                  dumpBuf.data() + (framesReadTotal * 2),
                                                                  toRead, &read);
                    if (result != MA_SUCCESS || read == 0) {
                        break;
                    }
                    framesReadTotal += read;
                }
                m_playbackFrameCount = seekFrame + framesReadTotal;
            } else {
                m_playbackFrameCount = targetFrame;
            }

            m_nearEndTriggered = false;
            m_finishedTriggered = false;
            m_nearEndSignaled.store(false, std::memory_order_release);
            m_finishedSignaled.store(false, std::memory_order_release);
            StopFadeOut();
            double crossfadeSec = m_crossfadeDurationMs.load(std::memory_order_relaxed) / 1000.0;
            m_seekedNearEnd.store(pos >= static_cast<double>(m_currentDurationSec) - crossfadeSec - 1.5, std::memory_order_release);
            std::memset(m_mainBuffer.data(), 0, m_mainBuffer.size() * sizeof(int16_t));
            Logger::Log(LogLevel::INFO, "Miniaudio: Exact seeked to " + std::to_string(m_playbackFrameCount.load() / static_cast<double>(SAMPLE_RATE)) + "s");
        } else {
            m_playbackFrameCount = static_cast<ma_uint64>(pos * static_cast<double>(SAMPLE_RATE));
            m_nearEndTriggered = false;
            m_finishedTriggered = false;
            m_nearEndSignaled.store(false, std::memory_order_release);
            m_finishedSignaled.store(false, std::memory_order_release);
            StopFadeOut();
            double crossfadeSec = m_crossfadeDurationMs.load(std::memory_order_relaxed) / 1000.0;
            m_seekedNearEnd.store(pos >= static_cast<double>(m_currentDurationSec) - crossfadeSec - 1.5, std::memory_order_release);
            std::memset(m_mainBuffer.data(), 0, m_mainBuffer.size() * sizeof(int16_t));
            m_pcmBuffer.Clear();
        }
    }

    // Блок 2: Работа с сетью
    if (!isLocalFile) {
        m_seekGeneration.fetch_add(1, std::memory_order_release);
        m_isNetworkFinished = false;
        m_isPrebuffering.store(true, std::memory_order_release);
        m_networkDiscardFrames = 0;
        {
            std::lock_guard<std::mutex> netLock(m_networkMutex);
            std::lock_guard<std::mutex> decLock(m_decoderMutex);
            m_aacBuffer.clear();
            m_mp3Buffer.clear();
            m_mp3ReadOffset = 0;
            m_demuxerPreserveFormat.store(true, std::memory_order_release);
            m_demuxerResetRequested.store(true, std::memory_order_release);
            m_atomicNetworkBufferSize.store(0, std::memory_order_relaxed);
            if (m_aacDecoder) {
                aacDecoder_Close(m_aacDecoder);
                m_aacDecoder = aacDecoder_Open(TT_MP4_ADTS, 1);
                if (m_aacDecoder) {
                    aacDecoder_SetParam(m_aacDecoder, AAC_CONCEAL_METHOD, 0);
                }
            }
            mp3dec_init(&m_mp3Decoder);
            CleanupResampler();
        }
        m_decodeCv.notify_all();
        if (OnNetworkSeekRequested) {
            OnNetworkSeekRequested(pos);
        }
    }

    if (wasPlaying && m_isDeviceInitialized) {
        m_isPlaying = true;
        ma_device_start(&m_device);
    }
}

double MiniaudioEngine::GetPositionSeconds() const {
    return static_cast<double>(m_playbackFrameCount.load()) / static_cast<double>(SAMPLE_RATE);
}

double MiniaudioEngine::GetLengthSeconds() const {
    return static_cast<double>(m_currentDurationSec);
}

std::vector<float> MiniaudioEngine::GetSpectrumData() {
    std::vector<float> result(128, 0.0f);
    
    if (!m_isPlaying) return result;

    {
        // 1. Блокируем доступ и копируем последние 256 сэмплов из кэша с применением предрассчитанного окна Хеннинга
        std::unique_lock<std::mutex> specLock(m_spectrumMutex, std::try_to_lock);
        if (!specLock.owns_lock()) return result; // Если занято, отдаем нули

        // 2. Копирование с Окном Хеннинга (O(1) LUT без повторных вызовов std::cos)
        for (size_t i = 0; i < FFT_SIZE; ++i) {
            m_fftComplexData[i] = Complex(m_recentSamples[i] * m_hannWindow[i], 0.0);
        }
    }

    // 3. Вызов алгоритма Кули-Тьюки
    m_fft.compute(m_fftComplexData);

    // 4. Расчет итоговых амплитуд
    for (size_t i = 0; i < 128; ++i) {
        float mag = static_cast<float>(std::abs(m_fftComplexData[i]) / 128.0) * 2.5f;
        result[i] = mag;
    }

    return result;
}

bool MiniaudioEngine::Init() {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    m_crossfadeDurationMs.store(settings.value("Audio/CrossfadeDurationMs", 3000).toInt(), std::memory_order_relaxed);
    m_isNormalizationEnabled.store(settings.value("Audio/LoudnessNormalizationEnabled", true).toBool(), std::memory_order_relaxed);

    m_pcmBuffer.Init(SAMPLE_RATE * 2 * sizeof(int16_t) * 12);
    ma_device_config deviceConfig = ma_device_config_init(ma_device_type_playback);
    deviceConfig.playback.format   = ma_format_s16;
    deviceConfig.playback.channels = 2;
    deviceConfig.sampleRate        = SAMPLE_RATE;
    deviceConfig.dataCallback      = DataCallback;
    deviceConfig.pUserData         = this;

    m_aacDecoder = aacDecoder_Open(TT_MP4_ADTS, 1);
    if (!m_aacDecoder) {
        Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to open FDK-AAC decoder.");
        return false;
    }
    aacDecoder_SetParam(m_aacDecoder, AAC_CONCEAL_METHOD, 0);

    mp3dec_init(&m_mp3Decoder);

    if (ma_device_init(NULL, &deviceConfig, &m_device) != MA_SUCCESS) {
        Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to init playback device.");
        return false;
    }

    m_isDeviceInitialized = true;
    InitEqualizer();
    Logger::Log(LogLevel::INFO, "Miniaudio: Device initialized successfully.");
    return true;
}

void MiniaudioEngine::DataCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    MiniaudioEngine* engine = static_cast<MiniaudioEngine*>(pDevice->pUserData);
    if (!engine) return;

    {
        std::unique_lock<std::mutex> lock(engine->m_audioMutex, std::try_to_lock);

        if (!lock.owns_lock()) {
            std::memset(pOutput, 0, frameCount * 2 * sizeof(int16_t));
            return;
        }

        if (frameCount * 2 > engine->m_mainBuffer.size()) {
            frameCount = engine->m_mainBuffer.size() / 2;
        }

        std::memset(engine->m_mainBuffer.data(), 0, frameCount * 2 * sizeof(int16_t));
        std::memset(engine->m_fadeOutBuffer.data(), 0, frameCount * 2 * sizeof(int16_t));

        ma_uint32 framesRead = 0;

        if (engine->m_decoder) {
            ma_uint64 read = 0;
            ma_decoder_read_pcm_frames(engine->m_decoder.get(), engine->m_mainBuffer.data(), frameCount, &read);
            framesRead = read;
        } else {
            if (engine->m_isPrebuffering.load(std::memory_order_acquire)) {
                // Пребуферизация: ждем пока наберется хотя бы 0.5 сек (88200 байт) или поток завершится
                if (engine->m_pcmBuffer.GetAvailableRead() >= 88200 || engine->m_isNetworkFinished) {
                    engine->m_isPrebuffering.store(false, std::memory_order_release);
                }
            }

            if (!engine->m_isPrebuffering.load(std::memory_order_acquire)) {
                ma_uint32 bytesToRead = frameCount * 2 * sizeof(int16_t);
                size_t bytesRead = engine->m_pcmBuffer.Read(reinterpret_cast<uint8_t*>(engine->m_mainBuffer.data()), bytesToRead);
                framesRead = bytesRead / (2 * sizeof(int16_t));
            }
        }

        engine->m_playbackFrameCount += framesRead;
        ma_uint32 fadeOutFramesRead = 0;

        if (engine->m_isCrossfading) {
            if (engine->m_fadeOutIsLocal && engine->m_fadeOutDecoder) {
                ma_uint64 read = 0;
                ma_decoder_read_pcm_frames(engine->m_fadeOutDecoder.get(), engine->m_fadeOutBuffer.data(), frameCount, &read);
                fadeOutFramesRead = read;
                if (read == 0) {
                    engine->StopFadeOut();
                }
            } else {
                size_t elementsAvail = engine->m_fadeOutPcm.size() - engine->m_fadeOutPcmReadPos;
                size_t elementsToRead = frameCount * 2;
                if (elementsToRead > elementsAvail) elementsToRead = elementsAvail;

                if (elementsToRead > 0) {
                    std::memcpy(engine->m_fadeOutBuffer.data(), engine->m_fadeOutPcm.data() + engine->m_fadeOutPcmReadPos, elementsToRead * sizeof(int16_t));
                    engine->m_fadeOutPcmReadPos += elementsToRead;
                    fadeOutFramesRead = elementsToRead / 2;
                } else {
                    engine->StopFadeOut();
                }
            }
        }

        if (engine->m_mixBuffer.size() < frameCount * 2) {
            engine->m_mixBuffer.resize(frameCount * 2, 0.0f);
        }

        for (ma_uint32 i = 0; i < frameCount; ++i) {
            float mainVol = 1.0f;
            float fadeOutVol = 0.0f;

            if (engine->m_isCrossfading) {
                if (framesRead > 0 && engine->m_crossfadeFramesTotal > 0) {
                    if (engine->m_crossfadeFramesRemaining > 0) {
                        float progress = 1.0f - (static_cast<float>(engine->m_crossfadeFramesRemaining) / engine->m_crossfadeFramesTotal);
                        float angle = progress * 1.57079632679f;
                        mainVol = std::sin(angle);
                        fadeOutVol = std::cos(angle);
                        engine->m_crossfadeFramesRemaining--;
                    } else {
                        engine->StopFadeOut();
                    }
                } else {
                    // New track is prebuffering: fade out residue gently to 0 instead of blasting at 100% volume
                    if (engine->m_crossfadeFramesTotal > 0 && engine->m_crossfadeFramesRemaining > 0) {
                        float progress = 1.0f - (static_cast<float>(engine->m_crossfadeFramesRemaining) / engine->m_crossfadeFramesTotal);
                        float angle = progress * 1.57079632679f;
                        fadeOutVol = std::cos(angle);
                        engine->m_crossfadeFramesRemaining--;
                    } else {
                        fadeOutVol = 0.0f;
                        engine->StopFadeOut();
                    }
                    mainVol = 0.0f;
                }
            }

            for (int c = 0; c < 2; ++c) {
                int idx = i * 2 + c;
                float s1 = (i < framesRead) ? (static_cast<float>(engine->m_mainBuffer[idx]) / 32768.0f) * mainVol : 0.0f;
                float s2 = 0.0f;
                if (i < fadeOutFramesRead) {
                    float sampleFade = fadeOutVol;
                    // Микросглаживание последних 128 сэмплов для устранения акустического щелчка при обрыве буфера
                    if (fadeOutFramesRead < frameCount && (fadeOutFramesRead - i) < 128) {
                        sampleFade *= static_cast<float>(fadeOutFramesRead - i) / 128.0f;
                    }
                    s2 = (static_cast<float>(engine->m_fadeOutBuffer[idx]) / 32768.0f) * sampleFade;
                }
                engine->m_mixBuffer[idx] = s1 + s2;
            }
        }

        // --- ЭКВАЛАЙЗЕР (32-bit float DSP Biquad in-place [-1.0f, 1.0f]) ---
        if (engine->m_eqEnabled.load(std::memory_order_relaxed) && engine->m_eqFiltersInitialized) {
            for (size_t b = 0; b < EQ_NUM_BANDS; ++b) {
                ma_peak2_process_pcm_frames(&engine->m_eqFilters[b], engine->m_mixBuffer.data(), engine->m_mixBuffer.data(), frameCount);
            }
        }

        // --- ВЫРАВНИВАНИЕ ГРОМКОСТИ / RMS NORMALIZATION & SOFT LIMITER ---
        const ma_uint32 totalSamples = frameCount * 2;
        if (engine->m_isNormalizationEnabled.load(std::memory_order_acquire)) {
            if (totalSamples > 0) {
                float sumSq = 0.0f;
                for (ma_uint32 i = 0; i < totalSamples; ++i) {
                    sumSq += engine->m_mixBuffer[i] * engine->m_mixBuffer[i];
                }
                float blockRms = std::sqrt(sumSq / static_cast<float>(totalSamples));

                // Target RMS ~0.20f (approx -14 dBFS / LUFS)
                constexpr float targetRms = 0.20f;
                // Extremely slow smoothing filter (10-second time constant)
                // Prevents annoying dynamic pumping/breathing between verses and choruses
                constexpr float alpha = 0.0008f;

                if (blockRms > 0.005f) {
                    float targetGain = targetRms / std::max(blockRms, 0.05f);
                    targetGain = std::clamp(targetGain, 0.75f, 1.35f);
                    engine->m_normGain += alpha * (targetGain - engine->m_normGain);
                } else {
                    // Silence or quiet pause: very slowly drift toward neutral gain
                    constexpr float alphaSilence = 0.0002f;
                    engine->m_normGain += alphaSilence * (1.0f - engine->m_normGain);
                }

                // Apply smoothed gain and transparent soft-clip peak limiter
                for (ma_uint32 i = 0; i < totalSamples; ++i) {
                    float s = engine->m_mixBuffer[i] * engine->m_normGain;
                    if (s > 0.95f) {
                        s = 0.95f + 0.05f * std::tanh((s - 0.95f) / 0.05f);
                    } else if (s < -0.95f) {
                        s = -0.95f + 0.05f * std::tanh((s + 0.95f) / 0.05f);
                    }
                    engine->m_mixBuffer[i] = s;
                }
            }
        } else {
            engine->m_normGain = 1.0f;
        }

        int16_t* pOut = static_cast<int16_t*>(pOutput);
        for (ma_uint32 i = 0; i < frameCount * 2; ++i) {
            float val = engine->m_mixBuffer[i] * 32767.0f;
            if (val > 32767.0f) val = 32767.0f;
            if (val < -32768.0f) val = -32768.0f;
            pOut[i] = static_cast<int16_t>(val);
        }

        {
            // Блокировка спектрограммы тоже стала NON-BLOCKING
            std::unique_lock<std::mutex> specLock(engine->m_spectrumMutex, std::try_to_lock);
            if (specLock.owns_lock()) {
                size_t samplesToCopy = std::min(static_cast<size_t>(frameCount), static_cast<size_t>(256));

                if (samplesToCopy > 0 && samplesToCopy < 256) {
                    std::memmove(engine->m_recentSamples.data(),
                                 engine->m_recentSamples.data() + samplesToCopy,
                                 (256 - samplesToCopy) * sizeof(float));
                }

                size_t startIdx = 256 - samplesToCopy;
                size_t pOutStart = frameCount - samplesToCopy;
                for (size_t i = 0; i < samplesToCopy; ++i) {
                    float left = engine->m_mixBuffer[(pOutStart + i) * 2] / 32768.0f;
                    float right = engine->m_mixBuffer[(pOutStart + i) * 2 + 1] / 32768.0f;
                    engine->m_recentSamples[startIdx + i] = (left + right) / 2.0f;
                }
            }
        }

        double currentSec = static_cast<double>(engine->m_playbackFrameCount.load()) / static_cast<double>(SAMPLE_RATE);
        double totalSec = static_cast<double>(engine->m_currentDurationSec);
        double crossfadeSec = engine->m_crossfadeDurationMs.load(std::memory_order_relaxed) / 1000.0;

        // --- ДЕТЕКТОР EOF ---
        if (framesRead == 0 && frameCount > 0 && !engine->m_isPrebuffering.load(std::memory_order_relaxed)) {
            static int s_underflowLogCount = 0;
            if (++s_underflowLogCount <= 5) {
                Logger::Log(LogLevel::WARNING, "audioCallback: underflow! currentSec=" + std::to_string(currentSec) +
                            " totalSec=" + std::to_string(totalSec) +
                            " isNetFin=" + std::to_string(engine->m_isNetworkFinished) +
                            " pcmAvailRead=" + std::to_string(engine->m_pcmBuffer.GetAvailableRead()) +
                            " aacBufSize=" + std::to_string(engine->m_aacBuffer.size()));
            }
            bool isEof = false;
            if (engine->m_decoder) {
                isEof = true;
            } else if (engine->m_isNetworkFinished && engine->m_pcmBuffer.GetAvailableRead() == 0) {
                if (totalSec <= 0.0 || currentSec >= totalSec - 5.0) {
                    isEof = true;
                }
            }

            if (isEof) {
                engine->m_playbackFrameCount = static_cast<ma_uint64>(totalSec * static_cast<double>(SAMPLE_RATE));
                currentSec = totalSec;
            }
        }

        if (totalSec > 0.0 || (framesRead == 0 && engine->m_decoder)) {
            if (totalSec > 0.0 && !engine->m_nearEndTriggered && currentSec >= totalSec - 10.0) {
                engine->m_nearEndTriggered = true;
                engine->m_nearEndSignaled.store(true, std::memory_order_release);
            }

            double endTriggerSec = totalSec;
            if (engine->m_isCrossfadeEnabled.load(std::memory_order_relaxed) && engine->m_crossfadeDurationMs.load(std::memory_order_relaxed) > 0 && totalSec > 0.0) {
                if (!engine->m_seekedNearEnd.load(std::memory_order_acquire)) {
                    // 1.5s lead time ensures next network track prebuffers without cutting into crossfade duration
                    endTriggerSec = totalSec - crossfadeSec - 1.5;
                    if (endTriggerSec < 0.0) endTriggerSec = 0.0;
                }
            }

            if (!engine->m_finishedTriggered && currentSec >= endTriggerSec) {
                engine->m_finishedTriggered = true;
                engine->m_finishedSignaled.store(true, std::memory_order_release);
            }
        }
    }
}

bool MiniaudioEngine::PlayStream(const std::string& url, int durationSec, bool crossfade, const std::string& trackId) {
    m_currentTrackId = trackId;

    QString localPath = PathManager::GetDownloadFilePath(trackId, "mp3");

    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetDownloadFilePath(trackId, "aac");
    }

    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(trackId) + ".mp3";
    }
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(trackId) + ".aac";
    }

    if (trackId.empty() || !QFile::exists(localPath)) {
        return false;
    }

    std::lock_guard<std::mutex> lock(m_audioMutex);

    m_currentDurationSec = durationSec;
    m_nearEndTriggered = false;
    m_finishedTriggered = false;
    m_nearEndSignaled.store(false, std::memory_order_release);
    m_finishedSignaled.store(false, std::memory_order_release);
    m_playbackFrameCount = 0;
    m_seekedNearEnd.store(false, std::memory_order_release);
    m_isPrebuffering.store(false, std::memory_order_release);

    if (crossfade && m_crossfadeDurationMs > 0) {
        InitiateCrossfade();
    } else {
        StopFadeOut();
        m_decoder.reset();
        m_pcmBuffer.Clear();
    }

    ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_s16, 2, SAMPLE_RATE);
    m_decoder.reset(new ma_decoder);

#ifdef _WIN32
    std::wstring wPath = localPath.toStdWString();
    if (ma_decoder_init_file_w(wPath.c_str(), &decoderConfig, m_decoder.get()) != MA_SUCCESS) {
#else
    if (ma_decoder_init_file(localPath.toStdString().c_str(), &decoderConfig, m_decoder.get()) != MA_SUCCESS) {
#endif
        m_decoder.reset();
        Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to init decoder for file: " + localPath.toStdString());
        return false;
    }

    m_isPlaying = true;
    ma_device_start(&m_device);
    Logger::Log(LogLevel::INFO, "Miniaudio: Playing local file -> " + localPath.toStdString());
    return true;
}

void MiniaudioEngine::Pause() {
    if (m_isDeviceInitialized && m_isPlaying) {
        m_isPlaying = false;
        ma_device_stop(&m_device);
    }
}

void MiniaudioEngine::Resume() {
    if (m_isDeviceInitialized && !m_isPlaying) {
        m_isPlaying = true;
        ma_device_start(&m_device);
    }
}

void MiniaudioEngine::SetVolume(float volume) {
    m_volume = volume;

    if (m_volume < 0.0f) m_volume = 0.0f;
    if (m_volume > 1.0f) m_volume = 1.0f;

    if (m_isDeviceInitialized) {
        float actualVolume = std::pow(m_volume, 3.0f);
        ma_device_set_master_volume(&m_device, actualVolume);
    }
}

void MiniaudioEngine::PushNetworkData(const uint8_t* data, size_t size) {
    {
        std::lock_guard<std::mutex> lock(m_networkMutex);
        m_aacBuffer.insert(m_aacBuffer.end(), data, data + size);
        size_t mp3Remaining = (m_mp3Buffer.size() > m_mp3ReadOffset) ? (m_mp3Buffer.size() - m_mp3ReadOffset) : 0;
        m_atomicNetworkBufferSize.store(m_aacBuffer.size() + mp3Remaining, std::memory_order_relaxed);
    }
    m_decodeCv.notify_one();
}

size_t MiniaudioEngine::GetNetworkBufferSize() const {
    return m_atomicNetworkBufferSize.load(std::memory_order_relaxed);
}

void MiniaudioEngine::DecodeLoop() {
    std::vector<uint8_t> localChunk;

    while (m_isDecoding) {
        if (m_demuxerResetRequested.exchange(false, std::memory_order_acq_rel)) {
            m_demuxer.Reset(m_demuxerPreserveFormat.load(std::memory_order_acquire));
        }

        {
            std::unique_lock<std::mutex> lock(m_networkMutex);
            m_decodeCv.wait(lock, [this]() {
                bool hasAac = (m_aacBuffer.size() >= 188) || (m_isNetworkFinished && !m_aacBuffer.empty());
                bool hasMp3 = (m_mp3Buffer.size() - m_mp3ReadOffset >= 8192) ||
                              (m_isNetworkFinished && m_mp3Buffer.size() > m_mp3ReadOffset);
                bool resetReq = m_demuxerResetRequested.load(std::memory_order_acquire);
                return !m_isDecoding || hasAac || hasMp3 || resetReq;
            });

            if (!m_isDecoding) break;

            if (m_demuxerResetRequested.exchange(false, std::memory_order_acq_rel)) {
                m_demuxer.Reset(m_demuxerPreserveFormat.load(std::memory_order_acquire));
            }

            if (m_aacBuffer.empty() && (m_mp3Buffer.size() <= m_mp3ReadOffset)) {
                if (m_isNetworkFinished) {
                    lock.unlock();
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
                continue;
            }

            if (!m_aacBuffer.empty()) {
                if (!m_demuxer.IsTsStreamDetermined()) {
                    m_demuxer.DetermineStreamType(m_aacBuffer.data(), m_aacBuffer.size());
                }

                size_t take = std::min(m_aacBuffer.size(), static_cast<size_t>(65536));
                if (m_demuxer.IsTsStream() && m_aacBuffer.size() > take) {
                    take -= (take % 188);
                    if (take == 0) take = 188;
                }
                localChunk.assign(m_aacBuffer.begin(), m_aacBuffer.begin() + take);
                m_aacBuffer.erase(m_aacBuffer.begin(), m_aacBuffer.begin() + take);
                size_t mp3Remaining = (m_mp3Buffer.size() > m_mp3ReadOffset) ? (m_mp3Buffer.size() - m_mp3ReadOffset) : 0;
                m_atomicNetworkBufferSize.store(m_aacBuffer.size() + mp3Remaining, std::memory_order_relaxed);
            }
        } // m_networkMutex unlocked

        uint64_t chunkGen = m_seekGeneration.load(std::memory_order_acquire);
        m_currentDecodeGen.store(chunkGen, std::memory_order_release);

        while (m_isDecoding && m_pcmBuffer.GetAvailableWrite() < 176400) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            if (m_seekGeneration.load(std::memory_order_acquire) != chunkGen) break;
        }
        if (!m_isDecoding) break;
        if (m_seekGeneration.load(std::memory_order_acquire) != chunkGen) {
            localChunk.clear();
            m_demuxer.Reset(true);
            continue;
        }

        if (!localChunk.empty()) {
            if (!m_demuxer.IsTsStreamDetermined()) {
                m_demuxer.DetermineStreamType(localChunk.data(), localChunk.size());
            }

            m_demuxer.ProcessBytes(localChunk.data(), localChunk.size());

            if (m_demuxer.IsTsStreamDetermined() && !m_demuxer.IsTsStream()) {
                if (m_seekGeneration.load(std::memory_order_acquire) == chunkGen) {
                    DecodeMp3Payload(nullptr, 0);
                }
            }
            localChunk.clear();
        }

        if (m_seekGeneration.load(std::memory_order_acquire) == chunkGen) {
            DecodeMp3Payload(nullptr, 0);
        }
    }
}

void MiniaudioEngine::EnsureResampler(ma_uint32 inSampleRate) {
    std::lock_guard<std::mutex> lock(m_resamplerMutex);
    if (inSampleRate == 0 || inSampleRate == SAMPLE_RATE) {
        if (m_isResamplerInitialized) {
            ma_resampler_uninit(&m_resampler, NULL);
            m_isResamplerInitialized = false;
            m_currentInputSampleRate = 0;
        }
        return;
    }

    if (m_isResamplerInitialized && m_currentInputSampleRate == inSampleRate) {
        return;
    }

    if (m_isResamplerInitialized) {
        ma_resampler_uninit(&m_resampler, NULL);
        m_isResamplerInitialized = false;
        m_currentInputSampleRate = 0;
    }

    ma_resampler_config config = ma_resampler_config_init(
        ma_format_s16,
        2,
        inSampleRate,
        SAMPLE_RATE,
        ma_resample_algorithm_linear
    );

    if (ma_resampler_init(&config, NULL, &m_resampler) == MA_SUCCESS) {
        m_isResamplerInitialized = true;
        m_currentInputSampleRate = inSampleRate;
        Logger::Log(LogLevel::INFO, "Miniaudio: Initialized resampler: " +
                    std::to_string(inSampleRate) + "Hz -> " + std::to_string(SAMPLE_RATE) + "Hz");
    } else {
        Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to init resampler for " +
                    std::to_string(inSampleRate) + "Hz");
    }
}

void MiniaudioEngine::CleanupResampler() {
    std::lock_guard<std::mutex> lock(m_resamplerMutex);
    if (m_isResamplerInitialized) {
        ma_resampler_uninit(&m_resampler, NULL);
        m_isResamplerInitialized = false;
        m_currentInputSampleRate = 0;
    }
}

void MiniaudioEngine::DecodeAACFrames() {
    // Вся логика декодирования теперь работает в неблокирующем цикле DecodeLoop
}

void MiniaudioEngine::DecodeAacPayload(const uint8_t* payload, size_t payloadSize) {
    if (!payload || payloadSize == 0) return;
    std::lock_guard<std::mutex> decLock(m_decoderMutex);
    if (!m_aacDecoder) return;

    UCHAR* pBuffer = const_cast<UCHAR*>(payload);
    UINT bufferSize = static_cast<UINT>(payloadSize);
    UINT bytesValid = bufferSize;

    int16_t pcmBuf[4096];
    int16_t stereoBuf[4096 * 2];
    int16_t resampledBuf[8192 * 2];

    while (bytesValid > 0) {
        UINT prevBytesValid = bytesValid;
        AAC_DECODER_ERROR fillErr = aacDecoder_Fill(m_aacDecoder, &pBuffer, &bufferSize, &bytesValid);
        if (fillErr != AAC_DEC_OK) {
            Logger::Log(LogLevel::ERROR, "aacDecoder_Fill error: 0x" + QString::number(fillErr, 16).toStdString());
            break;
        }

        bool decodedAny = false;
        while (true) {
            AAC_DECODER_ERROR err = aacDecoder_DecodeFrame(m_aacDecoder, pcmBuf, 4096, 0);

            if (err == AAC_DEC_NOT_ENOUGH_BITS) break;
            if (err != AAC_DEC_OK) {
                static int s_errCount = 0;
                if (++s_errCount <= 10) {
                    Logger::Log(LogLevel::ERROR, "aacDecoder_DecodeFrame error: 0x" + QString::number(err, 16).toStdString());
                }
                break;
            }

            decodedAny = true;
            CStreamInfo* info = aacDecoder_GetStreamInfo(m_aacDecoder);
            if (info && info->numChannels > 0) {
                ma_uint32 framesToOutput = info->frameSize;
                int16_t* pcmDataPtr = nullptr;

                if (info->numChannels == 1) {
                    int count = std::min<int>(info->frameSize, 4096);
                    for (int i = 0; i < count; ++i) {
                        stereoBuf[i * 2]     = pcmBuf[i];
                        stereoBuf[i * 2 + 1] = pcmBuf[i];
                    }
                    pcmDataPtr = stereoBuf;
                } else {
                    pcmDataPtr = pcmBuf;
                }

                ma_uint32 aacRate = (info->sampleRate > 0) ? static_cast<ma_uint32>(info->sampleRate) : SAMPLE_RATE;
                EnsureResampler(aacRate);

                if (m_isResamplerInitialized) {
                    std::lock_guard<std::mutex> resLock(m_resamplerMutex);
                    ma_uint64 inFrames = framesToOutput;
                    ma_uint64 outFrames = 8192;
                    ma_result r = ma_resampler_process_pcm_frames(&m_resampler, pcmDataPtr, &inFrames, resampledBuf, &outFrames);
                    if (r == MA_SUCCESS) {
                        framesToOutput = static_cast<ma_uint32>(outFrames);
                        pcmDataPtr = resampledBuf;
                    }
                }

                ma_uint64 discard = m_networkDiscardFrames.load();
                if (discard > 0) {
                    ma_uint64 framesToDrop = std::min<ma_uint64>(discard, framesToOutput);
                    m_networkDiscardFrames -= framesToDrop;
                    framesToOutput -= framesToDrop;
                    pcmDataPtr += (framesToDrop * 2);
                }

                if (framesToOutput > 0) {
                    if (m_seekGeneration.load(std::memory_order_acquire) != m_currentDecodeGen.load(std::memory_order_acquire)) break;
                    size_t bytesToOutput = framesToOutput * 2 * sizeof(int16_t);
                    while (m_isDecoding && m_pcmBuffer.GetAvailableWrite() < bytesToOutput) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                        if (m_seekGeneration.load(std::memory_order_acquire) != m_currentDecodeGen.load(std::memory_order_acquire)) break;
                    }
                    if (!m_isDecoding || m_seekGeneration.load(std::memory_order_acquire) != m_currentDecodeGen.load(std::memory_order_acquire)) break;
                    m_pcmBuffer.Write(reinterpret_cast<uint8_t*>(pcmDataPtr), bytesToOutput);
                }
            }
        }

        if (bytesValid == prevBytesValid && !decodedAny) {
            break;
        }
    }
}

void MiniaudioEngine::DecodeMp3Payload(const uint8_t* payload, size_t payloadSize) {
    std::lock_guard<std::mutex> decLock(m_decoderMutex);
    if (payload && payloadSize > 0) {
        m_mp3Buffer.insert(m_mp3Buffer.end(), payload, payload + payloadSize);
    }

    static constexpr size_t kMinBufferForDecode = 8192;
    static constexpr size_t kMaxFrameSize = 2048;

    bool isEof = m_isNetworkFinished && m_aacBuffer.empty();

    if (!isEof && (m_mp3Buffer.size() - m_mp3ReadOffset < kMinBufferForDecode)) {
        return;
    }

    int16_t pcmBuf[MINIMP3_MAX_SAMPLES_PER_FRAME];
    int16_t stereoBuf[MINIMP3_MAX_SAMPLES_PER_FRAME * 2];
    int16_t resampledBuf[8192 * 2];
    mp3dec_frame_info_t info;

    while (m_mp3Buffer.size() - m_mp3ReadOffset > 0) {
        if (m_pcmBuffer.GetAvailableWrite() < 176400) {
            break;
        }

        if (!isEof && (m_mp3Buffer.size() - m_mp3ReadOffset < kMaxFrameSize)) {
            break;
        }

        int samples = mp3dec_decode_frame(&m_mp3Decoder,
                                          m_mp3Buffer.data() + m_mp3ReadOffset,
                                          static_cast<int>(m_mp3Buffer.size() - m_mp3ReadOffset),
                                          pcmBuf, &info);

        if (info.frame_bytes == 0) {
            break;
        }

        if (samples == 0) {
            if (info.frame_bytes <= (m_mp3Buffer.size() - m_mp3ReadOffset)) {
                m_mp3ReadOffset += info.frame_bytes;
            } else {
                m_mp3ReadOffset = m_mp3Buffer.size();
            }
            continue;
        }

        if (info.channels > 0) {
            ma_uint32 framesToOutput = samples;
            int16_t* pcmDataPtr = nullptr;

            if (info.channels == 1) {
                int count = std::min<int>(samples, MINIMP3_MAX_SAMPLES_PER_FRAME);
                for (int i = 0; i < count; ++i) {
                    stereoBuf[i * 2]     = pcmBuf[i];
                    stereoBuf[i * 2 + 1] = pcmBuf[i];
                }
                pcmDataPtr = stereoBuf;
            } else {
                pcmDataPtr = pcmBuf;
            }

            ma_uint32 mp3Rate = (info.hz > 0) ? static_cast<ma_uint32>(info.hz) : SAMPLE_RATE;
            EnsureResampler(mp3Rate);

            if (m_isResamplerInitialized) {
                std::lock_guard<std::mutex> resLock(m_resamplerMutex);
                ma_uint64 inFrames = framesToOutput;
                ma_uint64 outFrames = 8192;
                ma_result r = ma_resampler_process_pcm_frames(&m_resampler, pcmDataPtr, &inFrames, resampledBuf, &outFrames);
                if (r == MA_SUCCESS) {
                    framesToOutput = static_cast<ma_uint32>(outFrames);
                    pcmDataPtr = resampledBuf;
                }
            }

            ma_uint64 discard = m_networkDiscardFrames.load();
            if (discard > 0) {
                ma_uint64 framesToDrop = std::min<ma_uint64>(discard, framesToOutput);
                m_networkDiscardFrames -= framesToDrop;
                framesToOutput -= framesToDrop;
                pcmDataPtr += (framesToDrop * 2);
            }

            if (framesToOutput > 0 && m_seekGeneration.load(std::memory_order_acquire) == m_currentDecodeGen.load(std::memory_order_acquire)) {
                size_t bytesToOutput = framesToOutput * 2 * sizeof(int16_t);
                m_pcmBuffer.Write(reinterpret_cast<uint8_t*>(pcmDataPtr), bytesToOutput);
            }
        }

        m_mp3ReadOffset += info.frame_bytes;
    }

    if (m_mp3ReadOffset >= m_mp3Buffer.size()) {
        m_mp3Buffer.clear();
        m_mp3ReadOffset = 0;
    } else if (m_mp3ReadOffset >= 32768) {
        m_mp3Buffer.erase(m_mp3Buffer.begin(), m_mp3Buffer.begin() + m_mp3ReadOffset);
        m_mp3ReadOffset = 0;
    }
}

void MiniaudioEngine::ClearBuffers(bool crossfade, int nextDurationSec) {
    m_seekGeneration.fetch_add(1, std::memory_order_release);
    m_isNetworkFinished = false;
    m_wasBufferPaused.store(false, std::memory_order_release);
    m_isPrebuffering.store(true, std::memory_order_release);

    {
        std::lock_guard<std::mutex> decLock(m_decoderMutex);
        std::lock_guard<std::mutex> netLock(m_networkMutex);
        std::lock_guard<std::mutex> lock(m_audioMutex);

        m_currentDurationSec = nextDurationSec;
        m_nearEndTriggered = false;
        m_finishedTriggered = false;
        m_nearEndSignaled.store(false, std::memory_order_release);
        m_finishedSignaled.store(false, std::memory_order_release);
        m_seekedNearEnd.store(false, std::memory_order_release);
        m_playbackFrameCount = 0;
        m_networkDiscardFrames = 0;
        m_normGain = std::clamp(m_normGain, 0.85f, 1.15f);

        if (crossfade && m_crossfadeDurationMs > 0) {
            InitiateCrossfade();
        } else {
            StopFadeOut();
            m_decoder.reset();
            m_pcmBuffer.Clear();
        }

        m_aacBuffer.clear();
        m_aacBuffer.shrink_to_fit();
        m_mp3Buffer.clear();
        m_mp3Buffer.shrink_to_fit();
        m_mp3ReadOffset = 0;
        m_demuxerPreserveFormat.store(false, std::memory_order_release);
        m_demuxerResetRequested.store(true, std::memory_order_release);
        m_atomicNetworkBufferSize.store(0, std::memory_order_relaxed);
        if (m_aacDecoder) {
            aacDecoder_Close(m_aacDecoder);
            m_aacDecoder = aacDecoder_Open(TT_MP4_ADTS, 1);
            if (m_aacDecoder) {
                aacDecoder_SetParam(m_aacDecoder, AAC_CONCEAL_METHOD, 0);
            }
        }
        mp3dec_init(&m_mp3Decoder);
        CleanupResampler();
    }
    m_decodeCv.notify_all();
}

void MiniaudioEngine::PrepareCrossfade() {
    std::lock_guard<std::mutex> lock(m_audioMutex);
    InitiateCrossfade();
}

void MiniaudioEngine::InitiateCrossfade() {
    if (m_isCrossfading && (!m_fadeOutPcm.empty() || m_fadeOutDecoder)) {
        m_pcmBuffer.Clear();
        return;
    }

    StopFadeOut();

    if (m_decoder) {
        m_fadeOutDecoder = std::move(m_decoder);
        m_fadeOutIsLocal = true;
    } else {
        m_fadeOutIsLocal = false;
        m_fadeOutPcm.clear();
        m_fadeOutPcmReadPos = 0;
        size_t avail = m_pcmBuffer.GetAvailableRead();
        size_t frameBytes = 2 * sizeof(int16_t);
        size_t safeBytesToRead = (avail / frameBytes) * frameBytes;
        if (safeBytesToRead > 0) {
            m_fadeOutPcm.resize(safeBytesToRead / sizeof(int16_t));
            m_pcmBuffer.Read(reinterpret_cast<uint8_t*>(m_fadeOutPcm.data()), safeBytesToRead);
        }
    }
    m_pcmBuffer.Clear();

    if (m_fadeOutDecoder || !m_fadeOutPcm.empty()) {
        ma_uint32 targetFrames = static_cast<ma_uint32>((m_crossfadeDurationMs.load(std::memory_order_relaxed) / 1000.0) * SAMPLE_RATE);
        m_crossfadeFramesTotal = targetFrames;
        m_crossfadeFramesRemaining = targetFrames;
        m_isCrossfading = (targetFrames > 0);
        Logger::Log(LogLevel::INFO, "Miniaudio: InitiateCrossfade started (fadeOutFrames=" +
                    std::to_string(m_fadeOutIsLocal ? 0 : (m_fadeOutPcm.size() / 2)) +
                    ", targetFrames=" + std::to_string(targetFrames) + ")");
    } else {
        m_isCrossfading = false;
        Logger::Log(LogLevel::WARNING, "Miniaudio: InitiateCrossfade skipped (no audio frames to fade out)");
    }
}

void MiniaudioEngine::StopFadeOut() {
    m_fadeOutDecoder.reset();
    m_fadeOutPcm.clear();
    m_fadeOutPcm.shrink_to_fit();
    m_isCrossfading = false;
}

void MiniaudioEngine::PollEvents() {
    if (m_nearEndSignaled.exchange(false, std::memory_order_acq_rel)) {
        if (OnTrackNearEnd) {
            OnTrackNearEnd();
        }
    }

    if (m_finishedSignaled.exchange(false, std::memory_order_acq_rel)) {
        if (OnTrackFinished) {
            OnTrackFinished();
        }
    }

    if (m_wasBufferPaused.load(std::memory_order_relaxed)) {
        size_t currentBuf = m_atomicNetworkBufferSize.load(std::memory_order_relaxed);
        if (currentBuf < 512 * 1024) {
            m_wasBufferPaused.store(false, std::memory_order_release);
            if (OnBufferLowWatermark) {
                OnBufferLowWatermark();
            }
        }
    }
}

void MiniaudioEngine::InitEqualizer() {
    LoadEqualizerConfig();

    for (size_t b = 0; b < EQ_NUM_BANDS; ++b) {
        ma_peak2_config config = ma_peak2_config_init(
            ma_format_f32,
            2,
            SAMPLE_RATE,
            static_cast<double>(m_eqGains[b]),
            EQ_Q,
            EQ_FREQUENCIES[b]
        );
        ma_result res = ma_peak2_init(&config, nullptr, &m_eqFilters[b]);
        if (res != MA_SUCCESS) {
            Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to init EQ filter for band " + std::to_string(b));
        }
    }
    m_eqFiltersInitialized = true;
    Logger::Log(LogLevel::INFO, "Miniaudio: 10-band equalizer initialized (f32 DSP).");
}

void MiniaudioEngine::SetEqualizerEnabled(bool enabled) {
    m_eqEnabled.store(enabled, std::memory_order_relaxed);
    SaveEqualizerConfig();
}

bool MiniaudioEngine::IsEqualizerEnabled() const {
    return m_eqEnabled.load(std::memory_order_relaxed);
}

void MiniaudioEngine::SetEqualizerBandGain(int bandIndex, float gainDb) {
    if (bandIndex < 0 || bandIndex >= static_cast<int>(EQ_NUM_BANDS)) return;
    gainDb = std::clamp(gainDb, -12.0f, 12.0f);
    m_eqGains[bandIndex] = gainDb;

    if (m_eqFiltersInitialized) {
        std::lock_guard<std::mutex> lock(m_audioMutex);
        ma_peak2_config config = ma_peak2_config_init(
            ma_format_f32,
            2,
            SAMPLE_RATE,
            static_cast<double>(gainDb),
            EQ_Q,
            EQ_FREQUENCIES[bandIndex]
        );
        ma_peak2_reinit(&config, &m_eqFilters[bandIndex]);
    }
    SaveEqualizerConfig();
}

float MiniaudioEngine::GetEqualizerBandGain(int bandIndex) const {
    if (bandIndex < 0 || bandIndex >= static_cast<int>(EQ_NUM_BANDS)) return 0.0f;
    return m_eqGains[bandIndex];
}

void MiniaudioEngine::SetEqualizerBands(const std::vector<float>& gainsDb) {
    std::lock_guard<std::mutex> lock(m_audioMutex);
    for (size_t b = 0; b < EQ_NUM_BANDS && b < gainsDb.size(); ++b) {
        float gain = std::clamp(gainsDb[b], -12.0f, 12.0f);
        m_eqGains[b] = gain;
        if (m_eqFiltersInitialized) {
            ma_peak2_config config = ma_peak2_config_init(
                ma_format_f32,
                2,
                SAMPLE_RATE,
                static_cast<double>(gain),
                EQ_Q,
                EQ_FREQUENCIES[b]
            );
            ma_peak2_reinit(&config, &m_eqFilters[b]);
        }
    }
    SaveEqualizerConfig();
}

std::vector<float> MiniaudioEngine::GetEqualizerBands() const {
    return std::vector<float>(m_eqGains.begin(), m_eqGains.end());
}

void MiniaudioEngine::SetEqualizerPreset(const std::string& presetName) {
    m_eqPreset = presetName;
    SaveEqualizerConfig();
}

std::string MiniaudioEngine::GetEqualizerPreset() const {
    return m_eqPreset;
}

void MiniaudioEngine::SaveEqualizerConfig() {
    QSettings settings("config.ini", QSettings::IniFormat);
    settings.beginGroup("Equalizer");
    settings.setValue("Enabled", m_eqEnabled.load(std::memory_order_relaxed));
    settings.setValue("Preset", QString::fromStdString(m_eqPreset));
    QStringList gainsList;
    for (size_t b = 0; b < EQ_NUM_BANDS; ++b) {
        gainsList.append(QString::number(m_eqGains[b], 'f', 1));
    }
    settings.setValue("Bands", gainsList.join(","));
    settings.endGroup();
}

void MiniaudioEngine::LoadEqualizerConfig() {
    QSettings settings("config.ini", QSettings::IniFormat);
    settings.beginGroup("Equalizer");
    m_eqEnabled.store(settings.value("Enabled", false).toBool(), std::memory_order_relaxed);
    m_eqPreset = settings.value("Preset", "Flat").toString().toStdString();
    QString bandsStr = settings.value("Bands", "").toString();
    settings.endGroup();

    if (!bandsStr.isEmpty()) {
        QStringList parts = bandsStr.split(",");
        for (int i = 0; i < parts.size() && i < static_cast<int>(EQ_NUM_BANDS); ++i) {
            bool ok = false;
            float val = parts[i].trimmed().toFloat(&ok);
            if (ok) {
                m_eqGains[i] = std::clamp(val, -12.0f, 12.0f);
            }
        }
    } else {
        m_eqGains.fill(0.0f);
    }
}

void MiniaudioEngine::SetNormalizationEnabled(bool enabled) {
    m_isNormalizationEnabled.store(enabled, std::memory_order_release);
    if (!enabled) {
        m_normGain = std::clamp(m_normGain, 0.85f, 1.15f);
    }
}

bool MiniaudioEngine::IsNormalizationEnabled() const {
    return m_isNormalizationEnabled.load(std::memory_order_acquire);
}
```

## File: core/audio/miniaudio/MiniaudioEngine.h
```c
#pragma once
#include "core/audio/IAudioEngine.h"
#include "miniaudio.h"
#include "minimp3.h"
#include "utils/buffer/RingBuffer.h"
#include "aacdecoder_lib.h"
#include "utils/parser/MpegTsDemuxer.h"
#include <core/audio/fourierTransform/FourierTransform.h>

#include <string>
#include <atomic>
#include <vector>
#include <array>
#include <mutex>
#include <memory>
#include <thread>
#include <condition_variable>


class MiniaudioEngine : public IAudioEngine {
public:
    MiniaudioEngine();
    ~MiniaudioEngine() override;

    bool Init() override;
    bool PlayStream(const std::string& url, int durationSec, bool crossfade, const std::string& trackId) override;
    void Pause() override;
    void Resume() override;
    void SetVolume(float volume) override;
    void SetPositionSeconds(double pos) override;

    float GetVolume() const override;
    bool IsPlaying() const override;
    double GetPositionSeconds() const override;
    double GetLengthSeconds() const override;
    std::vector<float> GetSpectrumData() override;

    // Метод, куда NetworkStreamer будет пушить скачанные байты AAC
    void PushNetworkData(const uint8_t* data, size_t size) override;
    void ClearBuffers(bool crossfade = false, int nextDurationSec = 0) override;
    void PollEvents() override;
    size_t GetNetworkBufferSize() const override;
    void SetBufferPaused(bool paused) override {
        m_wasBufferPaused.store(paused, std::memory_order_release);
    }

    void SetNetworkSkipSeconds(double seconds) override {
        m_networkDiscardFrames = static_cast<ma_uint64>(seconds * SAMPLE_RATE);
    }

    void SetNetworkStreamFinished() override {
        m_isNetworkFinished = true;
        m_decodeCv.notify_all();
    }

    void SetCrossfadeEnabled(bool enabled) override { m_isCrossfadeEnabled.store(enabled, std::memory_order_release); }
    bool IsCrossfadeEnabled() const override { return m_isCrossfadeEnabled.load(std::memory_order_acquire); }
    void SetCrossfadeDurationMs(int ms) override { m_crossfadeDurationMs.store(ms, std::memory_order_release); }
    int GetCrossfadeDurationMs() const override { return m_crossfadeDurationMs.load(std::memory_order_acquire); }
    void PrepareCrossfade() override;

    void SetEqualizerEnabled(bool enabled) override;
    bool IsEqualizerEnabled() const override;
    void SetEqualizerBandGain(int bandIndex, float gainDb) override;
    float GetEqualizerBandGain(int bandIndex) const override;
    void SetEqualizerBands(const std::vector<float>& gainsDb) override;
    std::vector<float> GetEqualizerBands() const override;
    void SetEqualizerPreset(const std::string& presetName) override;
    std::string GetEqualizerPreset() const override;

    void SetNormalizationEnabled(bool enabled) override;
    bool IsNormalizationEnabled() const override;

    static constexpr int SAMPLE_RATE = 44100;

private:
    static void DataCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);
    void DecodeAACFrames();   // функция для декодирования ADTS пакетов
    void InitiateCrossfade(); // Вспомогательный метод кроссфейда
    void StopFadeOut();       // Вспомогательный метод очистки затухания
    void DecodeLoop();

    // Кастомный удалитель для декодера
    struct DecoderDeleter {
        void operator()(ma_decoder* dec) const {
            if (dec) {
                ma_decoder_uninit(dec);
                delete dec;
            }
        }
    };

    ma_device m_device;
    std::thread m_decodeThread;
    std::atomic<bool> m_isDecoding{false};
    std::condition_variable m_decodeCv;
    std::vector<int16_t> m_mainBuffer;
    std::vector<int16_t> m_fadeOutBuffer;
    std::vector<float> m_mixBuffer;                                 // Буфер для микширования и 32-bit float DSP эквалайзера
    bool m_isDeviceInitialized = false;
    float m_volume = 1.0f;
    std::atomic<bool> m_isPlaying = false;
    std::unique_ptr<ma_decoder, DecoderDeleter> m_decoder;          // Декодер для чтения файлов
    bool m_isDecoderInitialized = false;                            // Флаг состояния декодера
    std::mutex m_audioMutex;                                        // Защита от конфликта потоков

    std::mutex m_decoderMutex;                                      // Защита декодеров (AAC/MP3) от одновременного ресета
    HANDLE_AACDECODER m_aacDecoder = nullptr;                       // Указатель на FDK-AAC декодер
    RingBuffer m_pcmBuffer;                                         // Потокобезопасный буфер для PCM
    std::vector<uint8_t> m_aacBuffer;                               // Временный буфер для сырых скачанных данных
    mutable std::mutex m_networkMutex;                              // Защита буфера скачивания
    std::atomic<size_t> m_atomicNetworkBufferSize{0};               // Неблокирующий размер сетевого буфера
    std::atomic<ma_uint64> m_playbackFrameCount{0};
    std::atomic<uint64_t> m_seekGeneration{0};
    std::atomic<uint64_t> m_currentDecodeGen{0};
    std::atomic<bool> m_isPrebuffering{true};

    // --- ПЕРЕМЕННЫЕ КРОССФЕЙДА И ТАЙМИНГОВ ---
    std::atomic<bool> m_isCrossfadeEnabled{false};
    std::atomic<int> m_crossfadeDurationMs{3000};
    int m_currentDurationSec = 0;
    bool m_nearEndTriggered = false;
    bool m_finishedTriggered = false;
    std::atomic<bool> m_nearEndSignaled{false};
    std::atomic<bool> m_finishedSignaled{false};
    std::atomic<bool> m_seekedNearEnd{false};

    bool m_isCrossfading = false;
    ma_uint32 m_crossfadeFramesTotal = 0;
    ma_uint32 m_crossfadeFramesRemaining = 0;

    bool m_fadeOutIsLocal = false;
    std::unique_ptr<ma_decoder, DecoderDeleter> m_fadeOutDecoder;
    std::vector<int16_t> m_fadeOutPcm;
    size_t m_fadeOutPcmReadPos = 0;
    // -----------------------------------------

    void DecodeAacPayload(const uint8_t* payload, size_t payloadSize);
    void DecodeMp3Payload(const uint8_t* payload, size_t payloadSize);

    // --- РЕСЕМПЛЕР СЕТЕВОГО ПОТОКА ---
    void EnsureResampler(ma_uint32 inSampleRate);
    void CleanupResampler();
    ma_resampler m_resampler;
    bool m_isResamplerInitialized = false;
    ma_uint32 m_currentInputSampleRate = 0;
    std::mutex m_resamplerMutex;

    mp3dec_t m_mp3Decoder;
    std::vector<uint8_t> m_mp3Buffer;
    size_t m_mp3ReadOffset = 0;
    MpegTsDemuxer m_demuxer;
    std::atomic<bool> m_demuxerResetRequested{false};
    std::atomic<bool> m_demuxerPreserveFormat{false};

    // --- ПЕРЕМЕННЫЕ ВИЗУАЛИЗАТОРА ---
    static constexpr size_t FFT_SIZE = 256;
    mutable std::mutex m_spectrumMutex;
    std::vector<float> m_recentSamples = std::vector<float>(FFT_SIZE, 0.0f);
    std::array<double, FFT_SIZE> m_hannWindow{};
    std::vector<Complex> m_fftComplexData;

    std::string m_currentTrackId;
    std::atomic<ma_uint64> m_networkDiscardFrames{0};

    std::atomic<bool> m_isNetworkFinished{false};
    std::atomic<bool> m_wasBufferPaused{false};

    FastFourierTransform m_fft{FFT_SIZE};
    
    // --- ПЕРЕМЕННЫЕ ЭКВАЛАЙЗЕРА ---
    static constexpr size_t EQ_NUM_BANDS = 10;
    static constexpr double EQ_FREQUENCIES[EQ_NUM_BANDS] = {
        31.0, 62.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0
    };
    static constexpr double EQ_Q = 1.414;

    void InitEqualizer();
    void SaveEqualizerConfig();
    void LoadEqualizerConfig();

    std::atomic<bool> m_eqEnabled{false};
    std::string m_eqPreset = "Flat";
    std::array<float, EQ_NUM_BANDS> m_eqGains{};
    std::array<ma_peak2, EQ_NUM_BANDS> m_eqFilters{};
    bool m_eqFiltersInitialized = false;

    // --- ПЕРЕМЕННЫЕ ВЫРАВНИВАНИЯ ГРОМКОСТИ (НОРМАЛИЗАЦИЯ) ---
    std::atomic<bool> m_isNormalizationEnabled{true};
    float m_normGain{1.0f};
};
```

## File: core/audio/playback/PlaybackController.cpp
```cpp
#include "PlaybackController.h"
#include "core/audio/IAudioEngine.h"
#include "core/playlist/PlaylistManager.h"
#include "core/api/IAudioProvider.h"
#include "services/network/NetworkStreamer.h"
#include "services/downloader/TrackDownloader.h"
#include "services/config/ConfigurationService.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"

#include <QFile>
#include <QTimer>
#include <QPointer>
#include <QCoreApplication>
#include <QSettings>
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
        if (m_currentStreamBuffer.size() < 6 * 1024 * 1024) {
            m_currentStreamBuffer.append(data);
        }
    });

    connect(&m_streamer, &NetworkStreamer::DownloadError, this, [this](const std::string& err) {
        Logger::Log(LogLevel::WARNING, "PlaybackController: Streamer download error: " + err);
        m_streamErrorCount++;
        IAudioProvider* provider = (m_providerResolver && !m_currentPlayingTrack.source.empty())
            ? m_providerResolver(m_currentPlayingTrack.source)
            : m_currentProvider;

        if (m_streamErrorCount <= 1 && !m_currentPlayingTrack.artist.empty() && provider) {
            std::string query = m_currentPlayingTrack.artist + " " + m_currentPlayingTrack.title;
            Logger::Log(LogLevel::INFO, "PlaybackController: Stream failed with HTTP error, attempting fallback search: " + query);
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
                        return;
                    }
                }
                Logger::Log(LogLevel::WARNING, "PlaybackController: No alternative URL found via search. Advancing to next track.");
                safeThis->m_streamErrorCount = 0;
                safeThis->m_playlist.Next();
            });
            return;
        }

        Logger::Log(LogLevel::WARNING, "PlaybackController: Skipping track due to stream errors.");
        m_streamErrorCount = 0;
        m_playlist.Next();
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
    if (m_currentProvider) {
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
    m_streamer.StopDownload();
    m_audio.ClearBuffers(false, 0);
    m_audio.Pause();
    m_preloadedTrack = Track();
    m_cachedNextUrl = "";
    m_savedPosition = 0.0;
    m_savedPositionTrackId = "";
}

void PlaybackController::CancelPlaybackAndRetries() {
    if (m_debounceTimer) {
        m_debounceTimer->stop();
    }
    m_playbackGeneration.fetch_add(1, std::memory_order_relaxed);
    CancelProviderFetch();
    CancelPreload();
    m_streamer.StopDownload();
    m_audio.Pause();
    m_audio.ClearBuffers(false, 0);
    Logger::Log(LogLevel::INFO, "PlaybackController: Playback and retries cancelled.");
}

void PlaybackController::HandleTrackFinished() {
    Logger::Log(LogLevel::INFO, "PlaybackController: Auto-switching to next track...");
    m_playlist.Next();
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
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetDownloadFilePath(track.GetSafeFilename(), "aac");
    }
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(track.GetSafeFilename()) + ".mp3";
    }
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(track.GetSafeFilename()) + ".aac";
    }
    bool isDownloaded = QFile::exists(localPath);

    // 0. RAM-кэш предыдущего трека i-1 (мгновенный возврат без сетевых запросов)
    if (attempt == 1 && !m_prevTrack.id.empty() && track.id == m_prevTrack.id && !m_prevTrackData.isEmpty()) {
        CancelProviderFetch();
        CancelPreload();
        m_skipCount = 0;
        m_currentPlayingTrack = track;
        m_streamer.StopDownload();
        bool shouldCrossfade = m_crossfadeEnabled && m_audio.IsPlaying();
        m_audio.ClearBuffers(shouldCrossfade, track.duration);
        m_audio.PushNetworkData(reinterpret_cast<const uint8_t*>(m_prevTrackData.constData()), m_prevTrackData.size());
        m_audio.SetNetworkStreamFinished();
        m_audio.Resume();
        HandleTrackNearEnd();
        return;
    }

    // Сохраняем текущий скачанный поток в качестве трека i-1 перед переключением
    if (!m_currentStreamTrack.id.empty() && !m_currentStreamBuffer.isEmpty()) {
        m_prevTrack = m_currentStreamTrack;
        m_prevTrackData = std::move(m_currentStreamBuffer);
        m_currentStreamBuffer.clear();
    }
    m_currentStreamTrack = track;
    m_currentStreamBuffer.clear();

    // 1. Локальный трек (скачан на диск) - играть немедленно без дебаунса
    if (isDownloaded) {
        CancelProviderFetch();
        CancelPreload();
        m_skipCount = 0;
        m_streamer.StopDownload();
        bool shouldCrossfade = m_crossfadeEnabled && m_audio.IsPlaying();
        if (m_audio.PlayStream("", track.duration, shouldCrossfade, track.GetSafeFilename())) {
            if (m_savedPosition > 0.0 && m_savedPositionTrackId == track.id) {
                m_audio.SetPositionSeconds(m_savedPosition);
                m_savedPosition = 0.0;
                m_savedPositionTrackId = "";
            }

            if (m_startPaused) { m_audio.Pause(); m_startPaused = false; }
            HandleTrackNearEnd(); // Предзагружаем URL следующего трека сразу же
        } else {
            m_playlist.Next();
        }
        return;
    }

    // 2. Предзагруженный сетевой URL / чанк - играть немедленно без дебаунса
    if (attempt == 1 && (!m_cachedNextUrl.empty() || !m_preloadUrl.empty()) && m_preloadedTrack.id == track.id) {
        CancelProviderFetch();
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

        if (m_savedPosition > 0.0 && m_savedPositionTrackId == track.id) {
            m_audio.SetPositionSeconds(m_savedPosition);
            m_savedPosition = 0.0;
            m_savedPositionTrackId = "";
        }

        if (m_startPaused) { m_audio.Pause(); m_startPaused = false; }
        HandleTrackNearEnd(); // Предзагружаем URL следующего трека сразу же
        return;
    }

    // 3. Сетевой трек (ссылка еще не получена)
    // Мгновенно останавливаем предыдущий аудиопоток и отменяем предыдущий запрос ссылки.
    // При холодном переключении трека буферы очищаются без кроссфейда, чтобы избежать воспроизведения случайных остаточных фрагментов предыдущего трека.
    CancelProviderFetch();
    m_streamer.StopDownload();
    m_audio.Pause();
    m_audio.ClearBuffers(false, track.duration);

    if (attempt == 1) {
        Logger::Log(LogLevel::INFO, "[Загрузка] " + track.artist + " - " + track.title + "...");
        m_pendingTrack = track;
        m_pendingGen = currentGen;
        m_debounceTimer->start(180); // 180ms debounce
    } else {
        ExecuteAttemptPlay(track, attempt, currentGen);
    }
}

void PlaybackController::ExecuteAttemptPlay(const Track& track, int attempt, int expectedGen) {
    if (expectedGen != m_playbackGeneration.load()) {
        return;
    }

    IAudioProvider* provider = (m_providerResolver && !track.source.empty()) ? m_providerResolver(track.source) : m_currentProvider;
    if (!provider) {
        if (expectedGen == m_playbackGeneration.load()) {
            m_playlist.Next();
        }
        return;
    }

    QPointer<PlaybackController> safeThis(this);
    auto executePlay = [safeThis, track, attempt, expectedGen](const std::string& freshUrl, bool isNetworkError) {
        if (!safeThis) return;
        if (expectedGen != safeThis->m_playbackGeneration.load()) return;

        if (!isNetworkError && freshUrl.empty()) {
            safeThis->m_skipCount++;
            if (safeThis->m_skipCount >= 5) {
                Logger::Log(LogLevel::ERROR, "Слишком много ошибок подряд. Остановка.");
                safeThis->m_skipCount = 0;
                return;
            }

            Logger::Log(LogLevel::WARNING, "Track is restricted or token invalid. Skipping...");
            safeThis->m_playlist.Next();
            return;
        }

        safeThis->m_skipCount = 0;

        if (!freshUrl.empty()) {
            safeThis->m_currentPlayingTrack = track;
            safeThis->m_currentPlayingUrl = freshUrl;
            safeThis->m_streamer.StopDownload();
            bool shouldCrossfade = safeThis->m_crossfadeEnabled && safeThis->m_audio.IsPlaying();
            safeThis->m_audio.ClearBuffers(shouldCrossfade, track.duration);
            safeThis->m_streamer.SetTrackDuration(track.duration);
            safeThis->m_streamer.StartDownload(freshUrl);
            safeThis->m_audio.Resume();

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
            safeThis->HandleTrackNearEnd(); // Предзагружаем URL следующего трека сразу после старта!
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
            safeThis->m_playlist.Next();
        }
    };

    provider->FetchTrackUrl(track.id, executePlay);
}

void PlaybackController::MaybeCacheTrack(const Track& track, const std::string& url) {
    if (!m_downloader || !m_configService || !m_configService->GetAudioDiskCacheEnabled()) {
        return;
    }
    if (track.id.empty() || url.empty()) {
        return;
    }
    QString mp3Path = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(track.GetSafeFilename()) + ".mp3";
    QString aacPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(track.GetSafeFilename()) + ".aac";
    if (QFile::exists(mp3Path) || QFile::exists(aacPath)) {
        return;
    }
    Logger::Log(LogLevel::INFO, "PlaybackController: Caching track to disk -> " + track.title);
    m_downloader->Download(track, url, PathManager::GetAudioCacheDir());
    PathManager::EnforceCacheLimit(PathManager::GetAudioCacheDir(), m_configService->GetAudioDiskCacheMaxMb());
}
```

## File: core/audio/playback/PlaybackController.h
```c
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
    void SetDownloader(class TrackDownloader* dl, class ConfigurationService* cfg) {
        m_downloader = dl;
        m_configService = cfg;
    }

    void AttemptPlay(const Track& track, int attempt = 1);
    void HandleTrackFinished();
    void HandleTrackNearEnd();
    void ClearState();
    void CancelPlaybackAndRetries();

    const QByteArray& GetPreloadedAudioChunk() const { return m_preloadedAudioChunk; }

private:
    void ExecuteAttemptPlay(const Track& track, int attempt, int expectedGen);
    void CancelProviderFetch();
    void StartPreload(const Track& track, const std::string& url);
    void CancelPreload();
    void MaybeCacheTrack(const Track& track, const std::string& url);

    IAudioEngine& m_audio;
    PlaylistManager& m_playlist;
    NetworkStreamer& m_streamer;
    QPointer<QNetworkAccessManager> m_nam;
    IAudioProvider* m_currentProvider = nullptr;
    std::function<IAudioProvider*(const std::string& source)> m_providerResolver;
    class TrackDownloader* m_downloader = nullptr;
    class ConfigurationService* m_configService = nullptr;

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

    bool m_startPaused = false;

    QTimer* m_debounceTimer = nullptr;
    Track m_pendingTrack;
    int m_pendingGen = 0;
};
```

## File: core/audio/IAudioEngine.h
```c
#pragma once
#include <string>
#include <vector>
#include <functional>

class IAudioEngine {
public:
    virtual ~IAudioEngine() = default;

    // Основные методы плеера
    virtual bool Init() = 0;
    virtual bool PlayStream(const std::string& url, int durationSec, bool crossfade, const std::string& trackId) = 0;
    virtual void Pause() = 0;
    virtual void Resume() = 0;
    virtual void SetVolume(float volume) = 0;
    virtual void SetPositionSeconds(double pos) = 0;

    // Геттеры
    virtual float GetVolume() const = 0;
    virtual bool IsPlaying() const = 0;
    virtual double GetPositionSeconds() const = 0;
    virtual double GetLengthSeconds() const = 0;
    virtual std::vector<float> GetSpectrumData() = 0;
    virtual void ClearBuffers(bool crossfade = false, int nextDurationSec = 0) = 0;
    virtual void SetNetworkSkipSeconds(double seconds) {}

    virtual void PushNetworkData(const uint8_t* data, size_t size) { (void)data; (void)size; }
    virtual void SetNetworkStreamFinished() {}
    virtual size_t GetNetworkBufferSize() const { return 0; }
    virtual void PollEvents() {}

    // Кроссфейд (плавный переход)
    virtual void SetCrossfadeEnabled(bool enabled) { (void)enabled; }
    virtual bool IsCrossfadeEnabled() const { return false; }
    virtual void SetCrossfadeDurationMs(int ms) { (void)ms; }
    virtual int GetCrossfadeDurationMs() const { return 3000; }
    virtual void PrepareCrossfade() {}

    // Эквалайзер (DSP biquad)
    virtual void SetEqualizerEnabled(bool enabled) { (void)enabled; }
    virtual bool IsEqualizerEnabled() const { return false; }
    virtual void SetEqualizerBandGain(int bandIndex, float gainDb) { (void)bandIndex; (void)gainDb; }
    virtual float GetEqualizerBandGain(int bandIndex) const { (void)bandIndex; return 0.0f; }
    virtual void SetEqualizerBands(const std::vector<float>& gainsDb) { (void)gainsDb; }
    virtual std::vector<float> GetEqualizerBands() const { return std::vector<float>(10, 0.0f); }
    virtual void SetEqualizerPreset(const std::string& presetName) { (void)presetName; }
    virtual std::string GetEqualizerPreset() const { return "Flat"; }

    // Выравнивание громкости (Нормализация)
    virtual void SetNormalizationEnabled(bool enabled) { (void)enabled; }
    virtual bool IsNormalizationEnabled() const { return false; }

    virtual void SetBufferPaused(bool paused) { (void)paused; }

    std::function<void()> OnTrackNearEnd;
    std::function<void()> OnTrackFinished;
    std::function<void()> OnBufferLowWatermark;
    std::function<void(double)> OnNetworkSeekRequested;

    std::function<void(const std::string&)> OnPlaybackError;
};
```

## File: core/auth/oauth/OAuthManager.cpp
```cpp
#include "OAuthManager.h"
#include "WebViewCookieReader.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"
#include <qtkeychain/keychain.h>

#include <QCoreApplication>
#include <QRegularExpression>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrl>
#include <ranges>

OAuthManager::OAuthManager(QObject* parent, QNetworkAccessManager* netManager)
    : QObject(parent), m_netManager(netManager) {
    if (!m_netManager) {
        m_netManager = new QNetworkAccessManager(this);
        m_ownsNetManager = true;
    }
    if (QCoreApplication::organizationName().isEmpty()) {
        QCoreApplication::setOrganizationName("VKAudioPlayer");
    }
    if (QCoreApplication::applicationName().isEmpty()) {
        QCoreApplication::setApplicationName("VKAudioPlayer");
    }

    Logger::Log(LogLevel::INFO, "auth (OAuth Manager) created. Secure storage initialized.");
}

OAuthManager::~OAuthManager() {
    if (m_ownsNetManager && m_netManager) {
        m_netManager->deleteLater();
        m_netManager = nullptr;
    }
}

void OAuthManager::SaveToken(const std::string& token, const QString& service) const {
    if (token.empty()) return;

    auto* job = new QKeychain::WritePasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("oauth_token");
    job->setTextData(QString::fromStdString(token));

    connect(job, &QKeychain::Job::finished, [service](QKeychain::Job* baseJob) {
        if (baseJob->error()) {
            Logger::Log(LogLevel::ERROR, "auth: Failed to securely save token for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
        } else {
            Logger::Log(LogLevel::INFO, "auth: Token securely saved for " + service.toStdString());
        }
    });

    job->start();
}

void OAuthManager::GetSavedTokens(const QString& service, std::function<void(const std::vector<std::string>&)> callback) const {
    auto* job = new QKeychain::ReadPasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("oauth_token");

    connect(job, &QKeychain::Job::finished, [service, callback](QKeychain::Job* baseJob) {
        std::vector<std::string> tokens;
        if (baseJob->error()) {
            if (baseJob->error() != QKeychain::Error::EntryNotFound) {
                Logger::Log(LogLevel::ERROR, "auth: Failed to read tokens for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
            }
            callback(tokens);
        } else {
            auto* readJob = qobject_cast<QKeychain::ReadPasswordJob*>(baseJob);
            QString data = readJob->textData().trimmed();
            if (data.startsWith("[")) {
                QJsonDocument doc = QJsonDocument::fromJson(data.toUtf8());
                if (doc.isArray()) {
                    for (const auto& val : doc.array()) {
                        QString str = val.toString().trimmed();
                        if (!str.isEmpty()) tokens.push_back(str.toStdString());
                    }
                }
            } else if (!data.isEmpty()) {
                tokens.push_back(data.toStdString());
            }
            callback(tokens);
        }
    });

    job->start();
}

void OAuthManager::GetSavedToken(const QString& service, std::function<void(const std::string&)> callback) const {
    GetSavedTokens(service, [callback](const std::vector<std::string>& tokens) {
        callback(tokens.empty() ? "" : tokens.front());
    });
}

void OAuthManager::ClearSavedToken(const QString& service) const {
    auto* job = new QKeychain::DeletePasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("oauth_token");

    connect(job, &QKeychain::Job::finished, [service](QKeychain::Job* baseJob) {
        if (baseJob->error() && baseJob->error() != QKeychain::Error::EntryNotFound) {
            Logger::Log(LogLevel::ERROR, "auth: Failed to delete token for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
        } else {
            Logger::Log(LogLevel::INFO, "auth: Token securely removed for " + service.toStdString());
        }
    });

    job->start();

    ClearSavedCookies(service);
}

void OAuthManager::SaveSecret(const std::string& secret, const QString& service) const {
    if (secret.empty()) return;

    auto* job = new QKeychain::WritePasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("oauth_secret");
    job->setTextData(QString::fromStdString(secret));

    connect(job, &QKeychain::Job::finished, [service](QKeychain::Job* baseJob) {
        if (baseJob->error()) {
            Logger::Log(LogLevel::ERROR, "auth: Failed to securely save secret for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
        } else {
            Logger::Log(LogLevel::INFO, "auth: Secret securely saved for " + service.toStdString());
        }
    });

    job->start();
}

void OAuthManager::GetSavedSecret(const QString& service, std::function<void(const std::string&)> callback) const {
    auto* job = new QKeychain::ReadPasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("oauth_secret");

    connect(job, &QKeychain::Job::finished, [service, callback](QKeychain::Job* baseJob) {
        if (baseJob->error()) {
            if (baseJob->error() != QKeychain::Error::EntryNotFound) {
                Logger::Log(LogLevel::ERROR, "auth: Failed to read secret for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
            }
            callback("");
        } else {
            auto* readJob = qobject_cast<QKeychain::ReadPasswordJob*>(baseJob);
            std::string secret = readJob ? readJob->textData().trimmed().toStdString() : "";
            callback(secret);
        }
    });

    job->start();
}

void OAuthManager::ClearSavedSecret(const QString& service) const {
    auto* job = new QKeychain::DeletePasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("oauth_secret");

    connect(job, &QKeychain::Job::finished, [service](QKeychain::Job* baseJob) {
        if (baseJob->error() && baseJob->error() != QKeychain::Error::EntryNotFound) {
            Logger::Log(LogLevel::ERROR, "auth: Failed to delete secret for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
        } else {
            Logger::Log(LogLevel::INFO, "auth: Secret securely removed for " + service.toStdString());
        }
    });

    job->start();
}

void OAuthManager::SaveCookies(const std::string& cookies, const QString& service) const {
    if (cookies.empty()) return;

    auto* job = new QKeychain::WritePasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("session_cookies");
    job->setTextData(QString::fromStdString(cookies));

    connect(job, &QKeychain::Job::finished, [service](QKeychain::Job* baseJob) {
        if (baseJob->error()) {
            Logger::Log(LogLevel::ERROR, "auth: Failed to securely save cookies for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
        } else {
            Logger::Log(LogLevel::INFO, "auth: Session cookies securely saved for " + service.toStdString());
        }
    });

    job->start();
}

void OAuthManager::GetSavedCookies(const QString& service, std::function<void(const std::string&)> callback) const {
    auto* job = new QKeychain::ReadPasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("session_cookies");

    connect(job, &QKeychain::Job::finished, [service, callback](QKeychain::Job* baseJob) {
        if (baseJob->error()) {
            if (baseJob->error() != QKeychain::Error::EntryNotFound) {
                Logger::Log(LogLevel::ERROR, "auth: Failed to read cookies for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
            }
            callback("");
        } else {
            auto* readJob = qobject_cast<QKeychain::ReadPasswordJob*>(baseJob);
            std::string cookies = readJob ? readJob->textData().trimmed().toStdString() : "";
            callback(cookies);
        }
    });

    job->start();
}

void OAuthManager::ClearSavedCookies(const QString& service) const {
    auto* job = new QKeychain::DeletePasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("session_cookies");

    connect(job, &QKeychain::Job::finished, [service](QKeychain::Job* baseJob) {
        if (baseJob->error() && baseJob->error() != QKeychain::Error::EntryNotFound) {
            Logger::Log(LogLevel::ERROR, "auth: Failed to delete cookies for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
        } else {
            Logger::Log(LogLevel::INFO, "auth: Session cookies securely removed for " + service.toStdString());
        }
    });

    job->start();
}

void OAuthManager::SaveUserId(const std::string& uid, const QString& service) const {
    if (uid.empty()) return;

    auto* job = new QKeychain::WritePasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("user_id");
    job->setTextData(QString::fromStdString(uid));

    connect(job, &QKeychain::Job::finished, [service](QKeychain::Job* baseJob) {
        if (baseJob->error()) {
            Logger::Log(LogLevel::ERROR, "auth: Failed to securely save user ID for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
        } else {
            Logger::Log(LogLevel::INFO, "auth: User ID securely cached for " + service.toStdString());
        }
    });

    job->start();
}

void OAuthManager::GetSavedUserId(const QString& service, std::function<void(const std::string&)> callback) const {
    auto* job = new QKeychain::ReadPasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("user_id");

    connect(job, &QKeychain::Job::finished, [service, callback](QKeychain::Job* baseJob) {
        if (baseJob->error()) {
            if (baseJob->error() != QKeychain::Error::EntryNotFound) {
                Logger::Log(LogLevel::ERROR, "auth: Failed to read cached user ID for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
            }
            callback("");
        } else {
            auto* readJob = qobject_cast<QKeychain::ReadPasswordJob*>(baseJob);
            std::string uid = readJob ? readJob->textData().trimmed().toStdString() : "";
            callback(uid);
        }
    });

    job->start();
}

void OAuthManager::ClearSavedUserId(const QString& service) const {
    auto* job = new QKeychain::DeletePasswordJob(service);
    job->setAutoDelete(true);
    job->setKey("user_id");

    connect(job, &QKeychain::Job::finished, [service](QKeychain::Job* baseJob) {
        if (baseJob->error() && baseJob->error() != QKeychain::Error::EntryNotFound) {
            Logger::Log(LogLevel::ERROR, "auth: Failed to delete cached user ID for " + service.toStdString() + ": " + baseJob->errorString().toStdString());
        } else {
            Logger::Log(LogLevel::INFO, "auth: Cached user ID removed for " + service.toStdString());
        }
    });

    job->start();
}

void OAuthManager::onUrlIntercepted(const QString& urlStr) {
    bool isSpotifyCallback = urlStr.startsWith("http://127.0.0.1:8080/callback");

    bool isYandexCallback = urlStr.startsWith("https://music.yandex.ru/") ||
                            urlStr.startsWith("https://oauth.yandex.ru/");

    if (!isSpotifyCallback && !isYandexCallback) {
        return;
    }

    if (urlStr.contains("access_token=")) {
        QRegularExpression re("access_token=([^&]+)");
        QRegularExpressionMatch match = re.match(urlStr);

        if (match.hasMatch()) {
            std::string token = match.captured(1).toStdString();
            Logger::Log(LogLevel::INFO, "auth: Token intercepted from URL! Starts with: " + token.substr(0, 6) + "...");

            emit TokenReceived(token);
        }
    }
    else if (urlStr.contains("code=")) {
        QRegularExpression re("code=([^&]+)");
        QRegularExpressionMatch match = re.match(urlStr);

        if (match.hasMatch()) {
            std::string code = match.captured(1).toStdString();
            Logger::Log(LogLevel::INFO, "auth: Spotify Authorization Code intercepted!");
            emit AuthCodeReceived(code);
        }
    }
    else if (urlStr.contains("error=")) {
        Logger::Log(LogLevel::ERROR, "auth: Auth failed or denied.");
        emit AuthFailed("URL auth error.");
    }
}

void OAuthManager::onScTokenIntercepted(const QString& tokenStr) {
    QString cleanToken = tokenStr;
    if (cleanToken.startsWith('"') && cleanToken.endsWith('"')) {
        cleanToken = cleanToken.mid(1, cleanToken.length() - 2);
    }

    Logger::Log(LogLevel::INFO, "auth: SC Token intercepted via JS-Sniper!");
    emit TokenReceived(cleanToken.toStdString());
}

void OAuthManager::onYtAuthIntercepted(const QString& cookies) {
    Logger::Log(LogLevel::INFO, "auth: YouTube Auth detected via JS-Sniper! Intercepted basic session cookies (length: " + std::to_string(cookies.size()) + ")");
    emit YtAuthSucceeded(cookies.toStdString());
}
```

## File: core/auth/oauth/OAuthManager.h
```c
#pragma once
#include <QObject>
#include <QString>
#include <string>
#include <vector>
#include <functional>

class QSettings;
class QNetworkAccessManager;

class OAuthManager : public QObject {
    Q_OBJECT
public:
    explicit OAuthManager(QObject* parent = nullptr, QNetworkAccessManager* netManager = nullptr);
    ~OAuthManager();

    void GetSavedToken(const QString& service, std::function<void(const std::string&)> callback) const;
    void GetSavedTokens(const QString& service, std::function<void(const std::vector<std::string>&)> callback) const;
    void SaveToken(const std::string& token, const QString& service = "VK") const;
    void ClearSavedToken(const QString& service = "VK") const;

    void SaveSecret(const std::string& secret, const QString& service = "VK") const;
    void GetSavedSecret(const QString& service, std::function<void(const std::string&)> callback) const;
    void ClearSavedSecret(const QString& service = "VK") const;

    void SaveCookies(const std::string& cookies, const QString& service = "VK") const;
    void GetSavedCookies(const QString& service, std::function<void(const std::string&)> callback) const;
    void ClearSavedCookies(const QString& service = "VK") const;

    void SaveUserId(const std::string& uid, const QString& service = "Yandex") const;
    void GetSavedUserId(const QString& service, std::function<void(const std::string&)> callback) const;
    void ClearSavedUserId(const QString& service = "Yandex") const;

    Q_INVOKABLE void onUrlIntercepted(const QString& urlStr);
    Q_INVOKABLE void onScTokenIntercepted(const QString& tokenStr);
    Q_INVOKABLE void onYtAuthIntercepted(const QString& cookies);

signals:
    void TokenReceived(const std::string& token);
    void AuthFailed(const std::string& error);
    void AuthCodeReceived(const std::string& code);
    void YtAuthSucceeded(const std::string& cookies);

private:
    QNetworkAccessManager* m_netManager = nullptr;
    bool m_ownsNetManager = false;
};
```

## File: core/auth/oauth/WebViewCookieReader.cpp
```cpp
#include "WebViewCookieReader.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"

#include <QStandardPaths>
#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QByteArray>
#include <QMap>
#include <QStringList>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QSqlError>
#include <QCoreApplication>
#include <QDateTime>

#ifdef _WIN32
#include <windows.h>
#undef ERROR
#include <wincrypt.h>
#include <bcrypt.h>

#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "bcrypt.lib")
#endif

std::string WebViewCookieReader::GetCookiesForDomains(const QStringList& domainPatterns) {
#ifdef _WIN32
    QString localAppData = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QStringList possibleDirs = {
        localAppData + "/VKAudioTeam/VKAudioPlayer/WebView2/EBWebView",
        localAppData + "/VKAudioPlayer/WebView2/EBWebView"
    };

    QString baseDir;
    QDateTime latestModTime;
    for (const auto& d : possibleDirs) {
        QString cookiesFile = d + "/Default/Network/Cookies";
        if (QFile::exists(d + "/Local State") && QFile::exists(cookiesFile)) {
            QFileInfo fi(cookiesFile);
            if (baseDir.isEmpty() || fi.lastModified() > latestModTime) {
                baseDir = d;
                latestModTime = fi.lastModified();
            }
        }
    }

    if (baseDir.isEmpty()) {
        Logger::Log(LogLevel::WARNING, "WebViewCookieReader: WebView2 user data directory not found.");
        return "";
    }

    // 1. Извлекаем зашифрованный AES-ключ из Local State
    QFile localStateFile(baseDir + "/Local State");
    if (!localStateFile.open(QIODevice::ReadOnly)) {
        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: Failed to open Local State");
        return "";
    }
    QJsonObject root = QJsonDocument::fromJson(localStateFile.readAll()).object();
    localStateFile.close();

    QString encKeyB64 = root["os_crypt"].toObject()["encrypted_key"].toString();
    if (encKeyB64.isEmpty()) {
        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: No encrypted_key in Local State");
        return "";
    }

    QByteArray encKey = QByteArray::fromBase64(encKeyB64.toUtf8());
    if (!encKey.startsWith("DPAPI")) {
        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: Encrypted key does not start with DPAPI");
        return "";
    }
    encKey = encKey.mid(5);

    // 2. Расшифровываем ключ через DPAPI
    DATA_BLOB inBlob;
    inBlob.cbData = static_cast<DWORD>(encKey.size());
    inBlob.pbData = reinterpret_cast<BYTE*>(encKey.data());
    DATA_BLOB outBlob;
    outBlob.cbData = 0;
    outBlob.pbData = nullptr;

    if (!CryptUnprotectData(&inBlob, nullptr, nullptr, nullptr, nullptr, 0, &outBlob)) {
        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: CryptUnprotectData failed with error " + std::to_string(GetLastError()));
        return "";
    }

    QByteArray aesKey(reinterpret_cast<const char*>(outBlob.pbData), outBlob.cbData);
    LocalFree(outBlob.pbData);

    // 3. Инициализируем BCrypt AES-GCM через RAII
    struct BCryptGuard {
        BCRYPT_ALG_HANDLE hAlg = nullptr;
        BCRYPT_KEY_HANDLE hKey = nullptr;
        ~BCryptGuard() {
            if (hKey) BCryptDestroyKey(hKey);
            if (hAlg) BCryptCloseAlgorithmProvider(hAlg, 0);
        }
    } bcrypt;

    NTSTATUS st = BCryptOpenAlgorithmProvider(&bcrypt.hAlg, BCRYPT_AES_ALGORITHM, nullptr, 0);
    if (st != 0) {
        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: BCryptOpenAlgorithmProvider failed.");
        return "";
    }

    st = BCryptSetProperty(bcrypt.hAlg, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0);
    if (st != 0) {
        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: BCryptSetProperty failed.");
        return "";
    }

    st = BCryptGenerateSymmetricKey(bcrypt.hAlg, &bcrypt.hKey, nullptr, 0, (PUCHAR)aesKey.data(), aesKey.size(), 0);
    if (st != 0) {
        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: BCryptGenerateSymmetricKey failed.");
        return "";
    }

    // Удаляем устаревший незащищенный временный файл в системном %TEMP%, если он остался от старых версий
    QString legacyTempPath = QDir::tempPath() + "/vkaudio_temp_cookies.db";
    if (QFile::exists(legacyTempPath)) {
        QFile::remove(legacyTempPath);
    }

    // 4. Копируем базу данных Cookies в изолированную защищенную директорию приложения
    QString secureTempDir = PathManager::GetTempDir();
    QDir().mkpath(secureTempDir);

    QDir tempDirObj(secureTempDir);
    const QStringList oldTempFiles = tempDirObj.entryList(QStringList() << "cookie_*.db" << "cookie_*.db-wal" << "cookie_*.db-shm"
                                                                       << "yt_cookie_*.db" << "yt_cookie_*.db-wal" << "yt_cookie_*.db-shm", QDir::Files);
    for (const QString& oldFile : oldTempFiles) {
        tempDirObj.remove(oldFile);
    }

    QString tempCookiesPath;
    {
        QTemporaryFile tempFile(secureTempDir + "/cookie_XXXXXX.db");
        tempFile.setAutoRemove(false);
        if (tempFile.open()) {
            tempCookiesPath = tempFile.fileName();
            tempFile.close();
            QFile::remove(tempCookiesPath);
        }
    }

    if (tempCookiesPath.isEmpty()) {
        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: Failed to allocate secure temporary database path.");
        return "";
    }

    struct TempDbGuard {
        QString path;
        ~TempDbGuard() {
            if (!path.isEmpty()) {
                QFile::remove(path);
                QFile::remove(path + "-wal");
                QFile::remove(path + "-shm");
                QFile::remove(path + "-journal");
            }
        }
    } tempDbGuard{tempCookiesPath};

    auto robustCopy = [](const QString& src, const QString& dst) -> bool {
#ifdef _WIN32
        HANDLE hSrc = CreateFileW((LPCWSTR)QDir::toNativeSeparators(src).utf16(),
                                  GENERIC_READ,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr,
                                  OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL,
                                  nullptr);
        if (hSrc == INVALID_HANDLE_VALUE) {
            Logger::Log(LogLevel::WARNING, "WebViewCookieReader: Failed to open source file for copy (" + src.toStdString() + "), Win32 error: " + std::to_string(GetLastError()));
            return false;
        }
        HANDLE hDst = CreateFileW((LPCWSTR)QDir::toNativeSeparators(dst).utf16(),
                                  GENERIC_WRITE,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr,
                                  CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_NORMAL,
                                  nullptr);
        if (hDst == INVALID_HANDLE_VALUE) {
            Logger::Log(LogLevel::WARNING, "WebViewCookieReader: Failed to open dest file for copy (" + dst.toStdString() + "), Win32 error: " + std::to_string(GetLastError()));
            CloseHandle(hSrc);
            return false;
        }
        char buffer[65536];
        DWORD bytesRead = 0, bytesWritten = 0;
        bool ok = true;
        while (ReadFile(hSrc, buffer, sizeof(buffer), &bytesRead, nullptr) && bytesRead > 0) {
            if (!WriteFile(hDst, buffer, bytesRead, &bytesWritten, nullptr) || bytesRead != bytesWritten) {
                ok = false;
                break;
            }
        }
        CloseHandle(hDst);
        CloseHandle(hSrc);
        return ok;
#else
        if (QFile::exists(dst)) QFile::remove(dst);
        return QFile::copy(src, dst);
#endif
    };

    if (!robustCopy(baseDir + "/Default/Network/Cookies", tempCookiesPath)) {
        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: Failed to copy Cookies database to secure temp path.");
        return "";
    }
    if (QFile::exists(baseDir + "/Default/Network/Cookies-wal")) {
        robustCopy(baseDir + "/Default/Network/Cookies-wal", tempCookiesPath + "-wal");
    }
    if (QFile::exists(baseDir + "/Default/Network/Cookies-shm")) {
        robustCopy(baseDir + "/Default/Network/Cookies-shm", tempCookiesPath + "-shm");
    }
    if (QFile::exists(baseDir + "/Default/Network/Cookies-journal")) {
        robustCopy(baseDir + "/Default/Network/Cookies-journal", tempCookiesPath + "-journal");
    }

    // 5. Читаем и расшифровываем куки из SQLite
    QMap<QString, QString> cookieMap;
    {
        const QString connName = QString("webview_cookie_reader_%1").arg(QDateTime::currentMSecsSinceEpoch());
        {
            QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connName);
            db.setDatabaseName(tempCookiesPath);
            if (db.open()) {
                QSqlQuery query(db);
                QStringList whereClauses;
                for (const QString& pat : domainPatterns) {
                    whereClauses.append("host_key LIKE '" + pat + "'");
                }
                QString sql = "SELECT name, encrypted_value, value FROM cookies";
                if (!whereClauses.isEmpty()) {
                    sql += " WHERE " + whereClauses.join(" OR ");
                }
                sql += " ORDER BY CASE WHEN host_key LIKE '%youtube.com' THEN 1 WHEN host_key LIKE '%vk.com%' OR host_key LIKE '%vk.ru%' THEN 1 ELSE 0 END ASC, creation_utc ASC";
                query.prepare(sql);
                if (query.exec()) {
                    while (query.next()) {
                        QString name = query.value(0).toString();
                        QByteArray enc = query.value(1).toByteArray();
                        QString plain = query.value(2).toString();
                        if (enc.startsWith("v10") || enc.startsWith("v11")) {
                            if (enc.size() > 3 + 12 + 16) {
                                QByteArray nonce = enc.mid(3, 12);
                                QByteArray ciphertext = enc.mid(15, enc.size() - 3 - 12 - 16);
                                QByteArray tag = enc.right(16);

                                BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO info;
                                BCRYPT_INIT_AUTH_MODE_INFO(info);
                                info.pbNonce = (PUCHAR)nonce.data();
                                info.cbNonce = nonce.size();
                                info.pbTag = (PUCHAR)tag.data();
                                info.cbTag = tag.size();

                                QByteArray outBuf(ciphertext.size(), 0);
                                ULONG outLen = 0;
                                st = BCryptDecrypt(bcrypt.hKey, (PUCHAR)ciphertext.data(), ciphertext.size(), &info, nullptr, 0, (PUCHAR)outBuf.data(), outBuf.size(), &outLen, 0);
                                if (st == 0) {
                                    outBuf.resize(outLen);
                                    if (outBuf.size() > 32) {
                                        outBuf = outBuf.mid(32);
                                    }
                                    cookieMap[name] = QString::fromUtf8(outBuf);
                                }
                            }
                        } else if (!enc.isEmpty()) {
                            cookieMap[name] = QString::fromUtf8(enc);
                        } else if (!plain.isEmpty()) {
                            cookieMap[name] = plain;
                        }
                    }
                } else {
                    Logger::Log(LogLevel::ERROR, "WebViewCookieReader: SQL query failed: " + query.lastError().text().toStdString());
                }
                db.close();
            } else {
                Logger::Log(LogLevel::ERROR, "WebViewCookieReader: Failed to open SQLite DB: " + db.lastError().text().toStdString());
            }
        }
        QSqlDatabase::removeDatabase(connName);
    }

    QFile::remove(tempCookiesPath);
    QFile::remove(tempCookiesPath + "-wal");
    QFile::remove(tempCookiesPath + "-shm");
    QFile::remove(tempCookiesPath + "-journal");

    if (cookieMap.isEmpty()) {
        return "";
    }

    QStringList pairs;
    for (auto it = cookieMap.begin(); it != cookieMap.end(); ++it) {
        pairs.append(it.key() + "=" + it.value());
    }

    return pairs.join("; ").toStdString();
#else
    return "";
#endif
}

std::string WebViewCookieReader::GetFullYouTubeCookies() {
    std::string cookies = GetCookiesForDomains({"%google.%", "%youtube.com"});
    if (!cookies.empty()) {
        Logger::Log(LogLevel::INFO, "WebViewCookieReader: Decrypted YouTube/Google cookies (length: " + std::to_string(cookies.size()) + ")");
    }
    return cookies;
}

std::string WebViewCookieReader::GetFullVkCookies() {
    std::string cookies = GetCookiesForDomains({"%vk.com", "%vk.ru"});
    if (!cookies.empty()) {
        Logger::Log(LogLevel::INFO, "WebViewCookieReader: Decrypted VK cookies (length: " + std::to_string(cookies.size()) + ")");
    }
    return cookies;
}

bool WebViewCookieReader::ClearServiceCache(const std::string& service) {
#ifdef _WIN32
    QString localAppData = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    QString appData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);

    QStringList possibleDirs = {
        appData + "/WebView2/EBWebView",
        localAppData + "/VKAudioTeam/VKAudioPlayer/WebView2/EBWebView",
        localAppData + "/VKAudioPlayer/WebView2/EBWebView",
        QCoreApplication::applicationDirPath() + "/VKAudioPlayer.exe.WebView2/EBWebView",
        QDir::currentPath() + "/VKAudioPlayer.exe.WebView2/EBWebView"
    };
    possibleDirs.removeDuplicates();

    QString svc = QString::fromStdString(service).trimmed().toLower();
    QString whereClause;

    if (svc == "vk") {
        whereClause = "host_key LIKE '%vk.com%' OR host_key LIKE '%vk.ru%' OR host_key LIKE '%userapi.com%' OR host_key LIKE '%mail.ru%'";
    } else if (svc == "spotify") {
        whereClause = "host_key LIKE '%spotify.com%'";
    } else if (svc == "sc" || svc == "soundcloud") {
        whereClause = "host_key LIKE '%soundcloud.com%'";
    } else if (svc == "yandex") {
        whereClause = "host_key LIKE '%yandex%' OR host_key LIKE '%ya.ru%'";
    } else if (svc == "youtube" || svc == "yt") {
        whereClause = "host_key LIKE '%youtube.com%' OR host_key LIKE '%google.%' OR host_key LIKE '%googlevideo.com%'";
    } else if (svc == "all") {
        whereClause = "";
    } else {
        Logger::Log(LogLevel::WARNING, "WebViewCookieReader: Unknown service for cookie clearing: " + service);
        return false;
    }

    bool anyFound = false;
    for (int i = 0; i < possibleDirs.size(); ++i) {
        const QString& baseDir = possibleDirs[i];
        if (!QDir(baseDir).exists()) continue;

        anyFound = true;
        QString dbPath = baseDir + "/Default/Network/Cookies";
        if (QFile::exists(dbPath)) {
            QString connName = QString("webview_cookie_cleaner_%1_%2").arg(i).arg(QDateTime::currentMSecsSinceEpoch());
            {
                QSqlDatabase db = QSqlDatabase::addDatabase("QSQLITE", connName);
                db.setDatabaseName(dbPath);
                if (db.open()) {
                    QSqlQuery q(db);
                    QString sql = "DELETE FROM cookies";
                    if (!whereClause.isEmpty()) {
                        sql += " WHERE " + whereClause;
                    }
                    if (q.exec(sql)) {
                        Logger::Log(LogLevel::INFO, "WebViewCookieReader: Cleared cookies for " + service + " from " + dbPath.toStdString());
                    } else {
                        Logger::Log(LogLevel::ERROR, "WebViewCookieReader: Failed to delete cookies: " + q.lastError().text().toStdString());
                    }
                    q.exec("PRAGMA wal_checkpoint(TRUNCATE);");
                    db.close();
                } else {
                    Logger::Log(LogLevel::ERROR, "WebViewCookieReader: Failed to open Cookies DB for cleaning: " + db.lastError().text().toStdString());
                }
            }
            QSqlDatabase::removeDatabase(connName);
        }

        // Удаление специфичных папок IndexedDB
        QDir indexedDbDir(baseDir + "/Default/IndexedDB");
        if (indexedDbDir.exists()) {
            QStringList subDirs = indexedDbDir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
            for (const QString& subDir : subDirs) {
                bool shouldDelete = false;
                QString lowerName = subDir.toLower();
                if (svc == "all") {
                    shouldDelete = true;
                } else if (svc == "vk" && (lowerName.contains("vk.com") || lowerName.contains("vk.ru"))) {
                    shouldDelete = true;
                } else if (svc == "spotify" && lowerName.contains("spotify.com")) {
                    shouldDelete = true;
                } else if ((svc == "sc" || svc == "soundcloud") && lowerName.contains("soundcloud.com")) {
                    shouldDelete = true;
                } else if (svc == "yandex" && lowerName.contains("yandex")) {
                    shouldDelete = true;
                } else if ((svc == "youtube" || svc == "yt") && (lowerName.contains("youtube") || lowerName.contains("google"))) {
                    shouldDelete = true;
                }

                if (shouldDelete) {
                    QDir(indexedDbDir.filePath(subDir)).removeRecursively();
                    Logger::Log(LogLevel::INFO, "WebViewCookieReader: Removed IndexedDB directory: " + subDir.toStdString());
                }
            }
        }

        // Очищаем Cache и Code Cache
        QDir(baseDir + "/Default/Cache").removeRecursively();
        QDir(baseDir + "/Default/Code Cache").removeRecursively();

        if (svc == "all" || svc == "sc" || svc == "soundcloud") {
            QDir(baseDir + "/Default/Local Storage").removeRecursively();
            QDir(baseDir + "/Default/Session Storage").removeRecursively();
            QDir(baseDir + "/Default/Service Worker").removeRecursively();
        }
    }

    return anyFound;
#else
    return true;
#endif
}
```

## File: core/auth/oauth/WebViewCookieReader.h
```c
#pragma once

#include <string>
#include <QStringList>

class WebViewCookieReader {
public:
    static std::string GetFullYouTubeCookies();
    static std::string GetFullVkCookies();
    static std::string GetCookiesForDomains(const QStringList& domainPatterns);
    static bool ClearServiceCache(const std::string& service);
};
```

## File: core/auth/router/SourceRouter.cpp
```cpp
#include "SourceRouter.h"
#include "core/auth/oauth/OAuthManager.h"
#include "core/auth/oauth/WebViewCookieReader.h"
#include "core/api/vk/VkClient.h"
#include "core/api/spotify/SpotifyClient.h"
#include "core/api/soundcloud/SoundCloudClient.h"
#include "core/api/yandex/YandexClient.h"
#include "core/api/youtube/YouTubeClient.h"
#include "UnifiedSearchAggregator.h"
#include "utils/logger/Logger.h"

#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QWindow>
#include <QUrl>
#include "core/api/vk/VkAuthService.h"
#include "core/api/vk/VkDeviceManager.h"
#include <QPointer>
#include <QTimer>
#include <QDateTime>
#include <QNetworkAccessManager>
#include <algorithm>
#include <unordered_set>


SourceRouter::SourceRouter(const QMap<QString, QString>& envVars,
                           QNetworkAccessManager* networkManager,
                           QObject* parent)
    : QObject(parent), m_networkManager(networkManager), m_envVars(envVars) {
    m_authManager = std::make_unique<OAuthManager>(this, m_networkManager);
    m_vkAuthService = std::make_unique<VkAuthService>(this, m_networkManager);
    m_searchAggregator = std::make_unique<UnifiedSearchAggregator>([this](const std::string& src) {
        return GetOrCreateProvider(src);
    });

    connect(m_vkAuthService.get(), &VkAuthService::AuthSuccess, this, [this](const std::string& token, const std::string& secret, int userId) {
        m_authManager->SaveToken(token, "VK");
        if (!secret.empty()) {
            m_authManager->SaveSecret(secret, "VK");
        }
        if (userId > 0) {
            m_authManager->SaveUserId(std::to_string(userId), "VK");
        }
        emit AuthUiStateChanged(false);
        EmitStatus("[УСПЕХ] Вход в VK выполнен через нативный протокол VK Android!");

        auto* vk = GetVkClient();
        if (vk) {
            vk->SetAccessToken(token);
            if (!secret.empty()) vk->SetSecret(secret);
            if (userId > 0) vk->SetUserId(std::to_string(userId));
            vk->FetchAllUserAudio(0, 200);
        }
        emit SourceAuthSuccess("VK");
        emit ProviderReady(true);
    });

    connect(m_vkAuthService.get(), &VkAuthService::StatusChanged, this, [this](const QString& status) {
        EmitStatus("[VK] " + status.toStdString());
    });

    connect(m_vkAuthService.get(), &VkAuthService::AuthError, this, [this](const QString& err) {
        EmitStatus("[ОШИБКА VK] " + err.toStdString());
    });

    connect(m_vkAuthService.get(), &VkAuthService::PasswordRequired, this, [this](const QString& /*sid*/) {
        EmitStatus("[VK] Введите пароль от аккаунта командой:\n     pass <ваш_пароль>");
    });

    connect(m_vkAuthService.get(), &VkAuthService::CodeRequired, this, [this](const QString& method, const QString& /*sid*/, const QString& mask) {
        std::string methodDesc = "код подтверждения";
        if (method == "codegen" || method == "2fa") {
            methodDesc = "2FA-код из Google Authenticator / приложения VK";
        } else if (method == "sms") {
            methodDesc = "SMS-код" + (mask.isEmpty() ? std::string() : (" (на номер " + mask.toStdString() + ")"));
        } else if (method == "push") {
            methodDesc = "Push-код из уведомления VK";
        }
        EmitStatus("[VK] Требуется " + methodDesc + ". Введите код командой:\n     code <код>");
    });

    connect(m_vkAuthService.get(), &VkAuthService::CaptchaRequired, this, [this](const QString& redirectUri, const QString& captchaImg, const QString& /*sid*/) {
        std::string msg = "[VK] Внимание: сервер запрашивает капчу!\n";
        if (!captchaImg.isEmpty()) msg += "     Картинка: " + captchaImg.toStdString() + "\n";
        if (!redirectUri.isEmpty()) msg += "     Страница: " + redirectUri.toStdString() + "\n";
        msg += "     Для отправки решения введите: captcha <текст_с_картинки>";
        EmitStatus(msg);
    });

    // Прием универсального токена из WebView
    connect(m_authManager.get(), &OAuthManager::TokenReceived, this, [this](const std::string& token) {
        if (m_currentAuthService == "Spotify") {
            OnSpotifyTokenReceived(token);
        } else if (m_currentAuthService == "SoundCloud") {
            if (m_authEngine) { m_authEngine->deleteLater(); m_authEngine = nullptr; }

            m_authManager->SaveToken(token, "SoundCloud");
            emit AuthUiStateChanged(false);
            emit SourceAuthSuccess("SoundCloud");
            EmitStatus("[УСПЕХ] Авторизация SoundCloud пройдена! Токен перехвачен.");

            auto* sc = GetSoundCloudClient();
            if (sc) {
                sc->SetAccessToken(token);
                sc->InitializeWithToken();
            }
            emit ProviderReady(true);
        } else if (m_currentAuthService == "Yandex") {
            if (m_authEngine) { m_authEngine->deleteLater(); m_authEngine = nullptr; }
            m_authManager->SaveToken(token, "Yandex");
            m_authManager->ClearSavedUserId("Yandex");
            emit AuthUiStateChanged(false);
            emit SourceAuthSuccess("Yandex");
            EmitStatus("[УСПЕХ] Авторизация Yandex пройдена!");

            auto* ya = GetYandexClient();
            if (ya) {
                ya->SetAccessToken(token);
                ya->SetUserId("");
                ya->FetchAllUserAudio(0, 200);
            }
            emit ProviderReady(true);
        }
    });

    // Перехват успеха авторизации YouTube
    connect(m_authManager.get(), &OAuthManager::YtAuthSucceeded, this, [this](const std::string& cookies) {
        if (m_authEngine) {
            m_authEngine->deleteLater();
            m_authEngine = nullptr;
        }

        emit AuthUiStateChanged(false);
        emit SourceAuthSuccess("YouTube");
        EmitStatus("[УСПЕХ] Авторизация YouTube Music пройдена! Чтение учетных данных сессии...");

        TryFinalizeYouTubeAuth(0, cookies);
    });

    connect(m_authManager.get(), &OAuthManager::AuthCodeReceived, this, [this](const std::string& code) {
        static std::string lastCode = "";
        if (code == lastCode) return;
        lastCode = code;

        if (m_currentAuthService == "Spotify") {
            if (m_authEngine) {
                m_authEngine->deleteLater();
                m_authEngine = nullptr;
                emit AuthUiStateChanged(false);
                EmitStatus("[Инфо] Код перехвачен. Закрываем окно авторизации...");
            }

            Logger::Log(LogLevel::INFO, "SourceRouter: Exchanging Spotify code for token...");
            auto* sp = GetSpotifyClient();
            if (sp) {
                sp->ExchangeCodeForToken(code);
            }
        }
    });
}

SourceRouter::~SourceRouter() {
    if (m_silentAuthTimer) {
        m_silentAuthTimer->stop();
        m_silentAuthTimer = nullptr;
    }
    if (m_authEngine) {
        m_authEngine->deleteLater();
    }
}

void SourceRouter::EmitStatus(const std::string& msg) {
    Logger::Log(LogLevel::INFO, "SourceRouter: " + msg);
    emit StatusMessageRequested(msg);
}

IAudioProvider* SourceRouter::GetOrCreateProvider(const std::string& sourceName) {
    std::string key = sourceName;
    if (key == "vk" || key == "VK") key = "VK";
    else if (key == "spotify" || key == "Spotify") key = "Spotify";
    else if (key == "soundcloud" || key == "sc" || key == "SoundCloud") key = "SoundCloud";
    else if (key == "yandex" || key == "Yandex") key = "Yandex";
    else if (key == "youtube" || key == "yt" || key == "YouTube") key = "YouTube";
    else return nullptr;

    auto it = m_providers.find(key);
    if (it != m_providers.end()) {
        return it->second.get();
    }

    std::unique_ptr<IAudioProvider> provider;
    if (key == "VK") {
        auto vk = std::make_unique<VkClient>(this, m_networkManager);
        connect(vk.get(), &VkClient::TokenExpired, this, &SourceRouter::OnVkTokenExpired);
        connect(vk.get(), &VkClient::UserBlocked, this, [this](const std::string& service, const std::string& reason) {
            Logger::Log(LogLevel::ERROR, "SourceRouter: User blocked on " + service + ": " + reason);
            EmitStatus("[ВНИМАНИЕ] Аккаунт " + service + " временно заморожен (" + reason + ")! Проверьте аккаунт в официальном приложении VK.");
        });
        provider = std::move(vk);
    } else if (key == "Spotify") {
        auto sp = std::make_unique<SpotifyClient>(this, m_networkManager);
        connect(sp.get(), &SpotifyClient::TokenReceived, this, &SourceRouter::OnSpotifyTokenReceived);
        connect(sp.get(), &SpotifyClient::AuthError, this, &SourceRouter::OnSpotifyAuthError);
        provider = std::move(sp);
    } else if (key == "SoundCloud") {
        provider = std::make_unique<SoundCloudClient>(this, m_networkManager);
    } else if (key == "Yandex") {
        auto ya = std::make_unique<YandexClient>(this, m_networkManager);
        connect(ya.get(), &YandexClient::UserIdFetched, this, [this](const std::string& uid) {
            m_authManager->SaveUserId(uid, "Yandex");
        });
        provider = std::move(ya);
    } else if (key == "YouTube") {
        auto yt = std::make_unique<YouTubeClient>(this, m_networkManager);
        connect(yt.get(), &YouTubeClient::TokenExpired, this, [this]() {
            if (m_isAuthFlowActive) {
                Logger::Log(LogLevel::INFO, "SourceRouter: Auth already in progress, skipping duplicate YouTube TokenExpired.");
                return;
            }
            Logger::Log(LogLevel::WARNING, "SourceRouter: YouTube session expired or BotGuard rejected.");
            EmitStatus("[ВНИМАНИЕ] Сессия YouTube Music устарела или отклонена.");
            m_authManager->ClearSavedToken("YouTube");
            auto* ytc = GetYouTubeClient();
            if (ytc) ytc->SetAccessToken("");
            StartAuthFlow("YouTube", "https://accounts.google.com/ServiceLogin?service=youtube&continue=https%3A%2F%2Fmusic.youtube.com%2F");
        });
        provider = std::move(yt);
    }

    IAudioProvider* ptr = provider.get();
    if (ptr) {
        connect(ptr, &IAudioProvider::AudioFetched, this, [this, ptr](const std::vector<Track>& t) {
            if (m_currentProvider == ptr) emit AudioFetched(t);
        });
        connect(ptr, &IAudioProvider::FinishedFetching, this, [this, ptr]() {
            if (m_currentProvider == ptr) emit FinishedFetching();
        });
    }
    m_providers[key] = std::move(provider);
    return ptr;
}

VkClient* SourceRouter::GetVkClient() const {
    return static_cast<VkClient*>(const_cast<SourceRouter*>(this)->GetOrCreateProvider("VK"));
}

SpotifyClient* SourceRouter::GetSpotifyClient() const {
    return static_cast<SpotifyClient*>(const_cast<SourceRouter*>(this)->GetOrCreateProvider("Spotify"));
}

SoundCloudClient* SourceRouter::GetSoundCloudClient() const {
    return static_cast<SoundCloudClient*>(const_cast<SourceRouter*>(this)->GetOrCreateProvider("SoundCloud"));
}

YandexClient* SourceRouter::GetYandexClient() const {
    return static_cast<YandexClient*>(const_cast<SourceRouter*>(this)->GetOrCreateProvider("Yandex"));
}

YouTubeClient* SourceRouter::GetYouTubeClient() const {
    return static_cast<YouTubeClient*>(const_cast<SourceRouter*>(this)->GetOrCreateProvider("YouTube"));
}

void SourceRouter::StartAuthFlow(const QString& service, const QString& authUrl, bool forceVisible) {
    if (m_isAuthFlowActive && m_authEngine) {
        Logger::Log(LogLevel::WARNING, "SourceRouter: Auth flow already active for " + m_currentAuthService.toStdString());
        return;
    }
    m_isAuthFlowActive = true;
    m_currentAuthService = service;
    Logger::Log(LogLevel::INFO, "SourceRouter: Starting auth flow via QML for " + service.toStdString() +
                                (forceVisible ? " (visible)..." : " (silent)..."));

    if (forceVisible) {
        emit AuthUiStateChanged(true);
        EmitStatus("=== Авторизация " + service.toStdString() + " === Откроется окно браузера.");
    } else {
        EmitStatus("[" + service.toStdString() + "] Фоновое обновление сессии...");
    }

#if defined(Q_OS_ANDROID)
    emit WebViewAuthRequested(service, authUrl);
    return;
#else
    if (m_silentAuthTimer) {
        m_silentAuthTimer->stop();
        m_silentAuthTimer->deleteLater();
        m_silentAuthTimer = nullptr;
    }

    if (!forceVisible) {
        m_silentAuthTimer = new QTimer(this);
        m_silentAuthTimer->setSingleShot(true);
        connect(m_silentAuthTimer, &QTimer::timeout, this, [this, service, authUrl]() {
            Logger::Log(LogLevel::WARNING, "SourceRouter: Silent auth timeout for " + service.toStdString() + ". Falling back to visible auth.");
            if (m_authEngine) {
                m_authEngine->deleteLater();
                m_authEngine = nullptr;
            }
            m_isAuthFlowActive = false;
            EmitStatus("[" + service.toStdString() + "] Фоновое обновление не удалось (требуется вход). Открываем окно...");
            StartAuthFlow(service, authUrl, /*forceVisible=*/true);
        });
        m_silentAuthTimer->start(7000);
    }

    if (m_authEngine) {
        m_authEngine->deleteLater();
        m_authEngine = nullptr;
    }

    m_authEngine = new QQmlApplicationEngine();
    m_authEngine->rootContext()->setContextProperty("cppAuthManager", m_authManager.get());
    m_authEngine->rootContext()->setContextProperty("cppAuthUrl", authUrl);
    m_authEngine->rootContext()->setContextProperty("cppForceVisible", forceVisible);
    m_authEngine->load(QUrl(QStringLiteral("qrc:/core/auth/auth.qml")));

    if (m_authEngine->rootObjects().isEmpty()) {
        Logger::Log(LogLevel::ERROR, "SourceRouter: Failed to load auth.qml!");
        if (m_silentAuthTimer) {
            m_silentAuthTimer->stop();
            m_silentAuthTimer->deleteLater();
            m_silentAuthTimer = nullptr;
        }
        m_authEngine->deleteLater();
        m_authEngine = nullptr;
        m_isAuthFlowActive = false;
        emit AuthUiStateChanged(false);
    } else {
        QWindow* rootWindow = qobject_cast<QWindow*>(m_authEngine->rootObjects().first());
        if (rootWindow) {
            connect(rootWindow, &QWindow::visibleChanged, this, [this, forceVisible](bool visible) {
                if (!visible && forceVisible && m_authEngine) {
                    if (m_silentAuthTimer) {
                        m_silentAuthTimer->stop();
                        m_silentAuthTimer->deleteLater();
                        m_silentAuthTimer = nullptr;
                    }
                    m_authEngine->deleteLater();
                    m_authEngine = nullptr;
                    m_isAuthFlowActive = false;
                    emit AuthUiStateChanged(false);
                    EmitStatus("[Инфо] Окно авторизации закрыто.");
                }
            });
        }
    }
#endif
}

void SourceRouter::OnSpotifyTokenReceived(const std::string& token) {
    m_isAuthFlowActive = false;
    m_authManager->SaveToken(token, "Spotify");
    emit AuthUiStateChanged(false);
    EmitStatus("[УСПЕХ] Авторизация Spotify пройдена!");

    auto* sp = GetSpotifyClient();
    if (sp) {
        sp->SetAccessToken(token);
        sp->FetchAllUserAudio(0, 50);
    }
    emit ProviderReady(true);
}

void SourceRouter::OnSpotifyAuthError(const std::string& err) {
    m_isAuthFlowActive = false;
    EmitStatus("[ОШИБКА] Не удалось получить токен Spotify: " + err);
    emit AuthUiStateChanged(false);
}

void SourceRouter::OnVkTokenExpired() {
    if (m_isAuthFlowActive) {
        Logger::Log(LogLevel::INFO, "SourceRouter: Auth already in progress, skipping duplicate OnVkTokenExpired.");
        return;
    }
    qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lastAuthAttemptMs < 15000) {
        Logger::Log(LogLevel::WARNING, "SourceRouter: Rate limiting VK auth flow (cooldown 15s).");
        return;
    }
    m_lastAuthAttemptMs = now;

    QPointer<SourceRouter> safeThis(this);
    m_authManager->GetSavedSecret("VK", [safeThis](const std::string& secret) {
        if (!safeThis) return;
        if (!secret.empty()) {
            safeThis->EmitStatus("[VK] Токен устарел. Выполняется фоновое продление сессии через secret...");
            safeThis->m_vkAuthService->RefreshToken(secret, [safeThis, secret](bool ok, const std::string& newToken, const std::string& err) {
                if (!safeThis) return;
                if (ok && !newToken.empty()) {
                    safeThis->m_authManager->SaveToken(newToken, "VK");
                    auto* vk = safeThis->GetVkClient();
                    if (vk) {
                        vk->SetAccessToken(newToken);
                        vk->SetSecret(secret);
                        Logger::Log(LogLevel::INFO, "SourceRouter: VK token silently refreshed via secret!");
                        safeThis->EmitStatus("[УСПЕХ] Токен VK успешно продлен в фоне!");
                        emit safeThis->ProviderReady(true);
                    }
                    return;
                }

                Logger::Log(LogLevel::WARNING, "SourceRouter: Silent refresh failed (" + err + "). Requesting manual login.");
                safeThis->EmitStatus("[VK] Не удалось продлить сессию в фоне. Требуется повторный вход.");
                auto* vk = safeThis->GetVkClient();
                if (vk) vk->SetAccessToken("");
                safeThis->m_authManager->ClearSavedToken("VK");
                emit safeThis->SourceAuthRequired("VK");
                emit safeThis->ProviderReady(false);
            });
            return;
        }

        Logger::Log(LogLevel::WARNING, "SourceRouter: No VK secret found.");
        safeThis->EmitStatus("[VK] Требуется авторизация в аккаунте.");
        auto* vk = safeThis->GetVkClient();
        if (vk) vk->SetAccessToken("");
        safeThis->m_authManager->ClearSavedToken("VK");
        emit safeThis->SourceAuthRequired("VK");
        emit safeThis->ProviderReady(false);
    });
}

void SourceRouter::StartVkService() {
    QPointer<SourceRouter> safeThis(this);
    m_authManager->GetSavedToken("VK", [safeThis](const std::string& savedToken) {
        if (!safeThis) return;
        if (savedToken.empty()) {
            safeThis->EmitStatus("[VK] Требуется авторизация в аккаунте.");
            emit safeThis->SourceAuthRequired("VK");
            emit safeThis->ProviderReady(false);
        } else {
            safeThis->EmitStatus("[VK] Проверка сохраненного токена...");
            auto* vk = safeThis->GetVkClient();
            if (vk) {
                safeThis->m_authManager->GetSavedSecret("VK", [safeThis, vk, savedToken](const std::string& savedSecret) {
                    if (!safeThis || !vk) return;
                    vk->SetAccessToken(savedToken);
                    if (!savedSecret.empty()) vk->SetSecret(savedSecret);

                    vk->ValidateToken([safeThis, vk](bool isValid) {
                        if (!safeThis) return;
                        if (isValid) {
                            Logger::Log(LogLevel::INFO, "SourceRouter: Saved VK token is valid.");
                            emit safeThis->AuthUiStateChanged(false);
                            emit safeThis->SourceAuthSuccess("VK");
                            emit safeThis->ProviderReady(true);
                            vk->FetchAllUserAudio(0, 200);
                        } else {
                            Logger::Log(LogLevel::WARNING, "SourceRouter: Saved VK token is invalid or expired. Attempting refresh...");
                            safeThis->OnVkTokenExpired();
                        }
                    });
                });
            }
        }
    });
}

void SourceRouter::StartSoundCloudService() {
    m_authManager->GetSavedToken("SoundCloud", [this](const std::string& savedToken) {
        if (savedToken.empty()) {
            EmitStatus("[SoundCloud] Требуется авторизация в аккаунте.");
            emit SourceAuthRequired("SoundCloud");
            emit ProviderReady(false);
        } else {
            EmitStatus("[SoundCloud] Инициализация по сохраненному токену...");
            auto* sc = GetSoundCloudClient();
            if (sc) {
                sc->SetAccessToken(savedToken);
                sc->InitializeWithToken();
            }
            emit SourceAuthSuccess("SoundCloud");
            emit ProviderReady(true);
        }
    });
}

void SourceRouter::StartSpotifyService() {
    QString spDc = m_envVars.value("SPOTIFY_SP_DC", "");
    QString clientId = m_envVars.value("SPOTIFY_CLIENT_ID", "");

    m_authManager->GetSavedToken("Spotify", [this, spDc, clientId](const std::string& savedToken) {
        auto* sp = GetSpotifyClient();
        if (!sp) return;

        if (!spDc.isEmpty()) {
            if (savedToken.empty()) {
                EmitStatus("[Spotify] Требуется авторизация в аккаунте.");
                emit SourceAuthRequired("Spotify");
                emit ProviderReady(false);
            } else {
                sp->SetAccessToken(savedToken);
                EmitStatus("[Spotify] Проверка сохраненного токена (sp_dc)...");

                sp->ValidateToken([this, spDc, sp](bool isValid) {
                    if (isValid) {
                        emit AuthUiStateChanged(false);
                        EmitStatus("[УСПЕХ] Синхронизация треков Spotify...");
                        emit SourceAuthSuccess("Spotify");
                        emit ProviderReady(true);
                        sp->FetchAllUserAudio(0, 50);
                    } else {
                        EmitStatus("[ВНИМАНИЕ] Токен Spotify устарел.");
                        m_authManager->ClearSavedToken("Spotify");
                        sp->SetAccessToken("");
                        emit SourceAuthRequired("Spotify");
                        emit ProviderReady(false);
                    }
                });
            }
        } else if (!clientId.isEmpty()) {
            if (savedToken.empty()) {
                EmitStatus("[Spotify] Требуется авторизация в аккаунте.");
                emit SourceAuthRequired("Spotify");
                emit ProviderReady(false);
            } else {
                sp->SetAccessToken(savedToken);
                EmitStatus("[Spotify] Проверка сохраненного токена (PKCE)...");

                sp->ValidateToken([this, clientId, sp](bool isValid) {
                    if (isValid) {
                        emit AuthUiStateChanged(false);
                        EmitStatus("[УСПЕХ] Синхронизация треков Spotify...");
                        emit SourceAuthSuccess("Spotify");
                        emit ProviderReady(true);
                        sp->FetchAllUserAudio(0, 50);
                    } else {
                        EmitStatus("[ВНИМАНИЕ] Токен Spotify устарел.");
                        m_authManager->ClearSavedToken("Spotify");
                        sp->SetAccessToken("");
                        emit SourceAuthRequired("Spotify");
                        emit ProviderReady(false);
                    }
                });
            }
        } else {
            emit AuthUiStateChanged(false);
            EmitStatus("[Spotify] Требуется авторизация в аккаунте.");
            emit SourceAuthRequired("Spotify");
            emit ProviderReady(false);
        }
    });
}

void SourceRouter::StartYandexService() {
    m_authManager->GetSavedToken("Yandex", [this](const std::string& savedToken) {
        if (savedToken.empty()) {
            EmitStatus("[Yandex] Требуется авторизация в аккаунте.");
            emit SourceAuthRequired("Yandex");
            emit ProviderReady(false);
        } else {
            EmitStatus("[Yandex] Инициализация по сохраненному токену...");
            auto* ya = GetYandexClient();
            if (ya) {
                ya->SetAccessToken(savedToken);
                QPointer<SourceRouter> safeThis(this);
                m_authManager->GetSavedUserId("Yandex", [safeThis, ya](const std::string& savedUid) {
                    if (safeThis && ya && !savedUid.empty()) {
                        ya->SetUserId(savedUid);
                        Logger::Log(LogLevel::INFO, "SourceRouter: Loaded cached Yandex UID: " + savedUid);
                    }
                    if (ya) ya->FetchAllUserAudio(0, 200);
                    if (safeThis) {
                        emit safeThis->SourceAuthSuccess("Yandex");
                        emit safeThis->ProviderReady(true);
                    }
                });
            }
        }
    });
}

void SourceRouter::StartYouTubeService() {
    QString envCookie = m_envVars.value("YOUTUBE_COOKIE", "");

    m_authManager->GetSavedToken("YouTube", [this, envCookie](const std::string& savedToken) {
        std::string effectiveToken = !envCookie.isEmpty() ? envCookie.toStdString() : savedToken;

        if (effectiveToken.empty() || effectiveToken.find("SID=") == std::string::npos) {
            std::string fullCookies = WebViewCookieReader::GetFullYouTubeCookies();
            if (!fullCookies.empty() &&
                (fullCookies.find("SAPISID=") != std::string::npos || fullCookies.find("__Secure-1PAPISID=") != std::string::npos) &&
                (fullCookies.find("SID=") != std::string::npos || fullCookies.find("__Secure-1PSID=") != std::string::npos)) {
                Logger::Log(LogLevel::INFO, "SourceRouter: Retrieved active YouTube session from WebView2 storage.");
                effectiveToken = fullCookies;
                m_authManager->SaveToken(effectiveToken, "YouTube");
            }
        }

        bool hasValidCookies = !effectiveToken.empty() &&
                               (effectiveToken.find("SAPISID=") != std::string::npos ||
                                effectiveToken.find("__Secure-1PAPISID=") != std::string::npos ||
                                effectiveToken.find("__Secure-3PAPISID=") != std::string::npos);

        auto* yt = GetYouTubeClient();

        if (!hasValidCookies) {
            if (!effectiveToken.empty()) {
                m_authManager->ClearSavedToken("YouTube");
            }
            EmitStatus("[YouTube] Требуется авторизация в аккаунте.");
            emit SourceAuthRequired("YouTube");
            emit ProviderReady(false);
        } else {
            EmitStatus("[YouTube] Сессия найдена. Загрузка избранных треков...");
            if (yt) {
                yt->SetAccessToken(effectiveToken);
                yt->FetchAllUserAudio(0, 100);
            }
            emit AuthUiStateChanged(false);
            emit SourceAuthSuccess("YouTube");
            emit ProviderReady(true);
        }
    });
}

void SourceRouter::TryFinalizeYouTubeAuth(int attempt, const std::string& jsCookies) {
    // If jsCookies already has SAPISID (e.g. from Android CookieManager or JS), finalize immediately!
    if (!jsCookies.empty() &&
        (jsCookies.find("SAPISID=") != std::string::npos ||
         jsCookies.find("__Secure-1PAPISID=") != std::string::npos ||
         jsCookies.find("__Secure-3PAPISID=") != std::string::npos)) {
        Logger::Log(LogLevel::INFO, "SourceRouter: YouTube session captured via CookieManager/JS (length: " +
                                    std::to_string(jsCookies.size()) + ")");
        m_authManager->SaveToken(jsCookies, "YouTube");
        auto* yt = GetYouTubeClient();
        if (yt) {
            yt->SetAccessToken(jsCookies);
            yt->FetchAllUserAudio(0, 100);
        }
        emit SourceAuthSuccess("YouTube");
        emit ProviderReady(true);
        EmitStatus("[УСПЕХ] Сессия YouTube Music сохранена! Синхронизация избранных треков...");
        return;
    }

    std::string fullCookies = WebViewCookieReader::GetFullYouTubeCookies();
    bool hasAuthCookies = !fullCookies.empty() &&
                          (fullCookies.find("SAPISID=") != std::string::npos ||
                           fullCookies.find("__Secure-1PAPISID=") != std::string::npos ||
                           fullCookies.find("__Secure-3PAPISID=") != std::string::npos);

    if (hasAuthCookies) {
        Logger::Log(LogLevel::INFO, "SourceRouter: YouTube session successfully extracted from WebView storage (length: " +
                                    std::to_string(fullCookies.size()) + ")");
        m_authManager->SaveToken(fullCookies, "YouTube");
        auto* yt = GetYouTubeClient();
        if (yt) {
            yt->SetAccessToken(fullCookies);
            yt->FetchAllUserAudio(0, 100);
        }
        emit SourceAuthSuccess("YouTube");
        emit ProviderReady(true);
        EmitStatus("[УСПЕХ] Сессия YouTube Music сохранена! Синхронизация избранных треков...");
        return;
    }

    if (attempt < 8) {
        Logger::Log(LogLevel::INFO, "SourceRouter: Waiting for WebView cookie commit, retry " + std::to_string(attempt + 1) + "/8...");
        QPointer<SourceRouter> safeThis(this);
        QTimer::singleShot(300, this, [safeThis, attempt, jsCookies]() {
            if (safeThis) {
                safeThis->TryFinalizeYouTubeAuth(attempt + 1, jsCookies);
            }
        });
        return;
    }

    // Fallback
    std::string fallbackToken = !fullCookies.empty() ? fullCookies : jsCookies;
    Logger::Log(LogLevel::WARNING, "SourceRouter: Finalizing YouTube auth with fallback cookies (length: " +
                                  std::to_string(fallbackToken.size()) + ")");
    m_authManager->SaveToken(fallbackToken, "YouTube");
    auto* yt = GetYouTubeClient();
    if (yt) {
        yt->SetAccessToken(fallbackToken);
        yt->FetchAllUserAudio(0, 100);
    }
    emit SourceAuthSuccess("YouTube");
    emit ProviderReady(true);
}

void SourceRouter::SwitchSource(const std::string& newSource) {
    std::string normSource = newSource;
    std::string lowerS = newSource;
    for (char& c : lowerS) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (lowerS == "vk") normSource = "VK";
    else if (lowerS == "yandex") normSource = "Yandex";
    else if (lowerS == "spotify") normSource = "Spotify";
    else if (lowerS == "soundcloud" || lowerS == "sc") normSource = "SoundCloud";
    else if (lowerS == "youtube" || lowerS == "yt") normSource = "YouTube";
    else if (lowerS == "offline") normSource = "Offline";
    else if (lowerS == "all") normSource = "All";

    Logger::Log(LogLevel::INFO, "SourceRouter: Switching audio source to " + normSource);

    if (normSource == "Offline" || normSource == "All" || normSource.rfind("Custom:", 0) == 0) {
        m_currentProvider = nullptr;
    } else {
        m_currentProvider = GetOrCreateProvider(normSource);
    }

    emit SourceChanged(normSource);

    if (normSource == "VK") {
        StartVkService();
    } else if (normSource == "Spotify") {
        StartSpotifyService();
    } else if (normSource == "SoundCloud") {
        StartSoundCloudService();
    } else if (normSource == "Yandex") {
        StartYandexService();
    } else if (normSource == "YouTube") {
        StartYouTubeService();
    } else if (normSource == "Offline") {
        emit AuthUiStateChanged(false);
        emit ProviderReady(false);
    } else if (normSource == "All" || normSource.rfind("Custom:", 0) == 0) {
        EnsureAllProvidersInitialized();
        emit AuthUiStateChanged(false);
        emit ProviderReady(true);
    }
}

IAudioProvider* SourceRouter::GetProvider(const std::string& sourceName) const {
    if (sourceName == "VK" || sourceName == "vk") {
        auto* vk = GetVkClient();
        if (vk && vk->GetAccessToken().empty()) {
            const_cast<SourceRouter*>(this)->PreinitializeVkClient();
        }
        return vk;
    }
    if (sourceName == "Spotify" || sourceName == "spotify") {
        auto* sp = GetSpotifyClient();
        if (sp && sp->GetAccessToken().empty()) {
            const_cast<SourceRouter*>(this)->PreinitializeSpotifyClient();
        }
        return sp;
    }
    if (sourceName == "SoundCloud" || sourceName == "soundcloud" || sourceName == "sc") {
        auto* sc = GetSoundCloudClient();
        if (sc && sc->GetAccessToken().empty()) {
            const_cast<SourceRouter*>(this)->PreinitializeSoundCloudClient();
        }
        return sc;
    }
    if (sourceName == "Yandex" || sourceName == "yandex") {
        auto* ya = GetYandexClient();
        if (ya && ya->GetAccessToken().empty()) {
            const_cast<SourceRouter*>(this)->PreinitializeYandexClient();
        }
        return ya;
    }
    if (sourceName == "YouTube" || sourceName == "youtube" || sourceName == "yt") {
        auto* yt = GetYouTubeClient();
        if (yt && yt->GetAccessToken().empty()) {
            const_cast<SourceRouter*>(this)->PreinitializeYouTubeClient();
        }
        return yt;
    }
    return nullptr;
}

void SourceRouter::Logout(const std::string& service) {
    if (m_silentAuthTimer) {
        m_silentAuthTimer->stop();
        m_silentAuthTimer->deleteLater();
        m_silentAuthTimer = nullptr;
    }
    if (m_authEngine) {
        m_authEngine->deleteLater();
        m_authEngine = nullptr;
        emit AuthUiStateChanged(false);
    }

    auto processLogout = [this](const QString& svcName, IAudioProvider* client) {
        m_authManager->ClearSavedToken(svcName);
        m_authManager->ClearSavedSecret(svcName);
        m_authManager->ClearSavedCookies(svcName);
        m_authManager->ClearSavedUserId(svcName);
        WebViewCookieReader::ClearServiceCache(svcName.toStdString());
        if (client) client->SetAccessToken("");
        if (svcName == "Yandex") {
            auto* ya = GetYandexClient();
            if (ya) ya->SetUserId("");
        }
    };

    std::string lowerSvc = service;
    for (char& c : lowerSvc) c = std::tolower(c);

    auto getExistingProvider = [this](const std::string& name) -> IAudioProvider* {
        auto it = m_providers.find(name);
        return it != m_providers.end() ? it->second.get() : nullptr;
    };

    if (lowerSvc == "vk" || lowerSvc == "all") processLogout("VK", getExistingProvider("VK"));
    if (lowerSvc == "spotify" || lowerSvc == "all") processLogout("Spotify", getExistingProvider("Spotify"));
    if (lowerSvc == "sc" || lowerSvc == "soundcloud" || lowerSvc == "all") processLogout("SoundCloud", getExistingProvider("SoundCloud"));
    if (lowerSvc == "yandex" || lowerSvc == "all") processLogout("Yandex", getExistingProvider("Yandex"));
    if (lowerSvc == "youtube" || lowerSvc == "yt" || lowerSvc == "all") processLogout("YouTube", getExistingProvider("YouTube"));
}

void SourceRouter::CheckSourceAuthorized(const std::string& source, std::function<void(bool isAuth)> callback) const {
    std::string s = source;
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    if (s == "vk") {
        m_authManager->GetSavedToken("VK", [callback](const std::string& token) {
            callback(!token.empty());
        });
    } else if (s == "yandex") {
        m_authManager->GetSavedToken("Yandex", [callback](const std::string& token) {
            callback(!token.empty());
        });
    } else if (s == "soundcloud" || s == "sc") {
        m_authManager->GetSavedToken("SoundCloud", [callback](const std::string& token) {
            callback(!token.empty());
        });
    } else if (s == "spotify") {
        QString spDc = m_envVars.value("SPOTIFY_SP_DC", "");
        if (!spDc.isEmpty()) {
            callback(true);
            return;
        }
        m_authManager->GetSavedToken("Spotify", [callback](const std::string& token) {
            callback(!token.empty());
        });
    } else if (s == "youtube" || s == "yt") {
        QString envCookie = m_envVars.value("YOUTUBE_COOKIE", "");
        if (!envCookie.isEmpty()) {
            callback(true);
            return;
        }
        m_authManager->GetSavedToken("YouTube", [callback](const std::string& savedToken) {
            std::string token = savedToken;
            if (token.empty() || token.find("SID=") == std::string::npos) {
                std::string fullCookies = WebViewCookieReader::GetFullYouTubeCookies();
                if (!fullCookies.empty() &&
                    (fullCookies.find("SAPISID=") != std::string::npos || fullCookies.find("__Secure-1PAPISID=") != std::string::npos) &&
                    (fullCookies.find("SID=") != std::string::npos || fullCookies.find("__Secure-1PSID=") != std::string::npos)) {
                    token = fullCookies;
                }
            }
            bool hasValidCookies = (!token.empty() &&
                                   (token.find("SAPISID=") != std::string::npos ||
                                    token.find("__Secure-1PAPISID=") != std::string::npos ||
                                    token.find("__Secure-3PAPISID=") != std::string::npos) &&
                                   (token.find("SID=") != std::string::npos ||
                                    token.find("__Secure-1PSID=") != std::string::npos ||
                                    token.find("__Secure-3PSID=") != std::string::npos));
            callback(hasValidCookies);
        });
    } else {
        callback(false);
    }
}

void SourceRouter::FindNextAuthorizedSource(const std::string& excludedSource, std::function<void(const std::string& nextSource)> callback) const {
    if (excludedSource == "all" || excludedSource == "ALL") {
        if (callback) callback("Offline");
        return;
    }

    const std::vector<std::string> allSources = {"VK", "Yandex", "Spotify", "SoundCloud", "YouTube"};
    auto candidates = std::make_shared<std::vector<std::string>>();
    candidates->reserve(allSources.size());
    for (const auto& s : allSources) {
        if (QString::compare(QString::fromStdString(s), QString::fromStdString(excludedSource), Qt::CaseInsensitive) != 0) {
            candidates->push_back(s);
        }
    }

    CheckNextCandidate(candidates, 0, std::move(callback));
}

void SourceRouter::CheckNextCandidate(const std::shared_ptr<const std::vector<std::string>>& candidates,
                                      size_t index,
                                      std::function<void(const std::string& nextSource)> callback) const {
    if (!candidates || index >= candidates->size()) {
        if (callback) callback("Offline");
        return;
    }

    QPointer<const SourceRouter> safeThis(this);
    const std::string cand = (*candidates)[index];

    CheckSourceAuthorized(cand, [safeThis, candidates, index, cand, callback = std::move(callback)](bool isAuth) mutable {
        if (!safeThis) return;
        if (isAuth) {
            if (callback) callback(cand);
        } else {
            safeThis->CheckNextCandidate(candidates, index + 1, std::move(callback));
        }
    });
}

void SourceRouter::PreinitializeVkClient() {
    auto* vk = GetVkClient();
    if (!vk || !vk->GetAccessToken().empty()) return;

    QPointer<SourceRouter> safeThis(this);
    m_authManager->GetSavedToken("VK", [safeThis](const std::string& savedToken) {
        if (!safeThis || savedToken.empty()) return;

        safeThis->m_authManager->GetSavedSecret("VK", [safeThis, savedToken](const std::string& savedSecret) {
            if (!safeThis) return;
            auto* vkClient = safeThis->GetVkClient();
            if (vkClient && vkClient->GetAccessToken().empty()) {
                vkClient->SetAccessToken(savedToken);
                if (!savedSecret.empty()) {
                    vkClient->SetSecret(savedSecret);
                }
                safeThis->m_authManager->GetSavedUserId("VK", [safeThis, vkClient](const std::string& uid) {
                    if (safeThis && vkClient && !uid.empty()) {
                        vkClient->SetUserId(uid);
                        Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized VK client with cached UID: " + uid);
                    }
                });
                Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized VK client with saved token & secret.");
            }
        });
    });
}

void SourceRouter::PreinitializeYandexClient() {
    auto* ya = GetYandexClient();
    if (ya && ya->GetAccessToken().empty()) {
        QPointer<SourceRouter> safeThis(this);
        m_authManager->GetSavedToken("Yandex", [safeThis](const std::string& token) {
            if (!safeThis || token.empty()) return;
            auto* yaClient = safeThis->GetYandexClient();
            if (yaClient && yaClient->GetAccessToken().empty()) {
                yaClient->SetAccessToken(token);
                safeThis->m_authManager->GetSavedUserId("Yandex", [safeThis, yaClient](const std::string& uid) {
                    if (safeThis && yaClient && !uid.empty()) {
                        yaClient->SetUserId(uid);
                        Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized Yandex client with cached UID: " + uid);
                    }
                });
                Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized Yandex client with saved token.");
            }
        });
    }
}

void SourceRouter::PreinitializeSoundCloudClient() {
    auto* sc = GetSoundCloudClient();
    if (sc && sc->GetAccessToken().empty()) {
        QPointer<SourceRouter> safeThis(this);
        m_authManager->GetSavedToken("SoundCloud", [safeThis](const std::string& token) {
            if (!safeThis || token.empty()) return;
            auto* scClient = safeThis->GetSoundCloudClient();
            if (scClient && scClient->GetAccessToken().empty()) {
                scClient->SetAccessToken(token);
                scClient->InitializeWithToken();
                Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized SoundCloud client with saved token.");
            }
        });
    }
}

void SourceRouter::PreinitializeSpotifyClient() {
    auto* sp = GetSpotifyClient();
    if (sp && sp->GetAccessToken().empty()) {
        QString spDc = m_envVars.value("SPOTIFY_SP_DC", "");
        if (!spDc.isEmpty()) {
            sp->AuthWithSpDc(spDc);
        } else {
            QPointer<SourceRouter> safeThis(this);
            m_authManager->GetSavedToken("Spotify", [safeThis](const std::string& token) {
                if (!safeThis || token.empty()) return;
                auto* spClient = safeThis->GetSpotifyClient();
                if (spClient && spClient->GetAccessToken().empty()) {
                    spClient->SetAccessToken(token);
                    Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized Spotify client with saved token.");
                }
            });
        }
    }
}

void SourceRouter::PreinitializeYouTubeClient() {
    auto* yt = GetYouTubeClient();
    if (yt && yt->GetAccessToken().empty()) {
        QString envCookie = m_envVars.value("YOUTUBE_COOKIE", "");
        QPointer<SourceRouter> safeThis(this);
        m_authManager->GetSavedToken("YouTube", [safeThis, envCookie](const std::string& savedToken) {
            if (!safeThis) return;
            auto* ytClient = safeThis->GetYouTubeClient();
            if (!ytClient) return;

            std::string token = !envCookie.isEmpty() ? envCookie.toStdString() : savedToken;
            if (token.empty() || token.find("SID=") == std::string::npos) {
                std::string fullCookies = WebViewCookieReader::GetFullYouTubeCookies();
                if (!fullCookies.empty() &&
                    (fullCookies.find("SAPISID=") != std::string::npos || fullCookies.find("__Secure-1PAPISID=") != std::string::npos) &&
                    (fullCookies.find("SID=") != std::string::npos || fullCookies.find("__Secure-1PSID=") != std::string::npos)) {
                    token = fullCookies;
                    safeThis->m_authManager->SaveToken(token, "YouTube");
                }
            }
            if (!token.empty() && ytClient->GetAccessToken().empty()) {
                ytClient->SetAccessToken(token);
                Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized YouTube client with saved cookies.");
            }
        });
    }
}

void SourceRouter::EnsureAllProvidersInitialized() {
    PreinitializeVkClient();
    PreinitializeYandexClient();
    PreinitializeSoundCloudClient();
    PreinitializeSpotifyClient();
    PreinitializeYouTubeClient();
}

void SourceRouter::Search(const std::string& source, const std::string& query, int count, int offset,
                          std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (m_searchAggregator) {
        m_searchAggregator->Search(source, query, count, offset, std::move(callback));
    } else if (callback) {
        callback({}, "Search aggregator unavailable");
    }
}

void SourceRouter::AddTrackToFavorites(const Track& track, std::function<void(bool success, const std::string& error)> callback) {
    if (m_searchAggregator) {
        m_searchAggregator->AddTrackToFavorites(track, std::move(callback));
    } else if (callback) {
        callback(false, "Search aggregator unavailable");
    }
}

void SourceRouter::RemoveTrackFromFavorites(const Track& track, std::function<void(bool success, const std::string& error)> callback) {
    if (m_searchAggregator) {
        m_searchAggregator->RemoveTrackFromFavorites(track, std::move(callback));
    } else if (callback) {
        callback(false, "Search aggregator unavailable");
    }
}

void SourceRouter::AuthenticateSource(const std::string& service) {
    if (service == "VK") {
        emit SourceAuthRequired("VK");
    } else if (service == "Yandex") {
        EmitStatus("[Yandex] Открываем окно авторизации...");
        StartAuthFlow("Yandex", "https://oauth.yandex.ru/authorize?response_type=token&client_id=23cabbbdc6cd418abb4b39c32c41195d", true);
    } else if (service == "SoundCloud") {
        EmitStatus("[SoundCloud] Открываем окно авторизации...");
        StartAuthFlow("SoundCloud", "https://soundcloud.com/signin", true);
    } else if (service == "Spotify") {
        QString spDc = m_envVars.value("SPOTIFY_SP_DC", "");
        QString clientId = m_envVars.value("SPOTIFY_CLIENT_ID", "");
        auto* sp = GetSpotifyClient();
        if (sp && !clientId.isEmpty()) {
            std::string authUrl = sp->StartAuthPkce(clientId);
            StartAuthFlow("Spotify", QString::fromStdString(authUrl), true);
        } else if (sp && !spDc.isEmpty()) {
            sp->AuthWithSpDc(spDc);
        }
    } else if (service == "YouTube") {
        EmitStatus("[YouTube] Открываем окно авторизации...");
        StartAuthFlow("YouTube", "https://accounts.google.com/ServiceLogin?service=youtube&continue=https%3A%2F%2Fmusic.youtube.com%2F", true);
    }
}

void SourceRouter::RevalidateCurrentSource() {
    std::string currentSource = "";
    for (const auto& [name, prov] : m_providers) {
        if (prov.get() == m_currentProvider) {
            currentSource = name;
            break;
        }
    }
    if (currentSource.empty() || currentSource == "Offline" || currentSource == "All" || currentSource.rfind("Custom:", 0) == 0) {
        return;
    }

    Logger::Log(LogLevel::INFO, "SourceRouter: Revalidating session for current source " + currentSource);
    EmitStatus("[Сеть] Проверка сессии для " + currentSource + "...");

    if (currentSource == "VK") {
        auto* vk = GetVkClient();
        if (vk && !vk->GetAccessToken().empty()) {
            QPointer<SourceRouter> safeThis(this);
            vk->ValidateToken([safeThis, vk](bool isValid) {
                if (!safeThis) return;
                if (isValid) {
                    safeThis->EmitStatus("[Сеть] Соединение с VK подтверждено.");
                    emit safeThis->SourceAuthSuccess("VK");
                    emit safeThis->ProviderReady(true);
                } else {
                    safeThis->OnVkTokenExpired();
                }
            });
        } else {
            emit SourceAuthRequired("VK");
            emit ProviderReady(false);
        }
    } else if (currentSource == "Spotify") {
        auto* sp = GetSpotifyClient();
        if (sp && !sp->GetAccessToken().empty()) {
            sp->ValidateToken([this](bool isValid) {
                if (isValid) {
                    EmitStatus("[Сеть] Соединение со Spotify подтверждено.");
                    emit SourceAuthSuccess("Spotify");
                    emit ProviderReady(true);
                } else {
                    EmitStatus("[Внимание] Сессия Spotify устарела.");
                    m_authManager->ClearSavedToken("Spotify");
                    emit SourceAuthRequired("Spotify");
                    emit ProviderReady(false);
                }
            });
        }
    } else if (currentSource == "SoundCloud") {
        auto* sc = GetSoundCloudClient();
        if (sc && !sc->GetAccessToken().empty()) {
            EmitStatus("[Сеть] Соединение с SoundCloud активно.");
            emit SourceAuthSuccess("SoundCloud");
            emit ProviderReady(true);
        }
    } else if (currentSource == "Yandex") {
        auto* ya = GetYandexClient();
        if (ya && !ya->GetAccessToken().empty()) {
            EmitStatus("[Сеть] Соединение с Яндекс Музыкой активно.");
            emit SourceAuthSuccess("Yandex");
            emit ProviderReady(true);
        }
    } else if (currentSource == "YouTube") {
        auto* yt = GetYouTubeClient();
        if (yt && !yt->GetAccessToken().empty()) {
            EmitStatus("[Сеть] Соединение с YouTube Music активно.");
            emit SourceAuthSuccess("YouTube");
            emit ProviderReady(true);
        }
    }
}
```

## File: core/auth/router/SourceRouter.h
```c
#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QMap>
#include <memory>
#include <string>
#include <vector>
#include <unordered_map>
#include <functional>
#include "models/Track.h"

class VkClient;
class SpotifyClient;
class SoundCloudClient;
class YandexClient;
class YouTubeClient;
class QNetworkAccessManager;

class VkAuthService;
class OAuthManager;
class IAudioProvider;
class UnifiedSearchAggregator;
class QQmlApplicationEngine;
class QTimer;

class SourceRouter : public QObject {
    Q_OBJECT
public:
    explicit SourceRouter(const QMap<QString, QString>& envVars,
                          QNetworkAccessManager* networkManager = nullptr,
                          QObject* parent = nullptr);
    ~SourceRouter() override;

    void SwitchSource(const std::string& newSource);
    IAudioProvider* GetCurrentProvider() const { return m_currentProvider; }
    IAudioProvider* GetProvider(const std::string& sourceName) const;
    IAudioProvider* GetOrCreateProvider(const std::string& sourceName);

    VkClient* GetVkClient() const;
    SpotifyClient* GetSpotifyClient() const;
    SoundCloudClient* GetSoundCloudClient() const;
    YandexClient* GetYandexClient() const;
    YouTubeClient* GetYouTubeClient() const;

    OAuthManager* GetAuthManager() const { return m_authManager.get(); }
    VkAuthService* GetVkAuthService() const { return m_vkAuthService.get(); }

    void CheckSourceAuthorized(const std::string& source, std::function<void(bool isAuth)> callback) const;
    void FindNextAuthorizedSource(const std::string& excludedSource, std::function<void(const std::string& nextSource)> callback) const;
    void EnsureAllProvidersInitialized();
    void PreinitializeVkClient();
    void PreinitializeSpotifyClient();
    void PreinitializeSoundCloudClient();
    void PreinitializeYandexClient();
    void PreinitializeYouTubeClient();

    void Search(const std::string& source, const std::string& query, int count, int offset,
                std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback);
    void AddTrackToFavorites(const Track& track, std::function<void(bool success, const std::string& error)> callback);
    void RemoveTrackFromFavorites(const Track& track, std::function<void(bool success, const std::string& error)> callback);

    void AuthenticateSource(const std::string& service);
    void RevalidateCurrentSource();
    void SetCurrentAuthService(const QString& service) { m_currentAuthService = service; }
    QString GetCurrentAuthService() const { return m_currentAuthService; }

signals:
    void SourceChanged(const std::string& newSource);
    void ProviderReady(bool isOnline);
    void AuthUiStateChanged(bool isWaiting);
    void StatusMessageRequested(const std::string& msg);
    void AudioFetched(const std::vector<Track>& tracks);
    void FinishedFetching();
    void SourceAuthRequired(const std::string& source);
    void SourceAuthSuccess(const std::string& source);
    void WebViewAuthRequested(const QString& service, const QString& authUrl);

public slots:
    void Logout(const std::string& service);
    void OnVkTokenExpired();

private slots:
    void OnSpotifyTokenReceived(const std::string& token);
    void OnSpotifyAuthError(const std::string& err);

private:
    void EmitStatus(const std::string& msg);

    void StartVkService();
    void StartSpotifyService();
    void StartSoundCloudService();
    void StartYandexService();
    void StartYouTubeService();
    void TryFinalizeYouTubeAuth(int attempt, const std::string& jsCookies);

    void StartAuthFlow(const QString& service, const QString& authUrl, bool forceVisible = false);
    void CheckNextCandidate(const std::shared_ptr<const std::vector<std::string>>& candidates,
                            size_t index,
                            std::function<void(const std::string& nextSource)> callback) const;

    QNetworkAccessManager* m_networkManager = nullptr;
    std::unordered_map<std::string, std::unique_ptr<IAudioProvider>> m_providers;

    std::unique_ptr<OAuthManager> m_authManager;
    std::unique_ptr<VkAuthService> m_vkAuthService;
    std::unique_ptr<UnifiedSearchAggregator> m_searchAggregator;

    QQmlApplicationEngine* m_authEngine = nullptr;
    QTimer* m_silentAuthTimer = nullptr;
    QString m_currentAuthService;
    QMap<QString, QString> m_envVars;
    IAudioProvider* m_currentProvider = nullptr;

    bool m_isAuthFlowActive = false;
    qint64 m_lastAuthAttemptMs = 0;
};
```

## File: core/auth/router/UnifiedSearchAggregator.cpp
```cpp
#include "UnifiedSearchAggregator.h"
#include "core/api/IAudioProvider.h"
#include <unordered_set>
#include <algorithm>
#include <cctype>
#include <memory>

UnifiedSearchAggregator::UnifiedSearchAggregator(ProviderResolver resolver)
    : m_resolver(std::move(resolver)) {}

void UnifiedSearchAggregator::Search(const std::string& source, const std::string& query, int count, int offset,
                                    std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (query.empty()) {
        if (callback) callback({}, "");
        return;
    }

    std::string s = source;
    std::string lowerS = s;
    for (char& ch : lowerS) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));

    bool isAll = (lowerS == "all" || lowerS == "все" || lowerS.empty() ||
                  s.rfind("Custom:", 0) == 0 ||
                  (lowerS != "vk" && lowerS != "yandex" && lowerS != "youtube" && lowerS != "soundcloud" && lowerS != "spotify" && lowerS != "offline"));

    if (lowerS == "offline") {
        if (callback) callback({}, "");
        return;
    }

    if (isAll) {
        std::vector<std::string> activeSources = {"VK", "Yandex", "YouTube", "SoundCloud"};
        const size_t numSources = activeSources.size();
        auto resultsPerSource = std::make_shared<std::vector<std::vector<Track>>>(numSources);
        auto remaining = std::make_shared<int>(static_cast<int>(numSources));

        for (size_t srcIdx = 0; srcIdx < numSources; ++srcIdx) {
            const auto& src = activeSources[srcIdx];
            IAudioProvider* prov = m_resolver ? m_resolver(src) : nullptr;
            if (!prov) {
                (*remaining)--;
                if (*remaining == 0 && callback) {
                    callback({}, "");
                }
                continue;
            }

            prov->SearchAudio(query, count, offset, [resultsPerSource, remaining, callback, srcIdx, numSources](const std::vector<Track>& res, const std::string&) {
                if (!res.empty()) {
                    (*resultsPerSource)[srcIdx] = res;
                }
                (*remaining)--;
                if (*remaining == 0) {
                    // Interleave results round-robin from each source for balanced relevance
                    size_t maxLen = 0;
                    for (const auto& list : *resultsPerSource) {
                        if (list.size() > maxLen) maxLen = list.size();
                    }
                    std::vector<Track> merged;
                    std::unordered_set<std::string> seenIds;
                    for (size_t i = 0; i < maxLen; ++i) {
                        for (size_t sIdx = 0; sIdx < numSources; ++sIdx) {
                            if (i < (*resultsPerSource)[sIdx].size()) {
                                const auto& tr = (*resultsPerSource)[sIdx][i];
                                if (!tr.id.empty()) {
                                    if (seenIds.insert(tr.id).second) {
                                        merged.push_back(tr);
                                    }
                                } else {
                                    merged.push_back(tr);
                                }
                            }
                        }
                    }
                    if (callback) callback(merged, "");
                }
            });
        }
    } else {
        IAudioProvider* prov = m_resolver ? m_resolver(s) : nullptr;
        if (!prov) {
            if (callback) callback({}, "Unknown provider: " + s);
            return;
        }
        prov->SearchAudio(query, count, offset, callback);
    }
}

void UnifiedSearchAggregator::AddTrackToFavorites(const Track& track, std::function<void(bool success, const std::string& error)> callback) {
    IAudioProvider* prov = m_resolver ? m_resolver(track.source) : nullptr;
    if (!prov) {
        if (callback) callback(false, "Unknown provider for track: " + track.source);
        return;
    }
    prov->AddTrackToFavorites(track.id, track.ownerId, callback);
}

void UnifiedSearchAggregator::RemoveTrackFromFavorites(const Track& track, std::function<void(bool success, const std::string& error)> callback) {
    IAudioProvider* prov = m_resolver ? m_resolver(track.source) : nullptr;
    if (!prov) {
        if (callback) callback(false, "Unknown provider for track: " + track.source);
        return;
    }
    prov->RemoveTrackFromFavorites(track.id, track.ownerId, callback);
}
```

## File: core/auth/router/UnifiedSearchAggregator.h
```c
#pragma once

#include <string>
#include <vector>
#include <functional>
#include "models/Track.h"

class IAudioProvider;

class UnifiedSearchAggregator {
public:
    using ProviderResolver = std::function<IAudioProvider*(const std::string&)>;

    explicit UnifiedSearchAggregator(ProviderResolver resolver);

    void Search(const std::string& source, const std::string& query, int count, int offset,
                std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback);

    void AddTrackToFavorites(const Track& track,
                             std::function<void(bool success, const std::string& error)> callback);

    void RemoveTrackFromFavorites(const Track& track,
                                std::function<void(bool success, const std::string& error)> callback);

private:
    ProviderResolver m_resolver;
};
```

## File: core/auth/auth.qml
```
import QtQuick
import QtQuick.Window
import QtWebView
import QtQml

Window {
    id: authWindow
    width: 900
    height: 700
    x: (Screen.width - width) / 2
    y: (Screen.height - height) / 2
    color: "#181818"
    visible: true
    flags: Qt.Window
    title: "Авторизация"

    WebView {
        id: webView
        anchors.fill: parent
        url: cppAuthUrl

        onLoadingChanged: function(loadRequest) {
            console.warn("[QML] Loading status=" + loadRequest.status + " error=" + loadRequest.errorString + " url=" + loadRequest.url)
        }

        onUrlChanged: {
            var currentStr = url.toString()
            console.warn("[QML] Текущий URL: " + currentStr)
            cppAuthManager.onUrlIntercepted(currentStr)
        }
    }

    Timer {
        id: universalSniper
        interval: 300
        running: true
        repeat: true
        onTriggered: {
            // --- SOUNDCLOUD ---
            if (cppAuthUrl.indexOf("soundcloud.com") !== -1) {
                var scCode = `
                    (function() {
                        var token = window.localStorage.getItem('oauth_token');
                        if (token) return token;
                        var cookies = document.cookie.split(';');
                        for (var i = 0; i < cookies.length; i++) {
                            var c = cookies[i].trim();
                            if (c.indexOf('oauth_token=') === 0) {
                                return c.substring('oauth_token='.length, c.length);
                            }
                        }
                        return "";
                    })();
                `;
                webView.runJavaScript(scCode, function(result) {
                    if (result && result !== "null" && result !== "") {
                        console.log("[QML] SoundCloud Token intercepted.");
                        cppAuthManager.onScTokenIntercepted(result);
                        universalSniper.running = false;
                    }
                });
            }
            // --- YOUTUBE MUSIC ---
            else if (cppAuthUrl.indexOf("youtube.com") !== -1 || cppAuthUrl.indexOf("google.com") !== -1) {
                var currentUrl = webView.url.toString();
                // Strictly require being on music.youtube.com domain, NOT on accounts.google.com!
                if (currentUrl.indexOf("https://music.youtube.com") === 0 || currentUrl.indexOf("http://music.youtube.com") === 0) {
                    var ytCode = `
                        (function() {
                            if (window.location.hostname !== "music.youtube.com") return "";

                            // Ensure YouTube Music SPA config is loaded and user is authenticated
                            if (!window.ytcfg || typeof window.ytcfg.get !== 'function') {
                                return "";
                            }
                            if (window.ytcfg.get('LOGGED_IN') !== true) {
                                return "";
                            }

                            var cookies = document.cookie;
                            if (!cookies) return "";

                            // SAPISID is strictly set only on authenticated sessions
                            var hasSapisid = cookies.indexOf('SAPISID=') !== -1 || cookies.indexOf('__Secure-1PAPISID=') !== -1;
                            if (!hasSapisid) return "";

                            return cookies;
                        })();
                    `;
                    webView.runJavaScript(ytCode, function(result) {
                        if (result && result !== "null" && result !== "") {
                            console.log("[QML] YouTube: Authorization detected, cookies intercepted.");
                            cppAuthManager.onYtAuthIntercepted(result);
                            universalSniper.running = false;
                        }
                    });
                }
            }
        }
    }
}
```

## File: core/lyrics/LyricsFetcher.cpp
```cpp
#include "LyricsFetcher.h"
#include "utils/logger/Logger.h"

#include <QUrl>
#include <QUrlQuery>
#include <QNetworkRequest>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

LyricsFetcher::LyricsFetcher(QObject* parent, QNetworkAccessManager* manager) 
    : QObject(parent), m_manager(manager ? manager : new QNetworkAccessManager(this)) {
    Logger::Log(LogLevel::INFO, "LyricsFetcher created.");
}

LyricsFetcher::~LyricsFetcher() {
    Logger::Log(LogLevel::INFO, "LyricsFetcher destroyed.");
}

// ЭТАП 1: Точный поиск (LRCLIB /api/get)
void LyricsFetcher::FetchLyrics(const std::string& artist, const std::string& title, std::function<void(const std::string&)> callback) {
    if (artist.empty() || title.empty()) {
        callback("");
        return;
    }

    QUrl url("https://lrclib.net/api/get");
    QUrlQuery query;
    query.addQueryItem("artist_name", QString::fromStdString(artist));
    query.addQueryItem("track_name", QString::fromStdString(title));
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "VKAudioPlayer/1.0 (C++ Qt)");

    QNetworkReply* reply = m_manager->get(request);

    QObject::connect(reply, &QNetworkReply::finished, this, [this, reply, artist, title, callback]() {
        if (reply->error() == QNetworkReply::NoError) {
            QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
            QJsonObject root = doc.object();

            QString synced = root["syncedLyrics"].toString();
            QString plain = root["plainLyrics"].toString();
            QString result = !synced.isEmpty() ? synced : plain;

            if (!result.isEmpty()) {
                Logger::Log(LogLevel::INFO, "LyricsFetcher: Exact match found in LRCLIB.");
                callback(result.toStdString());
                reply->deleteLater();
                return;
            }
        }

        reply->deleteLater();
        SearchLrcLibFallback(artist, title, callback);
    });
}

// ЭТАП 2: Нечеткий поиск (LRCLIB /api/search)
void LyricsFetcher::SearchLrcLibFallback(const std::string& artist, const std::string& title, std::function<void(const std::string&)> callback) {
    QUrl url("https://lrclib.net/api/search");
    QUrlQuery query;
    query.addQueryItem("q", QString::fromStdString(artist + " " + title));
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setRawHeader("User-Agent", "VKAudioPlayer/1.0 (C++ Qt)");

    QNetworkReply* reply = m_manager->get(request);

    QObject::connect(reply, &QNetworkReply::finished, this, [reply, callback]() {
        if (reply->error() == QNetworkReply::NoError) {
            QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
            if (doc.isArray() && !doc.array().isEmpty()) {
                QJsonObject firstHit = doc.array()[0].toObject();
                QString synced = firstHit["syncedLyrics"].toString();
                QString plain = firstHit["plainLyrics"].toString();
                QString result = !synced.isEmpty() ? synced : plain;

                if (!result.isEmpty()) {
                    Logger::Log(LogLevel::INFO, "LyricsFetcher: Search match found in LRCLIB.");
                    callback(result.toStdString());
                    reply->deleteLater();
                    return;
                }
            }
        }

        // Если и тут пусто — отдаем пустую строку и не мучаем систему
        Logger::Log(LogLevel::WARNING, "LyricsFetcher: No lyrics found in LRCLIB databases.");
        callback("");
        reply->deleteLater();
    });
}
```

## File: core/lyrics/LyricsFetcher.h
```c
#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <string>
#include <functional>

class LyricsFetcher : public QObject {
    Q_OBJECT
public:
    explicit LyricsFetcher(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~LyricsFetcher();

    void FetchLyrics(const std::string& artist, const std::string& title, std::function<void(const std::string&)> callback);

private:
    void SearchLrcLibFallback(const std::string& artist, const std::string& title, std::function<void(const std::string&)> callback);

    QNetworkAccessManager* m_manager;
};
```

## File: core/playlist/PlaylistManager.cpp
```cpp
#include "PlaylistManager.h"
#include "utils/logger/Logger.h"
#include <random>
#include <algorithm>

void PlaylistManager::AddTrack(const Track& track) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_tracks.push_back(track);
    m_playQueue.push_back(m_tracks.size() - 1);
}

void PlaylistManager::SetTracks(const std::vector<Track>& tracks) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_tracks = tracks;
    RebuildQueue(false);
}

void PlaylistManager::PlayTrackNow(const Track& track) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_activeTrack = track;
    int foundIdx = -1;
    for (size_t i = 0; i < m_tracks.size(); ++i) {
        if (m_tracks[i].id == track.id) {
            foundIdx = static_cast<int>(i);
            break;
        }
    }
    if (foundIdx == -1) {
        m_tracks.push_back(track);
        foundIdx = static_cast<int>(m_tracks.size() - 1);
        if (m_playQueue.empty()) {
            m_playQueue.push_back(foundIdx);
            m_queueIndex = 0;
        } else {
            m_playQueue.insert(m_playQueue.begin() + m_queueIndex + 1, foundIdx);
            m_queueIndex++;
        }
    } else {
        auto it = std::find(m_playQueue.begin(), m_playQueue.end(), foundIdx);
        if (it != m_playQueue.end()) {
            m_queueIndex = std::distance(m_playQueue.begin(), it);
        } else {
            m_playQueue.insert(m_playQueue.begin() + m_queueIndex + 1, foundIdx);
            m_queueIndex++;
        }
    }
}

bool PlaylistManager::HasTracks() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return !m_tracks.empty();
}

bool PlaylistManager::IsShuffle() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_isShuffle;
}

Track PlaylistManager::GetCurrentTrack() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_activeTrack.id.empty()) {
        return m_activeTrack;
    }
    if (m_tracks.empty() || m_queueIndex < 0 || m_queueIndex >= m_playQueue.size()) {
        return Track();
    }
    return m_tracks[m_playQueue[m_queueIndex]];
}

int PlaylistManager::GetCurrentAbsoluteIndex() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_tracks.empty() ? -1 : m_playQueue[m_queueIndex];
}

Track PlaylistManager::PeekNextTrack() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_tracks.empty() || m_playQueue.empty()) return Track();

    if (m_repeatMode == RepeatMode::One) return m_tracks[m_playQueue[m_queueIndex]];

    int previewIndex = m_queueIndex + 1;

    if (previewIndex >= m_playQueue.size()) {
        if (m_repeatMode == RepeatMode::All) {
            previewIndex = 0;
        } else {
            return Track();
        }
    }
    return m_tracks[m_playQueue[previewIndex]];
}

void PlaylistManager::RebuildQueue(bool keepCurrentTrack) {
    // Внимание: Этот метод вызывается ИЗ ДРУГИХ методов, которые УЖЕ залочили мьютекс.
    if (m_tracks.empty()) return;

    bool hasActiveTrack = !m_activeTrack.id.empty();
    int currentTrackIndex = -1;
    if (hasActiveTrack) {
        for (int i = 0; i < static_cast<int>(m_tracks.size()); ++i) {
            if (m_tracks[i].id == m_activeTrack.id) {
                currentTrackIndex = i;
                break;
            }
        }
    }

    m_playQueue.clear();
    for (int i = 0; i < static_cast<int>(m_tracks.size()); ++i) {
        m_playQueue.push_back(i);
    }

    if (m_isShuffle) {
        std::random_device rd;
        std::mt19937 g(rd());
        std::shuffle(m_playQueue.begin(), m_playQueue.end(), g);

        if (keepCurrentTrack && currentTrackIndex != -1) {
            auto it = std::find(m_playQueue.begin(), m_playQueue.end(), currentTrackIndex);
            if (it != m_playQueue.end()) {
                std::iter_swap(m_playQueue.begin(), it);
            }
        }
        m_queueIndex = 0;
    } else {
        if (keepCurrentTrack && currentTrackIndex != -1) {
            m_queueIndex = currentTrackIndex;
        } else {
            m_queueIndex = 0;
        }
    }
}

void PlaylistManager::Next() {
    Track nextTrack;
    bool shouldPlay = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_tracks.empty()) return;

        if (m_repeatMode == RepeatMode::One) {
            // Остаемся на том же треке
        } else {
            bool activeIsExternal = false;
            if (!m_activeTrack.id.empty()) {
                activeIsExternal = true;
                for (const auto& t : m_tracks) {
                    if (t.id == m_activeTrack.id) {
                        activeIsExternal = false;
                        break;
                    }
                }
            }

            if (!activeIsExternal) {
                m_queueIndex++;
                if (m_queueIndex >= m_playQueue.size()) {
                    if (m_repeatMode == RepeatMode::All) {
                        if (m_isShuffle) RebuildQueue(false);
                        else m_queueIndex = 0;
                    } else {
                        m_queueIndex--;
                        Logger::Log(LogLevel::INFO, "Playlist reached the end.");
                        return;
                    }
                }
            }
        }
        nextTrack = m_tracks[m_playQueue[m_queueIndex]];
        m_activeTrack = nextTrack;
        shouldPlay = true;
    } // Мьютекс разблокирован здесь

    // Дергаем коллбек ВНЕ блокировки мьютекса
    if (shouldPlay && OnTrackRequested) {
        OnTrackRequested(nextTrack);
    }
}

void PlaylistManager::Previous() {
    Track prevTrack;
    bool shouldPlay = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_tracks.empty()) return;

        if (m_repeatMode != RepeatMode::One) {
            bool activeIsExternal = false;
            if (!m_activeTrack.id.empty()) {
                activeIsExternal = true;
                for (const auto& t : m_tracks) {
                    if (t.id == m_activeTrack.id) {
                        activeIsExternal = false;
                        break;
                    }
                }
            }

            if (!activeIsExternal) {
                m_queueIndex--;
                if (m_queueIndex < 0) {
                    m_queueIndex = m_repeatMode == RepeatMode::All ? m_playQueue.size() - 1 : 0;
                }
            }
        }
        prevTrack = m_tracks[m_playQueue[m_queueIndex]];
        m_activeTrack = prevTrack;
        shouldPlay = true;
    }

    if (shouldPlay && OnTrackRequested) {
        OnTrackRequested(prevTrack);
    }
}

void PlaylistManager::JumpTo(int index) {
    Track targetTrack;
    bool shouldPlay = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (index < 0 || index >= m_tracks.size()) {
            Logger::Log(LogLevel::WARNING, "Invalid track index!");
            return;
        }

        auto it = std::find(m_playQueue.begin(), m_playQueue.end(), index);
        if (it != m_playQueue.end()) {
            m_queueIndex = std::distance(m_playQueue.begin(), it);
            targetTrack = m_tracks[m_playQueue[m_queueIndex]];
            m_activeTrack = targetTrack;
            shouldPlay = true;
        }
    }

    if (shouldPlay && OnTrackRequested) {
        OnTrackRequested(targetTrack);
    }
}

void PlaylistManager::JumpToQueueIndex(int index) {
    Track targetTrack;
    bool shouldPlay = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (index < 0 || index >= m_playQueue.size()) {
            Logger::Log(LogLevel::WARNING, "Invalid queue index!");
            return;
        }

        m_queueIndex = index;
        targetTrack = m_tracks[m_playQueue[m_queueIndex]];
        m_activeTrack = targetTrack;
        shouldPlay = true;
    }

    if (shouldPlay && OnTrackRequested) {
        OnTrackRequested(targetTrack);
    }
}

void PlaylistManager::RemoveQueueTrack(int index) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (index < 0 || index >= static_cast<int>(m_playQueue.size())) {
        Logger::Log(LogLevel::WARNING, "Invalid queue index for removal: " + std::to_string(index));
        return;
    }

    int trackIdx = m_playQueue[index];
    m_playQueue.erase(m_playQueue.begin() + index);

    if (index < m_queueIndex) {
        m_queueIndex--;
    } else if (m_queueIndex >= static_cast<int>(m_playQueue.size())) {
        m_queueIndex = std::max(0, static_cast<int>(m_playQueue.size()) - 1);
    }

    bool stillInQueue = false;
    for (int idx : m_playQueue) {
        if (idx == trackIdx) {
            stillInQueue = true;
            break;
        }
    }

    if (!stillInQueue && trackIdx >= 0 && trackIdx < static_cast<int>(m_tracks.size())) {
        m_tracks.erase(m_tracks.begin() + trackIdx);
        for (int& idx : m_playQueue) {
            if (idx > trackIdx) {
                idx--;
            }
        }
    }
}

void PlaylistManager::ToggleShuffle() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_isShuffle = !m_isShuffle;
    RebuildQueue(true);
    if (m_activeTrack.id.empty() && !m_playQueue.empty() && m_playQueue[0] < static_cast<int>(m_tracks.size())) {
        m_activeTrack = m_tracks[m_playQueue[0]];
    }
    Logger::Log(LogLevel::INFO, std::string("Shuffle is now ") + (m_isShuffle ? "ON" : "OFF"));
}

void PlaylistManager::SetShuffle(bool enable) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_isShuffle == enable) return;

    m_isShuffle = enable;
    RebuildQueue(true);
    if (m_activeTrack.id.empty() && !m_playQueue.empty() && m_playQueue[0] < static_cast<int>(m_tracks.size())) {
        m_activeTrack = m_tracks[m_playQueue[0]];
    }
    Logger::Log(LogLevel::INFO, std::string("Shuffle is now ") + (m_isShuffle ? "ON (Reshuffled)" : "OFF"));
}

void PlaylistManager::ToggleRepeat() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_repeatMode == RepeatMode::All) {
        m_repeatMode = RepeatMode::One;
        Logger::Log(LogLevel::INFO, "Repeat Mode: ONE TRACK");
    } else if (m_repeatMode == RepeatMode::One) {
        m_repeatMode = RepeatMode::None;
        Logger::Log(LogLevel::INFO, "Repeat Mode: NONE");
    } else {
        m_repeatMode = RepeatMode::All;
        Logger::Log(LogLevel::INFO, "Repeat Mode: ALL TRACKS");
    }
}

size_t PlaylistManager::GetQueueSize() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_playQueue.size();
}

int PlaylistManager::GetCurrentQueueIndex() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_queueIndex;
}

std::vector<Track> PlaylistManager::GetQueueSlice(size_t offset, size_t count) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<Track> slice;
    if (offset >= m_playQueue.size()) return slice;
    size_t end = std::min(m_playQueue.size(), offset + count);
    slice.reserve(end - offset);
    for (size_t i = offset; i < end; ++i) {
        int trackIdx = m_playQueue[i];
        if (trackIdx >= 0 && trackIdx < static_cast<int>(m_tracks.size())) {
            slice.push_back(m_tracks[trackIdx]);
        }
    }
    return slice;
}

std::vector<Track> PlaylistManager::GetQueueTracks() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<Track> queue;
    for (int index : m_playQueue) {
        queue.push_back(m_tracks[index]);
    }
    return queue;
}

std::vector<Track> PlaylistManager::GetAllTracks() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_tracks;
}

void PlaylistManager::InsertTrack(int position, const Track& track) {
    std::lock_guard<std::mutex> lock(m_mutex);
    
    bool wasEmpty = m_playQueue.empty();

    if (position < 0) position = 0;
    if (position > m_tracks.size()) position = m_tracks.size();

    m_tracks.insert(m_tracks.begin() + position, track);

    for (int& idx : m_playQueue) {
        if (idx >= position) {
            idx++;
        }
    }

    if (m_isShuffle) {
        m_playQueue.push_back(position);
    } else {
        m_playQueue.insert(m_playQueue.begin() + position, position);

        if (!wasEmpty && position <= m_queueIndex) {
            m_queueIndex++;
        }
    }
}

void PlaylistManager::Clear() {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_tracks.clear();
    m_playQueue.clear();
    m_queueIndex = 0;
    m_activeTrack = Track();
}

void PlaylistManager::ClearKeepActive() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_activeTrack.id.empty() && !m_tracks.empty() && m_queueIndex >= 0 && m_queueIndex < static_cast<int>(m_playQueue.size())) {
        m_activeTrack = m_tracks[m_playQueue[m_queueIndex]];
    }
    m_tracks.clear();
    m_playQueue.clear();
    m_queueIndex = 0;
}

void PlaylistManager::TruncateQueueAfterCurrent() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_queueIndex >= 0 && m_queueIndex < static_cast<int>(m_playQueue.size())) {
        m_playQueue.erase(m_playQueue.begin() + m_queueIndex + 1, m_playQueue.end());
    } else {
        m_playQueue.clear();
        m_queueIndex = 0;
    }
}

void PlaylistManager::SetActiveTrack(const Track& track) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_activeTrack = track;
}

void PlaylistManager::AlignWithActiveTrack() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_activeTrack.id.empty() || m_tracks.empty()) return;

    for (size_t i = 0; i < m_tracks.size(); ++i) {
        if (m_tracks[i].id == m_activeTrack.id) {
            auto it = std::find(m_playQueue.begin(), m_playQueue.end(), static_cast<int>(i));
            if (it != m_playQueue.end()) {
                m_queueIndex = static_cast<int>(std::distance(m_playQueue.begin(), it));
            }
            break;
        }
    }
}

void PlaylistManager::RemoveTrack(int index) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (index < 0 || index >= static_cast<int>(m_tracks.size())) return;

    m_tracks.erase(m_tracks.begin() + index);
    if (m_tracks.empty()) {
        m_playQueue.clear();
        m_queueIndex = 0;
    } else {
        RebuildQueue(true);
        if (m_queueIndex >= static_cast<int>(m_tracks.size())) {
            m_queueIndex = static_cast<int>(m_tracks.size()) - 1;
        }
    }
}

int PlaylistManager::FindTrackIndexById(const std::string& trackId) const {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (size_t i = 0; i < m_tracks.size(); ++i) {
        if (m_tracks[i].id == trackId) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

void PlaylistManager::MoveTrack(int fromIndex, int toIndex) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (fromIndex < 0 || fromIndex >= static_cast<int>(m_tracks.size())) return;
    if (toIndex < 0 || toIndex >= static_cast<int>(m_tracks.size())) return;
    if (fromIndex == toIndex) return;

    std::string currentPlayingTrackId;
    if (m_queueIndex >= 0 && m_queueIndex < static_cast<int>(m_playQueue.size())) {
        int trackIdx = m_playQueue[m_queueIndex];
        if (trackIdx >= 0 && trackIdx < static_cast<int>(m_tracks.size())) {
            currentPlayingTrackId = m_tracks[trackIdx].id;
        }
    }

    Track t = std::move(m_tracks[fromIndex]);
    m_tracks.erase(m_tracks.begin() + fromIndex);
    m_tracks.insert(m_tracks.begin() + toIndex, std::move(t));

    if (!m_isShuffle) {
        m_playQueue.clear();
        m_playQueue.reserve(m_tracks.size());
        for (int i = 0; i < static_cast<int>(m_tracks.size()); ++i) {
            m_playQueue.push_back(i);
        }
    } else {
        for (int& idx : m_playQueue) {
            if (idx == fromIndex) {
                idx = toIndex;
            } else if (fromIndex < toIndex) {
                if (idx > fromIndex && idx <= toIndex) {
                    idx--;
                }
            } else {
                if (idx >= toIndex && idx < fromIndex) {
                    idx++;
                }
            }
        }
    }

    if (!currentPlayingTrackId.empty()) {
        for (size_t i = 0; i < m_playQueue.size(); ++i) {
            int trackIdx = m_playQueue[i];
            if (trackIdx >= 0 && trackIdx < static_cast<int>(m_tracks.size()) &&
                m_tracks[trackIdx].id == currentPlayingTrackId) {
                m_queueIndex = static_cast<int>(i);
                break;
            }
        }
    }
}

void PlaylistManager::RestoreShuffleQueue(const std::vector<std::string>& shuffledIds) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_isShuffle = true;
    m_playQueue.clear();

    for (const std::string& id : shuffledIds) {
        auto it = std::find_if(m_tracks.begin(), m_tracks.end(), [&](const Track& t){ return t.id == id; });
        if (it != m_tracks.end()) {
            m_playQueue.push_back(std::distance(m_tracks.begin(), it));
        }
    }

    if (m_playQueue.size() != m_tracks.size()) {
        m_playQueue.clear();
        for (int i = 0; i < m_tracks.size(); ++i) m_playQueue.push_back(i);

        std::random_device rd;
        std::mt19937 g(rd());
        std::shuffle(m_playQueue.begin(), m_playQueue.end(), g);
        Logger::Log(LogLevel::WARNING, "PlaylistManager: Shuffle queue mismatched, created a new one.");
    } else {
        Logger::Log(LogLevel::INFO, "PlaylistManager: Shuffle queue successfully restored from DB.");
    }
}

int PlaylistManager::GetRepeatMode() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return static_cast<int>(m_repeatMode);
}

void PlaylistManager::SetRepeatMode(int mode) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (mode >= 0 && mode <= 2) {
        m_repeatMode = static_cast<RepeatMode>(mode);
    }
}
```

## File: core/playlist/PlaylistManager.h
```c
#pragma once
#include "models/Track.h"
#include <vector>
#include <string>
#include <functional>
#include <mutex>

enum class RepeatMode { None, One, All };

class PlaylistManager {
public:
    PlaylistManager() = default;
    ~PlaylistManager() = default;

    void SetTracks(const std::vector<Track>& tracks);
    void AddTrack(const Track& track);
    void AppendTracks(const std::vector<Track>& tracks);
    void InsertTrack(int position, const Track& track);
    void PlayTrackNow(const Track& track);
    void PlayTrackAt(int index);
    void PlayTrack(const Track& track);
    void Next();
    void Previous();
    void JumpTo(int index);

    bool HasTracks() const;
    bool IsShuffle() const;

    Track GetCurrentTrack() const;
    int GetCurrentAbsoluteIndex() const;
    bool HasCurrentTrack() const;
    Track PeekNextTrack() const;

    void JumpToQueueIndex(int index);
    void RemoveQueueTrack(int index);

    void RemoveTrack(int index);
    int FindTrackIndexById(const std::string& trackId) const;
    void MoveTrack(int fromIndex, int toIndex);

    void ToggleShuffle();
    void SetShuffle(bool enable);
    void ToggleRepeat();
    int GetRepeatMode() const;
    void SetRepeatMode(int mode);
    void RestoreShuffleQueue(const std::vector<std::string>& shuffledIds);

    void Clear();
    void ClearKeepActive();
    void TruncateQueueAfterCurrent();
    void SetActiveTrack(const Track& track);
    void AlignWithActiveTrack();

    std::function<void(const Track&)> OnTrackRequested;
    size_t GetQueueSize() const;
    int GetCurrentQueueIndex() const;
    std::vector<Track> GetQueueSlice(size_t offset, size_t count) const;
    std::vector<Track> GetQueueTracks() const;
    std::vector<Track> GetAllTracks() const;

private:
    std::vector<Track> m_tracks;
    std::vector<int> m_playQueue;
    int m_queueIndex = 0;
    Track m_activeTrack;

    bool m_isShuffle = false;
    RepeatMode m_repeatMode = RepeatMode::All;

    mutable std::mutex m_mutex;

    void RebuildQueue(bool keepCurrentTrack);
};
```

## File: core/shazam/AudioCaptureService.cpp
```cpp
#include "AudioCaptureService.h"
#include "utils/path/PathManager.h"
#include "utils/logger/Logger.h"

#include <thread>
#include <chrono>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

bool AudioCaptureService::RecordToFile(const std::string& filePath, int durationSeconds) {
#ifdef _WIN32
    mciSendStringA("open new type waveaudio alias rec", NULL, 0, NULL);
    mciSendStringA("record rec", NULL, 0, NULL);
    std::this_thread::sleep_for(std::chrono::seconds(durationSeconds > 0 ? durationSeconds : 7));

    std::string saveCmd = "save rec \"" + filePath + "\"";
    MCIERROR err = mciSendStringA(saveCmd.c_str(), NULL, 0, NULL);
    mciSendStringA("close rec", NULL, 0, NULL);
    return (err == 0);
#else
    Logger::Log(LogLevel::WARNING, "AudioCaptureService: Microphone recording is currently only implemented for Windows.");
    return false;
#endif
}

std::string AudioCaptureService::GetDefaultRecordPath() {
    return (PathManager::GetTempDir() + "/shazam_mic_record.wav").toStdString();
}
```

## File: core/shazam/AudioCaptureService.h
```c
#pragma once
#include "IAudioCaptureService.h"

class AudioCaptureService : public IAudioCaptureService {
public:
    AudioCaptureService() = default;
    ~AudioCaptureService() override = default;

    bool RecordToFile(const std::string& filePath, int durationSeconds) override;
    std::string GetDefaultRecordPath() override;
};
```

## File: core/shazam/IAudioCaptureService.h
```c
#pragma once
#include <string>

class IAudioCaptureService {
public:
    virtual ~IAudioCaptureService() = default;
    virtual bool RecordToFile(const std::string& filePath, int durationSeconds) = 0;
    virtual std::string GetDefaultRecordPath() = 0;
};
```

## File: core/shazam/ShazamFFI.h
```c
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

#ifdef _WIN32
char* generate_shazam_signature(const char* file_path);
void free_shazam_string(char* s);
#else
inline char* generate_shazam_signature(const char* file_path) {
    (void)file_path;
    return nullptr;
}
inline void free_shazam_string(char* s) {
    (void)s;
}
#endif

#ifdef __cplusplus
}
#endif
```

## File: core/ApplicationCore.cpp
```cpp
#include "ApplicationCore.h"
#include <QCoreApplication>
#include <QFile>
#include <QTimer>
#include <QNetworkAccessManager>
#include <QNetworkDiskCache>
#include <QSslError>
#include <QThreadPool>
#include <iostream>
#include <unordered_set>

#include "core/audio/miniaudio/MiniaudioEngine.h"
#include "core/lyrics/LyricsFetcher.h"
#include "core/playlist/PlaylistManager.h"
#include "core/auth/router/SourceRouter.h"
#include "services/database/DatabaseManager.h"
#include "services/downloader/TrackDownloader.h"
#include "services/network/NetworkStreamer.h"
#include "services/config/ConfigurationService.h"
#include "services/session/PlaybackSessionService.h"
#include "ui/IUiController.h"
#include "ui/UiFactory.h"
#include "core/audio/playback/PlaybackController.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"

ApplicationCore::ApplicationCore(const QMap<QString, QString>& envVars, UiMode uiMode, QObject* parent)
    : QObject(parent), m_envVars(envVars), m_uiMode(uiMode) {
    m_configService = std::make_unique<ConfigurationService>();
    m_sessionService = std::make_unique<PlaybackSessionService>();
}

ApplicationCore::~ApplicationCore() {
    if (m_audioPollTimer) {
        m_audioPollTimer->stop();
    }
    if (m_ui) {
        m_ui->Stop();
    }
    if (m_streamer) {
        m_streamer->StopDownload();
    }
    if (m_audio) {
        m_audio->Pause();
    }
    if (m_sessionService && m_audio && m_playlist && m_dbManager && m_configService) {
        m_sessionService->SaveSessionState(m_activeSource, *m_audio, *m_playlist, *m_dbManager, *m_configService);
    }
    QThreadPool::globalInstance()->waitForDone(2000);
}

IAudioEngine& ApplicationCore::GetAudio() const { return *m_audio; }
PlaylistManager& ApplicationCore::GetPlaylist() const { return *m_playlist; }
SourceRouter& ApplicationCore::GetRouter() const { return *m_router; }
OAuthManager* ApplicationCore::GetAuthManager() const { return m_router ? m_router->GetAuthManager() : nullptr; }
DatabaseManager& ApplicationCore::GetDbManager() const { return *m_dbManager; }
TrackDownloader& ApplicationCore::GetDownloader() const { return *m_downloader; }
LyricsFetcher& ApplicationCore::GetLyricsFetcher() const { return *m_lyricsFetcher; }
PlaybackController& ApplicationCore::GetPlaybackCtrl() const { return *m_playbackCtrl; }
ConfigurationService* ApplicationCore::GetConfigService() const { return m_configService.get(); }
QNetworkAccessManager* ApplicationCore::GetNetworkManager() const { return m_networkManager.get(); }
PlaybackSessionService* ApplicationCore::GetSessionService() const { return m_sessionService.get(); }
NetworkStreamer& ApplicationCore::GetStreamer() const { return *m_streamer; }

bool ApplicationCore::Initialize() {
    m_configService->EnsureDefaultConfig();
    m_activeSource = m_configService->GetActiveSource();

    // Запрет прямого вывода логов в консоль, чтобы не ломать TUI
    Logger::SetConsoleOutputEnabled(false);

    // 1. Единый сетевой пул соединений QNetworkAccessManager
    m_networkManager = std::make_unique<QNetworkAccessManager>(this);
    connect(m_networkManager.get(), &QNetworkAccessManager::sslErrors, this, [](QNetworkReply* reply, const QList<QSslError>& errors) {
        for (const auto& err : errors) {
            Logger::Log(LogLevel::WARNING, "NetworkManager SSL Warning: " + err.errorString().toStdString());
        }
        if (reply) {
            reply->ignoreSslErrors();
        }
    });

    // Подключение дискового HTTP-кэша (OPT-NET-04)
    auto diskCache = new QNetworkDiskCache(this);
    QString cachePath = PathManager::GetCacheDir() + "/http_cache";
    diskCache->setCacheDirectory(cachePath);
    int cacheSizeMb = m_configService->GetDiskCacheSizeMb();
    diskCache->setMaximumCacheSize(static_cast<qint64>(cacheSizeMb) * 1024 * 1024);
    m_networkManager->setCache(diskCache);
    Logger::Log(LogLevel::INFO, "HTTP Disk Cache initialized: dir=" + cachePath.toStdString() +
                " limit=" + std::to_string(cacheSizeMb) + " MB");

    // 2. Создание базовых сервисов
    m_dbManager = std::make_unique<DatabaseManager>();
    if (!m_dbManager->Init()) return false;

    if (m_activeSource.rfind("Custom:", 0) == 0) {
        std::string plName = m_activeSource.substr(7);
        int dummyId = -1;
        m_dbManager->LoadPlaylistTracksByName(plName, dummyId);
        if (dummyId == -1) {
            Logger::Log(LogLevel::WARNING, "ApplicationCore: Saved custom playlist '" + plName + "' no longer exists, resetting source to VK");
            m_activeSource = "VK";
            m_configService->SetActiveSource("VK");
        }
    }

    m_audio = std::make_unique<MiniaudioEngine>();
    if (!m_audio->Init()) return false;
    m_audio->SetNormalizationEnabled(m_configService->GetLoudnessNormalizationEnabled());

    m_playlist = std::make_unique<PlaylistManager>();
    m_downloader = std::make_unique<TrackDownloader>(this, m_networkManager.get());
    m_lyricsFetcher = std::make_unique<LyricsFetcher>(this, m_networkManager.get());
    m_streamer = std::make_unique<NetworkStreamer>(this, m_networkManager.get());

    // 3. DI в контроллеры
    m_playbackCtrl = std::make_unique<PlaybackController>(*m_audio, *m_playlist, *m_streamer, m_networkManager.get());
    m_playbackCtrl->SetDownloader(m_downloader.get(), m_configService.get());
    m_router = std::make_unique<SourceRouter>(m_envVars, m_networkManager.get(), this);

    // 4. Создание или внедрение UI через UiFactory / Dependency Injection
    if (m_uiFactory) {
        m_ui = m_uiFactory(*this);
    } else if (!m_ui) {
        m_ui = UiFactory::Create(m_uiMode, *this);
    }

    if (!m_ui) {
        Logger::Log(LogLevel::ERROR, "ApplicationCore: Failed to create UI controller");
        return false;
    }

    m_sessionService->RestoreSessionState(*m_audio, *m_playlist, *m_playbackCtrl, *m_configService);
    WireConnections();

    m_audioPollTimer = new QTimer(this);
    connect(m_audioPollTimer, &QTimer::timeout, this, [this]() {
        if (m_audio) {
            m_audio->PollEvents();

            if (m_streamer) {
                m_streamer->UpdatePlaybackPosition(m_audio->GetPositionSeconds());
            }
        }
    });
    m_audioPollTimer->start(20);

    return true;
}

void ApplicationCore::Start() {
    m_router->EnsureAllProvidersInitialized();
    m_router->SwitchSource(m_activeSource);
    if (m_ui) {
        m_ui->Start();
    }
}

void ApplicationCore::WireConnections() {
    // Сеть -> Аудио
    connect(m_streamer.get(), &NetworkStreamer::DataReceived, this, [this](const QByteArray& data) {
        m_audio->PushNetworkData(reinterpret_cast<const uint8_t*>(data.constData()), data.size());
        if (m_audio->GetNetworkBufferSize() >= 2 * 1024 * 1024) {
            m_audio->SetBufferPaused(true);
            m_streamer->PauseDownload();
        }
    });
    connect(m_streamer.get(), &NetworkStreamer::ExactSeekOffset, this, [this](double skipSeconds) {
        m_audio->SetNetworkSkipSeconds(skipSeconds);
    });
    connect(m_streamer.get(), &NetworkStreamer::DownloadFinished, this, [this]() {
        m_audio->SetNetworkStreamFinished();
    });
    connect(m_streamer.get(), &NetworkStreamer::DownloadError, this, [this](const std::string& err) {
        std::string msg = "[Ошибка] Ошибка стриминга: " + err;
        if (m_ui) m_ui->SetStatusMessage(msg);
    });

    // Аудио -> Воспроизведение
    m_audio->OnNetworkSeekRequested = [this](double targetSeconds) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, targetSeconds]() {
            m_streamer->SeekTo(targetSeconds);
        }, Qt::QueuedConnection);
    };
    m_audio->OnBufferLowWatermark = [this]() {
        m_streamer->ResumeDownload();
    };
    m_audio->OnTrackFinished = [this]() { m_playbackCtrl->HandleTrackFinished(); };
    m_audio->OnTrackNearEnd = [this]() { m_playbackCtrl->HandleTrackNearEnd(); };
    m_audio->OnPlaybackError = [this](const std::string& err) {
        Logger::Log(LogLevel::ERROR, "Playback failed: " + err + ". Skipping to next track...");
        std::string msg = "[Ошибка] Ошибка воспроизведения: " + err;
        if (m_ui) m_ui->SetStatusMessage(msg);
        m_playlist->Next();
    };

    // Плейлист -> Воспроизведение
    m_playlist->OnTrackRequested = [this](const Track& track) {
        m_playbackCtrl->AttemptPlay(track);
        if (m_ui) m_ui->OnTrackChanged(track);
    };

    // UI команды
    if (m_ui) {
        connect(m_ui.get(), &IUiController::QuitRequested, this, []() {
            Logger::Log(LogLevel::INFO, ">>> ApplicationCore: QuitRequested received! <<<");
            QCoreApplication::quit();
        });

        connect(m_ui.get(), &IUiController::OfflineModeRequested, this, [this]() {
            InitPlaylistAndStart(false);
        }, Qt::QueuedConnection);

        connect(m_ui.get(), &IUiController::SourceChanged, m_router.get(), [this](const std::string& source) {
            if (source == m_activeSource && !m_activeSource.empty()) return;
            m_router->SwitchSource(source);
        }, Qt::QueuedConnection);

        connect(m_ui.get(), &IUiController::LogoutRequested, this, &ApplicationCore::HandleLogout, Qt::QueuedConnection);

        m_ui->OnGaplessModeChanged = [this](bool isCrossfade) {
            m_configService->SetCrossfadeEnabled(isCrossfade);
            m_playbackCtrl->SetCrossfadeEnabled(isCrossfade);
            m_audio->SetCrossfadeEnabled(isCrossfade);
            Logger::Log(LogLevel::INFO, std::string("Crossfade transition set to ") + (isCrossfade ? "ON" : "OFF"));
        };
    }

    // Роутер событий
    connect(m_router.get(), &SourceRouter::SourceChanged, this, [this](const std::string& newSource) {
        if (!m_activeSource.empty() && m_playlist->HasTracks()) {
            m_sessionService->SaveSessionState(m_activeSource, *m_audio, *m_playlist, *m_dbManager, *m_configService);
        }
        m_activeSource = newSource;
        m_configService->SetActiveSource(newSource);
        if (m_ui) m_ui->SetCurrentProvider(m_router->GetCurrentProvider());
        m_playbackCtrl->SetCurrentProvider(m_router->GetCurrentProvider());

        bool isAudioActive = m_audio->IsPlaying() || m_isPlaybackStarted;
        if (!isAudioActive) {
            m_playbackCtrl->ClearState();
            m_isPlaybackStarted = false;
            m_playlist->Clear();
        } else {
            m_playlist->ClearKeepActive();
        }
    });

    connect(m_router.get(), &SourceRouter::AuthUiStateChanged, this, [this](bool isWaiting) {
        if (isWaiting) {
            m_playbackCtrl->CancelPlaybackAndRetries();
        }
        if (m_ui) {
            m_ui->SetWaitingAuth(isWaiting);
        }
    });

    connect(m_router.get(), &SourceRouter::ProviderReady, this, [this](bool isOnline) {
        m_syncIndex = 0;
        if (!m_isPlaybackStarted) {
            InitPlaylistAndStart(isOnline);
        } else {
            m_sessionService->PopulatePlaylistFromStorage(m_activeSource, isOnline, *m_dbManager, *m_playlist, *m_configService);
            m_playlist->AlignWithActiveTrack();
        }
        m_syncExistingIds.clear();
        for (const auto& t : m_playlist->GetAllTracks()) {
            m_syncExistingIds.insert(t.id);
        }
    });

    // Вывод статусов авторизации и сервисов в UI
    connect(m_router.get(), &SourceRouter::StatusMessageRequested, this, [this](const std::string& msg) {
        if (m_ui) m_ui->SetStatusMessage(msg);
    });

    // Provider Registry — получение обновлений треков через события роутера
    connect(m_router.get(), &SourceRouter::AudioFetched, this, &ApplicationCore::OnAudioFetched);
    connect(m_router.get(), &SourceRouter::FinishedFetching, this, &ApplicationCore::OnFinishedFetching);

    m_playbackCtrl->SetProviderResolver([this](const std::string& source) {
        return m_router->GetProvider(source);
    });
}

void ApplicationCore::InitPlaylistAndStart(bool isOnline) {
    if (m_isPlaybackStarted) return;

    auto sessionOpt = m_sessionService->LoadSessionForSource(m_activeSource, *m_dbManager, *m_configService);
    m_sessionService->PopulatePlaylistFromStorage(m_activeSource, isOnline, *m_dbManager, *m_playlist, *m_configService);

    if (m_playlist->HasTracks()) {
        m_isPlaybackStarted = true;
        int savePosMode = m_configService->GetSavePositionMode();
        if (sessionOpt.has_value()) {
            m_sessionService->ApplySessionToPlayback(sessionOpt.value(), savePosMode, *m_playlist, *m_playbackCtrl);
        } else {
            m_playbackCtrl->SetSavedPosition(0.0);
            m_playlist->OnTrackRequested(m_playlist->GetCurrentTrack());
        }
    } else {
        Logger::Log(LogLevel::WARNING, "[Оффлайн] Нет скачанных треков. Плеер пуст.");
    }
}

void ApplicationCore::OnAudioFetched(const std::vector<Track>& tracks) {
    int startPos = m_syncIndex;
    for (const auto& track : tracks) {
        if (m_syncExistingIds.find(track.id) == m_syncExistingIds.end()) {
            m_playlist->InsertTrack(m_syncIndex, track);
            m_syncExistingIds.insert(track.id);
        } else {
            int existingPos = m_playlist->FindTrackIndexById(track.id);
            if (existingPos >= 0 && existingPos != m_syncIndex) {
                m_playlist->MoveTrack(existingPos, m_syncIndex);
            }
        }
        m_syncIndex++;
    }

    m_dbManager->SaveTracks(tracks, true, startPos);
    if (!m_isPlaybackStarted) {
        InitPlaylistAndStart(true);
    }
    m_playlist->AlignWithActiveTrack();
    if (m_ui) {
        m_ui->OnAudioFetched(tracks);
    }
}

void ApplicationCore::OnFinishedFetching() {
    Logger::Log(LogLevel::INFO, "=== ФОНОВАЯ СИНХРОНИЗАЦИЯ ЗАВЕРШЕНА ===");
    m_syncExistingIds.clear();
    m_playlist->AlignWithActiveTrack();
    m_dbManager->SaveQueue(m_playlist->GetAllTracks(), m_activeSource, false);
    if (m_playlist->IsShuffle()) {
        m_dbManager->SaveQueue(m_playlist->GetQueueTracks(), m_activeSource, true);
    }
    m_dbManager->ExportQueueToTxt(m_playlist->GetQueueTracks(), "playlist.txt", m_playlist->IsShuffle());
    if (m_ui) {
        m_ui->OnFinishedFetching();
    }
}

void ApplicationCore::HandleLogout(const std::string& service) {
    Logger::Log(LogLevel::INFO, "ApplicationCore: Handling logout for service: " + service);

    auto setStatus = [this](const std::string& msg) {
        if (m_ui) m_ui->SetStatusMessage(msg);
    };

    std::string lowerSvc = service;
    for (char& c : lowerSvc) c = std::tolower(c);

    std::string canonicalSvc = "";
    if (lowerSvc == "vk") canonicalSvc = "VK";
    else if (lowerSvc == "spotify") canonicalSvc = "Spotify";
    else if (lowerSvc == "sc" || lowerSvc == "soundcloud") canonicalSvc = "SoundCloud";
    else if (lowerSvc == "yandex") canonicalSvc = "Yandex";
    else if (lowerSvc == "youtube" || lowerSvc == "yt") canonicalSvc = "YouTube";
    else if (lowerSvc == "all") canonicalSvc = "all";
    else canonicalSvc = service;

    std::vector<std::string> servicesToClear;
    if (canonicalSvc == "all") {
        servicesToClear = {"VK", "Spotify", "SoundCloud", "Yandex", "YouTube"};
    } else {
        servicesToClear = {canonicalSvc};
    }

    for (const auto& svc : servicesToClear) {
        m_router->Logout(svc);
        m_dbManager->ClearTracksForSource(svc);
        m_dbManager->ClearSourceSession(svc);
    }

    bool activeAffected = false;
    if (canonicalSvc == "all") {
        activeAffected = true;
    } else {
        if (QString::compare(QString::fromStdString(m_activeSource), QString::fromStdString(canonicalSvc), Qt::CaseInsensitive) == 0) {
            activeAffected = true;
        }
    }

    if (!activeAffected) {
        setStatus("[Выход] Токен, кэш и треки в БД для " + canonicalSvc + " удалены.");
        return;
    }

    m_playbackCtrl->ClearState();
    m_audio->Pause();
    m_isPlaybackStarted = false;
    m_playlist->Clear();

    QFile::remove(PathManager::GetPlaylistExportPath("playlist.txt"));

    m_router->FindNextAuthorizedSource(canonicalSvc, [this, setStatus](const std::string& nextSource) {
        if (nextSource != "Offline") {
            setStatus("[Выход] Переключение на авторизованный сервис: " + nextSource);
            m_router->SwitchSource(nextSource);
        } else {
            setStatus("[Выход] Авторизованных аккаунтов не найдено. Переключено в Оффлайн режим.");
            m_router->SwitchSource("Offline");
        }
    });
}
```

## File: core/ApplicationCore.h
```c
#pragma once

#include <QObject>
#include <memory>
#include <functional>
#include <QMap>
#include <QString>
#include <vector>
#include <string>
#include <unordered_set>

#include "ui/IUiController.h"

class DatabaseManager;
class IAudioEngine;
class MiniaudioEngine;
class PlaylistManager;
class TrackDownloader;
class LyricsFetcher;
class NetworkStreamer;
class PlaybackController;
class SourceRouter;
class OAuthManager;
class ConfigurationService;
class PlaybackSessionService;
class QNetworkAccessManager;
class QTimer;
struct Track;

class ApplicationCore : public QObject {
    Q_OBJECT
public:
    using UiFactoryFn = std::function<std::unique_ptr<IUiController>(ApplicationCore&)>;

    explicit ApplicationCore(const QMap<QString, QString>& envVars, UiMode uiMode = UiMode::TUI, QObject* parent = nullptr);
    ~ApplicationCore() override;

    void SetUiMode(UiMode mode) { m_uiMode = mode; }
    UiMode GetUiMode() const { return m_uiMode; }

    void SetUiFactory(UiFactoryFn factory) { m_uiFactory = std::move(factory); }
    void SetUi(std::unique_ptr<IUiController> ui) { m_ui = std::move(ui); }
    IUiController* GetUi() const { return m_ui.get(); }

    bool Initialize();
    void Start();

    // --- Service Getters (DI / UiFactory) ---
    IAudioEngine& GetAudio() const;
    IAudioEngine& GetAudioEngine() const { return GetAudio(); }
    PlaylistManager& GetPlaylist() const;
    SourceRouter& GetRouter() const;
    OAuthManager* GetAuthManager() const;
    DatabaseManager& GetDbManager() const;
    TrackDownloader& GetDownloader() const;
    LyricsFetcher& GetLyricsFetcher() const;
    PlaybackController& GetPlaybackCtrl() const;
    ConfigurationService* GetConfigService() const;
    QNetworkAccessManager* GetNetworkManager() const;
    PlaybackSessionService* GetSessionService() const;
    NetworkStreamer& GetStreamer() const;

private:
    void WireConnections();
    void InitPlaylistAndStart(bool isOnline);
    void OnAudioFetched(const std::vector<Track>& tracks);
    void OnFinishedFetching();
    void HandleLogout(const std::string& service);

    // --- DI Контейнер (хранилище зависимостей и сервисов) ---
    std::unique_ptr<ConfigurationService> m_configService;
    std::unique_ptr<PlaybackSessionService> m_sessionService;
    std::unique_ptr<QNetworkAccessManager> m_networkManager;

    std::unique_ptr<DatabaseManager> m_dbManager;
    std::unique_ptr<MiniaudioEngine> m_audio;
    std::unique_ptr<PlaylistManager> m_playlist;
    std::unique_ptr<TrackDownloader> m_downloader;
    std::unique_ptr<LyricsFetcher> m_lyricsFetcher;
    std::unique_ptr<NetworkStreamer> m_streamer;
    std::unique_ptr<PlaybackController> m_playbackCtrl;
    std::unique_ptr<SourceRouter> m_router;

    std::unique_ptr<IUiController> m_ui;
    UiFactoryFn m_uiFactory;
    UiMode m_uiMode = UiMode::TUI;

    QMap<QString, QString> m_envVars;
    std::string m_activeSource;
    bool m_isPlaybackStarted = false;
    int m_syncIndex = 0;
    std::unordered_set<std::string> m_syncExistingIds;
    QTimer* m_audioPollTimer = nullptr;
};
```

## File: models/Track.h
```c
#pragma once
#include <string>

struct Track {
    int64_t dbId = 0; // Локальный ID в SQLite (Tracks.id)
    std::string id;   // Внешний ID в сервисе (Tracks.external_id)
    std::string source;
    std::string ownerId;
    std::string artist;
    std::string title;
    std::string url;
    int duration = 0; // в секундах
    std::string coverUrl = "";
    std::string thumbnailUrl = "";
    std::string lyrics_id;
    std::string lyrics;
    bool isLibrary = false;

    std::string GetDisplayCoverUrl(bool fullRes = false) const {
        if (fullRes) {
            return !coverUrl.empty() ? coverUrl : thumbnailUrl;
        }
        return !thumbnailUrl.empty() ? thumbnailUrl : coverUrl;
    }

    // Вывод времени (ММ:СС)
    std::string GetFormattedDuration() const {
        int m = duration / 60;
        int s = duration % 60;
        std::string min = std::to_string(m);
        std::string sec = s < 10 ? "0" + std::to_string(s) : std::to_string(s);
        return min + ":" + sec;
    }

    std::string GetSafeFilename() const {
        std::string name = id + " - " + artist + " - " + title;
        const std::string invalidChars = "\\/:*?\"<>|";
        for (char& c : name) {
            if (invalidChars.find(c) != std::string::npos) {
                c = '_';
            }
        }
        return name;
    }
};
```

## File: services/cache/CoverCacheService.cpp
```cpp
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
        PathManager::TouchFile(localPath);
        return it.value();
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

        if (reply->error() == QNetworkReply::NoError) {
            QByteArray data = reply->readAll();
            if (!data.isEmpty()) {
                QPointer<CoverCacheService> safeThis(this);
                QThreadPool::globalInstance()->start([safeThis, task, data = std::move(data)]() {
                    QImage img;
                    if (img.loadFromData(data)) {
                        if (task.isThumbnail) {
                            img = img.scaled(140, 140, Qt::KeepAspectRatio, Qt::SmoothTransformation);
                        }
                        if (img.save(task.localPath, "JPG", 85)) {
                            PathManager::TouchFile(task.localPath);
                            static std::atomic<int> s_enforceCounter{0};
                            if (++s_enforceCounter % 25 == 0) {
                                int limit = safeThis ? safeThis->GetMaxCacheMb() : 50;
                                PathManager::EnforceCacheLimit(PathManager::GetCoversDir(), limit);
                            }

                            if (safeThis) {
                                QMetaObject::invokeMethod(safeThis, [safeThis, task]() {
                                    if (!safeThis) return;
                                    QString localUrl = QUrl::fromLocalFile(task.localPath).toString();
                                    QString dedupeKey = task.url + (task.isThumbnail ? "_t" : "_f");
                                    safeThis->m_verifiedLocalUrls.insert(dedupeKey, localUrl);
                                    emit safeThis->CoverCached(task.url, localUrl);
                                }, Qt::QueuedConnection);
                            }
                        }
                    }
                });
            }
        }

        ProcessDownloadQueue();
    });
}

void CoverCacheService::ClearCache() {
    m_verifiedLocalUrls.clear();
    m_activeAndPendingUrls.clear();
    QDir dir(PathManager::GetCoversDir());
    if (dir.exists()) {
        QFileInfoList list = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot);
        for (const QFileInfo& fi : list) {
            if (fi.fileName() == ".nomedia") continue;
            QFile::remove(fi.absoluteFilePath());
        }
    }
}

void CoverCacheService::SetMaxCacheMb(int mb) {
    m_maxCacheMb.store(std::clamp(mb, 10, 2000));
}

int CoverCacheService::GetMaxCacheMb() const {
    return m_maxCacheMb.load();
}

} // namespace services::cache
```

## File: services/cache/CoverCacheService.h
```c
#pragma once

#include <QObject>
#include <QString>
#include <QSet>
#include <QQueue>
#include <QUrl>
#include <atomic>

class QNetworkAccessManager;
class QNetworkReply;

namespace services::cache {

class CoverCacheService : public QObject {
    Q_OBJECT
public:
    static CoverCacheService& Instance();

    explicit CoverCacheService(QObject* parent = nullptr);
    ~CoverCacheService() override;

    /// Возвращает локальный URL (file://...) если обложка уже сохранена в кэш,
    /// либо возвращает исходный remoteUrl и асинхронно ставит загрузку в очередь.
    QString GetCoverUrl(const QString& remoteUrl, bool isThumbnail = false);
    QString GetCoverPath(const QString& remoteUrl, bool isThumbnail = false);
    void ClearCache();
    void SetMaxCacheMb(int mb);
    int GetMaxCacheMb() const;

signals:
    void CoverCached(const QString& remoteUrl, const QString& localFileUrl);

private slots:
    void ProcessDownloadQueue();

private:
    struct DownloadTask {
        QString url;
        QString localPath;
        bool isThumbnail;
    };

    QString GetDiskPath(const QString& remoteUrl, bool isThumbnail) const;
    void StartDownload(const DownloadTask& task);

    QNetworkAccessManager* m_netManager{nullptr};
    QSet<QString> m_activeAndPendingUrls;
    QHash<QString, QString> m_verifiedLocalUrls;
    QQueue<DownloadTask> m_downloadQueue;
    int m_activeDownloads{0};
    std::atomic<int> m_maxCacheMb{50};
    static constexpr int MAX_CONCURRENT_DOWNLOADS = 4;
};

} // namespace services::cache
```

## File: services/config/ConfigurationService.cpp
```cpp
#include "ConfigurationService.h"
#include "utils/path/PathManager.h"

#include <QSettings>
#include <QFile>
#include <algorithm>

ConfigurationService::ConfigurationService() = default;

void ConfigurationService::EnsureDefaultConfig() {
    QString configPath = PathManager::GetConfigPath();
    bool fileExisted = QFile::exists(configPath);
    QSettings settings(configPath, QSettings::IniFormat);

    if (!fileExisted && settings.allKeys().isEmpty()) {
        settings.setValue("Audio/CrossfadeDurationMs", 3000);
        settings.setValue("Audio/CrossfadePlayback", false);
        settings.setValue("Audio/LoudnessNormalizationEnabled", true);
        settings.setValue("Session/Volume", 1.0f);
        settings.setValue("Session/Shuffle", false);
        settings.setValue("Session/AutoPlay", false);
        settings.setValue("Session/Repeat", 1);
        settings.setValue("Playback/SavePosition", 2);
        settings.setValue("General/source", "VK");
        settings.setValue("Ui/ShowVisualizer", true);
        settings.setValue("Downloads/Path", "");
        settings.setValue("Network/DiskCacheSizeMb", 100);
        settings.setValue("Playback/SeekStepSeconds", 5);
        settings.setValue("UI/HapticFeedbackEnabled", true);
        settings.setValue("UI/SourceReactiveAccentEnabled", false);
        settings.setValue("UI/OnboardingCompleted", false);
        settings.sync();
    } else {
        if (!settings.contains("Session/Volume")) {
            settings.setValue("Session/Volume", 1.0f);
        }
        if (!settings.contains("Session/Shuffle")) {
            settings.setValue("Session/Shuffle", false);
        }
        if (!settings.contains("Network/DiskCacheSizeMb")) {
            settings.setValue("Network/DiskCacheSizeMb", 100);
        }
        if (!settings.contains("Downloads/Path")) {
            settings.setValue("Downloads/Path", "");
        }
        if (!settings.contains("Playback/SavePosition")) {
            settings.setValue("Playback/SavePosition", 2);
        }
        if (!settings.contains("Playback/AutoScroll")) {
            settings.setValue("Playback/AutoScroll", true);
        }
        if (!settings.contains("Playback/JumpToSourceTrack")) {
            settings.setValue("Playback/JumpToSourceTrack", true);
        }
        if (!settings.contains("Audio/CrossfadeDurationMs")) {
            settings.setValue("Audio/CrossfadeDurationMs", 3000);
        }
        if (!settings.contains("Audio/CrossfadePlayback")) {
            settings.setValue("Audio/CrossfadePlayback", false);
        }
        if (!settings.contains("Audio/LoudnessNormalizationEnabled")) {
            settings.setValue("Audio/LoudnessNormalizationEnabled", true);
        }
        if (!settings.contains("UI/HapticFeedbackEnabled")) {
            settings.setValue("UI/HapticFeedbackEnabled", true);
        }
        if (!settings.contains("UI/SourceReactiveAccentEnabled")) {
            settings.setValue("UI/SourceReactiveAccentEnabled", false);
        }
        if (!settings.contains("UI/OnboardingCompleted")) {
            settings.setValue("UI/OnboardingCompleted", false);
        }
        if (settings.contains("Session/Position")) {
            settings.remove("Session/Position");
        }
        if (settings.contains("Session/CurrentTrackIndex")) {
            settings.remove("Session/CurrentTrackIndex");
        }
        settings.sync();
    }

    QString ultimatePath = PathManager::GetUltimateConfigPath();
    if (!QFile::exists(ultimatePath)) {
        QSettings defaultUltimate(ultimatePath, QSettings::IniFormat);
        defaultUltimate.setValue("Visualizer/Height", 10);
        defaultUltimate.setValue("Visualizer/Width", 0);
        defaultUltimate.setValue("Visualizer/BarWidth", 2);
        defaultUltimate.setValue("Visualizer/BarSpacing", 1);
        defaultUltimate.setValue("Visualizer/BlockSpacing", 1);
        defaultUltimate.setValue("Visualizer/DrawBorders", true);
        defaultUltimate.setValue("Visualizer/Layout", "Visualizer,ProgressBar,TrackInfo");
        defaultUltimate.setValue("Visualizer/PaddingLeft", 2);
        defaultUltimate.setValue("Visualizer/Color", "gradient");
        defaultUltimate.setValue("Visualizer/GradientColors", "#32FF96,#F0B432,#FF5050");
        defaultUltimate.setValue("Background/Enabled", false);
        defaultUltimate.setValue("Background/Color", "gradient");
        defaultUltimate.setValue("Background/GradientColors", "#1E1E1E,#000000");
        defaultUltimate.setValue("Visualizer/Framerate", 30);
        defaultUltimate.setValue("Visualizer/Smoothing", 0.5);
        defaultUltimate.sync();
    }
}

std::string ConfigurationService::GetActiveSource() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("General/source", "All").toString().toStdString();
}

void ConfigurationService::SetActiveSource(const std::string& source) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("General/source", QString::fromStdString(source));
    settings.sync();
}

bool ConfigurationService::GetShuffle() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Session/Shuffle", false).toBool();
}

void ConfigurationService::SetShuffle(bool shuffle) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Session/Shuffle", shuffle);
    settings.sync();
}

int ConfigurationService::GetRepeatMode() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Session/Repeat", 1).toInt();
}

void ConfigurationService::SetRepeatMode(int mode) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Session/Repeat", mode);
    settings.sync();
}

float ConfigurationService::GetVolume() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Session/Volume", 1.0f).toFloat();
}

void ConfigurationService::SetVolume(float vol) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Session/Volume", vol);
    settings.sync();
}

bool ConfigurationService::GetAutoPlay() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Session/AutoPlay", false).toBool();
}

void ConfigurationService::SetAutoPlay(bool autoPlay) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Session/AutoPlay", autoPlay);
    settings.sync();
}

bool ConfigurationService::GetLoudnessNormalizationEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/LoudnessNormalizationEnabled", true).toBool();
}

void ConfigurationService::SetLoudnessNormalizationEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/LoudnessNormalizationEnabled", enabled);
    settings.sync();
}

bool ConfigurationService::GetCrossfadeEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/CrossfadePlayback", false).toBool();
}

void ConfigurationService::SetCrossfadeEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/CrossfadePlayback", enabled);
    settings.sync();
}

int ConfigurationService::GetCrossfadeDurationMs() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/CrossfadeDurationMs", 3000).toInt();
}

void ConfigurationService::SetCrossfadeDurationMs(int ms) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/CrossfadeDurationMs", ms);
    settings.sync();
}

int ConfigurationService::GetSavePositionMode() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    QVariant val = settings.value("Playback/SavePosition", 2);
    if (val.typeId() == QMetaType::Bool) {
        return val.toBool() ? 2 : 1;
    }
    bool ok = false;
    int m = val.toInt(&ok);
    if (ok) return std::clamp(m, 0, 2);
    return 2;
}

void ConfigurationService::SetSavePositionMode(int mode) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Playback/SavePosition", mode);
    settings.sync();
}

bool ConfigurationService::GetShowVisualizer() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/ShowVisualizer", true).toBool();
}

void ConfigurationService::SetShowVisualizer(bool show) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/ShowVisualizer", show);
    settings.sync();
}

QString ConfigurationService::GetDownloadsPath() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Downloads/Path", "").toString();
}

void ConfigurationService::SetDownloadsPath(const QString& path) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Downloads/Path", path);
    settings.sync();
    PathManager::InvalidateConfigCache();
}

int ConfigurationService::GetDiskCacheSizeMb() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    int mb = settings.value("Network/DiskCacheSizeMb", 100).toInt();
    return std::clamp(mb, 10, 10000);
}

void ConfigurationService::SetDiskCacheSizeMb(int mb) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Network/DiskCacheSizeMb", std::clamp(mb, 10, 10000));
    settings.sync();
}

bool ConfigurationService::GetAudioDiskCacheEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/DiskCacheEnabled", false).toBool();
}

void ConfigurationService::SetAudioDiskCacheEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/DiskCacheEnabled", enabled);
    settings.sync();
}

int ConfigurationService::GetAudioDiskCacheMaxMb() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    int mb = settings.value("Audio/DiskCacheMaxMb", 300).toInt();
    return std::clamp(mb, 50, 5000);
}

void ConfigurationService::SetAudioDiskCacheMaxMb(int mb) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/DiskCacheMaxMb", std::clamp(mb, 50, 5000));
    settings.sync();
}

int ConfigurationService::GetSeekStepSeconds() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    int step = settings.value("Playback/SeekStepSeconds", 5).toInt();
    return std::clamp(step, 1, 60);
}

void ConfigurationService::SetSeekStepSeconds(int seconds) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Playback/SeekStepSeconds", std::clamp(seconds, 1, 60));
    settings.sync();
}

bool ConfigurationService::GetGaplessPlayback() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/GaplessPlayback", true).toBool();
}

void ConfigurationService::SetGaplessPlayback(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/GaplessPlayback", enabled);
    settings.sync();
}

bool ConfigurationService::GetAutoScroll() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Playback/AutoScroll", true).toBool();
}

void ConfigurationService::SetAutoScroll(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Playback/AutoScroll", enabled);
    settings.sync();
}

bool ConfigurationService::GetJumpToSourceTrack() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Playback/JumpToSourceTrack", true).toBool();
}

void ConfigurationService::SetJumpToSourceTrack(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Playback/JumpToSourceTrack", enabled);
    settings.sync();
}

QString ConfigurationService::GetThemeBaseColor() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/ThemeBaseColor", "#09090C").toString();
}

void ConfigurationService::SetThemeBaseColor(const QString& color) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/ThemeBaseColor", color);
    settings.sync();
}

QString ConfigurationService::GetThemeSurfaceColor() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/ThemeSurfaceColor", "#16161D").toString();
}

void ConfigurationService::SetThemeSurfaceColor(const QString& color) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/ThemeSurfaceColor", color);
    settings.sync();
}

QString ConfigurationService::GetThemeAccentColor() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/ThemeAccentColor", "#47B881").toString();
}

void ConfigurationService::SetThemeAccentColor(const QString& color) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/ThemeAccentColor", color);
    settings.sync();
}

bool ConfigurationService::GetHapticFeedbackEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("UI/HapticFeedbackEnabled", true).toBool();
}

void ConfigurationService::SetHapticFeedbackEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("UI/HapticFeedbackEnabled", enabled);
    settings.sync();
}

bool ConfigurationService::GetSourceReactiveAccentEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("UI/SourceReactiveAccentEnabled", false).toBool();
}

void ConfigurationService::SetSourceReactiveAccentEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("UI/SourceReactiveAccentEnabled", enabled);
    settings.sync();
}

bool ConfigurationService::GetOnboardingCompleted() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("UI/OnboardingCompleted", false).toBool();
}

void ConfigurationService::SetOnboardingCompleted(bool completed) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("UI/OnboardingCompleted", completed);
    settings.sync();
}

QString ConfigurationService::GetCustomDefaultCoverPath() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("UI/CustomDefaultCoverPath", "").toString();
}

void ConfigurationService::SetCustomDefaultCoverPath(const QString& path) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("UI/CustomDefaultCoverPath", path);
    settings.sync();
}
```

## File: services/config/ConfigurationService.h
```c
#pragma once

#include <QString>
#include <string>

class ConfigurationService {
public:
    ConfigurationService();
    ~ConfigurationService() = default;

    void EnsureDefaultConfig();

    std::string GetActiveSource() const;
    void SetActiveSource(const std::string& source);

    bool GetShuffle() const;
    void SetShuffle(bool shuffle);

    int GetRepeatMode() const;
    void SetRepeatMode(int mode);

    float GetVolume() const;
    void SetVolume(float vol);

    bool GetAutoPlay() const;
    void SetAutoPlay(bool autoPlay);

    bool GetLoudnessNormalizationEnabled() const;
    void SetLoudnessNormalizationEnabled(bool enabled);

    bool GetCrossfadeEnabled() const;
    void SetCrossfadeEnabled(bool enabled);

    int GetCrossfadeDurationMs() const;
    void SetCrossfadeDurationMs(int ms);

    int GetSavePositionMode() const;
    void SetSavePositionMode(int mode);

    bool GetShowVisualizer() const;
    void SetShowVisualizer(bool show);

    QString GetDownloadsPath() const;
    void SetDownloadsPath(const QString& path);

    int GetDiskCacheSizeMb() const;
    void SetDiskCacheSizeMb(int mb);

    bool GetAudioDiskCacheEnabled() const;
    void SetAudioDiskCacheEnabled(bool enabled);

    int GetAudioDiskCacheMaxMb() const;
    void SetAudioDiskCacheMaxMb(int mb);

    int GetSeekStepSeconds() const;
    void SetSeekStepSeconds(int seconds);

    bool GetGaplessPlayback() const;
    void SetGaplessPlayback(bool enabled);

    bool GetAutoScroll() const;
    void SetAutoScroll(bool enabled);

    bool GetJumpToSourceTrack() const;
    void SetJumpToSourceTrack(bool enabled);

    QString GetThemeBaseColor() const;
    void SetThemeBaseColor(const QString& color);

    QString GetThemeSurfaceColor() const;
    void SetThemeSurfaceColor(const QString& color);

    QString GetThemeAccentColor() const;
    void SetThemeAccentColor(const QString& color);

    bool GetHapticFeedbackEnabled() const;
    void SetHapticFeedbackEnabled(bool enabled);

    bool GetSourceReactiveAccentEnabled() const;
    void SetSourceReactiveAccentEnabled(bool enabled);

    bool GetOnboardingCompleted() const;
    void SetOnboardingCompleted(bool completed);

    QString GetCustomDefaultCoverPath() const;
    void SetCustomDefaultCoverPath(const QString& path);
};
```

## File: services/database/repositories/PlaylistRepository.cpp
```cpp
#include "PlaylistRepository.h"
#include "TrackRepository.h"
#include "utils/logger/Logger.h"

#include <QVariant>
#include <QSqlError>

PlaylistRepository::PlaylistRepository(QSqlDatabase& db)
    : m_db(db) {}

bool PlaylistRepository::CreatePlaylist(const std::string& name) {
    if (name.empty()) return false;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return false;

    QSqlQuery query(db);
    query.prepare("INSERT INTO Playlists (name) VALUES (:name)");
    query.bindValue(":name", QString::fromStdString(name));
    if (!query.exec()) {
        Logger::Log(LogLevel::WARNING, "DB: Failed to create playlist '" + name + "': " + query.lastError().text().toStdString());
        return false;
    }
    Logger::Log(LogLevel::INFO, "DB: Created playlist '" + name + "'");
    return true;
}

bool PlaylistRepository::DeletePlaylist(int playlistId) {
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return false;

    QSqlQuery q1(db);
    q1.prepare("DELETE FROM PlaylistTracks WHERE playlist_id = :id");
    q1.bindValue(":id", playlistId);
    q1.exec();

    QSqlQuery q2(db);
    q2.prepare("DELETE FROM Playlists WHERE id = :id");
    q2.bindValue(":id", playlistId);
    return q2.exec();
}

bool PlaylistRepository::DeletePlaylist(const std::string& name) {
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return false;

    QSqlQuery query(db);
    query.prepare("SELECT id FROM Playlists WHERE name = :name COLLATE NOCASE");
    query.bindValue(":name", QString::fromStdString(name));
    if (query.exec() && query.next()) {
        int id = query.value(0).toInt();
        return DeletePlaylist(id);
    }
    return false;
}

std::vector<PlaylistInfo> PlaylistRepository::GetPlaylists() {
    std::vector<PlaylistInfo> list;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return list;

    QSqlQuery query(db);
    query.prepare("SELECT p.id, p.name, COUNT(pt.track_id) "
                  "FROM Playlists p "
                  "LEFT JOIN PlaylistTracks pt ON p.id = pt.playlist_id "
                  "GROUP BY p.id, p.name "
                  "ORDER BY p.id ASC");
    if (query.exec()) {
        while (query.next()) {
            PlaylistInfo info;
            info.id = query.value(0).toInt();
            info.name = query.value(1).toString().toStdString();
            info.trackCount = query.value(2).toInt();
            list.push_back(info);
        }
    }
    return list;
}

bool PlaylistRepository::AddTrackToPlaylist(int playlistId, const std::string& trackId) {
    if (trackId.empty() || playlistId <= 0) return false;

    if (IsTrackInPlaylist(playlistId, trackId)) {
        return false;
    }

    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return false;

    QSqlQuery posQuery(db);
    posQuery.prepare("SELECT COALESCE(MAX(position), -1) + 1 FROM PlaylistTracks WHERE playlist_id = :pid");
    posQuery.bindValue(":pid", playlistId);
    int nextPos = 0;
    if (posQuery.exec() && posQuery.next()) {
        nextPos = posQuery.value(0).toInt();
    }

    QSqlQuery insQuery(db);
    insQuery.prepare("INSERT OR REPLACE INTO PlaylistTracks (playlist_id, position, track_id) VALUES (:pid, :pos, :tid)");
    insQuery.bindValue(":pid", playlistId);
    insQuery.bindValue(":pos", nextPos);
    insQuery.bindValue(":tid", QString::fromStdString(trackId));
    return insQuery.exec();
}

bool PlaylistRepository::IsTrackInPlaylist(int playlistId, const std::string& trackId) {
    if (trackId.empty() || playlistId <= 0) return false;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return false;

    QSqlQuery q(db);
    q.prepare("SELECT 1 FROM PlaylistTracks WHERE playlist_id = :pid AND track_id = :tid LIMIT 1;");
    q.bindValue(":pid", playlistId);
    q.bindValue(":tid", QString::fromStdString(trackId));
    return q.exec() && q.next();
}

std::vector<int> PlaylistRepository::GetPlaylistIdsContainingTrack(const std::string& trackId) {
    std::vector<int> ids;
    if (trackId.empty()) return ids;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return ids;

    QSqlQuery q(db);
    q.prepare("SELECT DISTINCT playlist_id FROM PlaylistTracks WHERE track_id = :tid;");
    q.bindValue(":tid", QString::fromStdString(trackId));
    if (q.exec()) {
        while (q.next()) {
            ids.push_back(q.value(0).toInt());
        }
    }
    return ids;
}

bool PlaylistRepository::RemoveTrackFromPlaylist(int playlistId, int position) {
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return false;

    QSqlQuery delQuery(db);
    delQuery.prepare("DELETE FROM PlaylistTracks WHERE playlist_id = :pid AND position = :pos");
    delQuery.bindValue(":pid", playlistId);
    delQuery.bindValue(":pos", position);
    if (!delQuery.exec()) return false;

    QSqlQuery shiftQuery(db);
    shiftQuery.prepare("UPDATE PlaylistTracks SET position = position - 1 WHERE playlist_id = :pid AND position > :pos");
    shiftQuery.bindValue(":pid", playlistId);
    shiftQuery.bindValue(":pos", position);
    return shiftQuery.exec();
}

std::vector<Track> PlaylistRepository::LoadPlaylistTracks(int playlistId) {
    std::vector<Track> tracks;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return tracks;

    QSqlQuery query(db);
    query.prepare("SELECT t.id, t.external_id, t.artist, t.title, t.duration, t.cover_url, t.lyrics_id, t.lyrics, t.source "
                  "FROM PlaylistTracks pt "
                  "JOIN Tracks t ON pt.track_id = t.external_id "
                  "WHERE pt.playlist_id = :pid "
                  "ORDER BY pt.position ASC");
    query.bindValue(":pid", playlistId);
    if (query.exec()) {
        tracks.reserve(128);
        while (query.next()) {
            tracks.push_back(TrackRepository::TrackFromSqlRecord(query));
        }
    }
    return tracks;
}

std::vector<Track> PlaylistRepository::LoadPlaylistTracksByName(const std::string& name, int& outId) {
    outId = -1;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return {};

    QSqlQuery query(db);
    query.prepare("SELECT id FROM Playlists WHERE name = :name COLLATE NOCASE");
    query.bindValue(":name", QString::fromStdString(name));
    if (query.exec() && query.next()) {
        outId = query.value(0).toInt();
        return LoadPlaylistTracks(outId);
    }
    return {};
}
```

## File: services/database/repositories/PlaylistRepository.h
```c
#pragma once
#include <QSqlDatabase>
#include <QSqlQuery>
#include <vector>
#include <string>
#include "../../../models/Track.h"

struct PlaylistInfo {
    int id = 0;
    std::string name;
    int trackCount = 0;
};

class PlaylistRepository {
public:
    explicit PlaylistRepository(QSqlDatabase& db);

    bool CreatePlaylist(const std::string& name);
    bool DeletePlaylist(int playlistId);
    bool DeletePlaylist(const std::string& name);
    std::vector<PlaylistInfo> GetPlaylists();
    bool AddTrackToPlaylist(int playlistId, const std::string& trackId);
    bool IsTrackInPlaylist(int playlistId, const std::string& trackId);
    std::vector<int> GetPlaylistIdsContainingTrack(const std::string& trackId);
    bool RemoveTrackFromPlaylist(int playlistId, int position);
    std::vector<Track> LoadPlaylistTracks(int playlistId);
    std::vector<Track> LoadPlaylistTracksByName(const std::string& name, int& outId);

private:
    QSqlDatabase& m_db;
};
```

## File: services/database/repositories/SessionRepository.cpp
```cpp
#include "SessionRepository.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"

#include <QThreadPool>
#include <QUuid>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFile>
#include <QTextStream>
#include <QVariant>
#include <QSqlError>

SessionRepository::SessionRepository(QSqlDatabase& db)
    : m_db(db) {}

void SessionRepository::SaveQueue(const std::vector<Track>& currentQueue, const std::string& source, bool isShuffle) {
    if (source.empty()) return;

    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) {
        Logger::Log(LogLevel::ERROR, "DB: Database is not open in SaveQueue.");
        return;
    }

    QSqlQuery query(db);
    QJsonArray arr;
    for (const auto& track : currentQueue) {
        arr.append(QString::fromStdString(track.id));
    }
    QString jsonQueue = QString::fromUtf8(QJsonDocument(arr).toJson(QJsonDocument::Compact));

    if (isShuffle) {
        query.prepare(
            "INSERT INTO SourceSessions (source, shuffle_queue, updated_at) "
            "VALUES (:source, :queue, CURRENT_TIMESTAMP) "
            "ON CONFLICT(source) DO UPDATE SET "
            "shuffle_queue = excluded.shuffle_queue, "
            "updated_at = CURRENT_TIMESTAMP"
        );
    } else {
        query.prepare(
            "INSERT INTO SourceSessions (source, standard_queue, updated_at) "
            "VALUES (:source, :queue, CURRENT_TIMESTAMP) "
            "ON CONFLICT(source) DO UPDATE SET "
            "standard_queue = excluded.standard_queue, "
            "updated_at = CURRENT_TIMESTAMP"
        );
    }
    query.bindValue(":source", QString::fromStdString(source));
    query.bindValue(":queue", jsonQueue);
    query.exec();
}

std::vector<std::string> SessionRepository::LoadQueueIds(const std::string& source, bool isShuffle) const {
    std::vector<std::string> ids;
    if (source.empty()) return ids;

    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return ids;

    QSqlQuery query(db);
    if (isShuffle) {
        query.prepare("SELECT shuffle_queue FROM SourceSessions WHERE source = :source");
    } else {
        query.prepare("SELECT standard_queue FROM SourceSessions WHERE source = :source");
    }
    query.bindValue(":source", QString::fromStdString(source));
    if (query.exec() && query.next()) {
        QString jsonStr = query.value(0).toString();
        if (!jsonStr.isEmpty()) {
            QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8());
            if (doc.isArray()) {
                QJsonArray arr = doc.array();
                ids.reserve(arr.size());
                for (const auto& val : arr) {
                    ids.push_back(val.toString().toStdString());
                }
            }
        }
    }
    return ids;
}

void SessionRepository::ExportQueueToTxt(const std::vector<Track>& queue, const QString& filename, bool isShuffle) const {
    QThreadPool::globalInstance()->start([queue, filename, isShuffle]() {
        QString exportPath = PathManager::GetPlaylistExportPath(filename);
        QFile file(exportPath);
        if (file.open(QIODevice::WriteOnly | QIODevice::Text)) {
            QTextStream out(&file);
            out << "=== ТЕКУЩИЙ ПЛЕЙЛИСТ ===\n";
            out << "Режим: " << (isShuffle ? "SHUFFLE" : "СТАНДАРТНЫЙ") << "\n";
            out << "-------------------------\n\n";

            for (size_t i = 0; i < queue.size(); ++i) {
                out << "[" << (i + 1) << "]. " << QString::fromStdString(queue[i].artist)
                    << " - " << QString::fromStdString(queue[i].title)
                    << " [" << QString::fromStdString(queue[i].GetFormattedDuration()) << "]\n";
            }
            file.close();
        } else {
            Logger::Log(LogLevel::ERROR, "DB: Failed to generate playlist export.");
        }
    });
}

void SessionRepository::SaveSourceSession(const std::string& source, const std::string& trackId, int trackIndex, double positionSeconds) {
    if (source.empty()) return;
    QSqlQuery query(m_db);
    query.prepare("INSERT INTO SourceSessions (source, track_id, track_index, position_seconds, updated_at) "
                  "VALUES (:source, :track_id, :track_index, :position_seconds, CURRENT_TIMESTAMP) "
                  "ON CONFLICT(source) DO UPDATE SET "
                  "track_id = excluded.track_id, "
                  "track_index = excluded.track_index, "
                  "position_seconds = excluded.position_seconds, "
                  "updated_at = CURRENT_TIMESTAMP");
    query.bindValue(":source", QString::fromStdString(source));
    query.bindValue(":track_id", QString::fromStdString(trackId));
    query.bindValue(":track_index", trackIndex);
    query.bindValue(":position_seconds", positionSeconds > 0.0 ? positionSeconds : 0.0);
    if (!query.exec()) {
        Logger::Log(LogLevel::WARNING, "DB: Failed to save source session for '" + source + "': " + query.lastError().text().toStdString());
    }
}

std::optional<SourceSession> SessionRepository::LoadSourceSession(const std::string& source) const {
    if (source.empty()) return std::nullopt;
    QSqlQuery query(m_db);
    query.prepare("SELECT source, track_id, track_index, position_seconds, shuffle_queue, standard_queue FROM SourceSessions WHERE source = :source");
    query.bindValue(":source", QString::fromStdString(source));
    if (query.exec() && query.next()) {
        SourceSession session;
        session.source = query.value(0).toString().toStdString();
        session.trackId = query.value(1).toString().toStdString();
        session.trackIndex = query.value(2).toInt();
        session.positionSeconds = query.value(3).toDouble();
        session.shuffleQueue = query.value(4).toString().toStdString();
        session.standardQueue = query.value(5).toString().toStdString();
        return session;
    }
    return std::nullopt;
}

void SessionRepository::ClearSourceSession(const std::string& source) {
    if (source.empty()) return;
    QSqlQuery query(m_db);
    query.prepare("DELETE FROM SourceSessions WHERE source = :source");
    query.bindValue(":source", QString::fromStdString(source));
    query.exec();
}
```

## File: services/database/repositories/SessionRepository.h
```c
#pragma once
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QString>
#include <vector>
#include <string>
#include <optional>
#include "../../../models/Track.h"

struct SourceSession {
    std::string source;
    std::string trackId;
    int trackIndex = 0;
    double positionSeconds = 0.0;
    std::string shuffleQueue;
    std::string standardQueue;
};

class SessionRepository {
public:
    explicit SessionRepository(QSqlDatabase& db);

    void SaveQueue(const std::vector<Track>& currentQueue, const std::string& source, bool isShuffle);
    std::vector<std::string> LoadQueueIds(const std::string& source, bool isShuffle) const;
    void ExportQueueToTxt(const std::vector<Track>& queue, const QString& filename, bool isShuffle) const;

    void SaveSourceSession(const std::string& source, const std::string& trackId, int trackIndex, double positionSeconds);
    std::optional<SourceSession> LoadSourceSession(const std::string& source) const;
    void ClearSourceSession(const std::string& source);

private:
    QSqlDatabase& m_db;
};
```

## File: services/database/repositories/TrackRepository.cpp
```cpp
#include "TrackRepository.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"

#include <QThreadPool>
#include <QUuid>
#include <QVariant>
#include <QSqlError>
#include <QSqlRecord>
#include <unordered_map>

TrackRepository::TrackRepository(QSqlDatabase& db)
    : m_db(db) {}

void TrackRepository::SaveTracks(const std::vector<Track>& tracks, bool isLibrary, int startPosition) {
    if (tracks.empty()) return;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) {
        Logger::Log(LogLevel::ERROR, "DB: Database is not open in SaveTracks.");
        return;
    }

    db.transaction();
    QSqlQuery query(db);
    query.prepare(
        "INSERT INTO Tracks (source, external_id, artist, title, duration, cover_url, lyrics_id, lyrics, is_library, position) "
        "VALUES (:source, :external_id, :artist, :title, :duration, :cover_url, :lyrics_id, :lyrics, :is_library, :position) "
        "ON CONFLICT(source, external_id) DO UPDATE SET "
        "artist = excluded.artist, "
        "title = excluded.title, "
        "duration = excluded.duration, "
        "cover_url = excluded.cover_url, "
        "lyrics_id = CASE WHEN excluded.lyrics_id != '' THEN excluded.lyrics_id ELSE Tracks.lyrics_id END, "
        "lyrics = CASE WHEN excluded.lyrics != '' THEN excluded.lyrics ELSE Tracks.lyrics END, "
        "is_library = CASE WHEN excluded.is_library = 1 THEN 1 ELSE Tracks.is_library END, "
        "position = excluded.position"
    );

    for (size_t i = 0; i < tracks.size(); ++i) {
        const auto& track = tracks[i];
        query.bindValue(":source", QString::fromStdString(track.source));
        query.bindValue(":external_id", QString::fromStdString(track.id));
        query.bindValue(":artist", QString::fromStdString(track.artist));
        query.bindValue(":title", QString::fromStdString(track.title));
        query.bindValue(":duration", track.duration);
        query.bindValue(":cover_url", QString::fromStdString(track.coverUrl));
        query.bindValue(":lyrics_id", QString::fromStdString(track.lyrics_id));
        query.bindValue(":lyrics", QString::fromStdString(track.lyrics));
        query.bindValue(":is_library", isLibrary ? 1 : (track.isLibrary ? 1 : 0));
        query.bindValue(":position", static_cast<int>(startPosition + i));
        query.exec();
    }
    db.commit();
}

void TrackRepository::SetTrackIsLibrary(const std::string& trackId, bool isLibrary) {
    if (trackId.empty()) return;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return;

    QSqlQuery query(db);
    query.prepare("UPDATE Tracks SET is_library = :isLib WHERE external_id = :id");
    query.bindValue(":isLib", isLibrary ? 1 : 0);
    query.bindValue(":id", QString::fromStdString(trackId));
    if (!query.exec()) {
        Logger::Log(LogLevel::ERROR, "DB: Failed to set is_library for track " + trackId);
    }
}

Track TrackRepository::TrackFromSqlRecord(const QSqlQuery& query) {
    Track t;
    t.dbId = query.value(0).toLongLong();
    t.id = query.value(1).toString().toStdString();
    t.artist = query.value(2).toString().toStdString();
    t.title = query.value(3).toString().toStdString();
    t.duration = query.value(4).toInt();
    t.coverUrl = query.value(5).toString().toStdString();
    t.lyrics_id = query.value(6).toString().toStdString();
    t.lyrics = query.value(7).toString().toStdString();
    t.source = query.value(8).toString().toStdString();
    if (query.record().count() > 9) {
        t.isLibrary = query.value(9).toInt() == 1;
    } else {
        t.isLibrary = true;
    }
    auto usPos = t.id.find('_');
    if (usPos != std::string::npos) {
        t.ownerId = t.id.substr(0, usPos);
    }
    return t;
}

std::vector<Track> TrackRepository::LoadTracks(const std::string& source, const std::vector<std::string>& standardOrder) {
    std::vector<Track> tracks;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) {
        Logger::Log(LogLevel::ERROR, "DB: Database is not open in LoadTracks.");
        return tracks;
    }

    QSqlQuery query(db);

    if (source == "Offline") {
        query.prepare("SELECT id, external_id, artist, title, duration, cover_url, lyrics_id, lyrics, source, is_library "
                      "FROM Tracks "
                      "WHERE is_library = 1 "
                      "ORDER BY position ASC, id ASC");
    } else {
        query.prepare("SELECT id, external_id, artist, title, duration, cover_url, lyrics_id, lyrics, source, is_library "
                      "FROM Tracks "
                      "WHERE source = :source AND is_library = 1 "
                      "ORDER BY position ASC, id ASC");
        query.bindValue(":source", QString::fromStdString(source));
    }

    if (query.exec()) {
        tracks.reserve(512);
        while (query.next()) {
            tracks.push_back(TrackFromSqlRecord(query));
        }
    }

    if (source != "Offline" && !standardOrder.empty()) {
        std::unordered_map<std::string, Track> trackMap;
        trackMap.reserve(tracks.size());
        std::vector<std::string> originalOrder;
        originalOrder.reserve(tracks.size());
        for (auto& t : tracks) {
            originalOrder.push_back(t.id);
            trackMap.emplace(t.id, std::move(t));
        }

        std::vector<Track> ordered;
        ordered.reserve(tracks.size());
        for (const auto& id : standardOrder) {
            auto it = trackMap.find(id);
            if (it != trackMap.end()) {
                ordered.push_back(std::move(it->second));
                trackMap.erase(it);
            }
        }
        // Preserve original database position order for remaining tracks (never randomize via unordered_map iteration)
        for (const auto& id : originalOrder) {
            auto it = trackMap.find(id);
            if (it != trackMap.end()) {
                ordered.push_back(std::move(it->second));
                trackMap.erase(it);
            }
        }
        tracks = std::move(ordered);
    }

    Logger::Log(LogLevel::INFO, "DB: Loaded " + std::to_string(tracks.size()) + " tracks for source " + source);
    return tracks;
}

void TrackRepository::UpdateTrackLyrics(const std::string& trackId, const std::string& lyrics) {
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return;

    QSqlQuery query(db);
    query.prepare("UPDATE Tracks SET lyrics = :lyrics WHERE external_id = :id");
    query.bindValue(":lyrics", QString::fromStdString(lyrics));
    query.bindValue(":id", QString::fromStdString(trackId));
    if (!query.exec()) {
        Logger::Log(LogLevel::ERROR, "DB: Failed to update lyrics for track " + trackId);
    }
}

void TrackRepository::ClearTracksForSource(const std::string& source) {
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) return;

    if (source == "all" || source == "ALL") {
        QSqlQuery q1(db);
        q1.exec("DELETE FROM Tracks WHERE external_id NOT IN (SELECT track_id FROM PlaylistTracks)");
        q1.exec("UPDATE Tracks SET is_library = 0");
    } else {
        QSqlQuery q1(db);
        q1.prepare("DELETE FROM Tracks WHERE source = :source AND external_id NOT IN (SELECT track_id FROM PlaylistTracks)");
        q1.bindValue(":source", QString::fromStdString(source));
        q1.exec();

        QSqlQuery q2(db);
        q2.prepare("UPDATE Tracks SET is_library = 0 WHERE source = :source");
        q2.bindValue(":source", QString::fromStdString(source));
        q2.exec();
    }

    QSqlQuery qClean(db);
    qClean.exec("DELETE FROM PlaylistTracks WHERE track_id NOT IN (SELECT external_id FROM Tracks)");
}

std::vector<Track> TrackRepository::LoadAllSourcesTracks() {
    std::vector<Track> tracks;
    QSqlDatabase db = m_db.isOpen() ? m_db : QSqlDatabase::database();
    if (!db.isValid() || !db.isOpen()) {
        Logger::Log(LogLevel::ERROR, "DB: Database is not open in LoadAllSourcesTracks.");
        return tracks;
    }

    QSqlQuery query(db);
    query.prepare(
        "SELECT id, external_id, artist, title, duration, cover_url, lyrics_id, lyrics, source "
        "FROM Tracks "
        "WHERE is_library = 1 "
        "ORDER BY CASE source "
        "    WHEN 'VK' THEN 1 "
        "    WHEN 'Spotify' THEN 2 "
        "    WHEN 'SoundCloud' THEN 3 "
        "    WHEN 'Yandex' THEN 4 "
        "    WHEN 'YouTube' THEN 5 "
        "    ELSE 6 END, id ASC"
    );

    if (query.exec()) {
        tracks.reserve(1024);
        while (query.next()) {
            tracks.push_back(TrackFromSqlRecord(query));
        }
    }
    return tracks;
}
```

## File: services/database/repositories/TrackRepository.h
```c
#pragma once
#include <QSqlDatabase>
#include <QSqlQuery>
#include <vector>
#include <string>
#include "../../../models/Track.h"

class TrackRepository {
public:
    explicit TrackRepository(QSqlDatabase& db);

    void SaveTracks(const std::vector<Track>& tracks, bool isLibrary = true, int startPosition = 0);
    void SetTrackIsLibrary(const std::string& trackId, bool isLibrary);
    std::vector<Track> LoadTracks(const std::string& source, const std::vector<std::string>& standardOrder = {});
    std::vector<Track> LoadAllSourcesTracks();
    void ClearTracksForSource(const std::string& source);
    void UpdateTrackLyrics(const std::string& trackId, const std::string& lyrics);

    static Track TrackFromSqlRecord(const QSqlQuery& query);

private:
    QSqlDatabase& m_db;
};
```

## File: services/database/DatabaseManager.cpp
```cpp
#include "DatabaseManager.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"

#include <QSqlError>
#include <QVariant>
#include <QStringList>

namespace {
int ParseDurationSeconds(const QString& durationStr) {
    const QStringList parts = durationStr.split(':');
    if (parts.size() == 3) {
        return parts[0].toInt() * 3600 + parts[1].toInt() * 60 + parts[2].toInt();
    } else if (parts.size() == 2) {
        return parts[0].toInt() * 60 + parts[1].toInt();
    } else if (parts.size() == 1) {
        return parts[0].toInt();
    }
    return 0;
}
}

DatabaseManager::DatabaseManager() {
    m_db = QSqlDatabase::addDatabase("QSQLITE");
    m_db.setConnectOptions("QSQLITE_BUSY_TIMEOUT=5000");
    m_db.setDatabaseName(PathManager::GetDbPath());

    m_trackRepo = std::make_unique<TrackRepository>(m_db);
    m_playlistRepo = std::make_unique<PlaylistRepository>(m_db);
    m_sessionRepo = std::make_unique<SessionRepository>(m_db);
}

DatabaseManager::~DatabaseManager() {
    if (m_db.isOpen()) {
        m_db.close();
    }
}

bool DatabaseManager::Init() {
    if (!m_db.open()) {
        Logger::Log(LogLevel::ERROR, "DB: Failed to open database: " + m_db.lastError().text().toStdString());
        return false;
    }
    QSqlQuery pragma(m_db);
    pragma.exec("PRAGMA journal_mode = WAL;");
    pragma.exec("PRAGMA synchronous = NORMAL;");
    pragma.exec("PRAGMA busy_timeout = 5000;");
    pragma.exec("PRAGMA cache_size = -2000;");

    MigrateSchemaIfNeeded();
    CreateTables();
    return true;
}

void DatabaseManager::MigrateSchemaIfNeeded() {
    QSqlQuery checkQuery("PRAGMA table_info(Tracks)", m_db);
    bool hasExternalId = false;
    bool hasIntDuration = false;
    bool tableExists = false;

    while (checkQuery.next()) {
        tableExists = true;
        QString colName = checkQuery.value(1).toString();
        QString colType = checkQuery.value(2).toString().toUpper();
        if (colName == "external_id") hasExternalId = true;
        if (colName == "duration" && colType.contains("INT")) hasIntDuration = true;
    }

    if (tableExists && (!hasExternalId || !hasIntDuration)) {
        Logger::Log(LogLevel::INFO, "DB: Migrating Tracks table to new schema (INTEGER PK + external_id + INTEGER duration)...");

        m_db.transaction();
        QSqlQuery q(m_db);

        q.exec("ALTER TABLE Tracks RENAME TO Tracks_old;");

        q.exec("CREATE TABLE IF NOT EXISTS Tracks ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, "
               "source TEXT NOT NULL, "
               "external_id TEXT NOT NULL, "
               "artist TEXT, "
               "title TEXT, "
               "duration INTEGER DEFAULT 0, "
               "cover_url TEXT, "
               "lyrics_id TEXT, "
               "lyrics TEXT, "
               "UNIQUE(source, external_id))");

        q.exec("CREATE INDEX IF NOT EXISTS idx_tracks_source_id ON Tracks(source, id)");
        q.exec("CREATE INDEX IF NOT EXISTS idx_tracks_external_id ON Tracks(external_id)");

        QSqlQuery selectOld("SELECT id, source, artist, title, duration, cover_url, lyrics_id, lyrics FROM Tracks_old", m_db);
        QSqlQuery insertNew(m_db);
        insertNew.prepare("INSERT OR IGNORE INTO Tracks (source, external_id, artist, title, duration, cover_url, lyrics_id, lyrics) "
                          "VALUES (:source, :external_id, :artist, :title, :duration, :cover_url, :lyrics_id, :lyrics)");

        int migratedCount = 0;
        while (selectOld.next()) {
            QString extId = selectOld.value(0).toString();
            QString src = selectOld.value(1).toString();
            QString artist = selectOld.value(2).toString();
            QString title = selectOld.value(3).toString();
            QString durStr = selectOld.value(4).toString();
            int durSec = ParseDurationSeconds(durStr);
            QString cover = selectOld.value(5).toString();
            QString lyricsId = selectOld.value(6).toString();
            QString lyrics = selectOld.value(7).toString();

            insertNew.bindValue(":source", src);
            insertNew.bindValue(":external_id", extId);
            insertNew.bindValue(":artist", artist);
            insertNew.bindValue(":title", title);
            insertNew.bindValue(":duration", durSec);
            insertNew.bindValue(":cover_url", cover);
            insertNew.bindValue(":lyrics_id", lyricsId);
            insertNew.bindValue(":lyrics", lyrics);
            insertNew.exec();
            migratedCount++;
        }

        q.exec("DROP TABLE Tracks_old;");
        m_db.commit();

        Logger::Log(LogLevel::INFO, "DB: Successfully migrated " + std::to_string(migratedCount) + " tracks to new schema.");
    }

    // Проверяем наличие shuffle_queue и standard_queue в SourceSessions
    QSqlQuery checkSessions("PRAGMA table_info(SourceSessions)", m_db);
    bool hasShuffleQueue = false;
    bool hasStandardQueue = false;
    bool sessionsExists = false;
    while (checkSessions.next()) {
        sessionsExists = true;
        QString col = checkSessions.value(1).toString();
        if (col == "shuffle_queue") {
            hasShuffleQueue = true;
        } else if (col == "standard_queue") {
            hasStandardQueue = true;
        }
    }
    if (sessionsExists && !hasShuffleQueue) {
        QSqlQuery q(m_db);
        q.exec("ALTER TABLE SourceSessions ADD COLUMN shuffle_queue TEXT;");
    }
    if (sessionsExists && !hasStandardQueue) {
        QSqlQuery q(m_db);
        q.exec("ALTER TABLE SourceSessions ADD COLUMN standard_queue TEXT;");
    }

    // Проверяем наличие is_library в Tracks
    QSqlQuery checkTracksLib("PRAGMA table_info(Tracks)", m_db);
    bool hasIsLibrary = false;
    bool tracksTableExists = false;
    while (checkTracksLib.next()) {
        tracksTableExists = true;
        if (checkTracksLib.value(1).toString() == "is_library") {
            hasIsLibrary = true;
        }
    }
    if (tracksTableExists && !hasIsLibrary) {
        QSqlQuery q(m_db);
        q.exec("ALTER TABLE Tracks ADD COLUMN is_library INTEGER DEFAULT 1;");
        // Треки, которые числятся в пользовательских плейлистах, но не были зафиксированы как библиотека
        q.exec("UPDATE Tracks SET is_library = 0 WHERE external_id IN (SELECT track_id FROM PlaylistTracks) "
               "AND external_id NOT IN (SELECT track_id FROM SourceSessions);");
        Logger::Log(LogLevel::INFO, "DB: Added is_library column to Tracks table.");
    }

    // Проверяем наличие position в Tracks
    bool hasPosition = false;
    QSqlQuery checkTracksPos("PRAGMA table_info(Tracks)", m_db);
    while (checkTracksPos.next()) {
        if (checkTracksPos.value(1).toString() == "position") {
            hasPosition = true;
        }
    }
    if (tracksTableExists && !hasPosition) {
        QSqlQuery q(m_db);
        q.exec("ALTER TABLE Tracks ADD COLUMN position INTEGER DEFAULT 0;");
        Logger::Log(LogLevel::INFO, "DB: Added position column to Tracks table.");
    }
}

void DatabaseManager::CreateTables() {
    QSqlQuery query(m_db);
    query.exec("CREATE TABLE IF NOT EXISTS Settings (key TEXT PRIMARY KEY, value TEXT)");

    query.exec("CREATE TABLE IF NOT EXISTS Tracks ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, "
               "source TEXT NOT NULL, "
               "external_id TEXT NOT NULL, "
               "artist TEXT, "
               "title TEXT, "
               "duration INTEGER DEFAULT 0, "
               "cover_url TEXT, "
               "lyrics_id TEXT, "
               "lyrics TEXT, "
               "is_library INTEGER DEFAULT 1, "
               "position INTEGER DEFAULT 0, "
               "UNIQUE(source, external_id))");

    query.exec("CREATE INDEX IF NOT EXISTS idx_tracks_source_pos ON Tracks(source, position)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_tracks_source_id ON Tracks(source, id)");
    query.exec("CREATE INDEX IF NOT EXISTS idx_tracks_external_id ON Tracks(external_id)");
    query.exec("DROP INDEX IF EXISTS idx_tracks_source");
    query.exec("DROP INDEX IF EXISTS idx_tracks_lookup");

    query.exec("PRAGMA foreign_keys = ON");

    query.exec("CREATE TABLE IF NOT EXISTS Playlists ("
               "id INTEGER PRIMARY KEY AUTOINCREMENT, "
               "name TEXT UNIQUE NOT NULL, "
               "created_at DATETIME DEFAULT CURRENT_TIMESTAMP)");

    query.exec("CREATE TABLE IF NOT EXISTS PlaylistTracks ("
               "playlist_id INTEGER, "
               "position INTEGER, "
               "track_id TEXT, "
               "PRIMARY KEY(playlist_id, position), "
               "FOREIGN KEY(playlist_id) REFERENCES Playlists(id) ON DELETE CASCADE)");

    query.exec("DROP INDEX IF EXISTS idx_playlist_tracks_lookup");

    query.exec("CREATE TABLE IF NOT EXISTS SourceSessions ("
               "source TEXT PRIMARY KEY, "
               "track_id TEXT, "
               "track_index INTEGER, "
               "position_seconds REAL, "
               "shuffle_queue TEXT, "
               "standard_queue TEXT, "
               "updated_at DATETIME DEFAULT CURRENT_TIMESTAMP)");
}

void DatabaseManager::SetSetting(const QString& key, const QString& value) {
    QSqlQuery query;
    query.prepare("INSERT OR REPLACE INTO Settings (key, value) VALUES (:key, :value)");
    query.bindValue(":key", key);
    query.bindValue(":value", value);
    query.exec();
}

QString DatabaseManager::GetSetting(const QString& key) const {
    QSqlQuery query;
    query.prepare("SELECT value FROM Settings WHERE key = :key");
    query.bindValue(":key", key);
    if (query.exec() && query.next()) {
        return query.value(0).toString();
    }
    return "";
}

void DatabaseManager::ClearSetting(const QString& key) {
    QSqlQuery query;
    query.prepare("DELETE FROM Settings WHERE key = :key");
    query.bindValue(":key", key);
    query.exec();
}

void DatabaseManager::SaveTracks(const std::vector<Track>& tracks, bool isLibrary, int startPosition) {
    m_trackRepo->SaveTracks(tracks, isLibrary, startPosition);
}

void DatabaseManager::SetTrackIsLibrary(const std::string& trackId, bool isLibrary) {
    m_trackRepo->SetTrackIsLibrary(trackId, isLibrary);
}

Track DatabaseManager::TrackFromSqlRecord(const QSqlQuery& query) {
    return TrackRepository::TrackFromSqlRecord(query);
}

std::vector<Track> DatabaseManager::LoadTracks(const std::string& source) {
    std::vector<std::string> standardOrder;
    if (source != "Offline") {
        standardOrder = m_sessionRepo->LoadQueueIds(source, false);
    }
    return m_trackRepo->LoadTracks(source, standardOrder);
}

void DatabaseManager::UpdateTrackLyrics(const std::string& trackId, const std::string& lyrics) {
    m_trackRepo->UpdateTrackLyrics(trackId, lyrics);
}

void DatabaseManager::ClearTracksForSource(const std::string& source) {
    m_trackRepo->ClearTracksForSource(source);
    if (source == "all" || source == "ALL") {
        QSqlQuery q2(m_db);
        q2.exec("UPDATE SourceSessions SET shuffle_queue = '', standard_queue = ''");
        Logger::Log(LogLevel::INFO, "DB: Cleared all tracks and queues from database.");
    } else {
        QSqlQuery q2(m_db);
        q2.prepare("UPDATE SourceSessions SET shuffle_queue = '', standard_queue = '' WHERE source = :source");
        q2.bindValue(":source", QString::fromStdString(source));
        q2.exec();
        Logger::Log(LogLevel::INFO, "DB: Cleared tracks and queue for source: " + source);
    }
}

std::vector<Track> DatabaseManager::LoadAllSourcesTracks() {
    return m_trackRepo->LoadAllSourcesTracks();
}

void DatabaseManager::SaveQueue(const std::vector<Track>& currentQueue, const std::string& source, bool isShuffle) {
    m_sessionRepo->SaveQueue(currentQueue, source, isShuffle);
}

std::vector<std::string> DatabaseManager::LoadQueueIds(const std::string& source, bool isShuffle) const {
    return m_sessionRepo->LoadQueueIds(source, isShuffle);
}

void DatabaseManager::ExportQueueToTxt(const std::vector<Track>& queue, const QString& filename, bool isShuffle) const {
    m_sessionRepo->ExportQueueToTxt(queue, filename, isShuffle);
}

bool DatabaseManager::CreatePlaylist(const std::string& name) {
    return m_playlistRepo->CreatePlaylist(name);
}

bool DatabaseManager::DeletePlaylist(int playlistId) {
    std::string plName;
    {
        QSqlQuery q(m_db);
        q.prepare("SELECT name FROM Playlists WHERE id = :id");
        q.bindValue(":id", playlistId);
        if (q.exec() && q.next()) {
            plName = q.value(0).toString().toStdString();
        }
    }
    if (!plName.empty()) {
        m_sessionRepo->ClearSourceSession("Custom:" + plName);
    }
    return m_playlistRepo->DeletePlaylist(playlistId);
}

bool DatabaseManager::DeletePlaylist(const std::string& name) {
    if (!name.empty()) {
        m_sessionRepo->ClearSourceSession("Custom:" + name);
    }
    return m_playlistRepo->DeletePlaylist(name);
}

std::vector<PlaylistInfo> DatabaseManager::GetPlaylists() {
    return m_playlistRepo->GetPlaylists();
}

bool DatabaseManager::AddTrackToPlaylist(int playlistId, const std::string& trackId) {
    return m_playlistRepo->AddTrackToPlaylist(playlistId, trackId);
}

bool DatabaseManager::IsTrackInPlaylist(int playlistId, const std::string& trackId) {
    return m_playlistRepo->IsTrackInPlaylist(playlistId, trackId);
}

std::vector<int> DatabaseManager::GetPlaylistIdsContainingTrack(const std::string& trackId) {
    return m_playlistRepo->GetPlaylistIdsContainingTrack(trackId);
}

bool DatabaseManager::RemoveTrackFromPlaylist(int playlistId, int position) {
    return m_playlistRepo->RemoveTrackFromPlaylist(playlistId, position);
}

std::vector<Track> DatabaseManager::LoadPlaylistTracks(int playlistId) {
    return m_playlistRepo->LoadPlaylistTracks(playlistId);
}

std::vector<Track> DatabaseManager::LoadPlaylistTracksByName(const std::string& name, int& outId) {
    return m_playlistRepo->LoadPlaylistTracksByName(name, outId);
}

void DatabaseManager::SaveSourceSession(const std::string& source, const std::string& trackId, int trackIndex, double positionSeconds) {
    m_sessionRepo->SaveSourceSession(source, trackId, trackIndex, positionSeconds);
}

std::optional<SourceSession> DatabaseManager::LoadSourceSession(const std::string& source) const {
    return m_sessionRepo->LoadSourceSession(source);
}

void DatabaseManager::ClearSourceSession(const std::string& source) {
    m_sessionRepo->ClearSourceSession(source);
}
```

## File: services/database/DatabaseManager.h
```c
#pragma once
#include <QString>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <vector>
#include <optional>
#include <memory>
#include "models/Track.h"
#include "repositories/TrackRepository.h"
#include "repositories/PlaylistRepository.h"
#include "repositories/SessionRepository.h"

class DatabaseManager {
public:
    DatabaseManager();
    ~DatabaseManager();

    bool Init();

    // --- Доступ к репозиториям (паттерн Repository) ---
    TrackRepository& Tracks() { return *m_trackRepo; }
    const TrackRepository& Tracks() const { return *m_trackRepo; }

    PlaylistRepository& Playlists() { return *m_playlistRepo; }
    const PlaylistRepository& Playlists() const { return *m_playlistRepo; }

    SessionRepository& Sessions() { return *m_sessionRepo; }
    const SessionRepository& Sessions() const { return *m_sessionRepo; }

    // --- Настройки (Токен) ---
    void SetSetting(const QString& key, const QString& value);
    QString GetSetting(const QString& key) const;
    void ClearSetting(const QString& key);

    // --- Треки и очередь (Фасадные методы для обратной совместимости) ---
    void SaveTracks(const std::vector<Track>& tracks, bool isLibrary = true, int startPosition = 0);
    void SetTrackIsLibrary(const std::string& trackId, bool isLibrary);
    void SaveQueue(const std::vector<Track>& currentQueue, const std::string& source, bool isShuffle);
    std::vector<std::string> LoadQueueIds(const std::string& source, bool isShuffle) const;

    // Вывод в TXT прямо из БД
    void ExportQueueToTxt(const std::vector<Track>& queue, const QString& filename, bool isShuffle) const;
    std::vector<Track> LoadTracks(const std::string& source);
    void ClearTracksForSource(const std::string& source);

    // Общий плейлист (все источники)
    std::vector<Track> LoadAllSourcesTracks();

    // --- Пользовательские плейлисты ---
    bool CreatePlaylist(const std::string& name);
    bool DeletePlaylist(const std::string& name);
    bool DeletePlaylist(int playlistId);
    std::vector<PlaylistInfo> GetPlaylists();
    bool AddTrackToPlaylist(int playlistId, const std::string& trackId);
    bool IsTrackInPlaylist(int playlistId, const std::string& trackId);
    std::vector<int> GetPlaylistIdsContainingTrack(const std::string& trackId);
    bool RemoveTrackFromPlaylist(int playlistId, int position);
    std::vector<Track> LoadPlaylistTracks(int playlistId);
    std::vector<Track> LoadPlaylistTracksByName(const std::string& name, int& outId);

    // Обновление локального кэша текста
    void UpdateTrackLyrics(const std::string& trackId, const std::string& lyrics);

    // --- Сессии воспроизведения источников ---
    void SaveSourceSession(const std::string& source, const std::string& trackId, int trackIndex, double positionSeconds);
    std::optional<SourceSession> LoadSourceSession(const std::string& source) const;
    void ClearSourceSession(const std::string& source);

private:
    QSqlDatabase m_db;
    std::unique_ptr<TrackRepository> m_trackRepo;
    std::unique_ptr<PlaylistRepository> m_playlistRepo;
    std::unique_ptr<SessionRepository> m_sessionRepo;

    void CreateTables();
    void MigrateSchemaIfNeeded();
    static Track TrackFromSqlRecord(const QSqlQuery& query);
};
```

## File: services/downloader/TrackDownloader.cpp
```cpp
#include "TrackDownloader.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"
#include "services/network/NetworkStreamer.h"
#include "utils/parser/MpegTsDemuxer.h"
#include "utils/parser/Id3Utils.h"

#include <QDir>
#include <QFile>
#include <QNetworkRequest>
#include <QNetworkReply>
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

    void InjectID3v2(const QString& filePath, const Track& track, const QByteArray& coverData) {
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

        QFile srcFile(filePath);
        if (!srcFile.open(QIODevice::ReadOnly)) {
            Logger::Log(LogLevel::ERROR, "TrackDownloader: Failed to open source file for ID3 tagging: " + filePath.toStdString());
            return;
        }

        QString tempPath = filePath + ".tmp_id3";
        QFile dstFile(tempPath);
        if (!dstFile.open(QIODevice::WriteOnly)) {
            Logger::Log(LogLevel::ERROR, "TrackDownloader: Failed to create temp file for ID3 tagging: " + tempPath.toStdString());
            srcFile.close();
            return;
        }

        dstFile.write(header);
        dstFile.write(tagData);

        constexpr qint64 kChunkSize = 64 * 1024; // 64 KB streaming buffer
        char buffer[kChunkSize];
        bool readError = false;

        while (!srcFile.atEnd()) {
            qint64 bytesRead = srcFile.read(buffer, sizeof(buffer));
            if (bytesRead < 0) {
                readError = true;
                break;
            }
            if (bytesRead > 0) {
                dstFile.write(buffer, bytesRead);
            }
        }

        srcFile.close();
        dstFile.close();

        if (readError) {
            Logger::Log(LogLevel::ERROR, "TrackDownloader: Error while streaming audio data during ID3 tagging: " + filePath.toStdString());
            QFile::remove(tempPath);
            return;
        }

        if (!QFile::remove(filePath) || !QFile::rename(tempPath, filePath)) {
            Logger::Log(LogLevel::ERROR, "TrackDownloader: Failed to replace original file with tagged file: " + filePath.toStdString());
            QFile::remove(tempPath);
        }
    }
}

TrackDownloader::TrackDownloader(QObject* parent, QNetworkAccessManager* manager)
    : QObject(parent), m_manager(manager ? manager : new QNetworkAccessManager(this)) {
    QDir().mkpath(PathManager::GetDownloadsDir());
}

void TrackDownloader::Download(const Track& track, const std::string& urlStr, const QString& customDir) {
    std::string safeName = track.GetSafeFilename();

    QString filePath = PathManager::GetDownloadFilePath(safeName, "mp3", customDir);
    QString aacPath = PathManager::GetDownloadFilePath(safeName, "aac", customDir);
    auto syncPrint = [](const std::string& text) {
        Logger::Log(LogLevel::INFO, text);
    };

    if (QFile::exists(filePath) || QFile::exists(aacPath)) {
        Logger::Log(LogLevel::INFO, "[Загрузчик] Трек уже скачан: " + safeName);
        return;
    }

    QFileInfo fi(filePath);
    QDir().mkpath(fi.absolutePath());

    Logger::Log(LogLevel::INFO, "[Загрузчик] Старт загрузки (Universal Native): " + safeName);

    NetworkStreamer* streamer = new NetworkStreamer(this, m_manager);
    std::shared_ptr<QFile> file = std::make_shared<QFile>(filePath);
    if (!file->open(QIODevice::WriteOnly)) {
        Logger::Log(LogLevel::ERROR, "[Ошибка] Не удалось создать файл для сохранения: " + safeName);
        streamer->deleteLater();
        return;
    }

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

    connect(streamer, &NetworkStreamer::DownloadError, this, [streamer, file, safeName](const std::string& err) {
        file->close();
        file->remove();
        streamer->deleteLater();
        Logger::Log(LogLevel::ERROR, "[Загрузчик] Ошибка скачивания " + safeName + ": " + err);
    });

    QPointer<TrackDownloader> safeThis(this);

    connect(streamer, &NetworkStreamer::DownloadFinished, this, [safeThis, streamer, file, track, filePath, safeName, isAacFormat, customDir, syncPrint]() {
        file->close();
        streamer->deleteLater();

        if (!safeThis) return;

        QString finalPath = filePath;
        if (*isAacFormat) {
            finalPath = PathManager::GetDownloadFilePath(safeName, "aac", customDir);
            QFile::rename(filePath, finalPath);
        }

        if (track.coverUrl.empty()) {
            InjectID3v2(finalPath, track, QByteArray());
            syncPrint("[Загрузка] " + track.artist + " - " + track.title + " успешно сохранен.");
            return;
        }

        QNetworkRequest request((QUrl(QString::fromStdString(track.coverUrl))));
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::PreferCache);
        QNetworkReply* reply = safeThis->m_manager->get(request);

        connect(reply, &QNetworkReply::finished, safeThis, [safeThis, reply, finalPath, track, syncPrint]() {
            reply->deleteLater();
            if (!safeThis) return;

            QByteArray coverData;
            if (reply->error() == QNetworkReply::NoError) {
                coverData = reply->readAll();
            }

            InjectID3v2(finalPath, track, coverData);
            syncPrint("[Загрузка] " + track.artist + " - " + track.title + " успешно сохранен.");
        });
    });

    streamer->StartDownload(urlStr);
}
```

## File: services/downloader/TrackDownloader.h
```c
#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QFile>
#include <string>
#include "../../models/Track.h"

class TrackDownloader : public QObject {
    Q_OBJECT
public:
    explicit TrackDownloader(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    void Download(const Track& track, const std::string& url, const QString& customDir = QString());

private:
    QNetworkAccessManager* m_manager = nullptr;
};
```

## File: services/network/NetworkStreamer.cpp
```cpp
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
        m_downloadedBytes = startByteOffset;
    } else {
        m_bytesToSkip = 0;
        m_downloadedBytes = 0;
    }

    m_reply = m_manager->get(request);
    connect(m_reply, &QNetworkReply::sslErrors, this, [this](const QList<QSslError>&) {
        if (m_reply) m_reply->ignoreSslErrors();
    });
    m_reply->setReadBufferSize(512 * 1024);
    m_isPaused = false;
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
    m_isPaused = false;
    m_bytesToSkip = 0;
    m_readyChunks.clear();
    m_chunksInFlight = 0;
    m_currentChunkData.clear();
    m_currentChunkData.squeeze();
    m_aesKey.clear();
    m_loadedKeyUrl = QUrl();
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
    m_isPaused = false;
    m_bytesToSkip = 0;
    m_readyChunks.clear();
    m_chunksInFlight = 0;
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

    uint64_t currentMediaSeq = 0;
    QRegularExpressionMatch seqMatch = seqRegex.match(manifestData);
    if (seqMatch.hasMatch()) {
        currentMediaSeq = seqMatch.captured(1).toULongLong();
    }
    m_baseMediaSequence = currentMediaSeq;
    m_nextEmitSequence = currentMediaSeq;
    m_readyChunks.clear();
    m_chunksInFlight = 0;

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
            Logger::Log(LogLevel::INFO, "AES key downloaded successfully.");

            m_reply->deleteLater();
            m_reply = nullptr;

            StartChunkDownload();
        } else {
            Logger::Log(LogLevel::ERROR, "Failed to download AES key.");
            if (m_reply) {
                m_reply->deleteLater();
                m_reply = nullptr;
            }
        }
    });
}

void NetworkStreamer::DownloadNextChunk() {
    if (m_isPaused) {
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
    if (m_isPaused) return;

    if (m_streamType == StreamType::DirectHttp && m_totalFileSize == 0) {
        int statusCode = m_reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (statusCode == 206) {
            m_bytesToSkip = 0; // Range header was respected by server
            QByteArray cr = m_reply->rawHeader("Content-Range");
            if (!cr.isEmpty()) {
                int slashIdx = cr.lastIndexOf('/');
                if (slashIdx != -1) {
                    m_totalFileSize = cr.mid(slashIdx + 1).toLongLong();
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
            if (!m_isPaused && !m_chunkQueue.isEmpty()) {
                DownloadNextChunk();
            } else if (m_chunkQueue.isEmpty() && m_readyChunks.empty() && m_chunksInFlight == 0) {
                emit DownloadFinished();
            }
        }
        return;
    }

    QByteArray newData = reply->readAll();
    if (m_streamType == StreamType::DirectHttp) {
        if (m_bytesToSkip > 0) {
            qint64 skipNow = std::min<qint64>(static_cast<qint64>(newData.size()), m_bytesToSkip);
            newData.remove(0, skipNow);
            m_bytesToSkip -= skipNow;
        }
        if (!newData.isEmpty()) {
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

    uint64_t seq = completedChunk.mediaSequence;
    uint64_t currentGen = m_streamGeneration.load(std::memory_order_relaxed);

    m_downloadedPositionSec += completedChunk.durationSec;
    if (m_downloadedPositionSec - m_currentPlaybackSec >= BUFFER_AHEAD_MAX) {
        PauseDownload();
    }

    // --- PIPELINING: Скачивание следующего чанка запускаем СРАЗУ, не дожидаясь окончания дешифровки! ---
    if (!m_isPaused && !m_chunkQueue.isEmpty()) {
        DownloadNextChunk();
    }

    if (completedChunk.isEncrypted) {
        // Защита от мусорных HTML-страниц от ВК
        if (chunkData.startsWith("<!DOCTYPE") || chunkData.startsWith("<html")) {
            Logger::Log(LogLevel::ERROR, "NetworkStreamer: Returned HTML instead of audio!");
            DeliverChunk(seq, QByteArray(), currentGen, false);
            return;
        }

        m_chunksInFlight++;
        QByteArray key = m_aesKey;
        QByteArray iv = completedChunk.iv;
        QPointer<NetworkStreamer> safeThis(this);

        QThreadPool::globalInstance()->start([safeThis, chunkData = std::move(chunkData), key, iv, seq, currentGen]() mutable {
            if (chunkData.isEmpty() || !safeThis || safeThis->m_streamGeneration.load(std::memory_order_relaxed) != currentGen) {
                if (safeThis) {
                    QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, seq, currentGen]() {
                        if (safeThis) safeThis->DeliverChunk(seq, QByteArray(), currentGen, true);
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
                                uint64_t tempSeq = seq;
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
                    QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, seq, currentGen]() {
                        if (safeThis) safeThis->DeliverChunk(seq, QByteArray(), currentGen, true);
                    }, Qt::QueuedConnection);
                }
                return;
            }

            QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, chunkData = std::move(chunkData), seq, currentGen]() mutable {
                if (safeThis) {
                    safeThis->DeliverChunk(seq, std::move(chunkData), currentGen, true);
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
        DeliverChunk(seq, std::move(chunkData), currentGen, false);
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
    if (m_isPaused) {
        if (m_streamType == StreamType::DirectHttp) {
            if (m_totalFileSize > 0 && m_trackDurationSec > 0) {
                if (m_downloadedPositionSec - m_currentPlaybackSec <= BUFFER_AHEAD_MIN) {
                    ResumeDownload();
                }
            }
        } else {
            if (m_downloadedPositionSec - m_currentPlaybackSec <= BUFFER_AHEAD_MIN) {
                ResumeDownload();
            }
        }
    }
}

void NetworkStreamer::PauseDownload() {
    if (!m_isPaused) {
        m_isPaused = true;
        Logger::Log(LogLevel::INFO, "Buffer window limit reached (downloaded=" +
                    std::to_string(m_downloadedPositionSec) + "s, pos=" +
                    std::to_string(m_currentPlaybackSec) + "s). Pausing network read.");
    }
}

void NetworkStreamer::ResumeDownload() {
    if (m_isPaused) {
        m_isPaused = false;
        Logger::Log(LogLevel::INFO, "Buffer window below threshold (downloaded=" +
                    std::to_string(m_downloadedPositionSec) + "s, pos=" +
                    std::to_string(m_currentPlaybackSec) + "s). Resuming network read.");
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
}

void NetworkStreamer::OnErrorOccurred(QNetworkReply::NetworkError code) {
    if (m_reply) {
        std::string err = m_reply->errorString().toStdString();
        Logger::Log(LogLevel::ERROR, "Network error (" + std::to_string(code) + "): " + err);
        emit DownloadError(err);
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

    if (m_streamType == StreamType::DirectHttp) {
        if (m_totalFileSize > 0 && m_trackDurationSec > 0) {
            m_downloadedBytes = 0;
            m_seekStartSec = targetSeconds;
            m_downloadedPositionSec = targetSeconds;
            m_currentPlaybackSec = targetSeconds;
            m_isPaused = false;
            qint64 targetByte = static_cast<qint64>((targetSeconds / m_trackDurationSec) * m_totalFileSize);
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
        for (int i = targetIndex; i < m_hlsChunks.size(); ++i) {
            m_chunkQueue.enqueue(m_hlsChunks[i]);
        }
        m_nextEmitSequence = m_hlsChunks[targetIndex].mediaSequence;
        m_readyChunks.clear();
        m_chunksInFlight = 0;
        m_isPaused = false;
        m_currentPlaybackSec = targetSeconds;
        m_downloadedPositionSec = accumulatedTime;

        double skipSeconds = targetSeconds - accumulatedTime;
        if (skipSeconds < 0.0) skipSeconds = 0.0;

        emit ExactSeekOffset(skipSeconds);

        Logger::Log(LogLevel::INFO, "NetworkStreamer: Jumping to chunk " + std::to_string(targetIndex) + ". Skip PCM: " + std::to_string(skipSeconds) + "s");
        DownloadNextChunk();
    }
    else if (m_streamType == StreamType::EncryptedMonolith) {
        Logger::Log(LogLevel::WARNING, "NetworkStreamer: Monolith seek pending implementation.");
    }
}
```

## File: services/network/NetworkStreamer.h
```c
#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QByteArray>
#include <QQueue>
#include <QUrl>
#include <QStringList>
#include <string>
#include <atomic>
#include <map>

extern "C" {
#include "aes.h"
}

enum class StreamType {
    Unknown,
    DirectHttp,         // Открытые MP3
    HlsUnencrypted,     // Обычный m3u8
    HlsEncrypted,       // Зашифрованный m3u8
    EncryptedMonolith   // Зашифрованный m3u8, 1 чанк
};

struct HlsChunk {
    QUrl url;
    double durationSec = 0.0;
    bool isEncrypted = false;
    QUrl keyUrl;
    QByteArray iv;
    uint64_t mediaSequence = 0;
};

class NetworkStreamer : public QObject {
    Q_OBJECT
public:
    explicit NetworkStreamer(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~NetworkStreamer();

    void StartDownload(const std::string& url);
    void StartDownloadWithOffset(const std::string& url, qint64 startByteOffset);
    void StopDownload();
    void SeekTo(double targetSeconds);
    
    void SetTrackDuration(int durationSec) { m_trackDurationSec = durationSec; }
    bool IsPaused() const { return m_isPaused; }
    void UpdatePlaybackPosition(double currentSeconds);

signals:
    void DataReceived(const QByteArray& data);
    void DownloadFinished();
    void DownloadError(const std::string& errorString);
    void ExactSeekOffset(double skipSeconds);

public slots:
    void PauseDownload();
    void ResumeDownload();

private slots:
    void OnReadyRead();
    void OnChunkFinished();
    void OnErrorOccurred(QNetworkReply::NetworkError code);

private:
    void ParseM3u8(const QString& manifestData, const QUrl& baseUrl);
    void DownloadNextChunk();
    void DownloadKey(const QUrl& keyUrl);
    void StartChunkDownload();
    void DeliverChunk(uint64_t seq, QByteArray data, uint64_t currentGen, bool wasEncrypted);
    void AbortInFlightChunks();

    bool m_isPaused = false;
    QNetworkAccessManager* m_manager;
    QNetworkReply* m_reply;

    // --- ПЕРЕМЕННЫЕ РОУТИНГА ---
    StreamType m_streamType = StreamType::Unknown;
    QUrl m_baseUrl;
    qint64 m_totalFileSize = 0;
    int m_trackDurationSec = 0;
    qint64 m_downloadedBytes = 0;
    qint64 m_bytesToSkip = 0;
    double m_seekStartSec = 0.0;

    // --- ПЕРЕМЕННЫЕ ДЛЯ HLS ---
    QQueue<HlsChunk> m_chunkQueue;
    QVector<HlsChunk> m_hlsChunks;
    HlsChunk m_currentChunk;
    uint64_t m_baseMediaSequence = 0;
    QUrl m_loadedKeyUrl;
    QByteArray m_aesKey;
    QByteArray m_currentChunkData; // Буфер для накопления целого чанка
    double m_pendingSeekPos = -1.0;
    std::atomic<uint64_t> m_streamGeneration{0};

    // --- PIPELINING & REORDER BUFFER ---
    uint64_t m_nextEmitSequence = 0;
    std::map<uint64_t, QByteArray> m_readyChunks;
    int m_chunksInFlight = 0;

    // --- TIME-BASED BUFFER WINDOW THROTTLING ---
    double m_downloadedPositionSec = 0.0;
    double m_currentPlaybackSec = 0.0;
    static constexpr double BUFFER_AHEAD_MAX = 40.0; // Максимум 40 сек запаса вперед
    static constexpr double BUFFER_AHEAD_MIN = 15.0; // Порог возобновления скачивания
};
```

## File: services/session/PlaybackSessionService.cpp
```cpp
#include "PlaybackSessionService.h"
#include "core/audio/IAudioEngine.h"
#include "core/playlist/PlaylistManager.h"
#include "core/audio/playback/PlaybackController.h"
#include "services/config/ConfigurationService.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"

#include <QFile>
#include <QDir>
#include <QSet>

void PlaybackSessionService::RestoreSessionState(IAudioEngine& audio,
                                                 PlaylistManager& playlist,
                                                 PlaybackController& playbackCtrl,
                                                 const ConfigurationService& config) {
    playlist.SetRepeatMode(config.GetRepeatMode());
    audio.SetVolume(config.GetVolume());
    audio.SetCrossfadeEnabled(config.GetCrossfadeEnabled());
    audio.SetCrossfadeDurationMs(config.GetCrossfadeDurationMs());
    playbackCtrl.SetCrossfadeEnabled(config.GetCrossfadeEnabled());
    playbackCtrl.SetStartPaused(!config.GetAutoPlay());
}

void PlaybackSessionService::SaveSessionState(const std::string& activeSource,
                                              IAudioEngine& audio,
                                              PlaylistManager& playlist,
                                              DatabaseManager& dbManager,
                                              ConfigurationService& config) {
    Logger::Log(LogLevel::INFO, "PlaybackSessionService: Saving session state...");
    config.SetVolume(audio.GetVolume());
    config.SetShuffle(playlist.IsShuffle());
    config.SetRepeatMode(playlist.GetRepeatMode());
    if (!activeSource.empty()) {
        config.SetActiveSource(activeSource);
    }

    if (!activeSource.empty() && playlist.HasTracks()) {
        std::string currentTrackId = playlist.GetCurrentTrack().id;
        int currentIndex = playlist.GetCurrentAbsoluteIndex();
        double currentPos = audio.GetPositionSeconds();
        dbManager.SaveSourceSession(activeSource, currentTrackId, currentIndex, currentPos);
        dbManager.SaveQueue(playlist.GetAllTracks(), activeSource, false);
        if (playlist.IsShuffle()) {
            dbManager.SaveQueue(playlist.GetQueueTracks(), activeSource, true);
        }
    }
}

std::optional<SourceSession> PlaybackSessionService::LoadSessionForSource(const std::string& source,
                                                                         DatabaseManager& dbManager,
                                                                         const ConfigurationService& config) {
    int savePosMode = config.GetSavePositionMode();
    if (savePosMode > 0) {
        return dbManager.LoadSourceSession(source);
    }
    return std::nullopt;
}

bool PlaybackSessionService::PopulatePlaylistFromStorage(const std::string& activeSource,
                                                         bool isOnline,
                                                         DatabaseManager& dbManager,
                                                         PlaylistManager& playlist,
                                                         const ConfigurationService& config) {
    if (playlist.HasTracks()) return true;

    std::vector<Track> cachedTracks;
    if (activeSource == "All") {
        cachedTracks = dbManager.LoadAllSourcesTracks();
    } else if (activeSource.rfind("Custom:", 0) == 0) {
        std::string plName = activeSource.substr(7);
        int plId = -1;
        cachedTracks = dbManager.LoadPlaylistTracksByName(plName, plId);
        if (plId == -1) {
            cachedTracks = dbManager.LoadTracks("VK");
        }
    } else {
        cachedTracks = dbManager.LoadTracks(activeSource);
    }

    if (isOnline) {
        for (const auto& t : cachedTracks) {
            playlist.AddTrack(t);
        }
    } else {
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

        for (const auto& t : cachedTracks) {
            QString safeBase = QString::fromStdString(t.GetSafeFilename()).toLower();
            if (downloadedFiles.contains(safeBase + ".mp3") ||
                downloadedFiles.contains(safeBase + ".aac")) {
                playlist.AddTrack(t);
            }
        }
    }

    if (config.GetShuffle()) {
        std::vector<std::string> savedQueue = dbManager.LoadQueueIds(activeSource, true);
        if (!savedQueue.empty()) playlist.RestoreShuffleQueue(savedQueue);
        else playlist.SetShuffle(true);
    }

    return playlist.HasTracks();
}

void PlaybackSessionService::ApplySessionToPlayback(const SourceSession& session,
                                                    int savePosMode,
                                                    PlaylistManager& playlist,
                                                    PlaybackController& playbackCtrl) {
    const auto& allTracks = playlist.GetAllTracks();
    int targetIndex = -1;

    // 1. Поиск по trackId
    if (!session.trackId.empty()) {
        for (size_t i = 0; i < allTracks.size(); ++i) {
            if (allTracks[i].id == session.trackId) {
                targetIndex = static_cast<int>(i);
                break;
            }
        }
    }

    // 2. Фолбэк на trackIndex
    if (targetIndex < 0 && session.trackIndex >= 0 && session.trackIndex < static_cast<int>(allTracks.size())) {
        targetIndex = session.trackIndex;
    }

    // 3. Выставляем сохраненную позицию, если режим 2 (track + time)
    if (savePosMode == 2 && session.positionSeconds > 0.0) {
        playbackCtrl.SetSavedPosition(session.positionSeconds, session.trackId);
    } else {
        playbackCtrl.SetSavedPosition(0.0, "");
    }

    if (targetIndex >= 0 && targetIndex < static_cast<int>(allTracks.size())) {
        playlist.JumpTo(targetIndex);
    } else {
        playlist.OnTrackRequested(playlist.GetCurrentTrack());
    }
}
```

## File: services/session/PlaybackSessionService.h
```c
#pragma once

#include <string>
#include <optional>
#include <vector>
#include "services/database/DatabaseManager.h"

class IAudioEngine;
class PlaylistManager;
class PlaybackController;
class ConfigurationService;
struct Track;

class PlaybackSessionService {
public:
    PlaybackSessionService() = default;
    ~PlaybackSessionService() = default;

    void RestoreSessionState(IAudioEngine& audio,
                             PlaylistManager& playlist,
                             PlaybackController& playbackCtrl,
                             const ConfigurationService& config);

    void SaveSessionState(const std::string& activeSource,
                          IAudioEngine& audio,
                          PlaylistManager& playlist,
                          DatabaseManager& dbManager,
                          ConfigurationService& config);

    std::optional<SourceSession> LoadSessionForSource(const std::string& source,
                                                     DatabaseManager& dbManager,
                                                     const ConfigurationService& config);

    bool PopulatePlaylistFromStorage(const std::string& activeSource,
                                     bool isOnline,
                                     DatabaseManager& dbManager,
                                     PlaylistManager& playlist,
                                     const ConfigurationService& config);

    void ApplySessionToPlayback(const SourceSession& session,
                                int savePosMode,
                                PlaylistManager& playlist,
                                PlaybackController& playbackCtrl);
};
```

## File: ui/IUiController.h
```c
#pragma once

#include <QObject>
#include <string>
#include <vector>
#include <functional>

struct Track;
class IAudioProvider;

enum class UiMode {
    TUI,        // FTXUI современный терминальный интерфейс
    CLI,        // UltimateRenderer консольный интерфейс
    CLI_LIGHT,  // Минимальный легковесный консольный интерфейс (заготовка)
    ANDROID_UI  // Qt Quick / QML интерфейс для Android
};

// ==============================================================================
// IUiController
// ------------------------------------------------------------------------------
// Абстрактный базовый интерфейс контроллера пользовательского интерфейса.
// Полностью изолирует ядро (ApplicationCore) от конкретных реализаций UI
// (FTXUI, UltimateRenderer, Light CLI, а в будущем — Desktop GUI и Android).
// ==============================================================================
class IUiController : public QObject {
    Q_OBJECT
public:
    explicit IUiController(QObject* parent = nullptr) : QObject(parent) {}
    ~IUiController() override = default;

    virtual void Start() = 0;
    virtual void Stop() = 0;
    virtual void SetStatusMessage(const std::string& msg) = 0;

    virtual void SetCurrentProvider(IAudioProvider* provider) { Q_UNUSED(provider); }
    virtual void SetWaitingAuth(bool waiting) { Q_UNUSED(waiting); }
    virtual void OnTrackChanged(const Track& track) { Q_UNUSED(track); }
    virtual void OnAudioFetched(const std::vector<Track>& tracks) { Q_UNUSED(tracks); }
    virtual void OnFinishedFetching() {}

    std::function<void(bool)> OnGaplessModeChanged;

signals:
    void QuitRequested();
    void OfflineModeRequested();
    void SourceChanged(const std::string& sourceName);
    void LogoutRequested(const std::string& service);
};
```

## File: ui/UiFactory.cpp
```cpp
#include "ui/UiFactory.h"
#include "core/ApplicationCore.h"
#include "core/audio/IAudioEngine.h"
#include "utils/logger/Logger.h"

#ifdef ENABLE_FTXUI
#include "ui/tui/TuiController.h"
#endif

#include "ui/console/core/ConsoleController.h"
#include "ui/console/light/LightConsoleController.h"
#include "ui/android/AndroidUiController.h"
#include "core/auth/router/SourceRouter.h"

std::unique_ptr<IUiController> UiFactory::Create(UiMode mode, ApplicationCore& core) {
    switch (mode) {
        case UiMode::ANDROID_UI: {
            Logger::Log(LogLevel::INFO, "UiFactory: Creating Android UI controller (QML)");
            return std::make_unique<ui::android::AndroidUiController>(core);
        }
        case UiMode::TUI: {
#ifdef ENABLE_FTXUI
            Logger::Log(LogLevel::INFO, "UiFactory: Creating TUI controller (FTXUI)");
            return std::make_unique<tui::TuiController>(
                core.GetAudio(),
                core.GetPlaylist(),
                core.GetRouter(),
                core.GetDbManager(),
                core.GetDownloader(),
                core.GetLyricsFetcher(),
                core.GetPlaybackCtrl(),
                core.GetNetworkManager(),
                core.GetConfigService()
            );
#else
            Logger::Log(LogLevel::WARNING, "UiFactory: TUI (FTXUI) was disabled at build time. Falling back to CLI mode.");
            [[fallthrough]];
#endif
        }
        case UiMode::CLI: {
            Logger::Log(LogLevel::INFO, "UiFactory: Creating CLI controller (UltimateRenderer)");
            OAuthManager* authMgr = core.GetAuthManager();
            if (!authMgr) {
                Logger::Log(LogLevel::ERROR, "UiFactory: OAuthManager is null when creating ConsoleController");
                return nullptr;
            }
            auto console = std::make_unique<ConsoleController>(
                core.GetAudio(),
                core.GetPlaylist(),
                *authMgr,
                core.GetDbManager(),
                core.GetDownloader(),
                core.GetLyricsFetcher(),
                core.GetNetworkManager()
            );
            console->SetSourceRouter(&core.GetRouter());
            return console;
        }
        case UiMode::CLI_LIGHT: {
            Logger::Log(LogLevel::INFO, "UiFactory: Creating CLI_LIGHT controller (Lightweight Line CLI)");
            return std::make_unique<LightConsoleController>(
                core.GetAudio(),
                core.GetPlaylist(),
                core.GetDbManager(),
                core.GetDownloader(),
                core.GetLyricsFetcher(),
                core.GetNetworkManager()
            );
        }
    }
    return nullptr;
}
```

## File: ui/UiFactory.h
```c
#pragma once

#include <memory>
#include "ui/IUiController.h"

class ApplicationCore;

// ==============================================================================
// UiFactory
// ------------------------------------------------------------------------------
// Фабрика создания пользовательского интерфейса (FTXUI, CLI, CLI-Light).
// Поддерживает сборку с отключенным FTXUI (-DENABLE_FTXUI=OFF).
// ==============================================================================
class UiFactory {
public:
    static std::unique_ptr<IUiController> Create(UiMode mode, ApplicationCore& core);
};
```

## File: utils/buffer/RingBuffer.cpp
```cpp
#include "RingBuffer.h"
#include <algorithm>
#include <cstring>

RingBuffer::RingBuffer(size_t size) {
    Init(size);
}

RingBuffer::RingBuffer() = default;

void RingBuffer::Init(size_t size) {
    m_capacity = size + 1;
    m_buffer.resize(m_capacity);
    m_readPos.store(0, std::memory_order_relaxed);
    m_writePos.store(0, std::memory_order_relaxed);
}

void RingBuffer::Clear() {
    m_readPos.store(0, std::memory_order_relaxed);
    m_writePos.store(0, std::memory_order_relaxed);
}

size_t RingBuffer::GetAvailableRead() const {
    size_t w = m_writePos.load(std::memory_order_acquire);
    size_t r = m_readPos.load(std::memory_order_relaxed);
    if (w >= r) {
        return w - r;
    }
    return m_capacity - r + w;
}

size_t RingBuffer::GetAvailableWrite() const {
    size_t w = m_writePos.load(std::memory_order_relaxed);
    size_t r = m_readPos.load(std::memory_order_acquire);
    if (w >= r) {
        return m_capacity - 1 - (w - r);
    }
    return r - w - 1;
}

size_t RingBuffer::Write(const uint8_t* data, size_t sizeToWrite) {
    size_t r = m_readPos.load(std::memory_order_acquire);
    size_t w = m_writePos.load(std::memory_order_relaxed);

    size_t availableWrite;
    if (w >= r) {
        availableWrite = m_capacity - 1 - (w - r);
    } else {
        availableWrite = r - w - 1;
    }

    size_t actualWrite = std::min(sizeToWrite, availableWrite);
    if (actualWrite == 0) return 0; // Буфер переполнен

    size_t firstPart = std::min(actualWrite, m_capacity - w);
    std::memcpy(&m_buffer[w], data, firstPart);

    if (firstPart < actualWrite) {
        std::memcpy(&m_buffer[0], data + firstPart, actualWrite - firstPart);
    }

    // Сообщаем потоку чтения, что данные готовы
    m_writePos.store((w + actualWrite) % m_capacity, std::memory_order_release);

    return actualWrite;
}

size_t RingBuffer::Read(uint8_t* data, size_t sizeToRead) {
    size_t w = m_writePos.load(std::memory_order_acquire);
    size_t r = m_readPos.load(std::memory_order_relaxed);

    size_t availableRead;
    if (w >= r) {
        availableRead = w - r;
    } else {
        availableRead = m_capacity - r + w;
    }

    size_t actualRead = std::min(sizeToRead, availableRead);
    if (actualRead == 0) return 0; // Буфер пуст

    // Читаем первую часть
    size_t firstPart = std::min(actualRead, m_capacity - r);
    std::memcpy(data, &m_buffer[r], firstPart);

    // Дочитываем с начала буфера
    if (firstPart < actualRead) {
        std::memcpy(data + firstPart, &m_buffer[0], actualRead - firstPart);
    }

    // Сообщаем потоку записи, что место освободилось
    m_readPos.store((r + actualRead) % m_capacity, std::memory_order_release);

    return actualRead;
}
```

## File: utils/buffer/RingBuffer.h
```c
#pragma once
#include <vector>
#include <atomic>
#include <cstdint>

class RingBuffer {
public:
    explicit RingBuffer(size_t size);
    RingBuffer();

    // передача данных (вызывается фоновым потоком скачивания)
    size_t Write(const uint8_t* data, size_t sizeToWrite);

    // сбор данных (вызывается аудио-потоком)
    size_t Read(uint8_t* data, size_t sizeToRead);

    // Узнать, сколько байт доступно для чтения
    size_t GetAvailableRead() const;
    
    // Узнать, сколько свободного места осталось
    size_t GetAvailableWrite() const;

    // методы инициализации
    void Init(size_t size);

    // методы очистки
    void Clear();

private:
    std::vector<uint8_t> m_buffer;
    size_t m_capacity = 0;

    // Lock-free счетчики
    alignas(64) std::atomic<size_t> m_writePos{0};
    alignas(64) std::atomic<size_t> m_readPos{0};
};
```

## File: utils/env/EnvParser.cpp
```cpp
#include "EnvParser.h"
#include "utils/logger/Logger.h"
#include <QFile>
#include <QTextStream>

QMap<QString, QString> EnvParser::Parse(const QString& filePath) {
    QMap<QString, QString> env;
    QFile file(filePath);
    if (file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QTextStream in(&file);
        while (!in.atEnd()) {
            QString line = in.readLine().trimmed();
            if (line.isEmpty() || line.startsWith("#")) continue;
            int idx = line.indexOf('=');
            if (idx != -1) {
                QString key = line.left(idx).trimmed();
                QString value = line.mid(idx + 1).trimmed();
                if (value.startsWith('"') && value.endsWith('"')) {
                    value = value.mid(1, value.length() - 2);
                }
                env[key] = value;
            }
        }
    } else {
        Logger::Log(LogLevel::WARNING, "EnvParser: .env file not found at " + filePath.toStdString());
    }
    return env;
}
```

## File: utils/env/EnvParser.h
```c
#pragma once
#include <QString>
#include <QMap>

class EnvParser {
public:
    static QMap<QString, QString> Parse(const QString& filePath);
};
```

## File: utils/logger/Logger.cpp
```cpp
#define _CRT_SECURE_NO_WARNINGS
#include "Logger.h" // Обязательно подключаем заголовок
#include "utils/path/PathManager.h"
#include <iostream>
#include <fstream>
#include <filesystem>
#include <chrono>
#include <iomanip>
#include <sstream>

#if defined(Q_OS_ANDROID) || defined(__ANDROID__)
#include <android/log.h>
#endif

namespace fs = std::filesystem;

static std::ofstream logFile;
std::mutex Logger::s_mutex;

// Инициализация минимального уровня логов
std::atomic<LogLevel> Logger::s_minLogLevel = LogLevel::INFO;
std::atomic<bool> Logger::s_consoleOutputEnabled = true;
Logger::LogCallback Logger::s_callback = nullptr;

void Logger::SetLogCallback(LogCallback callback) {
    std::lock_guard<std::mutex> lock(s_mutex);
    s_callback = std::move(callback);
}

void Logger::Init() {
    PathManager::Init();
    std::string logPath = PathManager::GetLogFilePath().toStdString();

    // Открываем файл
    logFile.open(logPath, std::ios::out | std::ios::trunc);

    if (!logFile.is_open()) {
        std::cerr << "[ERROR] Failed to open log file at " << logPath << std::endl;
    }
}

void Logger::SetMinLogLevel(LogLevel level) {
    s_minLogLevel.store(level, std::memory_order_relaxed);
}

void Logger::Log(LogLevel level, const std::string& message) {
    // --- 1. Ограничение вывода через макросы (Compile-time) ---
    // Если собираем в Release (NDEBUG) и хотим видеть только ошибки:
    //#ifdef NDEBUG
    //    if (level != LogLevel::ERROR) return;
    //#endif

    // --- 2. Ограничение вывода через переменную (Runtime) ---
    // Так как enum: DEBUG=0, INFO=1, WARNING=2, ERROR=3
    // Если текущий уровень меньше установленного порога, просто выходим
    if (level < s_minLogLevel.load(std::memory_order_relaxed)) {
        return;
    }

    // Получаем текущее время
    auto now = std::chrono::system_clock::now();
    auto in_time_t = std::chrono::system_clock::to_time_t(now);

    // Потокобезопасное форматирование времени в строку [HH:MM:SS]
    std::tm timeInfo{};
#if defined(_WIN32)
    localtime_s(&timeInfo, &in_time_t);
#else
    localtime_r(&in_time_t, &timeInfo);
#endif

    char timeBuf[32];
    std::strftime(timeBuf, sizeof(timeBuf), "[%H:%M:%S] ", &timeInfo);
    std::string timeStr = timeBuf;

    std::string levelStr;
    switch (level) {
        case LogLevel::DEBUG:   levelStr = "[DEBUG] "; break;
        case LogLevel::INFO:    levelStr = "[INFO] "; break;
        case LogLevel::WARNING: levelStr = "[WARN] "; break;
        case LogLevel::ERROR:   levelStr = "[ERROR] "; break;
    }

    std::string fullMessage = timeStr + levelStr + message;
    std::string clearUi = "\r\033[2K\033[1A\r\033[2K";

    LogCallback cb = nullptr;
    {
        std::lock_guard<std::mutex> lock(s_mutex);

        if (s_consoleOutputEnabled.load(std::memory_order_relaxed)) {
            if (level == LogLevel::ERROR) {
                std::cerr << clearUi << fullMessage << "\n\n> ";
                std::cerr.flush();
            } else {
                std::cout << clearUi << fullMessage << "\n\n> ";
                std::cout.flush();
            }
        }

        // В файл логируем всё, что прошло фильтр
        if (logFile.is_open()) {
            logFile << fullMessage << std::endl;
            logFile.flush();
        }

        cb = s_callback;
    }

#if defined(Q_OS_ANDROID) || defined(__ANDROID__)
    android_LogPriority prio = ANDROID_LOG_INFO;
    switch (level) {
        case LogLevel::DEBUG:   prio = ANDROID_LOG_DEBUG; break;
        case LogLevel::INFO:    prio = ANDROID_LOG_INFO; break;
        case LogLevel::WARNING: prio = ANDROID_LOG_WARN; break;
        case LogLevel::ERROR:   prio = ANDROID_LOG_ERROR; break;
    }
    __android_log_print(prio, "VKAudioPlayer", "%s", message.c_str());
#endif

    // Вызываем callback ВНЕ мьютекса, чтобы избежать взаимоблокировки (deadlock)
    if (cb) {
        cb(level, message);
    }
}

void Logger::SetConsoleOutputEnabled(bool enabled) {
    s_consoleOutputEnabled.store(enabled, std::memory_order_relaxed);
}

void Logger::Close() {
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_callback = nullptr;
    }
    if (logFile.is_open()) {
        logFile.close();
    }
}
```

## File: utils/logger/Logger.h
```c
#pragma once
#include <string>
#include <mutex>
#include <functional>
#include <atomic>

#ifdef _WIN32
#undef ERROR
#endif

enum class LogLevel { DEBUG, INFO, WARNING, ERROR };

class Logger {
public:
    using LogCallback = std::function<void(LogLevel level, const std::string& message)>;

    static void Init();
    static void Log(LogLevel level, const std::string& message);
    static void Close();
    static std::mutex& GetMutex() { return s_mutex; }

    static void SetMinLogLevel(LogLevel level);
    static void SetConsoleOutputEnabled(bool enabled);
    static void SetLogCallback(LogCallback callback);
private:
    static std::mutex s_mutex;
    static std::atomic<LogLevel> s_minLogLevel;
    static std::atomic<bool> s_consoleOutputEnabled;
    static LogCallback s_callback;
};
```

## File: utils/parser/Id3Utils.h
```c
#pragma once
#include <cstdint>
#include <cstddef>
#include <QByteArray>

/**
 * @brief Общие утилиты для работы с заголовками и метаданными ID3v2
 * (DRY-утилита с корректной побитовой маской 0x7F для SyncSafe целых чисел).
 */
namespace Id3Utils {

/**
 * @brief Парсит 4-байтовое SyncSafe целое число в uint32_t (каждый байт содержит 7 значащих бит).
 * @param data Указатель на массив как минимум из 4 байт.
 */
inline uint32_t ParseSyncSafeSize(const uint8_t* data) noexcept {
    if (!data) return 0;
    return ((static_cast<uint32_t>(data[0]) & 0x7F) << 21) |
           ((static_cast<uint32_t>(data[1]) & 0x7F) << 14) |
           ((static_cast<uint32_t>(data[2]) & 0x7F) << 7)  |
           (static_cast<uint32_t>(data[3]) & 0x7F);
}

/**
 * @brief Проверяет наличие ID3v2 заголовка и возвращает полный размер тега (10 байт заголовка + размер данных).
 * @param data Указатель на входной буфер.
 * @param size Размер входного буфера.
 * @return Полный размер ID3v2 блока в байтах, либо 0, если заголовок отсутствует или некорректен.
 */
inline size_t ParseHeaderTotalSize(const uint8_t* data, size_t size) noexcept {
    if (!data || size < 10) return 0;
    if (data[0] == 'I' && data[1] == 'D' && data[2] == '3') {
        uint32_t tagSize = ParseSyncSafeSize(data + 6);
        return 10 + static_cast<size_t>(tagSize);
    }
    return 0;
}

/**
 * @brief Формирует 4-байтовый SyncSafe QByteArray из 32-битного целого числа.
 */
inline QByteArray MakeSyncSafe(uint32_t size) {
    QByteArray b(4, 0);
    b[0] = static_cast<char>((size >> 21) & 0x7F);
    b[1] = static_cast<char>((size >> 14) & 0x7F);
    b[2] = static_cast<char>((size >> 7) & 0x7F);
    b[3] = static_cast<char>(size & 0x7F);
    return b;
}

} // namespace Id3Utils
```

## File: utils/parser/MpegTsDemuxer.cpp
```cpp
#include "MpegTsDemuxer.h"
#include "Id3Utils.h"
#include "utils/logger/Logger.h"
#include <algorithm>
#include <cstring>
#include <QString>

MpegTsDemuxer::MpegTsDemuxer(PayloadCallback callback) : m_callback(callback) {}

void MpegTsDemuxer::Reset(bool preserveFormat) {
    m_buffer.clear();
    m_audioPid = 0x1FFF;
    m_id3BytesToSkip = 0;
    m_fmp4SampleSizes.clear();
    m_fmp4SampleIdx = 0;
    m_fmp4DefaultSampleSize = 0;
    if (!preserveFormat) {
        m_format = AudioFormat::Unknown;
        m_isTsStreamDetermined = false;
        m_isTsStream = false;
        m_isFmp4Stream = false;
    }
}

AudioFormat MpegTsDemuxer::DetectAudioFormat(const uint8_t* data, size_t size) {
    if (!data || size < 2) return AudioFormat::Unknown;
    for (size_t i = 0; i + 1 < size; ++i) {
        if (data[i] == 0xFF) {
            uint8_t b1 = data[i + 1];
            // MP3: check standard sync words (MPEG-1 / MPEG-2 Layer III: bits 2..1 are 01)
            if ((b1 & 0xE0) == 0xE0 && ((b1 >> 1) & 0x03) == 0x01) {
                return AudioFormat::MP3;
            }
            // ADTS (AAC): 12-bit sync (b1 & 0xF6) == 0xF0 (Layer == 00)
            if ((b1 & 0xF6) == 0xF0) {
                return AudioFormat::AAC_ADTS;
            }
        }
    }
    return AudioFormat::Unknown;
}

void MpegTsDemuxer::DetermineStreamType(const uint8_t* data, size_t size) {
    if (!m_isTsStreamDetermined && data && size >= 8) {
        // 1. Проверяем сигнатуры боксов ISO BMFF / fMP4 (SoundCloud HLS)
        uint32_t boxType = (static_cast<uint32_t>(data[4]) << 24) |
                           (static_cast<uint32_t>(data[5]) << 16) |
                           (static_cast<uint32_t>(data[6]) << 8)  |
                            static_cast<uint32_t>(data[7]);
        if (boxType == 0x73747970 /* styp */ ||
            boxType == 0x6D6F6F66 /* moof */ ||
            boxType == 0x66747970 /* ftyp */) {
            m_isFmp4Stream = true;
            m_isTsStream = false;
            m_format = AudioFormat::AAC_ADTS;
            m_isTsStreamDetermined = true;
            Logger::Log(LogLevel::INFO, "Demuxer: Detected fMP4 stream (SoundCloud HLS)");
            return;
        }

        // 2. Проверяем сигнатуры пакетов MPEG-TS (байт синхронизации 0x47 с шагом 188)
        size_t id3Size = Id3Utils::ParseHeaderTotalSize(data, size);
        const uint8_t* checkPtr = data + id3Size;
        size_t checkSize = (size > id3Size) ? (size - id3Size) : 0;
        if (checkSize >= 188 * 3) {
            bool found = false;
            for (size_t offset = 0; offset < std::min<size_t>(checkSize - 188 * 2, 188); ++offset) {
                if (checkPtr[offset] == 0x47 && checkPtr[offset + 188] == 0x47 &&
                    (offset + 376 >= checkSize || checkPtr[offset + 376] == 0x47)) {
                    found = true;
                    break;
                }
            }
            m_isTsStream = found;
            m_isTsStreamDetermined = true;
        } else if (checkSize >= 188 * 2) {
            bool found = false;
            for (size_t offset = 0; offset < std::min<size_t>(checkSize - 188, 188); ++offset) {
                if (checkPtr[offset] == 0x47 && checkPtr[offset + 188] == 0x47) {
                    found = true;
                    break;
                }
            }
            m_isTsStream = found;
            m_isTsStreamDetermined = true;
        }
    }
}

void MpegTsDemuxer::ParseMoov(const uint8_t* data, size_t size) {
    if (!data || size < 8) return;
    for (size_t i = 0; i + 8 <= size; ++i) {
        if (data[i] == 'e' && data[i+1] == 's' && data[i+2] == 'd' && data[i+3] == 's') {
            size_t p = i + 4;
            if (p + 4 <= size) p += 4; // Пропускаем версию и флаги esds
            while (p + 4 <= size) {
                uint8_t tag = data[p++];
                uint32_t len = 0;
                for (int b = 0; b < 4 && p < size; ++b) {
                    uint8_t c = data[p++];
                    len = (len << 7) | (c & 0x7F);
                    if (!(c & 0x80)) break;
                }
                if (tag == 0x05 && p + 2 <= size) { // DecSpecificInfoTag (AudioSpecificConfig)
                    uint8_t b0 = data[p];
                    uint8_t b1 = data[p+1];
                    m_fmp4Profile = (b0 >> 3) & 0x1F;
                    m_fmp4FreqIdx = ((b0 & 0x07) << 1) | ((b1 >> 7) & 0x01);
                    m_fmp4Channels = (b1 >> 3) & 0x0F;
                    Logger::Log(LogLevel::INFO, "Demuxer: Parsed AAC config from esds: profile=" +
                                std::to_string(m_fmp4Profile) + " freqIdx=" +
                                std::to_string(m_fmp4FreqIdx) + " channels=" +
                                std::to_string(m_fmp4Channels));
                    return;
                }
                if (tag != 0x03 && tag != 0x04) {
                    p += len;
                }
            }
            break;
        }
    }
}

void MpegTsDemuxer::ParseMoof(const uint8_t* data, size_t size) {
    size_t cursor = 0;
    while (cursor + 8 <= size) {
        uint32_t bSize = (static_cast<uint32_t>(data[cursor]) << 24) |
                         (static_cast<uint32_t>(data[cursor+1]) << 16) |
                         (static_cast<uint32_t>(data[cursor+2]) << 8) |
                          static_cast<uint32_t>(data[cursor+3]);
        uint32_t bType = (static_cast<uint32_t>(data[cursor+4]) << 24) |
                         (static_cast<uint32_t>(data[cursor+5]) << 16) |
                         (static_cast<uint32_t>(data[cursor+6]) << 8) |
                          static_cast<uint32_t>(data[cursor+7]);
        if (bSize < 8 || cursor + bSize > size) break;

        if (bType == 0x74726166 /* traf */) {
            size_t trafCursor = cursor + 8;
            size_t trafEnd = cursor + bSize;
            while (trafCursor + 8 <= trafEnd) {
                uint32_t subSize = (static_cast<uint32_t>(data[trafCursor]) << 24) |
                                   (static_cast<uint32_t>(data[trafCursor+1]) << 16) |
                                   (static_cast<uint32_t>(data[trafCursor+2]) << 8) |
                                    static_cast<uint32_t>(data[trafCursor+3]);
                uint32_t subType = (static_cast<uint32_t>(data[trafCursor+4]) << 24) |
                                   (static_cast<uint32_t>(data[trafCursor+5]) << 16) |
                                   (static_cast<uint32_t>(data[trafCursor+6]) << 8) |
                                    static_cast<uint32_t>(data[trafCursor+7]);
                if (subSize < 8 || trafCursor + subSize > trafEnd) break;

                if (subType == 0x74666864 /* tfhd */ && subSize >= 16) {
                    uint32_t flags = (static_cast<uint32_t>(data[trafCursor+9]) << 16) |
                                     (static_cast<uint32_t>(data[trafCursor+10]) << 8) |
                                      static_cast<uint32_t>(data[trafCursor+11]);
                    size_t tfhdPos = trafCursor + 16;
                    if ((flags & 0x01) && tfhdPos + 8 <= trafCursor + subSize) tfhdPos += 8;
                    if ((flags & 0x02) && tfhdPos + 4 <= trafCursor + subSize) tfhdPos += 4;
                    if ((flags & 0x08) && tfhdPos + 4 <= trafCursor + subSize) tfhdPos += 4;
                    if ((flags & 0x10) && tfhdPos + 4 <= trafCursor + subSize) {
                        m_fmp4DefaultSampleSize = (static_cast<uint32_t>(data[tfhdPos]) << 24) |
                                                  (static_cast<uint32_t>(data[tfhdPos+1]) << 16) |
                                                  (static_cast<uint32_t>(data[tfhdPos+2]) << 8) |
                                                   static_cast<uint32_t>(data[tfhdPos+3]);
                    }
                }
                else if (subType == 0x7472756E /* trun */ && subSize >= 16) {
                    uint32_t flags = (static_cast<uint32_t>(data[trafCursor+9]) << 16) |
                                     (static_cast<uint32_t>(data[trafCursor+10]) << 8) |
                                      static_cast<uint32_t>(data[trafCursor+11]);
                    uint32_t sampleCount = (static_cast<uint32_t>(data[trafCursor+12]) << 24) |
                                           (static_cast<uint32_t>(data[trafCursor+13]) << 16) |
                                           (static_cast<uint32_t>(data[trafCursor+14]) << 8) |
                                            static_cast<uint32_t>(data[trafCursor+15]);
                    size_t trunPos = trafCursor + 16;
                    if ((flags & 0x01) && trunPos + 4 <= trafCursor + subSize) trunPos += 4;
                    if ((flags & 0x04) && trunPos + 4 <= trafCursor + subSize) trunPos += 4;

                    m_fmp4SampleSizes.clear();
                    m_fmp4SampleSizes.reserve(sampleCount);
                    m_fmp4SampleIdx = 0;

                    for (uint32_t s = 0; s < sampleCount; ++s) {
                        if (flags & 0x100) trunPos += 4;
                        uint32_t sSize = m_fmp4DefaultSampleSize;
                        if (flags & 0x200) {
                            if (trunPos + 4 <= trafCursor + subSize) {
                                sSize = (static_cast<uint32_t>(data[trunPos]) << 24) |
                                        (static_cast<uint32_t>(data[trunPos+1]) << 16) |
                                        (static_cast<uint32_t>(data[trunPos+2]) << 8) |
                                         static_cast<uint32_t>(data[trunPos+3]);
                                trunPos += 4;
                            }
                        }
                        if (flags & 0x400) trunPos += 4;
                        if (flags & 0x800) trunPos += 4;
                        m_fmp4SampleSizes.push_back(sSize);
                    }
                }
                trafCursor += subSize;
            }
        }
        cursor += bSize;
    }
}

void MpegTsDemuxer::ProcessFmp4() {
    size_t cursor = 0;
    while (cursor + 8 <= m_buffer.size()) {
        uint32_t boxSize = (static_cast<uint32_t>(m_buffer[cursor]) << 24) |
                           (static_cast<uint32_t>(m_buffer[cursor+1]) << 16) |
                           (static_cast<uint32_t>(m_buffer[cursor+2]) << 8) |
                            static_cast<uint32_t>(m_buffer[cursor+3]);
        uint32_t boxType = (static_cast<uint32_t>(m_buffer[cursor+4]) << 24) |
                           (static_cast<uint32_t>(m_buffer[cursor+5]) << 16) |
                           (static_cast<uint32_t>(m_buffer[cursor+6]) << 8) |
                            static_cast<uint32_t>(m_buffer[cursor+7]);

        size_t headerSize = 8;
        size_t totalBoxSize = boxSize;
        if (boxSize == 1) {
            if (cursor + 16 > m_buffer.size()) break;
            uint64_t largeSize = 0;
            for (int i = 0; i < 8; ++i) largeSize = (largeSize << 8) | m_buffer[cursor + 8 + i];
            totalBoxSize = static_cast<size_t>(largeSize);
            headerSize = 16;
        } else if (boxSize == 0) {
            totalBoxSize = m_buffer.size() - cursor;
        }

        if (boxType == 0x6D6F6F66 /* moof */) {
            if (cursor + totalBoxSize > m_buffer.size()) {
                break; // Ждем полный moof бокс
            }
            ParseMoof(m_buffer.data() + cursor + headerSize, totalBoxSize - headerSize);
            cursor += totalBoxSize;
            continue;
        }
        else if (boxType == 0x6D646174 /* mdat */) {
            size_t mdatPayloadStart = cursor + headerSize;

            while (m_fmp4SampleIdx < m_fmp4SampleSizes.size()) {
                uint32_t sSize = m_fmp4SampleSizes[m_fmp4SampleIdx];
                if (mdatPayloadStart + sSize > m_buffer.size()) {
                    break; // Ждем прибытия целого сэмпла
                }

                // Формируем стандартный 7-байтный ADTS заголовок для декодера AAC
                uint32_t frameLen = sSize + 7;
                uint8_t profile = (m_fmp4Profile > 0) ? (m_fmp4Profile - 1) : 1;
                uint8_t freqIdx = m_fmp4FreqIdx;
                uint8_t channels = (m_fmp4Channels > 0) ? m_fmp4Channels : 2;

                uint8_t adts[7];
                adts[0] = 0xFF;
                adts[1] = 0xF1; // MPEG-4, Layer 0, no CRC
                adts[2] = ((profile & 3) << 6) | ((freqIdx & 0x0F) << 2) | ((channels >> 2) & 1);
                adts[3] = ((channels & 3) << 6) | ((frameLen >> 11) & 3);
                adts[4] = (frameLen >> 3) & 0xFF;
                adts[5] = ((frameLen & 7) << 5) | 0x1F;
                adts[6] = 0xFC;

                std::vector<uint8_t> frame(7 + sSize);
                std::memcpy(frame.data(), adts, 7);
                std::memcpy(frame.data() + 7, m_buffer.data() + mdatPayloadStart, sSize);

                m_callback(frame.data(), frame.size(), AudioFormat::AAC_ADTS);

                mdatPayloadStart += sSize;
                m_fmp4SampleIdx++;
            }

            if (m_fmp4SampleIdx >= m_fmp4SampleSizes.size()) {
                m_fmp4SampleSizes.clear();
                m_fmp4SampleIdx = 0;
                cursor += totalBoxSize;
            } else {
                if (mdatPayloadStart > cursor + headerSize) {
                    size_t consumed = mdatPayloadStart - (cursor + headerSize);
                    size_t newTotalBoxSize = totalBoxSize - consumed;
                    m_buffer[cursor] = (newTotalBoxSize >> 24) & 0xFF;
                    m_buffer[cursor+1] = (newTotalBoxSize >> 16) & 0xFF;
                    m_buffer[cursor+2] = (newTotalBoxSize >> 8) & 0xFF;
                    m_buffer[cursor+3] = newTotalBoxSize & 0xFF;
                    m_buffer.erase(m_buffer.begin() + cursor + headerSize, m_buffer.begin() + mdatPayloadStart);
                }
                break;
            }
            continue;
        }
        else if (boxType == 0x6D6F6F76 /* moov */) {
            if (cursor + totalBoxSize > m_buffer.size()) break;
            ParseMoov(m_buffer.data() + cursor + headerSize, totalBoxSize - headerSize);
            cursor += totalBoxSize;
            continue;
        }
        else {
            if (cursor + totalBoxSize > m_buffer.size()) break;
            cursor += totalBoxSize;
            continue;
        }
    }

    if (cursor > 0) {
        m_buffer.erase(m_buffer.begin(), m_buffer.begin() + cursor);
    }
}

void MpegTsDemuxer::ProcessBytes(const uint8_t* data, size_t size) {
    if (!data || size == 0) return;

    if (!m_isTsStreamDetermined) {
        m_buffer.insert(m_buffer.end(), data, data + size);
        DetermineStreamType(m_buffer.data(), m_buffer.size());
        if (!m_isTsStreamDetermined) {
            return;
        }
        if (m_isFmp4Stream) {
            ProcessFmp4();
            return;
        }
        if (!m_isTsStream) {
            size_t id3Size = Id3Utils::ParseHeaderTotalSize(m_buffer.data(), m_buffer.size());
            const uint8_t* rawData = m_buffer.data();
            size_t rawSize = m_buffer.size();
            if (id3Size > 0 && id3Size < rawSize) {
                rawData += id3Size;
                rawSize -= id3Size;
            }
            if (m_format == AudioFormat::Unknown) m_format = DetectAudioFormat(rawData, rawSize);
            m_callback(rawData, rawSize, m_format);
            m_buffer.clear();
            return;
        }
    } else if (m_isFmp4Stream) {
        m_buffer.insert(m_buffer.end(), data, data + size);
        ProcessFmp4();
        return;
    } else if (!m_isTsStream) {
        if (m_format == AudioFormat::Unknown) m_format = DetectAudioFormat(data, size);
        m_callback(data, size, m_format);
        return;
    } else {
        m_buffer.insert(m_buffer.end(), data, data + size);
    }
    size_t bytesConsumed = 0;

    while (m_buffer.size() - bytesConsumed >= 188) {
        const uint8_t* tsPacket = m_buffer.data() + bytesConsumed;

        if (tsPacket[0] != 0x47) {
            size_t syncPos = bytesConsumed + 1;
            bool foundSync = false;
            while (syncPos < m_buffer.size()) {
                if (m_buffer[syncPos] == 0x47) {
                    if (m_buffer.size() - syncPos >= 188 * 2) {
                        if (m_buffer[syncPos + 188] == 0x47) {
                            bytesConsumed = syncPos;
                            foundSync = true;
                            break;
                        }
                    } else {
                        bytesConsumed = syncPos;
                        foundSync = true;
                        break;
                    }
                }
                syncPos++;
            }
            if (!foundSync) {
                bytesConsumed = m_buffer.size();
                break;
            }
            continue;
        }

        uint16_t pid = ((tsPacket[1] & 0x1F) << 8) | tsPacket[2];
        uint8_t pusi = (tsPacket[1] & 0x40) >> 6;
        uint8_t afc  = (tsPacket[3] & 0x30) >> 4;

        size_t payloadOffset = 4;
        if (afc == 2 || afc == 3) payloadOffset += 1 + tsPacket[4];

        if ((afc == 1 || afc == 3) && payloadOffset < 188) {
            size_t payloadSize = 188 - payloadOffset;
            const uint8_t* payload = tsPacket + payloadOffset;

            if (pusi == 1 && payloadSize >= 9 && payload[0] == 0x00 && payload[1] == 0x00 && payload[2] == 0x01) {
                uint8_t streamId = payload[3];
                static int s_pusiCount = 0;
                if (++s_pusiCount <= 10) {
                    Logger::Log(LogLevel::INFO, "Demuxer PUSI: pid=" + std::to_string(pid) + " streamId=0x" + QString::number(streamId, 16).toStdString());
                }

                if (m_audioPid == 0x1FFF && streamId >= 0xC0 && streamId <= 0xDF) {
                    m_audioPid = pid;
                    Logger::Log(LogLevel::INFO, "Demuxer: Locked to AUDIO PID -> " + std::to_string(pid));
                }

                if (pid == m_audioPid) {
                    uint8_t pesHeaderLen = payload[8];
                    size_t pesTotalOffset = 9 + pesHeaderLen;
                    if (pesTotalOffset < payloadSize) {
                        payload += pesTotalOffset;
                        payloadSize -= pesTotalOffset;
                    } else {
                        payloadSize = 0;
                    }

                    size_t id3Size = Id3Utils::ParseHeaderTotalSize(payload, payloadSize);
                    if (id3Size > 0) {
                        m_id3BytesToSkip = id3Size;
                    }
                }
            }

            if (pid == m_audioPid && m_id3BytesToSkip > 0 && payloadSize > 0) {
                size_t toSkip = std::min(m_id3BytesToSkip, payloadSize);
                payload += toSkip;
                payloadSize -= toSkip;
                m_id3BytesToSkip -= toSkip;
            }

            if (payloadSize > 0 && pid == m_audioPid) {
                if (m_format == AudioFormat::Unknown) m_format = DetectAudioFormat(payload, payloadSize);
                m_callback(payload, payloadSize, m_format);
            }
        }
        bytesConsumed += 188;
    }

    if (bytesConsumed >= m_buffer.size()) {
        m_buffer.clear();
    } else if (bytesConsumed > 0) {
        m_buffer.erase(m_buffer.begin(), m_buffer.begin() + bytesConsumed);
    }
}
```

## File: utils/parser/MpegTsDemuxer.h
```c
#pragma once
#include <vector>
#include <cstdint>
#include <functional>

enum class AudioFormat { Unknown, AAC_ADTS, MP3 };

class MpegTsDemuxer {
public:
    using PayloadCallback = std::function<void(const uint8_t* payload, size_t payloadSize, AudioFormat format)>;

    explicit MpegTsDemuxer(PayloadCallback callback);

    void ProcessBytes(const uint8_t* data, size_t size);
    void Reset(bool preserveFormat = false);

    void DetermineStreamType(const uint8_t* data, size_t size);

    bool IsTsStream() const { return m_isTsStream; }
    bool IsTsStreamDetermined() const { return m_isTsStreamDetermined; }
    bool IsFmp4Stream() const { return m_isFmp4Stream; }

    void SetAudioFormat(AudioFormat format) { m_format = format; }
    AudioFormat GetAudioFormat() const { return m_format; }

private:
    AudioFormat DetectAudioFormat(const uint8_t* data, size_t size);
    void ProcessFmp4();
    void ParseMoof(const uint8_t* data, size_t size);
    void ParseMoov(const uint8_t* data, size_t size);

    PayloadCallback m_callback;
    std::vector<uint8_t> m_buffer;
    uint16_t m_audioPid = 0x1FFF;
    size_t m_id3BytesToSkip = 0;
    AudioFormat m_format = AudioFormat::Unknown;
    
    bool m_isTsStreamDetermined = false;
    bool m_isTsStream = false;
    bool m_isFmp4Stream = false;

    // fMP4 (SoundCloud HLS) parameters
    std::vector<uint32_t> m_fmp4SampleSizes;
    size_t m_fmp4SampleIdx = 0;
    uint32_t m_fmp4DefaultSampleSize = 0;
    uint8_t m_fmp4Profile = 2;       // AAC LC
    uint8_t m_fmp4FreqIdx = 4;       // 44100 Hz
    uint8_t m_fmp4Channels = 2;      // Stereo
};
```

## File: utils/path/PathManager.cpp
```cpp
#include "PathManager.h"
#include <QStandardPaths>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QDateTime>
#include <QRegularExpression>
#include <QCoreApplication>
#include <QSettings>

QString PathManager::s_appDataDir;
QString PathManager::s_downloadsDir;
QString PathManager::s_sessionDownloadsDir;
QString PathManager::s_lyricsDir;
QString PathManager::s_logsDir;
QString PathManager::s_tempDir;
QString PathManager::s_cacheDir;
QString PathManager::s_coversDir;
QString PathManager::s_audioCacheDir;
QString PathManager::s_cachedCustomDownloadsDir;
bool PathManager::s_customDownloadsDirCached = false;
bool PathManager::s_initialized = false;

void PathManager::Init() {
    if (s_initialized) return;

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    s_appDataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (s_appDataDir.isEmpty()) {
        s_appDataDir = QDir::currentPath() + "/VKAudioPlayer";
    }
#else
    // На десктопе сохраняем портативность: работаем в текущей директории приложения
    s_appDataDir = QDir::currentPath();
#endif

    QDir appDir(s_appDataDir);
    if (!appDir.exists()) {
        appDir.mkpath(".");
    }

    s_downloadsDir = s_appDataDir + "/downloads";
    s_lyricsDir = s_appDataDir + "/lyrics";
    s_logsDir = s_appDataDir + "/logs";
    s_tempDir = s_appDataDir + "/temp";
    s_cacheDir = s_appDataDir + "/cache";
    s_coversDir = s_cacheDir + "/covers";
    s_audioCacheDir = s_cacheDir + "/audio";

    QDir().mkpath(s_downloadsDir);
    QDir().mkpath(s_lyricsDir);
    QDir().mkpath(s_logsDir);
    QDir().mkpath(s_tempDir);
    QDir().mkpath(s_cacheDir);
    QDir().mkpath(s_coversDir);
    QDir().mkpath(s_audioCacheDir);

    // Скрываем кэш от системного медиа-сканера Android через .nomedia
    QFile noMediaCovers(s_coversDir + "/.nomedia");
    if (!noMediaCovers.exists()) {
        if (noMediaCovers.open(QIODevice::WriteOnly)) {
            noMediaCovers.close();
        }
    }
    QFile noMediaAudio(s_audioCacheDir + "/.nomedia");
    if (!noMediaAudio.exists()) {
        if (noMediaAudio.open(QIODevice::WriteOnly)) {
            noMediaAudio.close();
        }
    }

    s_initialized = true;
}

QString PathManager::GetAppDataDir() {
    if (!s_initialized) Init();
    return s_appDataDir;
}

QString PathManager::GetCustomDownloadsDir() {
    if (s_customDownloadsDirCached) {
        return s_cachedCustomDownloadsDir;
    }
    QSettings settings(GetConfigPath(), QSettings::IniFormat);
    QString path = settings.value("Downloads/Path", "").toString().trimmed();
    if (!path.isEmpty()) {
        s_cachedCustomDownloadsDir = QDir::cleanPath(path);
    } else {
        s_cachedCustomDownloadsDir.clear();
    }
    s_customDownloadsDirCached = true;
    return s_cachedCustomDownloadsDir;
}

void PathManager::InvalidateConfigCache() {
    s_customDownloadsDirCached = false;
    s_cachedCustomDownloadsDir.clear();
}

void PathManager::SetSessionDownloadsDir(const QString& dir) {
    if (!dir.isEmpty()) {
        s_sessionDownloadsDir = QDir::cleanPath(dir.trimmed());
    } else {
        s_sessionDownloadsDir.clear();
    }
}

QString PathManager::GetDownloadsDir() {
    if (!s_initialized) Init();
    QString custom = GetCustomDownloadsDir();
    if (!custom.isEmpty()) {
        QDir().mkpath(custom);
        return custom;
    }
    if (!s_sessionDownloadsDir.isEmpty()) {
        QDir().mkpath(s_sessionDownloadsDir);
        return s_sessionDownloadsDir;
    }
    return s_downloadsDir;
}

QString PathManager::GetLyricsDir() {
    if (!s_initialized) Init();
    return s_lyricsDir;
}

QString PathManager::GetLogsDir() {
    if (!s_initialized) Init();
    return s_logsDir;
}

QString PathManager::GetTempDir() {
    if (!s_initialized) Init();
    return s_tempDir;
}

QString PathManager::GetCacheDir() {
    if (!s_initialized) Init();
    return s_cacheDir;
}

QString PathManager::GetCoversDir() {
    if (!s_initialized) Init();
    return s_coversDir;
}

QString PathManager::GetAudioCacheDir() {
    if (!s_initialized) Init();
    return s_audioCacheDir;
}

void PathManager::EnforceCacheLimit(const QString& dirPath, int maxMb) {
    if (maxMb <= 0) return;
    QDir dir(dirPath);
    if (!dir.exists()) return;

    QFileInfoList list = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Time | QDir::Reversed);
    qint64 totalBytes = 0;
    for (const QFileInfo& fi : list) {
        if (fi.fileName() == ".nomedia") continue;
        totalBytes += fi.size();
    }
    qint64 maxBytes = static_cast<qint64>(maxMb) * 1024 * 1024;
    for (const QFileInfo& fi : list) {
        if (totalBytes <= maxBytes) break;
        if (fi.fileName() == ".nomedia") continue;
        qint64 sz = fi.size();
        if (QFile::remove(fi.absoluteFilePath())) {
            totalBytes -= sz;
        }
    }
}

bool PathManager::TouchFile(const QString& filePath) {
    if (filePath.isEmpty() || !QFile::exists(filePath)) return false;
    QFile file(filePath);
    return file.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
}

qint64 PathManager::GetDirectorySizeBytes(const QString& dirPath) {
    QDir dir(dirPath);
    if (!dir.exists()) return 0;
    qint64 total = 0;
    QDirIterator it(dirPath, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        if (it.fileName() == ".nomedia") continue;
        total += it.fileInfo().size();
    }
    return total;
}

QString PathManager::GetDbPath() {
    return GetAppDataDir() + "/player_data.db";
}

QString PathManager::GetConfigPath() {
    return GetAppDataDir() + "/config.ini";
}

QString PathManager::GetPlaylistExportPath(const QString& filename) {
    QString fname = filename.isEmpty() ? "playlist.txt" : filename;
    return GetAppDataDir() + "/" + fname;
}

QString PathManager::GetLogFilePath() {
    return GetLogsDir() + "/app.log";
}

QString PathManager::GetDownloadFilePath(const std::string& safeFilename, const QString& ext, const QString& customDir) {
    QString extension = ext.startsWith('.') ? ext : ("." + ext);
    if (!customDir.isEmpty()) {
        return QDir::cleanPath(customDir) + "/" + QString::fromStdString(safeFilename) + extension;
    }

    QString cfgDir = GetCustomDownloadsDir();
    if (!cfgDir.isEmpty()) {
        return cfgDir + "/" + QString::fromStdString(safeFilename) + extension;
    }

    if (!s_sessionDownloadsDir.isEmpty()) {
        QString sessionPath = s_sessionDownloadsDir + "/" + QString::fromStdString(safeFilename) + extension;
        if (QFile::exists(sessionPath)) {
            return sessionPath;
        }
    }

    QString defaultPath = s_downloadsDir + "/" + QString::fromStdString(safeFilename) + extension;
    if (QFile::exists(defaultPath)) {
        return defaultPath;
    }

    return GetDownloadsDir() + "/" + QString::fromStdString(safeFilename) + extension;
}

QString PathManager::GetLyricsFilePath(const std::string& artist, const std::string& title, bool isNewFile) {
    if (isNewFile) {
        QString safeArtist = QString::fromStdString(artist).replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_");
        QString safeTitle = QString::fromStdString(title).replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_");
        return GetLyricsDir() + "/" + safeArtist + " - " + safeTitle + ".txt";
    }
    return GetLyricsDir() + "/lyric.txt";
}

QString PathManager::GetUltimateConfigPath() {
    return GetAppDataDir() + "/ultimate.ini";
}
```

## File: utils/path/PathManager.h
```c
#pragma once
#include <QString>
#include <string>

class PathManager {
public:
    static void Init();

    static QString GetAppDataDir();
    static QString GetDownloadsDir();
    static QString GetCustomDownloadsDir();
    static void SetSessionDownloadsDir(const QString& dir);
    static QString GetLyricsDir();
    static QString GetLogsDir();
    static QString GetTempDir();
    static QString GetCacheDir();
    static QString GetCoversDir();
    static QString GetAudioCacheDir();
    static void EnforceCacheLimit(const QString& dirPath, int maxMb);
    static bool TouchFile(const QString& filePath);
    static qint64 GetDirectorySizeBytes(const QString& dirPath);

    static QString GetDbPath();
    static QString GetConfigPath();
    static QString GetPlaylistExportPath(const QString& filename = QString());
    static QString GetLogFilePath();

    static QString GetDownloadFilePath(const std::string& safeFilename, const QString& ext, const QString& customDir = QString());
    static QString GetLyricsFilePath(const std::string& artist, const std::string& title, bool isNewFile = false);

    static QString GetUltimateConfigPath();
    static void InvalidateConfigCache();

private:
    static QString s_appDataDir;
    static QString s_downloadsDir;
    static QString s_sessionDownloadsDir;
    static QString s_lyricsDir;
    static QString s_logsDir;
    static QString s_tempDir;
    static QString s_cacheDir;
    static QString s_coversDir;
    static QString s_audioCacheDir;
    static QString s_cachedCustomDownloadsDir;
    static bool s_customDownloadsDirCached;
    static bool s_initialized;
};
```

## File: utils/platform/DialogService.cpp
```cpp
#include "DialogService.h"

#include <QString>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")
#include <vector>
#else
#include <QFileDialog>
#endif

std::string DialogService::OpenAudioFileDialog() {
#ifdef _WIN32
    OPENFILENAMEW ofn;
    WCHAR szFile[MAX_PATH] = {0};

    ZeroMemory(&ofn, sizeof(OPENFILENAMEW));
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = NULL;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"Audio Files\0*.mp3;*.wav;*.aac;*.flac;*.ogg;*.m4a\0All Files\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&ofn) == TRUE) {
        return QString::fromWCharArray(ofn.lpstrFile).toStdString();
    }
    return "";
#else
    QString file = QFileDialog::getOpenFileName(nullptr, "Open Audio File", "", "Audio Files (*.mp3 *.wav *.aac *.flac *.ogg *.m4a);;All Files (*.*)");
    return file.toStdString();
#endif
}

std::string DialogService::ChooseFolderDialog(const std::string& title) {
#ifdef _WIN32
    std::string result;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IFileOpenDialog *pFileDialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileDialog)))) {
        DWORD dwOptions;
        if (SUCCEEDED(pFileDialog->GetOptions(&dwOptions))) {
            pFileDialog->SetOptions(dwOptions | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        }
        std::wstring wTitle = title.empty() ? L"Выберите папку для сохранения аудио" : QString::fromStdString(title).toStdWString();
        pFileDialog->SetTitle(wTitle.c_str());
        if (SUCCEEDED(pFileDialog->Show(NULL))) {
            IShellItem *pItem = nullptr;
            if (SUCCEEDED(pFileDialog->GetResult(&pItem))) {
                PWSTR pszFilePath = nullptr;
                if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath))) {
                    result = QString::fromWCharArray(pszFilePath).toStdString();
                    CoTaskMemFree(pszFilePath);
                }
                pItem->Release();
            }
        }
        pFileDialog->Release();
    }
    if (hr == S_OK) {
        CoUninitialize();
    }
    return result;
#else
    QString dir = QFileDialog::getExistingDirectory(nullptr, QString::fromStdString(title.empty() ? "Выберите папку для сохранения аудио" : title));
    return dir.toStdString();
#endif
}
```

## File: utils/platform/DialogService.h
```c
#pragma once
#include "IDialogService.h"

class DialogService : public IDialogService {
public:
    DialogService() = default;
    ~DialogService() override = default;

    std::string OpenAudioFileDialog() override;
    std::string ChooseFolderDialog(const std::string& title = "") override;
};
```

## File: utils/platform/IDialogService.h
```c
#pragma once
#include <string>

class IDialogService {
public:
    virtual ~IDialogService() = default;
    virtual std::string OpenAudioFileDialog() = 0;
    virtual std::string ChooseFolderDialog(const std::string& title = "") = 0;
};
```

## File: main.cpp
```cpp
#include <QGuiApplication>
#include <QtWebView>
#include <QCommandLineParser>
#include <QCommandLineOption>
#include <iostream>
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"
#include "utils/env/EnvParser.h"
#include "core/ApplicationCore.h"
#include "ui/UiFactory.h"

#ifdef _WIN32
#include <windows.h>
#include <DbgHelp.h>
#pragma comment(lib, "Dbghelp.lib")
#undef ERROR
#if defined(_DEBUG)
#include <crtdbg.h>
#endif

static LONG WINAPI CrashHandler(EXCEPTION_POINTERS* pException) {
    char buf[256];
    snprintf(buf, sizeof(buf), "[CRASH] Unhandled Exception: Code=0x%08lX, Addr=0x%p",
             pException->ExceptionRecord->ExceptionCode,
             pException->ExceptionRecord->ExceptionAddress);
    Logger::Log(LogLevel::ERROR, buf);
    Logger::Close();

    HANDLE hFile = CreateFileA("crash.dmp", GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hFile != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION mei;
        mei.ThreadId = GetCurrentThreadId();
        mei.ExceptionPointers = pException;
        mei.ClientPointers = FALSE;
        MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), hFile, MiniDumpNormal, &mei, NULL, NULL);
        CloseHandle(hFile);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
#endif

int main(int argc, char *argv[]) {
#ifdef _WIN32
    SetUnhandledExceptionFilter(CrashHandler);
#endif
#if defined(_WIN32) && defined(_DEBUG)
    int dbgFlags = _CrtSetDbgFlag(_CRTDBG_REPORT_FLAG);
    dbgFlags |= _CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF;
    _CrtSetDbgFlag(dbgFlags);
#endif
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD dwMode = 0;
    GetConsoleMode(hOut, &dwMode);
    dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(hOut, dwMode);
#endif

    PathManager::Init();
    Logger::Init();

    qInstallMessageHandler([](QtMsgType type, const QMessageLogContext &context, const QString &msg) {
        LogLevel level = LogLevel::INFO;
        switch (type) {
            case QtDebugMsg:    level = LogLevel::DEBUG; break;
            case QtInfoMsg:     level = LogLevel::INFO; break;
            case QtWarningMsg:  level = LogLevel::WARNING; break;
            case QtCriticalMsg:
            case QtFatalMsg:    level = LogLevel::ERROR; break;
        }
        std::string sourceInfo = "";
        if (context.file) {
            sourceInfo = " (" + std::string(context.file) + ":" + std::to_string(context.line) + ")";
        }
        Logger::Log(level, "[Qt] " + msg.toStdString() + sourceInfo);
    });

    QCoreApplication::setOrganizationName("VKAudioTeam");
    QCoreApplication::setApplicationName("VKAudioPlayer");
    QCoreApplication::setApplicationVersion("2.0.0");

    QtWebView::initialize();

    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);

    QCoreApplication::addLibraryPath(QCoreApplication::applicationDirPath());
    QCoreApplication::addLibraryPath(QCoreApplication::applicationDirPath() + "/plugins");

    QCommandLineParser parser;
    parser.setApplicationDescription("VKAudioPlayer - High-performance audio player & aggregator");
    QCommandLineOption helpOption = parser.addHelpOption();
    QCommandLineOption versionOption = parser.addVersionOption();

    QCommandLineOption tuiOption(QStringList() << "tui", "Launch Modern Terminal UI (FTXUI) [Default]");
    parser.addOption(tuiOption);

    QCommandLineOption cliOption(QStringList() << "cli", "Launch Classic Full Console UI (UltimateRenderer with animated visualizer)");
    parser.addOption(cliOption);

    QCommandLineOption cliLightOption(QStringList() << "cli-light", "Launch Lightweight Minimal Console UI (Low-resource line-based CLI)");
    parser.addOption(cliLightOption);

    if (!parser.parse(app.arguments())) {
        std::cerr << parser.errorText().toStdString() << "\n";
        return 1;
    }

    if (parser.isSet(helpOption)) {
        std::cout << parser.helpText().toStdString() << "\n";
        return 0;
    }

    if (parser.isSet(versionOption)) {
        std::cout << "VKAudioPlayer version " << QCoreApplication::applicationVersion().toStdString() << "\n";
        return 0;
    }

#if defined(Q_OS_ANDROID)
    UiMode uiMode = UiMode::ANDROID_UI;
    Logger::Log(LogLevel::INFO, "Main: Selected UI mode: ANDROID_UI (default on Android)");
#else
    UiMode uiMode = UiMode::TUI;
    if (parser.isSet(cliLightOption)) {
        uiMode = UiMode::CLI_LIGHT;
        Logger::Log(LogLevel::INFO, "Main: Selected UI mode: CLI_LIGHT (--cli-light)");
    } else if (parser.isSet(cliOption)) {
        uiMode = UiMode::CLI;
        Logger::Log(LogLevel::INFO, "Main: Selected UI mode: CLI (--cli)");
    } else {
        uiMode = UiMode::TUI;
        Logger::Log(LogLevel::INFO, "Main: Selected UI mode: TUI (default / --tui)");
    }
#endif

    QMap<QString, QString> envVars = EnvParser::Parse(".env");
    Logger::Log(LogLevel::INFO, "--- VK Audio Player Started ---");
    Logger::Log(LogLevel::INFO, "DB Path: " + PathManager::GetDbPath().toStdString());

    QObject::connect(&app, &QCoreApplication::aboutToQuit, []() {
        Logger::Log(LogLevel::INFO, ">>> QCoreApplication::aboutToQuit received! <<<");
    });

    auto appCore = std::make_unique<ApplicationCore>(envVars, uiMode);
    appCore->SetUiFactory([uiMode](ApplicationCore& core) {
        return UiFactory::Create(uiMode, core);
    });

    if (!appCore->Initialize()) {
        Logger::Log(LogLevel::ERROR, "Main: Failed to initialize ApplicationCore. Exiting.");
        return -1;
    }

    appCore->Start();
    Logger::Log(LogLevel::INFO, "Main: appCore->Start() finished, entering app.exec()...");

    int exitCode = app.exec();
    Logger::Log(LogLevel::INFO, "Main: app.exec() returned with exitCode=" + std::to_string(exitCode));
    appCore.reset();
    Logger::Close();
    return exitCode;
}
```

## File: resources.qrc
```
<!DOCTYPE RCC><RCC version="1.0">
    <qresource prefix="/">
        <file>core/auth/auth.qml</file>
        <file>ui/android/qml/Main.qml</file>
        <file>ui/android/qml/NowPlayingSheet.qml</file>
        <file>ui/android/qml/AuthDialog.qml</file>
        <file>ui/android/qml/AuthWebViewSheet.qml</file>
        <file>ui/android/qml/LogsDialog.qml</file>
        <file>ui/android/qml/ShazamDialog.qml</file>
        <file>ui/android/qml/ArgonIcon.qml</file>
        <file>ui/android/qml/SourceBadge.qml</file>
        <file>ui/android/qml/TrackDelegate.qml</file>
        <file>ui/android/qml/EqualizerSheet.qml</file>
        <file>ui/android/qml/SubScreen.qml</file>
        <file>ui/android/qml/SortSheet.qml</file>
        <file>ui/android/qml/Toast.qml</file>
        <file>ui/android/qml/TrackActionSheet.qml</file>
        <file>ui/android/qml/QueueSheet.qml</file>
        <file>ui/android/qml/NetworkPlaylistModal.qml</file>
        <file>ui/android/qml/ColorPickerSheet.qml</file>
        <file>ui/android/qml/OnboardingScreen.qml</file>
        <file>ui/android/assets/icons/services/vk.png</file>
        <file>ui/android/assets/icons/services/vk.svg</file>
        <file>ui/android/assets/icons/services/soundcloud.png</file>
        <file>ui/android/assets/icons/services/soundcloud.svg</file>
        <file>ui/android/assets/icons/services/yandex.png</file>
        <file>ui/android/assets/icons/services/yandex.svg</file>
        <file>ui/android/assets/icons/services/youtube.png</file>
        <file>ui/android/assets/icons/services/youtube.svg</file>
        <file>ui/android/assets/icons/services/offline.png</file>
        <file>ui/android/assets/icons/services/offline.svg</file>
        <file>ui/android/assets/icons/services/all.png</file>
        <file>ui/android/assets/icons/services/all.svg</file>
        <file>ui/android/assets/covers/anna-asti-bars.jpg</file>
        <file>ui/android/assets/covers/arctic-monkeys-do-i-wanna-know.jpg</file>
        <file>ui/android/assets/covers/basta-sansara.jpg</file>
        <file>ui/android/assets/covers/dora-cute-rock.jpg</file>
        <file>ui/android/assets/covers/dvrst-close-eyes.jpg</file>
        <file>ui/android/assets/covers/ghostface-why-not.jpg</file>
        <file>ui/android/assets/covers/imagine-dragons-believer.jpg</file>
        <file>ui/android/assets/covers/jony-kometa.jpg</file>
        <file>ui/android/assets/covers/linkin-park-in-the-end.jpg</file>
        <file>ui/android/assets/covers/lxst-cxntury-odium.jpg</file>
        <file>ui/android/assets/covers/macan-district.jpg</file>
        <file>ui/android/assets/covers/miyagi-minor.jpg</file>
        <file>ui/android/assets/covers/miyagi-yamakasi.jpg</file>
        <file>ui/android/assets/covers/pharaoh-phuneral.jpg</file>
        <file>ui/android/assets/covers/saluki-wildeast.jpg</file>
        <file>ui/android/assets/covers/vk-top-100.jpg</file>
        <file>ui/android/assets/covers/weeknd-blinding-lights.jpg</file>
        <file>ui/android/assets/covers/zivert-credo.jpg</file>
    </qresource>
</RCC>
```
