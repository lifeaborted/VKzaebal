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
            bool handled = false;
            if (!json.isNull() || statusCode == 401 || statusCode == 403) {
                handled = HandleApiError(json, statusCode);
            }
            if (!handled && statusCode == 401) {
                emit TokenExpired();
            }

            std::string failMsg = (statusCode > 0) ? ("HTTP " + std::to_string(statusCode) + ": " + err) : err;
            if (onFail) onFail(failMsg);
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