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

    void FetchRecommendations(int count, const std::string& moodFilter,
                              std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) override;
    void FetchWaveTracks(int count, const std::string& moodFilter, const std::string& seedTrackId,
                         std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) override;
    void FetchPersonalMixes(std::function<void(const std::vector<RecommendedMix>& mixes, const std::string& error)> callback) override;
    void FetchMixTracks(const RecommendedMix& mix,
                        std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) override;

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
    void RunWhenClientIdReady(std::function<void()> onReady, std::function<void(const std::string&)> onFail);
    void FailPendingRequests(const std::string& error = "SoundCloud client_id unavailable");
    void RequestCdnUrl(const std::string& trackId, const QString& transUrl, const QString& trackAuth, std::function<void(const std::string&, bool)> callback);

    std::string m_clientId;
    std::string m_userId;
    QString m_nextHref;
    bool m_isFetchingClientId = false;
    bool m_retriedClientIdOn401 = false;
    std::vector<std::pair<std::string, std::function<void(const std::string&, bool)>>> m_pendingTrackRequests;
    std::vector<std::pair<std::function<void()>, std::function<void(const std::string&)>>> m_pendingClientIdWaiters;
    std::unordered_map<std::string, TranscodingInfo> m_trackTranscodings;
    QPointer<QNetworkReply> m_currentFetchReply = nullptr;
};