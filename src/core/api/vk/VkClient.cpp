#include "VkClient.h"
#include "VkDeviceManager.h"
#include "utils/logger/Logger.h"

#include <QUrl>
#include <QUrlQuery>
#include <QNetworkRequest>
#include <QJsonObject>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QSslError>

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
    outBody.replace("+", "%2B");
    return request;
}

void VkClient::ValidateToken(std::function<void(bool isValid, bool isNetworkError)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, false);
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
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(10000);

    QNetworkReply* reply = m_manager->post(request, body);
    connect(reply, &QNetworkReply::sslErrors, this, [reply](const QList<QSslError>& errors) {
        for (const auto& err : errors) {
            Logger::Log(LogLevel::WARNING, "VK ValidateToken SSL Handshake Warning: " + err.errorString().toStdString());
        }
        reply->ignoreSslErrors();
    });

    QPointer<VkClient> safeThis(this);
    connect(reply, &QNetworkReply::finished, this, [safeThis, reply, callback]() {
        reply->deleteLater();
        if (!safeThis) return;
        safeThis->m_isValidatingToken = false;

        int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        QByteArray data = reply->readAll();

        if (reply->error() != QNetworkReply::NoError) {
            if (statusCode == 401) {
                Logger::Log(LogLevel::WARNING, "VkClient: ValidateToken rejected with HTTP 401.");
                if (callback) callback(false, false);
                return;
            }
            if (!data.isEmpty()) {
                QJsonDocument errDoc = QJsonDocument::fromJson(data);
                if (errDoc.isObject() && errDoc.object().contains("error")) {
                    int errCode = errDoc.object()["error"].toObject()["error_code"].toInt();
                    if (errCode == 5 || errCode == 15 || errCode == 27 || errCode == 1117) {
                        Logger::Log(LogLevel::WARNING, "VkClient: ValidateToken rejected with VK error code " + std::to_string(errCode));
                        if (callback) callback(false, false);
                        return;
                    }
                }
            }
            Logger::Log(LogLevel::WARNING, "VkClient: ValidateToken network error (" + std::to_string(statusCode) + "): " + reply->errorString().toStdString());
            if (callback) callback(false, true);
            return;
        }

        QJsonDocument json = QJsonDocument::fromJson(data);
        if (json.isNull() || !json.isObject()) {
            Logger::Log(LogLevel::WARNING, "VkClient: ValidateToken received invalid JSON.");
            if (callback) callback(false, true);
            return;
        }

        QJsonObject root = json.object();
        if (root.contains("error")) {
            QJsonObject errObj = root["error"].toObject();
            int errCode = errObj["error_code"].toInt();
            std::string errMsg = errObj["error_msg"].toString().toStdString();
            Logger::Log(LogLevel::ERROR, "VK API Error [" + std::to_string(errCode) + "]: " + errMsg);

            if (errMsg.find("user is blocked") != std::string::npos || errMsg.find("User is deactivated") != std::string::npos) {
                emit safeThis->UserBlocked("VK", errMsg);
                if (callback) callback(false, false);
                return;
            }
            if (errCode == 5 || errCode == 15 || errCode == 27 || errCode == 1117) {
                if (callback) callback(false, false);
                return;
            }
            if (callback) callback(false, true);
            return;
        }

        QJsonArray users = root["response"].toArray();
        if (!users.isEmpty()) {
            QJsonObject u = users[0].toObject();
            if (u.contains("deactivated")) {
                std::string status = u["deactivated"].toString().toStdString();
                Logger::Log(LogLevel::ERROR, "VK: Account is deactivated/frozen: " + status);
                emit safeThis->UserBlocked("VK", "User account is " + status);
                if (callback) callback(false, false);
                return;
            }
        }
        Logger::Log(LogLevel::INFO, "VkClient: Token validated successfully.");
        if (callback) callback(true, false);
    });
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

std::vector<Track> VkClient::ParseVkTracks(const QJsonArray& items, bool includeAccessKey) {
    std::vector<Track> tracks;
    tracks.reserve(items.size());

    for (const QJsonValue& val : items) {
        QJsonObject trackJson = val.toObject();
        Track track;

        int owner_id = trackJson["owner_id"].toInt();
        int audio_id = trackJson["id"].toInt();

        track.id = std::to_string(owner_id) + "_" + std::to_string(audio_id);
        if (includeAccessKey && trackJson.contains("access_key")) {
            QString ak = trackJson["access_key"].toString().trimmed();
            if (!ak.isEmpty()) {
                track.id += "_" + ak.toStdString();
            }
        }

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
        std::vector<Track> tracks = ParseVkTracks(items, true);
        if (callback) callback(tracks, "");
    }, [callback](const std::string& err) {
        if (callback) callback({}, err);
    }, body);
}

void VkClient::AddTrackToFavorites(const std::string& trackId, const std::string& ownerId,
                                   std::function<void(bool, const std::string&)> callback) {
    AddTrackToFavoritesWithId(trackId, ownerId, [callback](bool ok, const std::string& err, const std::string&) {
        if (callback) callback(ok, err);
    });
}

void VkClient::AddTrackToFavoritesWithId(const std::string& trackId, const std::string& ownerId,
                                         std::function<void(bool, const std::string&, const std::string&)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback(false, "VK access token is empty", trackId);
        return;
    }

    std::string cleanAudioId = trackId;
    std::string cleanOwnerId = ownerId;
    auto underscorePos = cleanAudioId.find('_');
    if (underscorePos != std::string::npos) {
        cleanOwnerId = cleanAudioId.substr(0, underscorePos);
        cleanAudioId = cleanAudioId.substr(underscorePos + 1);
        auto secondUnderscore = cleanAudioId.find('_');
        if (secondUnderscore != std::string::npos) {
            cleanAudioId = cleanAudioId.substr(0, secondUnderscore);
        }
    }
    if (cleanOwnerId.empty()) {
        cleanOwnerId = m_userId;
    }

    if (!m_userId.empty() && cleanOwnerId == m_userId) {
        if (callback) callback(true, "", m_userId + "_" + cleanAudioId);
        return;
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

    SendJsonRequest(request, [this, trackId, callback](const QJsonDocument& json) {
        QJsonObject root = json.object();
        if (root.contains("error")) {
            std::string errMsg = root["error"].toObject()["error_msg"].toString().toStdString();
            if (callback) callback(false, errMsg, trackId);
        } else {
            qint64 newAudioId = root["response"].toVariant().toLongLong();
            std::string resolvedId = (newAudioId > 0 && !m_userId.empty())
                ? (m_userId + "_" + std::to_string(newAudioId))
                : trackId;
            if (callback) callback(true, "", resolvedId);
        }
    }, [trackId, callback](const std::string& err) {
        if (callback) callback(false, err, trackId);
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

void VkClient::FetchRecommendations(int count, const std::string& moodFilter,
                                    std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    FetchWaveTracks(count, moodFilter, "", std::move(callback));
}

void VkClient::FetchWaveTracks(int count, const std::string& moodFilter, const std::string& seedTrackId,
                               std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (m_accessToken.empty()) {
        if (callback) callback({}, "VK access token is empty");
        return;
    }

    int safeCount = (count < 15) ? 40 : ((count > 100) ? 100 : count);

    auto fetchUserPersonalRecs = [this, safeCount, callback]() {
        std::vector<std::pair<QString, QString>> recParams = {
            {"access_token", QString::fromStdString(m_accessToken)},
            {"v", QString::fromStdString(m_apiVersion)},
            {"count", QString::number(safeCount)},
            {"shuffle", "1"},
            {"lang", "ru"},
            {"https", "1"}
        };
        if (!m_userId.empty()) {
            recParams.push_back({"user_id", QString::fromStdString(m_userId)});
        }
        QByteArray recBody;
        QNetworkRequest recReq = BuildSignedPostRequest("audio.getRecommendations", recParams, recBody);
        recReq.setTransferTimeout(8000);
        SendJsonRequest(recReq, [callback](const QJsonDocument& json) {
            QJsonValue resp = json.object()["response"];
            QJsonArray items = resp.isArray() ? resp.toArray() : resp.toObject()["items"].toArray();
            if (callback) callback(ParseVkTracks(items, true), "");
        }, [callback](const std::string& err) {
            if (callback) callback({}, err);
        }, recBody);
    };

    if (moodFilter == "recent" && !m_userId.empty()) {
        std::vector<std::pair<QString, QString>> recentParams = {
            {"access_token", QString::fromStdString(m_accessToken)},
            {"v", QString::fromStdString(m_apiVersion)},
            {"user_id", QString::fromStdString(m_userId)},
            {"count", QString::number(safeCount)},
            {"lang", "ru"},
            {"https", "1"}
        };
        QByteArray recentBody;
        QNetworkRequest recentReq = BuildSignedPostRequest("audio.getRecentAudios", recentParams, recentBody);
        recentReq.setTransferTimeout(8000);
        SendJsonRequest(recentReq, [fetchUserPersonalRecs, callback](const QJsonDocument& json) {
            QJsonValue resp = json.object()["response"];
            QJsonArray items = resp.isArray() ? resp.toArray() : resp.toObject()["items"].toArray();
            std::vector<Track> tracks = ParseVkTracks(items, true);
            if (!tracks.empty()) {
                if (callback) callback(tracks, "");
            } else {
                fetchUserPersonalRecs();
            }
        }, [fetchUserPersonalRecs](const std::string&) {
            fetchUserPersonalRecs();
        }, recentBody);
        return;
    }

    if (!seedTrackId.empty()) {
        std::string cleanTarget = seedTrackId;
        auto firstUs = cleanTarget.find('_');
        if (firstUs != std::string::npos) {
            auto secondUs = cleanTarget.find('_', firstUs + 1);
            if (secondUs != std::string::npos) {
                cleanTarget = cleanTarget.substr(0, secondUs);
            }
        }
        std::vector<std::pair<QString, QString>> seedParams = {
            {"access_token", QString::fromStdString(m_accessToken)},
            {"v", QString::fromStdString(m_apiVersion)},
            {"target_audio", QString::fromStdString(cleanTarget)},
            {"count", QString::number(safeCount)},
            {"shuffle", "1"},
            {"lang", "ru"},
            {"https", "1"}
        };
        QByteArray seedBody;
        QNetworkRequest seedReq = BuildSignedPostRequest("audio.getRecommendations", seedParams, seedBody);
        seedReq.setTransferTimeout(8000);
        SendJsonRequest(seedReq, [fetchUserPersonalRecs, callback](const QJsonDocument& json) {
            QJsonValue resp = json.object()["response"];
            QJsonArray items = resp.isArray() ? resp.toArray() : resp.toObject()["items"].toArray();
            std::vector<Track> tracks = ParseVkTracks(items, true);
            if (!tracks.empty()) {
                if (callback) callback(tracks, "");
            } else {
                fetchUserPersonalRecs();
            }
        }, [fetchUserPersonalRecs](const std::string&) {
            fetchUserPersonalRecs();
        }, seedBody);
        return;
    }

    fetchUserPersonalRecs();
}

static void AppendVkPlaylistItems(const QJsonArray& items, std::vector<RecommendedMix>& outMixes,
                                  std::unordered_set<std::string>& seenKeys) {
    auto extractPhoto = [](const QJsonObject& photoObj) -> QString {
        for (const QString& k : {QString("photo_600"), QString("photo_300"), QString("photo_1200"), QString("photo_270")}) {
            if (photoObj.contains(k) && !photoObj[k].toString().isEmpty()) return photoObj[k].toString();
        }
        return "";
    };

    for (const auto& val : items) {
        QJsonObject pl = val.toObject();
        int plId = pl["id"].toInt();
        int ownerId = pl["owner_id"].toInt();
        if (plId == 0 || ownerId == 0) continue;

        std::string uniq = std::to_string(ownerId) + "_" + std::to_string(plId);
        if (!seenKeys.insert(uniq).second) continue;

        RecommendedMix mix;
        mix.id = std::to_string(plId);
        mix.ownerId = std::to_string(ownerId);
        mix.accessKey = pl["access_key"].toString().toStdString();
        mix.title = pl["title"].toString().trimmed().toStdString();
        mix.source = "VK";
        if (mix.title.empty()) continue;

        QString subtitle = pl["subtitle"].toString().trimmed();
        QString desc = pl["description"].toString().trimmed();
        int cnt = pl["count"].toInt();
        if (!subtitle.isEmpty()) mix.subtitle = subtitle.toStdString();
        else if (!desc.isEmpty()) mix.subtitle = desc.toStdString();
        else if (cnt > 0) mix.subtitle = std::to_string(cnt) + " треков";
        else mix.subtitle = "Плейлист ВК";

        QString cover;
        if (pl.contains("photo") && pl["photo"].isObject()) {
            cover = extractPhoto(pl["photo"].toObject());
        }
        if (cover.isEmpty() && pl.contains("thumbs") && pl["thumbs"].isArray()) {
            QJsonArray thumbs = pl["thumbs"].toArray();
            if (!thumbs.isEmpty()) cover = extractPhoto(thumbs[0].toObject());
        }
        mix.coverUrl = cover.toStdString();
        outMixes.push_back(std::move(mix));
    }
}

void VkClient::FetchPersonalMixes(std::function<void(const std::vector<RecommendedMix>& mixes, const std::string& error)> callback) {
    if (m_accessToken.empty() || m_userId.empty()) {
        if (callback) callback({}, "");
        return;
    }

    auto fetchOwnPlaylistsOnly = [this, callback](std::vector<RecommendedMix> baseMixes,
                                                  std::unordered_set<std::string> seenKeys) {
        std::vector<std::pair<QString, QString>> params = {
            {"access_token", QString::fromStdString(m_accessToken)},
            {"v", QString::fromStdString(m_apiVersion)},
            {"owner_id", QString::fromStdString(m_userId)},
            {"count", "30"},
            {"extended", "1"},
            {"lang", "ru"},
            {"https", "1"}
        };
        QByteArray body;
        QNetworkRequest request = BuildSignedPostRequest("audio.getPlaylists", params, body);
        request.setTransferTimeout(8000);

        SendJsonRequest(request, [callback, baseMixes = std::move(baseMixes), seenKeys = std::move(seenKeys)](const QJsonDocument& json) mutable {
            QJsonArray items = json.object()["response"].toObject()["items"].toArray();
            AppendVkPlaylistItems(items, baseMixes, seenKeys);
            if (callback) callback(baseMixes, "");
        }, [callback, baseMixes](const std::string&) {
            if (callback) callback(baseMixes, "");
        }, body);
    };

    // Запрашиваем каталог музыки пользователя (v=5.129), содержащий «Собрано алгоритмами» (Открытия, Новинки, Плейлист дня) + личные плейлисты
    std::vector<std::pair<QString, QString>> catParams = {
        {"access_token", QString::fromStdString(m_accessToken)},
        {"v", "5.129"},
        {"url", QString("https://vk.ru/audios%1").arg(QString::fromStdString(m_userId))},
        {"need_blocks", "1"},
        {"lang", "ru"},
        {"https", "1"}
    };
    QByteArray catBody;
    QNetworkRequest catReq = BuildSignedPostRequest("catalog.getAudio", catParams, catBody);
    catReq.setTransferTimeout(8000);

    SendJsonRequest(catReq, [this, fetchOwnPlaylistsOnly](const QJsonDocument& json) {
        std::vector<RecommendedMix> mixes;
        std::unordered_set<std::string> seenKeys;
        mixes.push_back({"vk_recent", m_userId, "", "Недавнее", "Недавно прослушанные", "VK", ""});

        QJsonObject resp = json.object()["response"].toObject();
        if (resp.contains("playlists") && resp["playlists"].isArray()) {
            AppendVkPlaylistItems(resp["playlists"].toArray(), mixes, seenKeys);
        }
        fetchOwnPlaylistsOnly(std::move(mixes), std::move(seenKeys));
    }, [this, fetchOwnPlaylistsOnly](const std::string&) {
        std::vector<RecommendedMix> mixes;
        std::unordered_set<std::string> seenKeys;
        mixes.push_back({"vk_recent", m_userId, "", "Недавнее", "Недавно прослушанные", "VK", ""});
        fetchOwnPlaylistsOnly(std::move(mixes), std::move(seenKeys));
    }, catBody);
}

void VkClient::FetchMixTracks(const RecommendedMix& mix,
                              std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    if (mix.id == "vk_recent") {
        FetchWaveTracks(80, "recent", "", std::move(callback));
        return;
    }
    if (mix.id.rfind("vk_wave:", 0) == 0) {
        std::string mood = mix.id.substr(8);
        FetchWaveTracks(50, mood, "", std::move(callback));
        return;
    }

    if (m_accessToken.empty()) {
        if (callback) callback({}, "VK access token is empty");
        return;
    }

    const QString ownerStr = QString::fromStdString(mix.ownerId.empty() ? m_userId : mix.ownerId);
    const QString plIdStr = QString::fromStdString(mix.id);
    const QString akStr = QString::fromStdString(mix.accessKey);

    std::vector<std::pair<QString, QString>> params = {
        {"access_token", QString::fromStdString(m_accessToken)},
        {"v", QString::fromStdString(m_apiVersion)},
        {"owner_id", ownerStr},
        {"album_id", plIdStr},
        {"count", "100"},
        {"lang", "ru"},
        {"https", "1"}
    };
    if (!akStr.isEmpty()) {
        params.push_back({"access_key", akStr});
    }

    QByteArray body;
    QNetworkRequest request = BuildSignedPostRequest("audio.get", params, body);
    request.setTransferTimeout(8000);

    SendJsonRequest(request, [this, ownerStr, plIdStr, akStr, callback](const QJsonDocument& json) {
        QJsonArray items = json.object()["response"].toObject()["items"].toArray();
        std::vector<Track> parsed = ParseVkTracks(items, true);
        if (!parsed.empty()) {
            if (callback) callback(parsed, "");
            return;
        }
        // Фолбэк для системных/алгоритмических плейлистов ВК (v=5.127, playlist_id)
        QString code = QString("return API.audio.get({\"owner_id\":%1,\"playlist_id\":%2,\"access_key\":\"%3\",\"count\":100}).items;")
                           .arg(ownerStr, plIdStr, akStr);
        std::vector<std::pair<QString, QString>> execParams = {
            {"code", code},
            {"access_token", QString::fromStdString(m_accessToken)},
            {"v", "5.127"},
            {"lang", "ru"},
            {"https", "1"}
        };
        QByteArray execBody;
        QNetworkRequest execReq = BuildSignedPostRequest("execute", execParams, execBody);
        execReq.setTransferTimeout(8000);
        SendJsonRequest(execReq, [callback](const QJsonDocument& execJson) {
            QJsonArray execItems = execJson.object()["response"].toArray();
            if (callback) callback(ParseVkTracks(execItems, true), "");
        }, [callback](const std::string& err) {
            if (callback) callback({}, err);
        }, execBody);
    }, [callback](const std::string& err) {
        if (callback) callback({}, err);
    }, body);
}