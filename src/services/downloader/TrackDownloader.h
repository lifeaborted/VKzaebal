#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QFile>
#include <QSet>
#include <QString>
#include <functional>
#include <string>
#include "../../models/Track.h"

class TrackDownloader : public QObject {
    Q_OBJECT
public:
    explicit TrackDownloader(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~TrackDownloader() override;
    void Download(const Track& track, const std::string& url, const QString& customDir = QString(), std::function<void(bool success)> onFinished = nullptr);

private:
    QNetworkAccessManager* m_manager = nullptr;
    QSet<QString> m_activePartPaths;
};