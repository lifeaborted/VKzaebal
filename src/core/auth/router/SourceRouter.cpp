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
            FinishAuthFlow();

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
            FinishAuthFlow();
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
        FinishAuthFlow();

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
            if (m_authEngine || m_isAuthFlowActive) {
                FinishAuthFlow();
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
        FinishAuthFlow();
        emit AuthUiStateChanged(false);
    } else {
        QWindow* rootWindow = qobject_cast<QWindow*>(m_authEngine->rootObjects().first());
        if (rootWindow) {
            connect(rootWindow, &QWindow::visibleChanged, this, [this, forceVisible](bool visible) {
                if (!visible && forceVisible && m_authEngine) {
                    FinishAuthFlow();
                    emit AuthUiStateChanged(false);
                    EmitStatus("[Инфо] Окно авторизации закрыто.");
                }
            });
        }
    }
#endif
}

void SourceRouter::FinishAuthFlow() {
    if (m_silentAuthTimer) {
        m_silentAuthTimer->stop();
        m_silentAuthTimer->deleteLater();
        m_silentAuthTimer = nullptr;
    }
    if (m_authEngine) {
        m_authEngine->deleteLater();
        m_authEngine = nullptr;
    }
    if (m_isAuthFlowActive) {
        m_isAuthFlowActive = false;
        emit AuthUiStateChanged(false);
    }
}

void SourceRouter::OnSpotifyTokenReceived(const std::string& token) {
    FinishAuthFlow();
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
    FinishAuthFlow();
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
            safeThis->m_vkAuthService->RefreshToken(secret, [safeThis, secret](bool ok, const std::string& newToken, const std::string& err, bool isNetworkError) {
                if (!safeThis) return;
                if (ok && !newToken.empty()) {
                    safeThis->m_authManager->SaveToken(newToken, "VK");
                    auto* vk = safeThis->GetVkClient();
                    if (vk) {
                        vk->SetAccessToken(newToken);
                        vk->SetSecret(secret);
                        Logger::Log(LogLevel::INFO, "SourceRouter: VK token silently refreshed via secret!");
                        safeThis->EmitStatus("[УСПЕХ] Токен VK успешно продлен в фоне!");
                        emit safeThis->AuthUiStateChanged(false);
                        emit safeThis->SourceAuthSuccess("VK");
                        emit safeThis->ProviderReady(true);
                        if (safeThis->m_currentProvider == vk) {
                            vk->FetchAllUserAudio(0, 200);
                        }
                    }
                    return;
                }

                if (isNetworkError) {
                    Logger::Log(LogLevel::WARNING, "SourceRouter: Network error during VK silent refresh (" + err + "). Preserving saved token.");
                    safeThis->EmitStatus("[VK] Ошибка сети при продлении сессии — сохраненный токен оставлен.");
                    emit safeThis->ProviderReady(false);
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

                    vk->ValidateToken([safeThis, vk](bool isValid, bool isNetworkError) {
                        if (!safeThis) return;
                        if (isValid) {
                            Logger::Log(LogLevel::INFO, "SourceRouter: Saved VK token is valid.");
                            emit safeThis->AuthUiStateChanged(false);
                            emit safeThis->SourceAuthSuccess("VK");
                            emit safeThis->ProviderReady(true);
                            vk->FetchAllUserAudio(0, 200);
                        } else if (isNetworkError) {
                            Logger::Log(LogLevel::WARNING, "SourceRouter: Network error validating VK token. Preserving saved token.");
                            safeThis->EmitStatus("[VK] Нет соединения с сетью — сохранена локальная сессия.");
                            emit safeThis->ProviderReady(false);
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

    QPointer<SourceRouter> safeThis(this);
    m_authManager->GetSavedToken("Spotify", [safeThis, spDc, clientId](const std::string& savedToken) {
        if (!safeThis) return;
        auto* sp = safeThis->GetSpotifyClient();
        if (!sp) return;

        if (!spDc.isEmpty()) {
            if (savedToken.empty()) {
                safeThis->EmitStatus("[Spotify] Требуется авторизация в аккаунте.");
                emit safeThis->SourceAuthRequired("Spotify");
                emit safeThis->ProviderReady(false);
            } else {
                sp->SetAccessToken(savedToken);
                safeThis->EmitStatus("[Spotify] Проверка сохраненного токена (sp_dc)...");

                sp->ValidateToken([safeThis, sp](bool isValid, bool isNetworkError) {
                    if (!safeThis) return;
                    if (isValid) {
                        emit safeThis->AuthUiStateChanged(false);
                        safeThis->EmitStatus("[УСПЕХ] Синхронизация треков Spotify...");
                        emit safeThis->SourceAuthSuccess("Spotify");
                        emit safeThis->ProviderReady(true);
                        sp->FetchAllUserAudio(0, 50);
                    } else if (isNetworkError) {
                        Logger::Log(LogLevel::WARNING, "SourceRouter: Network error validating Spotify token (sp_dc). Preserving saved token.");
                        safeThis->EmitStatus("[Spotify] Нет соединения с сетью — сохранена локальная сессия.");
                        emit safeThis->ProviderReady(false);
                    } else {
                        safeThis->EmitStatus("[ВНИМАНИЕ] Токен Spotify устарел.");
                        safeThis->m_authManager->ClearSavedToken("Spotify");
                        sp->SetAccessToken("");
                        emit safeThis->SourceAuthRequired("Spotify");
                        emit safeThis->ProviderReady(false);
                    }
                });
            }
        } else if (!clientId.isEmpty()) {
            if (savedToken.empty()) {
                safeThis->EmitStatus("[Spotify] Требуется авторизация в аккаунте.");
                emit safeThis->SourceAuthRequired("Spotify");
                emit safeThis->ProviderReady(false);
            } else {
                sp->SetAccessToken(savedToken);
                safeThis->EmitStatus("[Spotify] Проверка сохраненного токена (PKCE)...");

                sp->ValidateToken([safeThis, sp](bool isValid, bool isNetworkError) {
                    if (!safeThis) return;
                    if (isValid) {
                        emit safeThis->AuthUiStateChanged(false);
                        safeThis->EmitStatus("[УСПЕХ] Синхронизация треков Spotify...");
                        emit safeThis->SourceAuthSuccess("Spotify");
                        emit safeThis->ProviderReady(true);
                        sp->FetchAllUserAudio(0, 50);
                    } else if (isNetworkError) {
                        Logger::Log(LogLevel::WARNING, "SourceRouter: Network error validating Spotify token (PKCE). Preserving saved token.");
                        safeThis->EmitStatus("[Spotify] Нет соединения с сетью — сохранена локальная сессия.");
                        emit safeThis->ProviderReady(false);
                    } else {
                        safeThis->EmitStatus("[ВНИМАНИЕ] Токен Spotify устарел.");
                        safeThis->m_authManager->ClearSavedToken("Spotify");
                        sp->SetAccessToken("");
                        emit safeThis->SourceAuthRequired("Spotify");
                        emit safeThis->ProviderReady(false);
                    }
                });
            }
        } else {
            emit safeThis->AuthUiStateChanged(false);
            safeThis->EmitStatus("[Spotify] Требуется авторизация в аккаунте.");
            emit safeThis->SourceAuthRequired("Spotify");
            emit safeThis->ProviderReady(false);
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
    FinishAuthFlow();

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
    for (char& c : lowerSvc) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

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

void SourceRouter::NotifyPreinitOneDone() {
    if (m_pendingPreinitReads > 0) {
        m_pendingPreinitReads--;
    }
    if (m_pendingPreinitReads == 0 && !m_preinitWaiters.empty()) {
        auto waiters = std::move(m_preinitWaiters);
        m_preinitWaiters.clear();
        for (auto& w : waiters) {
            if (w) w();
        }
    }
}

void SourceRouter::RunWhenProvidersInitialized(std::function<void()> callback) {
    if (!m_providersPreinitStarted) {
        EnsureAllProvidersInitialized();
    }
    if (m_pendingPreinitReads <= 0) {
        if (callback) callback();
        return;
    }
    m_preinitWaiters.push_back(std::move(callback));
}

void SourceRouter::EnsureAllProvidersInitialized() {
    if (m_providersPreinitStarted) {
        return;
    }
    m_providersPreinitStarted = true;
    m_pendingPreinitReads = 5;

    QPointer<SourceRouter> safeThis(this);
    auto finishOne = [safeThis]() {
        if (safeThis) safeThis->NotifyPreinitOneDone();
    };

    // VK
    if (auto* vk = GetVkClient(); vk && vk->GetAccessToken().empty()) {
        m_authManager->GetSavedToken("VK", [safeThis, finishOne](const std::string& savedToken) {
            if (!safeThis) return;
            if (savedToken.empty()) {
                finishOne();
                return;
            }
            safeThis->m_authManager->GetSavedSecret("VK", [safeThis, savedToken, finishOne](const std::string& savedSecret) {
                if (!safeThis) return;
                auto* vkClient = safeThis->GetVkClient();
                if (vkClient && vkClient->GetAccessToken().empty()) {
                    vkClient->SetAccessToken(savedToken);
                    if (!savedSecret.empty()) vkClient->SetSecret(savedSecret);
                    safeThis->m_authManager->GetSavedUserId("VK", [safeThis, vkClient](const std::string& uid) {
                        if (safeThis && vkClient && !uid.empty()) {
                            vkClient->SetUserId(uid);
                            Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized VK client with cached UID: " + uid);
                        }
                    });
                    Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized VK client with saved token & secret.");
                }
                finishOne();
            });
        });
    } else {
        finishOne();
    }

    // Yandex
    if (auto* ya = GetYandexClient(); ya && ya->GetAccessToken().empty()) {
        m_authManager->GetSavedToken("Yandex", [safeThis, finishOne](const std::string& token) {
            if (!safeThis) return;
            auto* yaClient = safeThis->GetYandexClient();
            if (yaClient && !token.empty() && yaClient->GetAccessToken().empty()) {
                yaClient->SetAccessToken(token);
                safeThis->m_authManager->GetSavedUserId("Yandex", [safeThis, yaClient](const std::string& uid) {
                    if (safeThis && yaClient && !uid.empty()) {
                        yaClient->SetUserId(uid);
                        Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized Yandex client with cached UID: " + uid);
                    }
                });
                Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized Yandex client with saved token.");
            }
            finishOne();
        });
    } else {
        finishOne();
    }

    // SoundCloud
    if (auto* sc = GetSoundCloudClient(); sc && sc->GetAccessToken().empty()) {
        m_authManager->GetSavedToken("SoundCloud", [safeThis, finishOne](const std::string& token) {
            if (!safeThis) return;
            auto* scClient = safeThis->GetSoundCloudClient();
            if (scClient && !token.empty() && scClient->GetAccessToken().empty()) {
                scClient->SetAccessToken(token);
                scClient->InitializeWithToken();
                Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized SoundCloud client with saved token.");
            }
            finishOne();
        });
    } else {
        finishOne();
    }

    // Spotify
    if (auto* sp = GetSpotifyClient(); sp && sp->GetAccessToken().empty()) {
        QString spDc = m_envVars.value("SPOTIFY_SP_DC", "");
        if (!spDc.isEmpty()) {
            sp->AuthWithSpDc(spDc);
            finishOne();
        } else {
            m_authManager->GetSavedToken("Spotify", [safeThis, finishOne](const std::string& token) {
                if (!safeThis) return;
                auto* spClient = safeThis->GetSpotifyClient();
                if (spClient && !token.empty() && spClient->GetAccessToken().empty()) {
                    spClient->SetAccessToken(token);
                    Logger::Log(LogLevel::INFO, "SourceRouter: Pre-initialized Spotify client with saved token.");
                }
                finishOne();
            });
        }
    } else {
        finishOne();
    }

    // YouTube
    if (auto* yt = GetYouTubeClient(); yt && yt->GetAccessToken().empty()) {
        QString envCookie = m_envVars.value("YOUTUBE_COOKIE", "");
        m_authManager->GetSavedToken("YouTube", [safeThis, envCookie, finishOne](const std::string& savedToken) {
            if (!safeThis) return;
            auto* ytClient = safeThis->GetYouTubeClient();
            if (ytClient) {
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
            }
            finishOne();
        });
    } else {
        finishOne();
    }

    // Safety timeout in case a platform Keychain backend stalls
    QTimer::singleShot(2500, this, [safeThis]() {
        if (!safeThis || safeThis->m_pendingPreinitReads <= 0) return;
        Logger::Log(LogLevel::WARNING, "SourceRouter: Keychain pre-init barrier timed out; flushing waiters.");
        safeThis->m_pendingPreinitReads = 0;
        auto waiters = std::move(safeThis->m_preinitWaiters);
        safeThis->m_preinitWaiters.clear();
        for (auto& w : waiters) {
            if (w) w();
        }
    });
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

void SourceRouter::AddTrackToFavoritesWithId(const Track& track,
                                             std::function<void(bool success, const std::string& error, const std::string& resolvedId)> callback) {
    if (m_searchAggregator) {
        m_searchAggregator->AddTrackToFavoritesWithId(track, std::move(callback));
    } else if (callback) {
        callback(false, "Search aggregator unavailable", track.id);
    }
}

void SourceRouter::RemoveTrackFromFavorites(const Track& track, std::function<void(bool success, const std::string& error)> callback) {
    if (m_searchAggregator) {
        m_searchAggregator->RemoveTrackFromFavorites(track, std::move(callback));
    } else if (callback) {
        callback(false, "Search aggregator unavailable");
    }
}

void SourceRouter::FetchRecommendations(const std::string& source, int count, const std::string& moodFilter,
                                        std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    FetchWaveTracks(source, count, moodFilter, "", std::move(callback));
}

void SourceRouter::FetchWaveTracks(const std::string& source, int count, const std::string& moodFilter, const std::string& seedTrackId,
                                   std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    std::string lowerS = source;
    for (char& ch : lowerS) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    bool isAll = (lowerS.empty() || lowerS == "all" || lowerS == "все" || lowerS == "offline" || source.rfind("Custom:", 0) == 0);

    if (!isAll) {
        EnsureAllProvidersInitialized();
        IAudioProvider* prov = GetOrCreateProvider(source);
        if (!prov) {
            if (callback) callback({}, "Unknown provider: " + source);
            return;
        }
        prov->FetchWaveTracks(count, moodFilter, seedTrackId, std::move(callback));
        return;
    }

    QPointer<SourceRouter> safeThis(this);
    RunWhenProvidersInitialized([safeThis, count, moodFilter, callback = std::move(callback)]() mutable {
        if (!safeThis) return;
        std::vector<std::string> candidates = {"VK", "Yandex", "SoundCloud", "YouTube"};
        std::vector<IAudioProvider*> activeProvs;
        for (const auto& name : candidates) {
            IAudioProvider* p = safeThis->GetProvider(name);
            if (!p) continue;
            if (name == "SoundCloud" || !p->GetAccessToken().empty()) {
                activeProvs.push_back(p);
            }
        }

        if (activeProvs.empty()) {
            if (callback) callback({}, "Нет авторизованных источников");
            return;
        }

        const size_t numProvs = activeProvs.size();
        int perSourceCount = std::max(10, (count + static_cast<int>(numProvs) - 1) / static_cast<int>(numProvs));
        auto resultsPerProv = std::make_shared<std::vector<std::vector<Track>>>(numProvs);
        auto remaining = std::make_shared<int>(static_cast<int>(numProvs));

        for (size_t i = 0; i < numProvs; ++i) {
            activeProvs[i]->FetchWaveTracks(perSourceCount, moodFilter, "", [resultsPerProv, remaining, callback, i, numProvs](const std::vector<Track>& res, const std::string&) {
                if (!res.empty()) {
                    (*resultsPerProv)[i] = res;
                }
                (*remaining)--;
                if (*remaining == 0) {
                    size_t maxLen = 0;
                    for (const auto& v : *resultsPerProv) maxLen = std::max(maxLen, v.size());
                    std::vector<Track> merged;
                    std::unordered_set<std::string> seen;
                    for (size_t row = 0; row < maxLen; ++row) {
                        for (size_t col = 0; col < numProvs; ++col) {
                            if (row < (*resultsPerProv)[col].size()) {
                                const auto& tr = (*resultsPerProv)[col][row];
                                std::string key = tr.source + ":" + tr.id;
                                if (seen.insert(key).second) {
                                    merged.push_back(tr);
                                }
                            }
                        }
                    }
                    if (callback) callback(merged, "");
                }
            });
        }
    });
}

void SourceRouter::FetchPersonalMixes(const std::string& source,
                                      std::function<void(const std::vector<RecommendedMix>& mixes, const std::string& error)> callback) {
    std::string lowerS = source;
    for (char& ch : lowerS) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    bool isAll = (lowerS.empty() || lowerS == "all" || lowerS == "все" || lowerS == "offline" || source.rfind("Custom:", 0) == 0);

    if (!isAll) {
        EnsureAllProvidersInitialized();
        IAudioProvider* prov = GetOrCreateProvider(source);
        if (!prov) {
            if (callback) callback({}, "Unknown provider: " + source);
            return;
        }
        prov->FetchPersonalMixes(std::move(callback));
        return;
    }

    QPointer<SourceRouter> safeThis(this);
    RunWhenProvidersInitialized([safeThis, callback = std::move(callback)]() mutable {
        if (!safeThis) return;
        std::vector<std::string> candidates = {"VK", "Yandex", "SoundCloud", "YouTube"};
        std::vector<IAudioProvider*> activeProvs;
        for (const auto& name : candidates) {
            IAudioProvider* p = safeThis->GetProvider(name);
            if (!p) continue;
            if (name == "SoundCloud" || !p->GetAccessToken().empty()) {
                activeProvs.push_back(p);
            }
        }

        if (activeProvs.empty()) {
            if (callback) callback({}, "");
            return;
        }

        const size_t numProvs = activeProvs.size();
        auto resultsPerProv = std::make_shared<std::vector<std::vector<RecommendedMix>>>(numProvs);
        auto remaining = std::make_shared<int>(static_cast<int>(numProvs));

        for (size_t i = 0; i < numProvs; ++i) {
            activeProvs[i]->FetchPersonalMixes([resultsPerProv, remaining, callback, i, numProvs](const std::vector<RecommendedMix>& res, const std::string&) {
                if (!res.empty()) {
                    (*resultsPerProv)[i] = res;
                }
                (*remaining)--;
                if (*remaining == 0) {
                    size_t maxLen = 0;
                    for (const auto& v : *resultsPerProv) maxLen = std::max(maxLen, v.size());
                    std::vector<RecommendedMix> merged;
                    for (size_t row = 0; row < maxLen; ++row) {
                        for (size_t col = 0; col < numProvs; ++col) {
                            if (row < (*resultsPerProv)[col].size()) {
                                merged.push_back((*resultsPerProv)[col][row]);
                            }
                        }
                    }
                    if (callback) callback(merged, "");
                }
            });
        }
    });
}

void SourceRouter::FetchMixTracks(const RecommendedMix& mix,
                                  std::function<void(const std::vector<Track>& tracks, const std::string& error)> callback) {
    EnsureAllProvidersInitialized();
    IAudioProvider* prov = GetOrCreateProvider(mix.source);
    if (!prov) {
        if (callback) callback({}, "Unknown provider: " + mix.source);
        return;
    }
    prov->FetchMixTracks(mix, std::move(callback));
}

void SourceRouter::SendWaveFeedback(const std::string& source, const std::string& eventType, const std::string& trackId, int playedSeconds) {
    IAudioProvider* prov = GetProvider(source);
    if (prov) {
        prov->SendWaveFeedback(eventType, trackId, playedSeconds);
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
            vk->ValidateToken([safeThis, vk](bool isValid, bool isNetworkError) {
                if (!safeThis) return;
                if (isValid) {
                    safeThis->EmitStatus("[Сеть] Соединение с VK подтверждено.");
                    emit safeThis->SourceAuthSuccess("VK");
                    emit safeThis->ProviderReady(true);
                } else if (isNetworkError) {
                    Logger::Log(LogLevel::WARNING, "SourceRouter: Network error revalidating VK token. Preserving saved token.");
                    safeThis->EmitStatus("[VK] Нет соединения с сетью — сохранена локальная сессия.");
                    emit safeThis->ProviderReady(false);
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
            QPointer<SourceRouter> safeThis(this);
            sp->ValidateToken([safeThis, sp](bool isValid, bool isNetworkError) {
                if (!safeThis) return;
                if (isValid) {
                    safeThis->EmitStatus("[Сеть] Соединение со Spotify подтверждено.");
                    emit safeThis->SourceAuthSuccess("Spotify");
                    emit safeThis->ProviderReady(true);
                } else if (isNetworkError) {
                    Logger::Log(LogLevel::WARNING, "SourceRouter: Network error revalidating Spotify token. Preserving saved token.");
                    safeThis->EmitStatus("[Spotify] Нет соединения с сетью — сохранена локальная сессия.");
                    emit safeThis->ProviderReady(false);
                } else {
                    safeThis->EmitStatus("[Внимание] Сессия Spotify устарела.");
                    safeThis->m_authManager->ClearSavedToken("Spotify");
                    sp->SetAccessToken("");
                    emit safeThis->SourceAuthRequired("Spotify");
                    emit safeThis->ProviderReady(false);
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