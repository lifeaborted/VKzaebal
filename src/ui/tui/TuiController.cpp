#include "TuiController.h"
#include "ui/tui/TuiTheme.h"
#include "core/audio/IAudioEngine.h"
#include "core/playlist/PlaylistManager.h"
#include "core/auth/router/SourceRouter.h"
#include "core/api/IAudioProvider.h"
#include "services/database/DatabaseManager.h"
#include "services/downloader/TrackDownloader.h"
#include "services/network/NetworkStreamer.h"
#include "core/audio/playback/PlaybackController.h"
#include "ui/console/commands/CommandDispatcher.h"
#include "services/config/ConfigurationService.h"
#include "ui/tui/services/TuiTrackService.h"
#include "core/api/vk/VkAuthService.h"
#include "core/api/vk/VkClient.h"
#include "core/auth/oauth/OAuthManager.h"
#include "utils/logger/Logger.h"

#include <ftxui/dom/linear_gradient.hpp>
#include <QCoreApplication>
#include <QPointer>
#include <QTimer>
#include <QNetworkInformation>
#include <iostream>
#include <algorithm>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef NOGDI
#define NOGDI
#endif
#include <windows.h>
#ifdef RGB
#undef RGB
#endif
#endif
#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace tui {

namespace {
class AutoHideCursorNode : public ftxui::Node {
public:
    explicit AutoHideCursorNode(ftxui::Element child) : m_child(std::move(child)) {}

    void ComputeRequirement() override {
        m_child->ComputeRequirement();
        requirement_ = m_child->requirement();
    }

    void SetBox(ftxui::Box box) override {
        m_child->SetBox(box);
        box_ = box;
    }

    void Render(ftxui::Screen& screen) override {
        screen.SetCursor(ftxui::Screen::Cursor{0, 0, ftxui::Screen::Cursor::Hidden});
        m_child->Render(screen);
    }

private:
    ftxui::Element m_child;
};

inline ftxui::Element AutoHideCursor(ftxui::Element child) {
    return std::make_shared<AutoHideCursorNode>(std::move(child));
}
} // namespace

TuiController::TuiController(
    IAudioEngine& audio,
    PlaylistManager& playlist,
    SourceRouter& router,
    DatabaseManager& dbManager,
    TrackDownloader& downloader,
    LyricsFetcher& lyricsFetcher,
    PlaybackController& playbackCtrl,
    QNetworkAccessManager* networkManager,
    ConfigurationService* configService,
    QObject* parent
) : IUiController(parent),
    m_audio(audio),
    m_playlist(playlist),
    m_router(router),
    m_dbManager(dbManager),
    m_downloader(downloader),
    m_lyricsFetcher(lyricsFetcher),
    m_playbackCtrl(playbackCtrl),
    m_netManager(networkManager),
    m_configService(configService),
    m_screen(ftxui::ScreenInteractive::Fullscreen()) {

    m_coverRenderer = std::make_unique<CoverArtRenderer>(m_netManager, this);
    connect(m_coverRenderer.get(), &CoverArtRenderer::CoverReady, this, [this](const std::string&) {
        m_screen.PostEvent(ftxui::Event::Custom);
    });

    m_trackService = std::make_unique<TuiTrackService>(m_router, m_dbManager, m_downloader, m_playlist, m_configService);

    QNetworkInformation::loadDefaultBackend();
    if (auto netInfo = QNetworkInformation::instance()) {
        m_isOnline = (netInfo->reachability() != QNetworkInformation::Reachability::Disconnected);
        connect(netInfo, &QNetworkInformation::reachabilityChanged, this, [this](QNetworkInformation::Reachability reach) {
            bool online = (reach != QNetworkInformation::Reachability::Disconnected);
            SetIsOnline(online);
        });
    }

    SetupComponents();
    WireCallbacks();

    m_spectrumTimer = new QTimer(this);
    connect(m_spectrumTimer, &QTimer::timeout, this, &TuiController::OnSpectrumTick);

    m_statusTimer = new QTimer(this);
    m_statusTimer->setSingleShot(true);
    connect(m_statusTimer, &QTimer::timeout, this, [this]() {
        QPointer<TuiController> safeThis(this);
        m_screen.Post([safeThis]() {
            if (safeThis && safeThis->m_nowPlayingScreen) {
                safeThis->m_nowPlayingScreen->SetStatusMessage("");
            }
        });
        m_screen.PostEvent(ftxui::Event::Custom);
    });
}

TuiController::~TuiController() {
    Stop();
}

void TuiController::SetupComponents() {
    // 0. Initialize Config
    m_themeConfig = std::make_unique<TuiThemeConfig>(this);
    m_themeConfig->Initialize();
    m_currentTheme = m_themeConfig->GetTheme();
    auto visCfg = m_themeConfig->GetVisualizerConfig();

    // 1. Shared Sidebar
    m_sidebar = std::make_shared<SidebarComponent>();
    m_sidebar->UpdateTheme(m_currentTheme);

    // Load playlists from DB into sidebar
    auto plInfos = m_dbManager.GetPlaylists();
    std::vector<std::string> plNames;
    for (const auto& pl : plInfos) {
        if (IsUserPlaylist(pl.name)) {
            plNames.push_back(pl.name);
        }
    }
    m_sidebar->SetPlaylists(plNames);

    // Restore saved source in Sidebar & SearchScreen
    std::string initialSource = m_configService ? m_configService->GetActiveSource() : "VK";
    if (initialSource.rfind("Custom:", 0) == 0) {
        std::string plName = initialSource.substr(7);
        int dummyId = -1;
        m_dbManager.LoadPlaylistTracksByName(plName, dummyId);
        if (dummyId == -1) {
            initialSource = "VK";
            if (m_configService) m_configService->SetActiveSource("VK");
        }
    }
    std::string sidebarId = initialSource;
    if (sidebarId.rfind("Custom:", 0) == 0) {
        sidebarId = sidebarId.substr(7);
    }
    m_sidebar->SetSelectedId(sidebarId);

    // 2. Screens
    m_nowPlayingScreen = std::make_shared<NowPlayingScreen>(m_audio, m_playlist, *m_coverRenderer, m_sidebar);
    m_nowPlayingScreen->UpdateTheme(m_currentTheme, visCfg);
    m_nowPlayingScreen->SetShowBottomBar(m_bottomBar.IsVisible());
    m_nowPlayingScreen->SetIsOnline(m_isOnline);
    m_nowPlayingScreen->SetActiveSource(sidebarId, true);
    if (m_configService) {
        m_nowPlayingScreen->SetAutoScroll(m_configService->GetAutoScroll());
    }
    QPointer<TuiController> selfPtr(this);
    m_router.CheckSourceAuthorized(sidebarId, [selfPtr, sidebarId](bool isAuth) {
        if (!selfPtr) return;
        selfPtr->m_screen.Post([selfPtr, sidebarId, isAuth]() {
            if (selfPtr && selfPtr->m_nowPlayingScreen) {
                selfPtr->m_nowPlayingScreen->SetActiveSource(sidebarId, isAuth);
            }
        });
        selfPtr->m_screen.PostEvent(ftxui::Event::Custom);
    });

    m_searchScreen = std::make_shared<SearchScreen>(m_audio, m_playlist, *m_coverRenderer, m_sidebar);
    m_searchScreen->UpdateTheme(m_currentTheme);
    m_searchScreen->SetSearchSource(sidebarId);
    m_searchScreen->SetShowBottomBar(m_bottomBar.IsVisible());
    m_searchScreen->SetIsOnline(m_isOnline);
    m_sidebar->SetShowBottomBar(m_bottomBar.IsVisible());
    m_bottomBar.SetIsOnline(m_isOnline);

    // 3. Modals & ModalManager
    m_playlistModal = std::make_shared<PlaylistModalComponent>();
    m_addToPlaylistModal = std::make_shared<AddToPlaylistModalComponent>();
    if (m_configService) {
        m_settingsModal = std::make_shared<SettingsModalComponent>(*m_configService, *m_themeConfig);
        m_settingsModal->OnToggleBottomBarRequested = [this]() { ToggleBottomBar(); };
    }
    m_helpModal = std::make_shared<HelpModalComponent>();
    m_helpModal->OnToggleBottomBarRequested = [this]() { ToggleBottomBar(); };
    m_equalizerModal = std::make_shared<EqualizerModalComponent>(m_audio);
    m_vkLoginModal = std::make_shared<VkLoginModalComponent>();

    m_vkLoginModal->OnSubmitCredentials = [this](const std::string& login, const std::string& password) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, login, password]() {
            auto* vkAuth = m_router.GetVkAuthService();
            if (vkAuth) {
                vkAuth->StartLogin(QString::fromStdString(login), QString::fromStdString(password));
            }
        }, Qt::QueuedConnection);
    };

    m_vkLoginModal->OnSubmitCode = [this](const std::string& code) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, code]() {
            auto* vkAuth = m_router.GetVkAuthService();
            if (vkAuth) {
                vkAuth->SubmitCode(QString::fromStdString(code));
            }
        }, Qt::QueuedConnection);
    };

    auto* vkAuth = m_router.GetVkAuthService();
    if (vkAuth) {
        connect(vkAuth, &VkAuthService::CodeRequired, this, [this](const QString& method, const QString& sid, const QString& phoneMask) {
            (void)sid;
            QPointer<TuiController> safeThis(this);
            std::string methodStr = method.toStdString();
            std::string maskStr = phoneMask.toStdString();
            m_screen.Post([safeThis, methodStr, maskStr]() {
                if (safeThis && safeThis->m_vkLoginModal) {
                    safeThis->m_vkLoginModal->SetCodeRequired(methodStr, maskStr);
                }
            });
            m_screen.PostEvent(ftxui::Event::Custom);
        });
        connect(vkAuth, &VkAuthService::AuthSuccess, this, [this](const std::string& /*token*/, const std::string& /*secret*/, int /*userId*/) {
            SetStatusMessage("[УСПЕХ] Авторизация в VK успешно завершена!");
            QPointer<TuiController> safeThis(this);
            m_screen.Post([safeThis]() {
                if (!safeThis) return;
                if (safeThis->m_vkLoginModal) {
                    safeThis->m_vkLoginModal->Hide();
                }
                if (safeThis->m_nowPlayingScreen) {
                    safeThis->m_nowPlayingScreen->SetActiveSource("VK", true);
                }
            });
            m_screen.PostEvent(ftxui::Event::Custom);
        });
        connect(vkAuth, &VkAuthService::AuthError, this, [this](const QString& err) {
            QPointer<TuiController> safeThis(this);
            std::string errStr = err.toStdString();
            m_screen.Post([safeThis, errStr]() {
                if (safeThis && safeThis->m_vkLoginModal) {
                    safeThis->m_vkLoginModal->SetError(errStr);
                }
            });
            m_screen.PostEvent(ftxui::Event::Custom);
        });
        connect(vkAuth, &VkAuthService::StatusChanged, this, [this](const QString& st) {
            QPointer<TuiController> safeThis(this);
            std::string statusStr = st.toStdString();
            m_screen.Post([safeThis, statusStr]() {
                if (safeThis && safeThis->m_vkLoginModal) {
                    safeThis->m_vkLoginModal->SetStatus(statusStr);
                }
            });
            m_screen.PostEvent(ftxui::Event::Custom);
        });
    }

    connect(&m_router, &SourceRouter::SourceAuthRequired, this, [this](const std::string& source) {
        QPointer<TuiController> safeThis(this);
        m_screen.Post([safeThis, source]() {
            if (safeThis && safeThis->m_nowPlayingScreen) {
                safeThis->m_nowPlayingScreen->SetActiveSource(source, false);
            }
        });
        m_screen.PostEvent(ftxui::Event::Custom);
    });

    connect(&m_router, &SourceRouter::SourceAuthSuccess, this, [this](const std::string& source) {
        QPointer<TuiController> safeThis(this);
        m_screen.Post([safeThis, source]() {
            if (safeThis && safeThis->m_nowPlayingScreen) {
                safeThis->m_nowPlayingScreen->SetActiveSource(source, true);
            }
        });
        m_screen.PostEvent(ftxui::Event::Custom);
    });

    m_modalManager.RegisterModal(m_playlistModal);
    m_modalManager.RegisterModal(m_addToPlaylistModal);
    if (m_settingsModal) m_modalManager.RegisterModal(m_settingsModal);
    m_modalManager.RegisterModal(m_helpModal);
    m_modalManager.RegisterModal(m_equalizerModal);
    m_modalManager.RegisterModal(m_vkLoginModal);
    m_modalManager.UpdateTheme(m_currentTheme);
    m_modalManager.SetShowBottomBar(m_bottomBar.IsVisible());

    // Wire live config reload
    m_themeConfig->OnConfigChanged = [this]() {
        ThemePalette newTheme = m_themeConfig->GetTheme();
        auto vis = m_themeConfig->GetVisualizerConfig();
        QPointer<TuiController> safeThis(this);
        m_screen.Post([safeThis, newTheme, vis]() {
            if (!safeThis) return;
            safeThis->m_currentTheme = newTheme;
            if (safeThis->m_sidebar) safeThis->m_sidebar->UpdateTheme(safeThis->m_currentTheme);
            if (safeThis->m_nowPlayingScreen) safeThis->m_nowPlayingScreen->UpdateTheme(safeThis->m_currentTheme, vis);
            if (safeThis->m_searchScreen) safeThis->m_searchScreen->UpdateTheme(safeThis->m_currentTheme);
            safeThis->m_modalManager.UpdateTheme(safeThis->m_currentTheme);
        });
        m_screen.PostEvent(ftxui::Event::Custom);
    };

    ReloadFavoriteIds();

    // 4. Command Dispatcher & Command Bar
    m_dispatcher = std::make_unique<CommandDispatcher>(
        m_audio, m_playlist, m_dbManager, m_downloader, m_lyricsFetcher,
        nullptr, nullptr, m_netManager
    );
    m_dispatcher->SetSourceRouter(&m_router);
    m_dispatcher->SetPrintCallback([this](const std::string& msg) {
        SetStatusMessage(msg);
    });
    m_dispatcher->OnSourceChangeRequested = [this](const std::string& src) {
        m_router.SwitchSource(src);
    };
    m_dispatcher->OnQuitRequested = [this]() {
        emit QuitRequested();
    };
    m_dispatcher->OnLogoutRequested = [this](const std::string& svc) {
        emit LogoutRequested(svc);
    };

    m_commandBar.OnExecuteCommand = [this](const std::string& cmd) {
        if (cmd == "h" || cmd == "help") {
            OpenHelpModal(false);
        } else if (cmd == "info" || cmd == "about" || cmd == "sys") {
            OpenHelpModal(true);
        } else if (cmd == "settings" || cmd == "cfg" || cmd == "config") {
            OpenSettingsModal();
        } else if (m_dispatcher) {
            QPointer<TuiController> safeThis(this);
            QMetaObject::invokeMethod(this, [safeThis, cmd]() {
                if (!safeThis || !safeThis->m_dispatcher) return;
                safeThis->m_dispatcher->Dispatch(cmd);
                if (cmd.rfind("pl", 0) == 0) {
                    safeThis->ReloadPlaylists();
                }
            }, Qt::QueuedConnection);
        }
        m_screen.PostEvent(ftxui::Event::Custom);
    };
    m_commandBar.OnDismiss = [this]() {
        m_screen.PostEvent(ftxui::Event::Custom);
    };

    // 5. Input Router
    TuiInputRouter::Callbacks callbacks;
    callbacks.getActiveScreenIndex = [this]() { return m_activeScreenIndex; };
    callbacks.isTypingInSearch = [this]() {
        return m_activeScreenIndex == 1 && m_searchScreen && m_searchScreen->IsInputActive();
    };
    callbacks.switchScreen = [this](int screenIndex) {
        SwitchScreen(static_cast<ScreenType>(screenIndex));
    };
    callbacks.toggleSearchMode = [this]() {
        if (m_searchScreen) m_searchScreen->ToggleSearchMode();
    };
    callbacks.toggleBottomBar = [this]() {
        ToggleBottomBar();
    };
    callbacks.toggleSidebar = [this]() {
        ToggleSidebar();
    };
    callbacks.openPlaylistModal = [this]() {
        OpenPlaylistManagerModal();
    };
    callbacks.openHelpModal = [this](bool showSystemInfo) {
        OpenHelpModal(showSystemInfo);
    };
    callbacks.openSettingsModal = [this]() {
        OpenSettingsModal();
    };
    callbacks.openEqualizerModal = [this]() {
        OpenEqualizerModal();
    };
    callbacks.cycleVisualizerMode = [this]() {
        if (m_nowPlayingScreen) m_nowPlayingScreen->CycleVisualizerMode();
    };
    callbacks.toggleLike = [this]() {
        Track cur = m_playlist.GetCurrentTrack();
        if (!cur.id.empty()) ToggleLikeForTrack(cur);
    };
    callbacks.quitRequested = [this]() {
        m_screen.Exit();
    };

    m_inputRouter = std::make_unique<TuiInputRouter>(
        m_modalManager, m_commandBar, m_audio, m_playlist, m_configService, m_screen, std::move(callbacks)
    );

    // 6. Containers
    m_tabContainer = ftxui::Container::Tab({m_nowPlayingScreen, m_searchScreen}, &m_activeScreenIndex);
    m_rootContainer = ftxui::Container::Horizontal({m_sidebar, m_tabContainer, m_commandBar.GetComponent()});

    // 7. Main Renderer with Modal Overlay
    auto renderer = ftxui::Renderer(m_rootContainer, [this]() {
        const auto& theme = m_currentTheme;
        auto bgCfg = m_themeConfig->GetBackgroundConfig();

        // Screen Body: Sidebar on the left (if visible), Tab Container on the right!
        ftxui::Element screenBody;
        if (m_showSidebar && m_sidebar) {
            screenBody = ftxui::hbox({
                m_sidebar->Render(),
                ftxui::separatorLight() | ftxui::color(theme.border),
                m_tabContainer->Render() | ftxui::flex
            }) | ftxui::flex;
        } else {
            screenBody = m_tabContainer->Render() | ftxui::flex;
        }

        bool hasBottom = (m_commandBar.IsActive() || m_bottomBar.IsVisible());
        ftxui::Element bottomElement;
        if (m_commandBar.IsActive()) {
            bottomElement = m_commandBar.Render(theme);
        } else if (m_bottomBar.IsVisible()) {
            bottomElement = m_bottomBar.RenderForScreen(m_activeScreenIndex, theme);
        }

        std::vector<ftxui::Element> rootChildren;
        rootChildren.push_back(std::move(screenBody) | ftxui::flex);
        if (hasBottom) {
            rootChildren.push_back(ftxui::separatorLight() | ftxui::color(theme.border));
            rootChildren.push_back(std::move(bottomElement));
            rootChildren.push_back(ftxui::text(""));
        }

        auto rootElem = ftxui::vbox(std::move(rootChildren)) | ftxui::flex;

        ftxui::Element finalElem;
        if (bgCfg.mode == BackgroundMode::GRADIENT && bgCfg.gradientStops.size() >= 2) {
            ftxui::LinearGradient grad;
            grad.Angle(90.0f);
            for (const auto& stop : bgCfg.gradientStops) {
                grad.Stop(ftxui::Color::RGB(stop.r, stop.g, stop.b));
            }
            finalElem = rootElem | ftxui::bgcolor(grad);
        } else {
            finalElem = rootElem | ftxui::bgcolor(bgCfg.color);
        }

        return m_modalManager.RenderOverlay(std::move(finalElem), AutoHideCursor);
    });

    m_mainComponent = ftxui::CatchEvent(renderer, [this](ftxui::Event event) {
        return m_inputRouter->RouteEvent(event);
    });
}

void TuiController::WireCallbacks() {
    // 1. Sidebar selection (unified across both screens)
    m_sidebar->SetOnSelectCallback([this](const std::string& id, bool isPlaylist) {
        if (m_searchScreen) {
            m_searchScreen->SetSearchSource(id);
        }

        if (m_activeScreenIndex == 0) {
            // Main screen: switch playback source and load its queue
            std::string targetSource = isPlaylist ? ("Custom:" + id) : id;
            QMetaObject::invokeMethod(QCoreApplication::instance(), [this, targetSource, id, isPlaylist]() {
                emit SourceChanged(targetSource);
                if (isPlaylist) {
                    SetStatusMessage("Загружен плейлист '" + id + "'");
                }
            }, Qt::QueuedConnection);
        } else if (m_activeScreenIndex == 1 && m_searchScreen) {
            // Search screen: ONLY change search source and re-run search query if present, NEVER change playback queue or auto-play!
            if (m_searchScreen->OnPerformSearch) {
                m_searchScreen->OnPerformSearch(
                    m_searchScreen->GetSearchQuery(),
                    id,
                    m_searchScreen->GetSearchMode()
                );
            }
        }

        m_screen.PostEvent(ftxui::Event::Custom);
    });

    m_sidebar->SetOnManagePlaylistsCallback([this]() {
        OpenPlaylistManagerModal();
    });

    m_sidebar->SetOnCreatePlaylistCallback([this]() {
        OpenPlaylistManagerModal();
    });

    m_sidebar->SetOnOpenSettingsCallback([this]() {
        OpenSettingsModal();
    });

    m_sidebar->SetOnOpenHelpCallback([this]() {
        OpenHelpModal(false);
    });

    if (m_playlistModal) {
        m_playlistModal->OnCreatePlaylistRequested = [this](const std::string& name) {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [this, name]() {
                bool ok = m_dbManager.CreatePlaylist(name);
                m_screen.Post([this, name, ok]() {
                    if (ok) {
                        ReloadPlaylists();
                        SetStatusMessage("[Плейлист] Создан: " + name);
                    } else {
                        SetStatusMessage("[Плейлист] Не удалось создать: " + name);
                    }
                    m_screen.PostEvent(ftxui::Event::Custom);
                });
            }, Qt::QueuedConnection);
        };

        m_playlistModal->OnDeletePlaylistRequested = [this](const std::string& name) {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [this, name]() {
                bool ok = m_dbManager.DeletePlaylist(name);
                m_screen.Post([this, name, ok]() {
                    if (ok) {
                        std::string activeSource = m_configService ? m_configService->GetActiveSource() : "";
                        if (activeSource == "Custom:" + name || (m_sidebar && m_sidebar->GetSelectedId() == name)) {
                            if (m_sidebar) m_sidebar->SetSelectedId("VK");
                            if (m_configService) m_configService->SetActiveSource("VK");
                            QMetaObject::invokeMethod(QCoreApplication::instance(), [this]() {
                                emit SourceChanged("VK");
                            }, Qt::QueuedConnection);
                        }
                        ReloadPlaylists();
                        SetStatusMessage("[Плейлист] Удален: " + name);
                    } else {
                        SetStatusMessage("[Плейлист] Не удалось удалить: " + name);
                    }
                    m_screen.PostEvent(ftxui::Event::Custom);
                });
            }, Qt::QueuedConnection);
        };

        m_playlistModal->OnCloseRequested = [this]() {
            m_screen.PostEvent(ftxui::Event::Custom);
        };
    }

    if (m_addToPlaylistModal) {
        m_addToPlaylistModal->OnAddToPlaylistSelected = [this](int playlistId, const std::string& playlistName, const Track& track) {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [this, playlistId, playlistName, track]() {
                m_dbManager.SaveTracks({track}, /*isLibrary=*/false);
                bool ok = m_dbManager.AddTrackToPlaylist(playlistId, track.id);
                m_screen.Post([this, playlistName, track, ok]() {
                    if (ok) {
                        SetStatusMessage("[Плейлист] Добавлено в '" + playlistName + "': " + track.title);
                        std::string activeSource = m_configService ? m_configService->GetActiveSource() : "";
                        if (activeSource == "Custom:" + playlistName) {
                            m_playlist.AddTrack(track);
                        }
                        ReloadPlaylists();
                        if (m_searchScreen) {
                            m_searchScreen->AddTrackToPlaylistMap(track.id, playlistName);
                        }
                    } else {
                        SetStatusMessage("[Плейлист] Трек уже есть в плейлисте '" + playlistName + "'");
                    }
                    m_screen.PostEvent(ftxui::Event::Custom);
                });
            }, Qt::QueuedConnection);
        };

        m_addToPlaylistModal->OnCloseRequested = [this]() {
            m_screen.PostEvent(ftxui::Event::Custom);
        };
    }

    if (m_settingsModal) {
        m_settingsModal->OnCloseRequested = [this]() {
            m_screen.PostEvent(ftxui::Event::Custom);
        };
        m_settingsModal->OnSettingsChanged = [this]() {
            m_currentTheme = m_themeConfig->GetTheme();
            auto vis = m_themeConfig->GetVisualizerConfig();
            if (m_sidebar) m_sidebar->UpdateTheme(m_currentTheme);
            if (m_nowPlayingScreen) {
                m_nowPlayingScreen->UpdateTheme(m_currentTheme, vis);
                if (m_configService) {
                    m_nowPlayingScreen->SetAutoScroll(m_configService->GetAutoScroll());
                }
            }
            if (m_searchScreen) m_searchScreen->UpdateTheme(m_currentTheme);
            m_modalManager.UpdateTheme(m_currentTheme);
            if (m_configService) {
                bool cfEnabled = m_configService->GetCrossfadeEnabled();
                int cfMs = m_configService->GetCrossfadeDurationMs();
                bool normEnabled = m_configService->GetLoudnessNormalizationEnabled();
                bool shufEnabled = m_configService->GetShuffle();
                int repMode = m_configService->GetRepeatMode();
                QMetaObject::invokeMethod(QCoreApplication::instance(), [this, cfEnabled, cfMs, normEnabled, shufEnabled, repMode]() {
                    if (OnGaplessModeChanged) {
                        OnGaplessModeChanged(cfEnabled);
                    } else {
                        m_audio.SetCrossfadeEnabled(cfEnabled);
                    }
                    m_audio.SetCrossfadeDurationMs(cfMs);
                    m_audio.SetNormalizationEnabled(normEnabled);
                    m_playlist.SetShuffle(shufEnabled);
                    m_playlist.SetRepeatMode(repMode);
                }, Qt::QueuedConnection);
            }
            m_screen.PostEvent(ftxui::Event::Custom);
        };
    }

    if (m_helpModal) {
        m_helpModal->OnCloseRequested = [this]() {
            m_screen.PostEvent(ftxui::Event::Custom);
        };
    }

    // 2. NowPlayingScreen Callbacks
    m_nowPlayingScreen->OnSeekRequested = [this](double seconds) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, seconds]() {
            m_audio.SetPositionSeconds(seconds);
        }, Qt::QueuedConnection);
    };

    m_nowPlayingScreen->OnPlayTrackRequested = [this](int trackIndex) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, trackIndex]() {
            m_playlist.JumpToQueueIndex(trackIndex);
        }, Qt::QueuedConnection);
    };

    m_nowPlayingScreen->OnTogglePlayPauseRequested = [this]() {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this]() {
            if (m_audio.IsPlaying()) m_audio.Pause();
            else m_audio.Resume();
        }, Qt::QueuedConnection);
    };

    m_nowPlayingScreen->OnNextTrackRequested = [this]( ) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this]() {
            m_playlist.Next();
        }, Qt::QueuedConnection);
    };

    m_nowPlayingScreen->OnPrevTrackRequested = [this]() {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this]() {
            m_playlist.Previous();
        }, Qt::QueuedConnection);
    };

    m_nowPlayingScreen->OnVolumeChanged = [this](float volume) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, volume]() {
            m_audio.SetVolume(volume);
        }, Qt::QueuedConnection);
    };

    m_nowPlayingScreen->OnToggleShuffleRequested = [this]() {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this]() {
            m_playlist.ToggleShuffle();
            bool autoPlay = m_configService ? m_configService->GetAutoPlay() : false;
            if (autoPlay && m_playlist.GetQueueSize() > 0) {
                auto firstTrack = m_playlist.GetCurrentTrack();
                if (!firstTrack.id.empty() && m_playlist.OnTrackRequested) {
                    m_playlist.OnTrackRequested(firstTrack);
                }
            }
            m_screen.PostEvent(ftxui::Event::Custom);
        }, Qt::QueuedConnection);
    };

    m_nowPlayingScreen->OnCycleRepeatRequested = [this]() {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this]() {
            m_playlist.ToggleRepeat();
        }, Qt::QueuedConnection);
    };

    m_nowPlayingScreen->OnToggleLike = [this](const Track& track) {
        ToggleLikeForTrack(track);
    };

    m_nowPlayingScreen->OnAddToPlaylist = [this](const Track& track) {
        OpenAddToPlaylistModal(track);
    };

    m_nowPlayingScreen->OnDownloadTrackRequested = [this](const Track& track) {
        DownloadTrack(track);
    };

    m_nowPlayingScreen->OnLoginRequested = [this](const std::string& source) {
        if (source == "VK") {
            OpenVkLoginModal();
        } else {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [this, source]() {
                m_router.AuthenticateSource(source);
            }, Qt::QueuedConnection);
        }
    };

    m_nowPlayingScreen->OnOpenEqualizerRequested = [this]() {
        OpenEqualizerModal();
    };

    // 3. SearchScreen Callbacks
    m_searchScreen->OnSearchModeChanged = [this](SearchMode mode) {
        if (m_activeScreenIndex == 1) {
            m_sidebar->SetShowPlaylists(mode == SearchMode::LOCAL);
            m_sidebar->SetItemDisabled("Offline", mode == SearchMode::API);
            m_screen.PostEvent(ftxui::Event::Custom);
        }
    };

    m_searchScreen->OnPerformSearch = [this](const std::string& query, const std::string& source, SearchMode mode) {
        QString q = QString::fromStdString(query).trimmed();
        if (q.isEmpty()) {
            m_searchGen.fetch_add(1, std::memory_order_relaxed);
            m_searchScreen->SetSearchLoading(false);
            m_screen.Post([this]() {
                m_searchScreen->SetSearchResults({}, "");
            });
            m_screen.PostEvent(ftxui::Event::Custom);
            return;
        }

        const uint64_t gen = m_searchGen.fetch_add(1, std::memory_order_relaxed) + 1;
        m_searchScreen->SetSearchLoading(true);
        m_screen.PostEvent(ftxui::Event::Custom);

        if (mode == SearchMode::LOCAL) {
            QMetaObject::invokeMethod(QCoreApplication::instance(), [this, q, source, gen]() {
                if (gen != m_searchGen.load(std::memory_order_relaxed)) return;
                std::vector<Track> matched = m_trackService ? m_trackService->SearchLocalTracks(source, q) : std::vector<Track>{};
                std::unordered_map<std::string, std::string> plMap;
                if (m_trackService) {
                    plMap = m_trackService->GetTrackPlaylistMap(matched);
                }
                if (gen != m_searchGen.load(std::memory_order_relaxed)) return;
                m_screen.Post([this, matched, plMap, gen]() {
                    if (gen != m_searchGen.load(std::memory_order_relaxed)) return;
                    m_searchScreen->SetTrackPlaylistMap(plMap);
                    m_searchScreen->SetSearchResults(matched, "");
                });
                m_screen.PostEvent(ftxui::Event::Custom);
            }, Qt::QueuedConnection);
        } else {
            if (!m_isOnline.load(std::memory_order_acquire)) {
                m_screen.Post([this, gen]() {
                    if (gen != m_searchGen.load(std::memory_order_relaxed)) return;
                    m_searchScreen->SetSearchResults({}, "Нет подключения к сети [OFFLINE]");
                });
                m_screen.PostEvent(ftxui::Event::Custom);
                return;
            }
            std::string qStd = q.toStdString();
            QMetaObject::invokeMethod(QCoreApplication::instance(), [this, qStd, source, gen]() {
                if (gen != m_searchGen.load(std::memory_order_relaxed)) return;
                m_router.Search(source, qStd, 50, 0, [this, gen](const std::vector<Track>& tracks, const std::string& error) {
                    if (gen != m_searchGen.load(std::memory_order_relaxed)) return;
                    if (!error.empty()) {
                        std::string errLower = error;
                        for (char& c : errLower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                        if (errLower.find("offline") != std::string::npos ||
                            errLower.find("connection refused") != std::string::npos ||
                            errLower.find("host not found") != std::string::npos ||
                            errLower.find("network") != std::string::npos ||
                            errLower.find("timed out") != std::string::npos) {
                            SetIsOnline(false);
                        }
                    } else if (!tracks.empty()) {
                        SetIsOnline(true);
                    }
                    std::unordered_map<std::string, std::string> plMap;
                    if (m_trackService && !tracks.empty()) {
                        plMap = m_trackService->GetTrackPlaylistMap(tracks);
                    }
                    m_screen.Post([this, tracks, error, plMap, gen]() {
                        if (gen != m_searchGen.load(std::memory_order_relaxed)) return;
                        m_searchScreen->SetTrackPlaylistMap(plMap);
                        m_searchScreen->SetSearchResults(tracks, error);
                    });
                    m_screen.PostEvent(ftxui::Event::Custom);
                });
            }, Qt::QueuedConnection);
        }
    };

    m_searchScreen->OnLoadMoreResults = [this](const std::string& query, const std::string& source, int offset) {
        if (!m_isOnline.load(std::memory_order_acquire)) return;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, query, source, offset]() {
            m_router.Search(source, query, 50, offset, [this](const std::vector<Track>& tracks, const std::string&) {
                std::unordered_map<std::string, std::string> plMap;
                if (m_trackService && !tracks.empty()) {
                    plMap = m_trackService->GetTrackPlaylistMap(tracks);
                }
                m_screen.Post([this, tracks, plMap]() {
                    for (const auto& kv : plMap) {
                        m_searchScreen->AddTrackToPlaylistMap(kv.first, kv.second);
                    }
                    m_searchScreen->AppendSearchResults(tracks);
                });
                m_screen.PostEvent(ftxui::Event::Custom);
            });
        }, Qt::QueuedConnection);
    };

    m_searchScreen->OnPlayTrackNow = [this](const Track& track) {
        std::string curSource = m_sidebar ? m_sidebar->GetSelectedId() : "";
        QPointer<TuiController> safeThis(this);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis, track, curSource]() {
            if (!safeThis) return;
            bool jumpToPos = safeThis->m_configService ? safeThis->m_configService->GetJumpToSourceTrack() : true;
            if (jumpToPos) {
                if (!track.source.empty() && track.source != "All" && track.source != "Offline" &&
                    track.source != "Custom" && track.source.rfind("Custom:", 0) != 0 &&
                    !curSource.empty() && curSource != track.source) {
                    std::string newSource = track.source;
                    safeThis->m_screen.Post([safeThis, newSource]() {
                        if (safeThis && safeThis->m_sidebar) {
                            safeThis->m_sidebar->SetSelectedId(newSource);
                        }
                    });
                    emit safeThis->SourceChanged(track.source);
                }
                int existingIdx = safeThis->m_playlist.FindTrackIndexById(track.id);
                if (existingIdx >= 0) {
                    safeThis->m_playlist.JumpTo(existingIdx);
                } else {
                    safeThis->m_playlist.SetActiveTrack(track);
                    safeThis->m_playbackCtrl.AttemptPlay(track);
                    safeThis->OnTrackChanged(track);
                }
            } else {
                safeThis->m_playlist.SetActiveTrack(track);
                safeThis->m_playbackCtrl.AttemptPlay(track);
                safeThis->OnTrackChanged(track);
            }
        }, Qt::QueuedConnection);
    };

    m_searchScreen->OnEnqueueTrack = [this](const Track& track) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [this, track]() {
            m_playlist.AddTrack(track);
            SetStatusMessage("Добавлено в очередь: " + track.title);
            m_screen.PostEvent(ftxui::Event::Custom);
        }, Qt::QueuedConnection);
    };

    m_searchScreen->OnAddToPlaylist = [this](const Track& track) {
        OpenAddToPlaylistModal(track);
    };

    m_searchScreen->OnLikeTrack = [this](const Track& track) {
        ToggleLikeForTrack(track);
    };

    m_searchScreen->OnDownloadTrack = [this](const Track& track) {
        DownloadTrack(track);
    };

    m_searchScreen->OnPlayQueueIndexRequested = m_nowPlayingScreen->OnPlayTrackRequested;
    m_searchScreen->OnSeekRequested = m_nowPlayingScreen->OnSeekRequested;
    m_searchScreen->OnTogglePlayPauseRequested = m_nowPlayingScreen->OnTogglePlayPauseRequested;
    m_searchScreen->OnNextTrackRequested = m_nowPlayingScreen->OnNextTrackRequested;
    m_searchScreen->OnPrevTrackRequested = m_nowPlayingScreen->OnPrevTrackRequested;
    m_searchScreen->OnVolumeChanged = m_nowPlayingScreen->OnVolumeChanged;
}

void TuiController::SwitchScreen(ScreenType type) {
    m_activeScreenIndex = static_cast<int>(type);
    m_activeScreenIndexAtomic.store(m_activeScreenIndex, std::memory_order_release);
    if (m_tabContainer) {
        if (type == ScreenType::NOW_PLAYING && m_nowPlayingScreen) {
            if (m_searchScreen) {
                m_searchScreen->DeactivateSearchInput();
            }
            m_tabContainer->SetActiveChild(m_nowPlayingScreen);
            m_sidebar->SetShowPlaylists(true);
            m_sidebar->SetItemDisabled("Offline", false);
        } else if (type == ScreenType::SEARCH && m_searchScreen) {
            m_tabContainer->SetActiveChild(m_searchScreen);
            bool isLocal = (m_searchScreen->GetSearchMode() == SearchMode::LOCAL);
            m_sidebar->SetShowPlaylists(isLocal);
            m_sidebar->SetItemDisabled("Offline", !isLocal);
        }
    }
    m_screen.PostEvent(ftxui::Event::Custom);
}

void TuiController::Start() {
    if (m_isRunning) return;
    m_isRunning = true;

#ifdef _WIN32
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_CURSOR_INFO cursorInfo;
    if (GetConsoleCursorInfo(hOut, &cursorInfo)) {
        cursorInfo.bVisible = FALSE;
        SetConsoleCursorInfo(hOut, &cursorInfo);
    }
#endif
    // Switch to alternate screen buffer, clear screen, home, hide cursor
    std::cout << "\033[?1049h\033[2J\033[H\033[?25l" << std::flush;

    // Start 30 FPS ticker (every 33ms) for smooth FFT and terminal-friendly progression
    m_spectrumTimer->start(33);

    // Initial resize/refresh events to ensure proper dimensions immediately
    m_screen.PostEvent(ftxui::Event::Special({0}));
    QTimer::singleShot(50, [this]() {
        m_screen.PostEvent(ftxui::Event::Special({0}));
        m_screen.PostEvent(ftxui::Event::Custom);
    });

    m_tuiThread = std::thread([this]() {
        Logger::Log(LogLevel::INFO, "TUI thread started, running FTXUI Loop...");
        m_screen.Loop(m_mainComponent);
        Logger::Log(LogLevel::INFO, "FTXUI Loop exited.");

        if (m_isRunning) {
            m_isRunning = false;
            QMetaObject::invokeMethod(this, [this]() {
                emit QuitRequested();
            }, Qt::QueuedConnection);
        }
    });
}

void TuiController::Stop() {
    bool wasRunning = m_isRunning.exchange(false);

    std::cout << "\033[?1000l\033[?1002l\033[?1003l\033[?1006l\033[?1049l\033[?25h" << std::flush;
#ifdef _WIN32
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_CURSOR_INFO cursorInfo;
    if (GetConsoleCursorInfo(hOut, &cursorInfo)) {
        cursorInfo.bVisible = TRUE;
        SetConsoleCursorInfo(hOut, &cursorInfo);
    }
#endif

    if (m_spectrumTimer) {
        m_spectrumTimer->stop();
    }
    if (m_statusTimer) {
        m_statusTimer->stop();
    }

    m_screen.Exit();

    if (m_tuiThread.joinable()) {
        if (m_tuiThread.get_id() != std::this_thread::get_id()) {
            m_tuiThread.join();
        } else {
            m_tuiThread.detach();
        }
    }
}

void TuiController::SetStatusMessage(const std::string& rawMsg) {
    if (rawMsg.empty()) return;

    if (rawMsg.find("Инициализация") != std::string::npos ||
        rawMsg.find("токен") != std::string::npos ||
        rawMsg.find("сохраненному") != std::string::npos) {
        return;
    }

    // Clean and sanitize string for top-right status bar (flatten newlines, strip asterisks and prompt chars)
    std::string msg;
    msg.reserve(rawMsg.size());
    bool prevSpace = false;
    for (char c : rawMsg) {
        if (c == '\r' || c == '\n') {
            if (!prevSpace && !msg.empty()) {
                msg.push_back(' ');
                prevSpace = true;
            }
        } else if (c == '*' && msg.empty()) {
            continue;
        } else {
            msg.push_back(c);
            prevSpace = (c == ' ');
        }
    }
    while (!msg.empty() && (msg.back() == ' ' || msg.back() == '>' || msg.back() == '*')) {
        msg.pop_back();
    }
    size_t first = msg.find_first_not_of(" \t*");
    if (first != std::string::npos) {
        msg = msg.substr(first);
    } else {
        msg.clear();
    }
    if (msg.empty()) return;

    if (msg.size() > 90) {
        msg = msg.substr(0, 87) + "...";
    }

    QPointer<TuiController> safeThis(this);
    m_screen.Post([safeThis, msg]() {
        if (safeThis && safeThis->m_nowPlayingScreen) {
            safeThis->m_nowPlayingScreen->SetStatusMessage(msg);
        }
    });

    // Safely start timer on Qt thread via invokeMethod
    QMetaObject::invokeMethod(this, [safeThis]() {
        if (safeThis && safeThis->m_statusTimer) {
            safeThis->m_statusTimer->start(3500);
        }
    }, Qt::QueuedConnection);

    m_screen.PostEvent(ftxui::Event::Custom);
}

void TuiController::SetCurrentProvider(IAudioProvider* provider) {
    if (m_dispatcher) {
        m_dispatcher->SetCurrentProvider(provider);
    }
}

void TuiController::OnTrackChanged(const Track& track) {
    m_playlist.SetActiveTrack(track);
    m_lastRequestedCoverUrl = track.coverUrl;
    if (m_coverRenderer) {
        m_coverRenderer->RequestCover(track.coverUrl);
    }
    bool liked = (m_favoriteTrackIds.count(track.id) > 0);
    QPointer<TuiController> safeThis(this);
    m_screen.Post([safeThis, liked]() {
        if (safeThis && safeThis->m_nowPlayingScreen) {
            safeThis->m_nowPlayingScreen->SetCurrentTrackLiked(liked);
        }
    });
    m_screen.PostEvent(ftxui::Event::Custom);
}

void TuiController::OnAudioFetched(const std::vector<Track>& tracks) {
    for (const auto& t : tracks) {
        if (!t.id.empty()) {
            m_favoriteTrackIds.insert(t.id);
        }
    }
    auto favCopy = m_favoriteTrackIds;
    Track cur = m_playlist.GetCurrentTrack();
    bool curLiked = (favCopy.count(cur.id) > 0);
    QPointer<TuiController> safeThis(this);
    m_screen.Post([safeThis, favCopy = std::move(favCopy), curLiked]() {
        if (!safeThis) return;
        if (safeThis->m_searchScreen) {
            safeThis->m_searchScreen->SetFavoriteTrackIds(favCopy);
        }
        if (safeThis->m_nowPlayingScreen) {
            safeThis->m_nowPlayingScreen->SetFavoriteTrackIds(favCopy);
            safeThis->m_nowPlayingScreen->SetCurrentTrackLiked(curLiked);
        }
    });
    m_screen.PostEvent(ftxui::Event::Custom);
}

void TuiController::OnFinishedFetching() {
    m_screen.PostEvent(ftxui::Event::Custom);
}

void TuiController::OnSpectrumTick() {
    if (!m_isRunning) return;

    const bool playing = m_audio.IsPlaying();
    const int screenIdx = m_activeScreenIndexAtomic.load(std::memory_order_acquire);
    const bool advanceTicker = (++m_searchThrottleCounter % 4 == 0);
    QPointer<TuiController> safeThis(this);

    if (playing) {
        m_spectrumDecayTicks = 45;
        if (screenIdx == 0) {
            std::vector<float> fft = m_audio.GetSpectrumData();
            m_screen.Post([safeThis, fft = std::move(fft), advanceTicker]() {
                if (!safeThis || !safeThis->m_nowPlayingScreen) return;
                safeThis->m_nowPlayingScreen->UpdateSpectrum(fft);
                if (advanceTicker) {
                    safeThis->m_nowPlayingScreen->AdvanceTicker();
                }
            });
            m_screen.PostEvent(ftxui::Event::Custom);
        } else if (screenIdx == 1 && advanceTicker) {
            // On Search screen: advance ticker for smooth marquee text scrolling
            m_screen.Post([safeThis]() {
                if (safeThis && safeThis->m_searchScreen) {
                    safeThis->m_searchScreen->AdvanceTicker();
                }
            });
            m_screen.PostEvent(ftxui::Event::Custom);
        }

        Track cur = m_playlist.GetCurrentTrack();
        if (m_coverRenderer && !cur.coverUrl.empty() && cur.coverUrl != m_lastRequestedCoverUrl) {
            m_lastRequestedCoverUrl = cur.coverUrl;
            m_coverRenderer->RequestCover(cur.coverUrl);
        }
    } else {
        if (screenIdx == 1 && advanceTicker) {
            m_screen.Post([safeThis]() {
                if (safeThis && safeThis->m_searchScreen) {
                    safeThis->m_searchScreen->AdvanceTicker();
                }
            });
            m_screen.PostEvent(ftxui::Event::Custom);
        }
        if (screenIdx == 0) {
            bool decaySpectrum = false;
            if (m_spectrumDecayTicks > 0) {
                --m_spectrumDecayTicks;
                decaySpectrum = true;
            }
            if (decaySpectrum || advanceTicker) {
                m_screen.Post([safeThis, decaySpectrum, advanceTicker]() {
                    if (!safeThis || !safeThis->m_nowPlayingScreen) return;
                    if (decaySpectrum) {
                        safeThis->m_nowPlayingScreen->UpdateSpectrum({});
                    }
                    if (advanceTicker) {
                        safeThis->m_nowPlayingScreen->AdvanceTicker();
                    }
                });
                m_screen.PostEvent(ftxui::Event::Custom);
            }
        }
    }
}

void TuiController::ReloadPlaylists() {
    QPointer<TuiController> safeThis(this);
    QMetaObject::invokeMethod(this, [safeThis]() {
        if (!safeThis) return;
        auto plInfos = safeThis->m_dbManager.GetPlaylists();
        std::vector<std::string> plNames;
        std::vector<PlaylistInfo> filtered;
        for (const auto& pl : plInfos) {
            if (IsUserPlaylist(pl.name)) {
                plNames.push_back(pl.name);
                filtered.push_back(pl);
            }
        }
        safeThis->m_screen.Post([safeThis, plNames = std::move(plNames), filtered = std::move(filtered)]() {
            if (!safeThis) return;
            if (safeThis->m_sidebar) {
                safeThis->m_sidebar->SetPlaylists(plNames);
            }
            if (safeThis->m_playlistModal) {
                safeThis->m_playlistModal->SetPlaylists(filtered);
            }
        });
        safeThis->m_screen.PostEvent(ftxui::Event::Custom);
    }, Qt::QueuedConnection);
}

void TuiController::OpenPlaylistManagerModal() {
    QPointer<TuiController> safeThis(this);
    QMetaObject::invokeMethod(this, [safeThis]() {
        if (!safeThis) return;
        auto plInfos = safeThis->m_dbManager.GetPlaylists();
        std::vector<PlaylistInfo> filtered;
        for (const auto& pl : plInfos) {
            if (IsUserPlaylist(pl.name)) {
                filtered.push_back(pl);
            }
        }
        safeThis->m_screen.Post([safeThis, filtered = std::move(filtered)]() {
            if (safeThis && safeThis->m_playlistModal) {
                safeThis->m_playlistModal->Show(filtered);
            }
        });
        safeThis->m_screen.PostEvent(ftxui::Event::Custom);
    }, Qt::QueuedConnection);
}

void TuiController::ReloadFavoriteIds() {
    if (m_trackService) {
        m_favoriteTrackIds = m_trackService->LoadFavoriteTrackIds();
    }
    if (m_searchScreen) {
        m_searchScreen->SetFavoriteTrackIds(m_favoriteTrackIds);
    }
    if (m_nowPlayingScreen) {
        m_nowPlayingScreen->SetFavoriteTrackIds(m_favoriteTrackIds);
        Track cur = m_playlist.GetCurrentTrack();
        m_nowPlayingScreen->SetCurrentTrackLiked(m_favoriteTrackIds.count(cur.id) > 0);
    }
}

void TuiController::ToggleLikeForTrack(const Track& track) {
    if (track.id.empty() || !m_trackService) return;

    QMetaObject::invokeMethod(QCoreApplication::instance(), [this, track]() {
        m_trackService->ToggleLikeForTrack(track, m_favoriteTrackIds, [this, track](bool ok, bool liked, const std::string& msg) {
            m_screen.Post([this, track, ok, liked, msg]() {
                if (ok) {
                    if (m_searchScreen) {
                        m_searchScreen->SetTrackLiked(track.id, liked);
                    }
                    if (m_nowPlayingScreen) {
                        m_nowPlayingScreen->SetTrackLiked(track.id, liked);
                    }
                    Track cur = m_playlist.GetCurrentTrack();
                    if (cur.id == track.id && m_nowPlayingScreen) {
                        m_nowPlayingScreen->SetCurrentTrackLiked(liked);
                    }
                }
                SetStatusMessage(msg);
            });
        });
    }, Qt::QueuedConnection);
}

void TuiController::OpenAddToPlaylistModal(const Track& track) {
    if (track.id.empty()) return;

    QPointer<TuiController> safeThis(this);
    QMetaObject::invokeMethod(this, [safeThis, track]() {
        if (!safeThis) return;
        auto allPls = safeThis->m_dbManager.GetPlaylists();
        auto containedIds = safeThis->m_dbManager.GetPlaylistIdsContainingTrack(track.id);
        std::unordered_set<int> inPls(containedIds.begin(), containedIds.end());

        std::vector<PlaylistSelectionItem> items;
        for (const auto& pl : allPls) {
            if (IsUserPlaylist(pl.name)) {
                PlaylistSelectionItem item;
                item.id = pl.id;
                item.name = pl.name;
                item.trackCount = pl.trackCount;
                item.alreadyContains = (inPls.count(pl.id) > 0);
                items.push_back(item);
            }
        }

        safeThis->m_screen.Post([safeThis, track, items = std::move(items)]() {
            if (safeThis && safeThis->m_addToPlaylistModal) {
                safeThis->m_addToPlaylistModal->Show(track, items);
            }
        });
        safeThis->m_screen.PostEvent(ftxui::Event::Custom);
    }, Qt::QueuedConnection);
}

void TuiController::ToggleBottomBar() {
    m_bottomBar.Toggle();
    bool show = m_bottomBar.IsVisible();
    if (m_nowPlayingScreen) m_nowPlayingScreen->SetShowBottomBar(show);
    if (m_searchScreen) m_searchScreen->SetShowBottomBar(show);
    if (m_sidebar) m_sidebar->SetShowBottomBar(show);
    m_modalManager.SetShowBottomBar(show);
    m_screen.PostEvent(ftxui::Event::Custom);
}

void TuiController::ToggleSidebar() {
    m_showSidebar = !m_showSidebar;
    if (m_sidebar) m_sidebar->SetVisible(m_showSidebar);
    m_screen.PostEvent(ftxui::Event::Custom);
}

void TuiController::OpenSettingsModal() {
    if (m_settingsModal) {
        m_settingsModal->Show();
        m_screen.PostEvent(ftxui::Event::Custom);
    }
}

void TuiController::OpenHelpModal(bool showSystemInfo) {
    if (m_helpModal) {
        m_helpModal->Show(showSystemInfo);
        m_screen.PostEvent(ftxui::Event::Custom);
    }
}

void TuiController::OpenEqualizerModal() {
    if (m_equalizerModal) {
        m_equalizerModal->Show();
        m_screen.PostEvent(ftxui::Event::Custom);
    }
}

void TuiController::OpenVkLoginModal() {
    if (m_vkLoginModal) {
        m_vkLoginModal->Show();
        m_screen.PostEvent(ftxui::Event::Custom);
    }
}

void TuiController::DownloadTrack(const Track& track) {
    if (track.id.empty() || !m_trackService) return;
    QMetaObject::invokeMethod(QCoreApplication::instance(), [this, track]() {
        m_trackService->DownloadTrack(track, [this](const std::string& msg) {
            SetStatusMessage(msg);
            m_screen.PostEvent(ftxui::Event::Custom);
        });
    }, Qt::QueuedConnection);
}

void TuiController::SetIsOnline(bool online) {
    if (m_isOnline.exchange(online, std::memory_order_acq_rel) == online) return;
    QPointer<TuiController> safeThis(this);
    m_screen.Post([safeThis, online]() {
        if (!safeThis) return;
        safeThis->m_bottomBar.SetIsOnline(online);
        if (safeThis->m_nowPlayingScreen) safeThis->m_nowPlayingScreen->SetIsOnline(online);
        if (safeThis->m_searchScreen) safeThis->m_searchScreen->SetIsOnline(online);
    });
    m_screen.PostEvent(ftxui::Event::Custom);

    if (online) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [safeThis]() {
            if (safeThis) safeThis->m_router.RevalidateCurrentSource();
        }, Qt::QueuedConnection);
    }
}

} // namespace tui
