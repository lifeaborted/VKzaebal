#include "YandexClient.h"
#include "utils/logger/Logger.h"
#include <QUrl>
#include <QUrlQuery>
#include <QNetworkRequest>
#include <QJsonObject>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QXmlStreamReader>
#include <QDateTime>

YandexClient::YandexClient(QObject* parent, QNetworkAccessManager* manager) : BaseApiProvider(parent, manager) {
    Logger::Log(LogLevel::INFO, "YandexClient created.");
}
YandexClient::~YandexClient() {
    Logger::Log(LogLevel::INFO, "YandexClient destroyed.");
}

bool YandexClient::HandleApiError(const QJsonDocument& json, int httpStatusCode) {
    if (httpStatusCode == 401) {
        Logger::Log(LogLevel::WARNING, "Yandex API Error [401]: Token expired or unauthorized.");
        emit TokenExpired();
        return true;
    }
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
        std::string parsedUid;
        if (uidVal.isDouble()) {
            qint64 num = uidVal.toInteger(0);
            if (num > 0) parsedUid = std::to_string(num);
        } else if (uidVal.isString()) {
            parsedUid = uidVal.toString().trimmed().toStdString();
        }
        if (parsedUid.empty() || parsedUid == "0") {
            Logger::Log(LogLevel::ERROR, "Yandex: Invalid or empty User ID in /account/status response.");
            callback(false);
            return;
        }
        m_userId = parsedUid;
        Logger::Log(LogLevel::INFO, "Yandex: Successfully got User ID: " + m_userId);
        emit UserIdFetched(m_userId);
        callback(true);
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

void YandexClient::FetchRecommendations(int count, const std::string& moodFilter,
                                        std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    FetchWaveTracks(count, moodFilter, "", std::move(callback));
}

void YandexClient::FetchWaveTracks(int /*count*/, const std::string& moodFilter, const std::string& seedTrackId,
                                   std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    auto fetchChartFallback = [this, callback]() {
        QUrl chartUrl("https://api.music.yandex.net/landing3?blocks=chart");
        QNetworkRequest req(chartUrl);
        if (!m_accessToken.empty()) {
            req.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        }
        req.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");
        req.setTransferTimeout(8000);

        SendJsonRequest(req, [callback](const QJsonDocument& json) {
            QJsonArray blocks = json.object()["result"].toObject()["blocks"].toArray();
            QJsonArray trackObjs;
            for (const auto& bVal : blocks) {
                QJsonArray entities = bVal.toObject()["entities"].toArray();
                for (const auto& eVal : entities) {
                    QJsonObject data = eVal.toObject()["data"].toObject();
                    if (data.contains("track") && data["track"].isObject()) {
                        trackObjs.append(data["track"].toObject());
                    } else if (data.contains("title")) {
                        trackObjs.append(data);
                    }
                }
            }
            if (callback) callback(ParseYandexTracks(trackObjs), "");
        }, [callback](const std::string& err) {
            if (callback) callback({}, err);
        });
    };

    if (m_accessToken.empty() || moodFilter == "popular") {
        fetchChartFallback();
        return;
    }

    QString stationId = seedTrackId.empty()
        ? QString("user:onyourwave")
        : QString("track:%1").arg(QString::fromStdString(seedTrackId));

    QUrl url(QString("https://api.music.yandex.net/rotor/station/%1/tracks").arg(stationId));
    QUrlQuery q;
    q.addQueryItem("settings2", "true");
    if (moodFilter == "energy" || moodFilter == "calm") {
        q.addQueryItem("moodEnergy", QString::fromStdString(moodFilter));
    } else if (moodFilter == "discover" || moodFilter == "favorite") {
        q.addQueryItem("diversity", QString::fromStdString(moodFilter));
    }
    url.setQuery(q);

    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");
    request.setTransferTimeout(8000);

    SendJsonRequest(request, [this, fetchChartFallback, callback](const QJsonDocument& json) {
        QJsonObject resObj = json.object()["result"].toObject();
        QString batchId = resObj["batchId"].toString();
        if (!batchId.isEmpty()) {
            m_lastRotorBatchId = batchId.toStdString();
        }
        QJsonArray seq = resObj["sequence"].toArray();
        QJsonArray trackItems;
        for (const auto& itemVal : seq) {
            QJsonObject itemObj = itemVal.toObject();
            if (itemObj.contains("track") && itemObj["track"].isObject()) {
                trackItems.append(itemObj["track"].toObject());
            }
        }
        std::vector<Track> tracks = ParseYandexTracks(trackItems);
        if (!tracks.empty()) {
            if (callback) callback(tracks, "");
        } else {
            fetchChartFallback();
        }
    }, [fetchChartFallback](const std::string&) {
        fetchChartFallback();
    });
}

void YandexClient::SendWaveFeedback(const std::string& eventType, const std::string& trackId, int playedSeconds) {
    if (m_accessToken.empty() || trackId.empty()) return;

    QUrl url("https://api.music.yandex.net/rotor/station/user:onyourwave/feedback");
    if (!m_lastRotorBatchId.empty()) {
        QUrlQuery q;
        q.addQueryItem("batch-id", QString::fromStdString(m_lastRotorBatchId));
        url.setQuery(q);
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");

    QJsonObject bodyObj;
    bodyObj["type"] = QString::fromStdString(eventType);
    bodyObj["timestamp"] = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    bodyObj["trackId"] = QString::fromStdString(trackId);
    if (playedSeconds > 0) {
        bodyObj["totalPlayedSeconds"] = playedSeconds;
    }

    QByteArray payload = QJsonDocument(bodyObj).toJson(QJsonDocument::Compact);
    SendJsonRequest(request, [](const QJsonDocument&) {}, [](const std::string&) {}, payload);
}

void YandexClient::FetchPersonalMixes(std::function<void(const std::vector<RecommendedMix>& mixes, const std::string& error)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback({}, "");
        return;
    }

    QUrl url("https://api.music.yandex.net/landing3?blocks=personal-playlists");
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
    request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");
    request.setTransferTimeout(8000);

    SendJsonRequest(request, [this, callback](const QJsonDocument& json) {
        std::vector<RecommendedMix> mixes;
        mixes.push_back({"ya_wave:default", m_userId, "", "Моя волна", "Бесконечный поток Яндекса", "Yandex", ""});

        QJsonArray blocks = json.object()["result"].toObject()["blocks"].toArray();
        for (const auto& bVal : blocks) {
            QJsonArray entities = bVal.toObject()["entities"].toArray();
            for (const auto& eVal : entities) {
                QJsonObject data = eVal.toObject()["data"].toObject()["data"].toObject();
                if (data.isEmpty()) data = eVal.toObject()["data"].toObject();

                int kind = data["kind"].toInt();
                QJsonValue uidVal = data["uid"];
                QString uidStr = uidVal.isString() ? uidVal.toString() : QString::number(static_cast<qint64>(uidVal.toDouble()));
                if (kind == 0) continue;

                RecommendedMix mix;
                mix.id = std::to_string(kind);
                mix.ownerId = uidStr.toStdString();
                mix.title = data["title"].toString().toStdString();
                mix.subtitle = data["description"].toString().trimmed().toStdString();
                if (mix.subtitle.empty()) mix.subtitle = "Умный плейлист Яндекса";
                mix.source = "Yandex";

                QString coverUri = data["cover"].toObject()["uri"].toString();
                if (coverUri.isEmpty()) coverUri = data["ogImage"].toString();
                if (!coverUri.isEmpty()) {
                    coverUri.replace("%%", "400x400");
                    mix.coverUrl = "https://" + coverUri.toStdString();
                }

                if (!mix.title.empty()) {
                    mixes.push_back(std::move(mix));
                }
            }
        }
        if (callback) callback(mixes, "");
    }, [this, callback](const std::string&) {
        std::vector<RecommendedMix> fallback = {
            {"ya_wave:default", m_userId, "", "Моя волна", "Бесконечный поток Яндекса", "Yandex", ""}
        };
        if (callback) callback(fallback, "");
    });
}

void YandexClient::FetchMixTracks(const RecommendedMix& mix,
                                  std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (mix.id.rfind("ya_wave:", 0) == 0) {
        std::string mood = mix.id.substr(8);
        FetchWaveTracks(30, mood, "", std::move(callback));
        return;
    }

    EnsureUserId([this, mix, callback](bool ok) {
        std::string ownerUid = mix.ownerId.empty() ? m_userId : mix.ownerId;
        if (!ok && ownerUid.empty()) {
            if (callback) callback({}, "Yandex UID unavailable");
            return;
        }

        QUrl url(QString("https://api.music.yandex.net/users/%1/playlists/%2")
                     .arg(QString::fromStdString(ownerUid), QString::fromStdString(mix.id)));
        QNetworkRequest request(url);
        request.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
        request.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");
        request.setTransferTimeout(8000);

        SendJsonRequest(request, [this, callback](const QJsonDocument& json) {
            QJsonArray rawTracks = json.object()["result"].toObject()["tracks"].toArray();
            QJsonArray fullTrackObjs;
            QStringList stubIds;

            for (const auto& tVal : rawTracks) {
                QJsonObject wrapper = tVal.toObject();
                if (wrapper.contains("track") && wrapper["track"].isObject()) {
                    fullTrackObjs.append(wrapper["track"].toObject());
                } else {
                    QJsonValue idV = wrapper["id"];
                    QString idS = idV.isString() ? idV.toString() : QString::number(idV.toInt());
                    if (!idS.isEmpty() && idS != "0") stubIds.append(idS);
                }
            }

            if (!fullTrackObjs.isEmpty()) {
                if (callback) callback(ParseYandexTracks(fullTrackObjs), "");
                return;
            }
            if (stubIds.isEmpty()) {
                if (callback) callback({}, "");
                return;
            }

            QUrl batchUrl("https://api.music.yandex.net/tracks");
            QNetworkRequest batchReq(batchUrl);
            batchReq.setHeader(QNetworkRequest::ContentTypeHeader, "application/x-www-form-urlencoded");
            batchReq.setRawHeader("Authorization", QByteArray("OAuth ") + QByteArray::fromStdString(m_accessToken));
            batchReq.setHeader(QNetworkRequest::UserAgentHeader, "Yandex-Music-API");
            QByteArray postData = "track-ids=" + stubIds.mid(0, 100).join(",").toUtf8();

            SendJsonRequest(batchReq, [callback](const QJsonDocument& bJson) {
                if (callback) callback(ParseYandexTracks(bJson.object()["result"].toArray()), "");
            }, [callback](const std::string& err) {
                if (callback) callback({}, err);
            }, postData);
        }, [callback](const std::string& err) {
            if (callback) callback({}, err);
        });
    });
}