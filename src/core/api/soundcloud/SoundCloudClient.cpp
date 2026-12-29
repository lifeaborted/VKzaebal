#include "SoundCloudClient.h"
#include "utils/logger/Logger.h"
#include "utils/path/PathManager.h"
#include <QJsonArray>
#include <QUrlQuery>
#include <QRegularExpression>
#include <QJsonObject>
#include <QSettings>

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
        if (m_accessToken.empty() || !m_retriedClientIdOn401) {
            m_retriedClientIdOn401 = !m_accessToken.empty();
            Logger::Log(LogLevel::WARNING, "SoundCloud: 401 Unauthorized. Clearing cached client_id and refreshing...");
            m_clientId.clear();
            QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
            settings.remove("SoundCloud/ClientId");
            if (!m_isFetchingClientId) {
                FetchClientId();
            }
        } else {
            Logger::Log(LogLevel::WARNING, "SoundCloud: 401 Unauthorized persists after client_id refresh. Token expired.");
            emit TokenExpired();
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
    m_retriedClientIdOn401 = false;
    if (!m_clientId.empty()) {
        FetchMe();
    } else {
        FetchClientId();
    }
}

void SoundCloudClient::RunWhenClientIdReady(std::function<void()> onReady, std::function<void(const std::string&)> onFail) {
    if (!m_clientId.empty()) {
        if (onReady) onReady();
        return;
    }
    m_pendingClientIdWaiters.push_back({std::move(onReady), std::move(onFail)});
    if (!m_isFetchingClientId) {
        FetchClientId();
    }
}

void SoundCloudClient::FailPendingRequests(const std::string& error) {
    auto pending = std::move(m_pendingTrackRequests);
    m_pendingTrackRequests.clear();
    for (const auto& req : pending) {
        if (req.second) req.second("", true);
    }

    auto waiters = std::move(m_pendingClientIdWaiters);
    m_pendingClientIdWaiters.clear();
    for (const auto& w : waiters) {
        if (w.second) w.second(error);
    }
}

void SoundCloudClient::FetchClientId() {
    if (m_isFetchingClientId) return;
    m_isFetchingClientId = true;

    QNetworkRequest request((QUrl("https://soundcloud.com")));
    request.setTransferTimeout(8000);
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
                FailPendingRequests("Could not find JS files on SC homepage.");
            }
        } else {
            m_isFetchingClientId = false;
            emit ApiError("Failed to load SC homepage.");
            FailPendingRequests("Failed to load SC homepage.");
        }
        reply->deleteLater();
    });
}

void SoundCloudClient::ExtractClientIdFromJs(const QString& jsUrl) {
    QNetworkRequest request((QUrl(jsUrl)));
    request.setTransferTimeout(8000);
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
                if (!m_accessToken.empty()) {
                    FetchMe();
                }

                auto pending = std::move(m_pendingTrackRequests);
                m_pendingTrackRequests.clear();
                for (const auto& req : pending) {
                    FetchTrackUrl(req.first, req.second);
                }

                auto waiters = std::move(m_pendingClientIdWaiters);
                m_pendingClientIdWaiters.clear();
                for (const auto& w : waiters) {
                    if (w.first) w.first();
                }
            } else {
                emit ApiError("Could not extract client_id.");
                FailPendingRequests("Could not extract client_id.");
            }
        } else {
            emit ApiError("Failed to load JS file.");
            FailPendingRequests("Failed to load JS file.");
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
        qint64 uid = json.object()["id"].toInteger();
        if (uid > 0) {
            m_retriedClientIdOn401 = false;
            m_userId = std::to_string(uid);
            Logger::Log(LogLevel::INFO, "SoundCloud: User ID: " + m_userId);
            QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
            settings.setValue("SoundCloud/UserId", QString::fromStdString(m_userId));
            FetchAllUserAudio(0, 50);
        } else {
            emit ApiError("Invalid SoundCloud user ID in profile response.");
        }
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

        qint64 trackIdVal = trackObj["id"].toInteger();
        if (trackIdVal <= 0) continue;

        Track track;
        track.id = std::to_string(trackIdVal);
        track.source = "SoundCloud";
        track.ownerId = std::to_string(trackObj["user"].toObject()["id"].toInteger());
        track.artist = trackObj["user"].toObject()["username"].toString().toStdString();
        track.title = trackObj["title"].toString().toStdString();
        track.duration = static_cast<int>(trackObj["duration"].toInteger() / 1000);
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
        RunWhenClientIdReady(doSearch, [callback](const std::string& err) {
            if (callback) callback({}, err);
        });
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

void SoundCloudClient::RequestCdnUrl(const std::string& trackId, const QString& transUrl, const QString& trackAuth, std::function<void(const std::string&, bool)> callback) {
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
    }, [this, trackId, callback](const std::string& err) {
        m_currentFetchReply = nullptr;
        m_trackTranscodings.erase(trackId);
        const bool isPermanentClientErr =
            (err.find("HTTP 401") != std::string::npos ||
             err.find("HTTP 403") != std::string::npos ||
             err.find("HTTP 404") != std::string::npos ||
             err.find("requires authentication") != std::string::npos);
        callback("", !isPermanentClientErr);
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
        RequestCdnUrl(trackId, it->second.transUrl, it->second.trackAuth, callback);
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
        RequestCdnUrl(trackId, transUrl, trackAuth, callback);
    }, [this, callback](const std::string& err) {
        m_currentFetchReply = nullptr;
        const bool isPermanentClientErr =
            (err.find("HTTP 401") != std::string::npos ||
             err.find("HTTP 403") != std::string::npos ||
             err.find("HTTP 404") != std::string::npos ||
             err.find("requires authentication") != std::string::npos);
        callback("", !isPermanentClientErr);
    });
}
void SoundCloudClient::FetchRecommendations(std::function<void(const std::vector<Track>&)> callback) {
    if (m_clientId.empty()) {
        RunWhenClientIdReady(
            [this, callback]() { FetchRecommendations(callback); },
            [callback](const std::string&) { if (callback) callback({}); }
        );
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
                    qint64 trackIdVal = trackObj["id"].toInteger();
                    if (trackIdVal > 0) {
                        fetchRelatedForTrack(std::to_string(trackIdVal));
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
                        qint64 tid = tVal.toObject()["id"].toInteger();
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

void SoundCloudClient::FetchRecommendations(int count, const std::string& moodFilter,
                                            std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    FetchWaveTracks(count, moodFilter, "", std::move(callback));
}

void SoundCloudClient::FetchWaveTracks(int count, const std::string& /*moodFilter*/, const std::string& seedTrackId,
                                       std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (m_clientId.empty()) {
        RunWhenClientIdReady(
            [this, count, seedTrackId, callback]() {
                FetchWaveTracks(count, "", seedTrackId, callback);
            },
            [callback](const std::string& err) {
                if (callback) callback({}, err);
            }
        );
        return;
    }

    if (!seedTrackId.empty()) {
        int safeCount = (count < 10) ? 25 : ((count > 50) ? 50 : count);
        QUrl url(QString("https://api-v2.soundcloud.com/tracks/%1/related?client_id=%2&limit=%3")
                     .arg(QString::fromStdString(seedTrackId), QString::fromStdString(m_clientId), QString::number(safeCount)));
        QNetworkRequest req(url);
        if (!m_accessToken.empty()) {
            req.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        }
        req.setTransferTimeout(8000);
        SendJsonRequest(req, [this, callback](const QJsonDocument& json) {
            std::vector<Track> tracks = ParseSoundCloudTracks(json.object()["collection"].toArray());
            if (callback) callback(tracks, "");
        }, [callback](const std::string& err) {
            if (callback) callback({}, err);
        });
        return;
    }

    FetchRecommendations([callback](const std::vector<Track>& tracks) {
        if (callback) callback(tracks, "");
    });
}

void SoundCloudClient::FetchPersonalMixes(std::function<void(const std::vector<RecommendedMix>& mixes, const std::string& error)> callback) {
    if (m_clientId.empty()) {
        RunWhenClientIdReady(
            [this, callback]() { FetchPersonalMixes(callback); },
            [callback](const std::string& err) {
                if (callback) callback({}, err);
            }
        );
        return;
    }

    QUrl url(QString("https://api-v2.soundcloud.com/mixed-selections?client_id=%1&limit=10")
                 .arg(QString::fromStdString(m_clientId)));
    QNetworkRequest req(url);
    if (!m_accessToken.empty()) {
        req.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    }
    req.setTransferTimeout(8000);

    SendJsonRequest(req, [callback](const QJsonDocument& json) {
        std::vector<RecommendedMix> mixes;
        QJsonArray selections = json.object()["collection"].toArray();
        for (const auto& selVal : selections) {
            QJsonObject selObj = selVal.toObject();
            QString sectionTitle = selObj["title"].toString();
            QJsonArray items = selObj["items"].toObject()["collection"].toArray();
            for (const auto& itVal : items) {
                QJsonObject itObj = itVal.toObject();
                QString urn = itObj["urn"].toString();
                if (urn.isEmpty() && itObj.contains("id")) {
                    urn = QString::number(itObj["id"].toVariant().toLongLong());
                }
                QString title = itObj["title"].toString();
                if (urn.isEmpty() || title.isEmpty()) continue;

                RecommendedMix mix;
                mix.id = urn.toStdString();
                mix.title = title.toStdString();
                QString desc = itObj["short_description"].toString().trimmed();
                mix.subtitle = desc.isEmpty() ? sectionTitle.toStdString() : desc.toStdString();
                if (mix.subtitle.empty()) mix.subtitle = "SoundCloud Mix";
                mix.source = "SoundCloud";

                QString art = itObj["artwork_url"].toString();
                if (art.isEmpty()) art = itObj["calculated_artwork_url"].toString();
                if (!art.isEmpty()) {
                    art.replace("-large", "-t500x500");
                    mix.coverUrl = art.toStdString();
                }
                mixes.push_back(std::move(mix));
                if (mixes.size() >= 12) break;
            }
            if (mixes.size() >= 12) break;
        }
        if (callback) callback(mixes, "");
    }, [callback](const std::string& err) {
        if (callback) callback({}, err);
    });
}

void SoundCloudClient::FetchMixTracks(const RecommendedMix& mix,
                                      std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (m_clientId.empty()) {
        RunWhenClientIdReady(
            [this, mix, callback]() { FetchMixTracks(mix, callback); },
            [callback](const std::string& err) {
                if (callback) callback({}, err);
            }
        );
        return;
    }

    QString endpoint;
    if (mix.id.find("soundcloud:system-playlists:") == 0) {
        endpoint = QString("https://api-v2.soundcloud.com/system-playlists/%1?client_id=%2")
                       .arg(QString::fromStdString(mix.id), QString::fromStdString(m_clientId));
    } else {
        QString cleanId = QString::fromStdString(mix.id);
        int lastColon = cleanId.lastIndexOf(':');
        if (lastColon != -1) cleanId = cleanId.mid(lastColon + 1);
        endpoint = QString("https://api-v2.soundcloud.com/playlists/%1?client_id=%2")
                       .arg(cleanId, QString::fromStdString(m_clientId));
    }

    QNetworkRequest req((QUrl(endpoint)));
    if (!m_accessToken.empty()) {
        req.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    }
    req.setTransferTimeout(8000);

    SendJsonRequest(req, [this, callback](const QJsonDocument& json) {
        QJsonArray rawTracks = json.object()["tracks"].toArray();
        QJsonArray fullObjs;
        QStringList stubIds;

        for (const auto& tVal : rawTracks) {
            QJsonObject tObj = tVal.toObject();
            if (tObj.contains("title") && tObj.contains("media")) {
                fullObjs.append(tObj);
            } else {
                qint64 tid = tObj["id"].toVariant().toLongLong();
                if (tid > 0 && stubIds.size() < 45) {
                    stubIds.append(QString::number(tid));
                }
            }
        }

        std::vector<Track> parsed = ParseSoundCloudTracks(fullObjs);
        if (stubIds.isEmpty()) {
            if (callback) callback(parsed, "");
            return;
        }

        QUrl batchUrl(QString("https://api-v2.soundcloud.com/tracks?ids=%1&client_id=%2")
                          .arg(stubIds.join(","), QString::fromStdString(m_clientId)));
        QNetworkRequest batchReq(batchUrl);
        if (!m_accessToken.empty()) {
            batchReq.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        }
        batchReq.setTransferTimeout(8000);

        SendJsonRequest(batchReq, [this, parsed = std::move(parsed), callback](const QJsonDocument& bJson) mutable {
            QJsonArray arr = bJson.isArray() ? bJson.array() : bJson.object()["collection"].toArray();
            std::vector<Track> more = ParseSoundCloudTracks(arr);
            parsed.insert(parsed.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
            if (callback) callback(parsed, "");
        }, [parsed, callback](const std::string& err) {
            if (!parsed.empty()) {
                if (callback) callback(parsed, "");
            } else {
                if (callback) callback({}, err);
            }
        });
    }, [callback](const std::string& err) {
        if (callback) callback({}, err);
    });
}
