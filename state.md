# Техническое состояние проекта VKAudioPlayer (`state.md`)

> Авторитетный справочник для старта в новой сессии без контекста. Все пути, идентификаторы, таблицы SQLite, команды и дефекты проверены по кодовой базе.

---

## 1. Назначение проекта и стек

**VKAudioPlayer** (временное имя, запланирован ребрендинг) — легковесный кроссплатформенный аудиоплеер-агрегатор (VK, Яндекс Музыка, SoundCloud, YouTube Music, частично Spotify, локальные файлы) с потоковым воспроизведением через RAM и минимальным потреблением ресурсов.

- **Язык и сборка:** `C++20` (`CMAKE_CXX_STANDARD 20`), `CMake >= 3.16`, `AUTOMOC`/`AUTORCC`/`AUTOUIC` ON.
- **Qt6:** обязательные `Core`, `Gui`, `Widgets`, `Network`, `Sql`, `Qml`, `Quick`, `QuickControls2`, `Concurrent`, `Svg`; опциональный `WebView` (нативный, не `QtWebEngine`).
- **Аудио и кодеки:** `miniaudio` (WASAPI, ALSA, PulseAudio, AAudio, OpenSL ES), вендоренные `libs/fdk-aac` (`2.0.3`), `libs/minimp3`, `libs/tiny-aes` (AES-128-CBC).
- **Данные, секреты, JS:** `SQLite` (`Qt6::Sql`), `qt6keychain` (`0.17.0`), `QSettings` (`config.ini`, `ultimate.ini`), `QJSEngine` (YouTube `po_token`).
- **Shazam и TUI:** Rust `cdylib` в `shazam_ffi/` (`Rust 1.87+`, `shazamio-core`, пока только Windows); `FTXUI` (`5.0.0`, опция `ENABLE_FTXUI`, на Android `OFF`).
- **Платформы и режимы (`src/main.cpp`):** Windows (`--tui` по умолчанию, `--cli`, `--cli-light`); Linux (ядро + TUI/CLI, Win32-модули заглушены, баг `QFileDialog` в `DialogService.cpp`); Android `arm64_v8a`/`x86_64` (принудительно `UiMode::ANDROID_UI`, Qt Quick/QML, Java/JNI `MediaSessionCompat`, KDAB OpenSSL 3).
- **Git:** ветка `feature/android`, `HEAD = dd1c9d8` (infinite scroll поиска). Рабочее дерево грязное: 53 модифицированных отслеживаемых файла (19 UI/Android + ядро/провайдеры) и неотслеживаемые `design-concepts/`, `.agents/`, `AGENTS.md`, `ColorPickerSheet.qml`, `src/ui/android/assets/`, документы.

---

## 2. Структура репозитория и карта модулей

### 2.1. Карта каталогов и файлов

- **Вход и сборка:** `CMakeLists.txt`, `conanfile.txt`, `src/main.cpp` (`QGuiApplication`, `QtWebView::initialize()`, Win32 `MiniDump` + UTF-8 VT консоль), `src/resources.qrc` (`core/auth/auth.qml`, 18 Android QML, 6 SVG сервисов).
- **Модели:** `src/models/Track.h` — `Track` (`dbId`, `id`, `source`, `ownerId`, `artist`, `title`, `url`, `duration`, `coverUrl`, `thumbnailUrl`, `lyrics_id`, `lyrics`, `isLibrary`, `GetDisplayCoverUrl()`, `GetSafeFilename()`), `RecommendedMix` (`id`, `ownerId`, `accessKey`, `title`, `subtitle`, `source`, `coverUrl`).
- **Ядро (`src/core/`):**
  - `ApplicationCore.{h,cpp}` — DI-контейнер, владение сервисами, 20 мс `QTimer`, смена источника/выход/синк.
  - `api/`: `IAudioProvider.h`, `BaseApiProvider.{h,cpp}` (`SendJsonRequest` + JSON-парсинг в пуле), `vk/{VkClient,VkAuthService,VkDeviceManager}.{h,cpp}`, `yandex/YandexClient.{h,cpp}`, `soundcloud/SoundCloudClient.{h,cpp}`, `spotify/SpotifyClient.{h,cpp}`, `youtube/{YouTubeClient,YouTubeExtractor,YouTubePoTokenGenerator}.{h,cpp}`.
  - `audio/`: `IAudioEngine.h`, `miniaudio/{miniaudio.h,miniaudio_impl.cpp,MiniaudioEngine.{h,cpp}}`, `fourierTransform/FourierTransform.{h,cpp}` (256-pt Cooley-Tukey FFT с LUT), `playback/PlaybackController.{h,cpp}`.
  - `auth/`: `auth.qml`, `oauth/{OAuthManager,WebViewCookieReader}.{h,cpp}`, `router/{SourceRouter,UnifiedSearchAggregator}.{h,cpp}`.
  - `playlist/PlaylistManager.{h,cpp}` (mutex-guarded треки/очередь/shuffle/repeat/activeTrack), `lyrics/LyricsFetcher.{h,cpp}` (LRCLIB), `shazam/{ShazamFFI.h,IAudioCaptureService.h,AudioCaptureService.{h,cpp}}`.
- **Сервисы (`src/services/`):** `network/NetworkStreamer.{h,cpp}`, `database/{DatabaseManager.{h,cpp},repositories/{TrackRepository,PlaylistRepository,SessionRepository}.{h,cpp}}`, `downloader/TrackDownloader.{h,cpp}`, `config/ConfigurationService.{h,cpp}`, `session/PlaybackSessionService.{h,cpp}`, `cache/CoverCacheService.{h,cpp}` (`namespace services::cache`, singleton).
- **Утилиты (`src/utils/`):** `buffer/RingBuffer.{h,cpp}`, `parser/{MpegTsDemuxer.{h,cpp},Id3Utils.h}`, `logger/Logger.{h,cpp}`, `path/PathManager.{h,cpp}`, `platform/{IDialogService.h,DialogService.{h,cpp}}`, `env/EnvParser.{h,cpp}`.
- **UI (`src/ui/`):** `IUiController.h`, `UiFactory.cpp`.
  - **Android (`src/ui/android/`):** `AndroidUiController.{h,cpp}`, `AndroidPlayerBridge.{h,cpp}` (~3500 строк), `TrackListModel.{h,cpp}`, 18 QML в `src/ui/android/qml/` (`Main.qml` [4159 строк, 5 вкладок: Главная, Поиск, Распознавание, Медиатека, Настройки], `SubScreen.qml`, `NowPlayingSheet.qml`, `QueueSheet.qml`, `TrackActionSheet.qml`, `SortSheet.qml`, `EqualizerSheet.qml`, `AuthDialog.qml`, `AuthWebViewSheet.qml`, `ColorPickerSheet.qml`, `NetworkPlaylistModal.qml`, `LogsDialog.qml`, `OnboardingScreen.qml`, `ShazamDialog.qml` [не используется], `TrackDelegate.qml`, `ArgonIcon.qml`, `SourceBadge.qml`, `Toast.qml`), 6 SVG в `src/ui/android/assets/icons/services/{all,offline,soundcloud,vk,yandex,youtube}.svg`.
  - **Desktop TUI (`src/ui/tui/`):** `TuiController`, `NowPlayingScreen` (3 режима FFT + `CoverArtRenderer`), `SearchScreen` (Local/API + infinite scroll), `SidebarComponent`, `TuiCommandBar`, `TuiBottomBar`, `TuiInputRouter` (EN+RU хоткеи + фикс `\x1B\x1B`), `TuiTrackService`, `TuiModalManager` + 6 модалок в `src/ui/tui/components/` (`PlaylistModalComponent`, `AddToPlaylistModalComponent`, `SettingsModalComponent`, `HelpModalComponent`, `EqualizerModalComponent`, `VkLoginModalComponent`).
  - **CLI (`src/ui/console/`):** `ConsoleController`, `ConsoleRenderer`, `UltimateRenderer`, `CommandDispatcher` (`Playback`/`Volume`/`Playlist`/`SystemCommands`), `LightConsoleController`.
- **Прочее:** `android/{AndroidManifest.xml,build.gradle,src/com/vkaudioplayer/MediaNotificationManager.java}`, `libs/{fdk-aac,minimp3,tiny-aes}`, `3rdparty/android_openssl/android_openssl.cmake`, `shazam_ffi/{Cargo.toml,src/lib.rs,shazamio-core/}`, `scripts/profiler/`, `tests/profiler/`, `design-concepts/`, `.agents/skills/`.

### 2.2. Ключевые интерфейсы

| Класс / Интерфейс | Файл | Основные методы и сигналы |
| :--- | :--- | :--- |
| `IAudioProvider` | `src/core/api/IAudioProvider.h` | Чисто виртуальные: `SetAccessToken`, `FetchTrackUrl(trackId, cb)`, `FetchAllUserAudio(offset, count)`. Опциональные: `GetAccessToken`, `CancelFetchTrackUrl`, `SearchAudio`, `AddTrackToFavorites`, `AddTrackToFavoritesWithId`, `RemoveTrackFromFavorites`, `FetchRecommendations`, `FetchWaveTracks`, `FetchPersonalMixes`, `FetchMixTracks`, `SendWaveFeedback`. Сигналы: `AudioFetched`, `ApiError`, `TokenExpired`, `UserBlocked`, `FinishedFetching`. |
| `IAudioEngine` | `src/core/audio/IAudioEngine.h` | `Init`, `PlayStream(url, durationSec, crossfade, trackId)`, `Pause`, `Resume`, `SetVolume`, `SetPositionSeconds`, `ClearBuffers`, `SetNetworkSkipSeconds`, `PushNetworkData`, `SetNetworkStreamFinished`, `GetNetworkBufferSize`, `PollEvents`, `SetBufferPaused`, `GetSpectrumData`; кроссфейд (`SetCrossfadeEnabled`/`DurationMs`/`PrepareCrossfade`), 10-band EQ (`SetEqualizerEnabled`/`BandGain`/`Bands`/`Preset`), нормализация (`SetNormalizationEnabled`, `SetTrackPrecalculatedGain`, `ResetTrackNormalization`, `GetCurrentTrackCalculatedGain`/`Rms`). Колбэки: `OnTrackNearEnd`, `OnTrackFinished`, `OnBufferLowWatermark`, `OnNetworkSeekRequested`, `OnPlaybackError`. |
| `IUiController` | `src/ui/IUiController.h` | `UiMode::{TUI, CLI, CLI_LIGHT, ANDROID_UI}`. Методы: `Start`, `Stop`, `SetStatusMessage`, `SetCurrentProvider`, `SetWaitingAuth`, `OnTrackChanged`, `OnAudioFetched`, `OnFinishedFetching`, `OnGaplessModeChanged`. Сигналы: `QuitRequested`, `OfflineModeRequested`, `SourceChanged`, `LogoutRequested`. |
| `AndroidPlayerBridge` | `src/ui/android/AndroidPlayerBridge.h` | Свойство QML `player`. 73 `Q_PROPERTY` (транспорт, позиция, громкость, текст, избранное, `upNextTracks`, рекомендации/миксы/Волна, нормализация, кроссфейд, haptics, EQ, кэш/`QStorageInfo`, Shazam, авторизация, 3-цветная тема + `isSourceReactiveAccent`, онбординг, кастомная обложка, логи) и 134 слота/`Q_INVOKABLE` (14 `Q_INVOKABLE` в `public:` + 120 `public slots:`). 250 мс `QTimer` опрашивает движок и `PlaylistManager`. |
| `TrackListModel` | `src/ui/android/TrackListModel.h` | `trackModel` (`previewTrackModel` на 8 строк не используется). `Q_PROPERTY(int count)` + 10 ролей: `title`, `artist`, `durationStr`, `duration`, `coverUrl`, `thumbnailUrl`, `source`, `isPlaying`, `isLibrary`, `index`. Реагирует на `CoverCacheService::CoverCached` через `m_coverUrlToRowIndex`. Методы: `SetTracks`, `AppendTracks`, `ClearTracks`, `SetPlayingIndex`, `UpdateTrackLibraryStatus`, `Sort`, `Shuffle`. |

---

## 3. Архитектура, потоки данных и конвенции

### 3.1. DI (`ApplicationCore`) и цикл событий
`ApplicationCore` владеет через `std::unique_ptr` сервисами (`ConfigurationService`, `PlaybackSessionService`, `QNetworkAccessManager`, `DatabaseManager`, `MiniaudioEngine`, `PlaylistManager`, `TrackDownloader`, `LyricsFetcher`, `NetworkStreamer`, `PlaybackController`, `SourceRouter`, `IUiController`), отдаёт ссылки в `UiFactory`, связывает сигналы в `WireConnections()` и запускает `m_audioPollTimer` (**20 мс**) -> `IAudioEngine::PollEvents()`.

### 3.2. Конвейер In-Memory Streaming
1. **`PlaybackController::AttemptPlay`:** (0) RAM-кэш предыдущего трека `m_prevTrackData` (трек `i-1`, до 6 МБ) -> (1) локальный файл (`downloads/` или `cache/audio/` `.mp3`/`.aac`) -> (2) предбуфер следующего трека (`HandleTrackNearEnd` заранее берёт URL + первые 192 КБ Range для non-HLS) -> (3) дебаунс 180 мс -> `provider->FetchTrackUrl()` -> `NetworkStreamer::StartDownload()`.
2. **`NetworkStreamer`:** ставит `CacheSaveControlAttribute = false` и `AlwaysNetwork` (поток не попадает в дисковый HTTP-кэш). Режимы: `DirectHttp` (HTTP Range seek), `HlsUnencrypted`, `HlsEncrypted` (конвейер сегментов + AES-128-CBC `tiny-aes` в `QThreadPool` + reorder `std::map<seq, QByteArray>` + стрип ID3 + выравнивание 188B TS), `EncryptedMonolith`. Backpressure: по времени (40 с макс / 15 с мин) и по байтам в `ApplicationCore` (пауза при `>= 2 МБ`, возобновление по `OnBufferLowWatermark` при `< 512 КБ`).
3. **`MiniaudioEngine::DecodeLoop` (`std::thread`):** `MpegTsDemuxer` (сырой MP3/AAC, 188B MPEG-TS PES, SoundCloud HLS fMP4 `moov/esds`+`moof/tfhd/trun`+`mdat` с синтезом 7B ADTS) -> `FDK-AAC` (DRC/лимитер выключены) или `minimp3` -> `ma_resampler` -> PCM (44.1 кГц, s16 stereo) в 12-секундный lock-free SPSC `RingBuffer` (`alignas(64)` атомики).
4. **`MiniaudioEngine::DataCallback` (real-time):** только `std::try_to_lock` (`m_audioMutex`, `m_spectrumMutex`), 0.5 с пребуфера, преаллоцированные `m_mainBuffer`/`m_fadeOutBuffer`/`m_mixBuffer`. Читает локальный `ma_decoder` или `RingBuffer`, микширует sin/cos кроссфейд (старт за 1.5 с), 10-полосный `f32` `ma_peak2` EQ (`EQ_FREQUENCIES`: 31/62/125/250/500 Гц, 1/2/4/8/16 кГц), нормализацию (целевой RMS `0.28` / ~-11 LUFS, проба 2.5 с или `gain` из БД) + `tanh` лимитер, 256 моно-сэмплов в Hann+FFT. События пишет в атомарные флаги -> `PollEvents()` (20 мс) диспатчит `OnTrackNearEnd` (-10 с), `OnTrackFinished`, `OnBufferLowWatermark`.

### 3.3. Потоки, асинхронность и Android JNI
- **Главный Qt-поток:** владеет общим `QNetworkAccessManager` (`QNetworkDiskCache` в `cache/http_cache/` для JSON/метаданных, глобальный ignore SSL warnings), провайдерами, `SourceRouter`, `NetworkStreamer`, `PlaybackController`, `DatabaseManager`.
- **`QThreadPool::globalInstance()`:** парсинг JSON (`BaseApiProvider::SendJsonRequest`), AES HLS (`NetworkStreamer`), JS YouTube (`YouTubeExtractor`, `YouTubePoTokenGenerator`), ресайз/сохранение обложек (`CoverCacheService`, до 4 потоков), экспорт `.txt` (`SessionRepository`).
- **Конвенция async:** захват `QPointer<Self>` + атомарный generation counter (`m_playbackGeneration`, `m_streamGeneration`, `m_seekGeneration`, `m_currentExtractionGen`) + маршалинг `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`. Отменяемый `QNetworkReply`: `disconnect()` -> `abort()` -> `deleteLater()`.
- **Android (`MediaNotificationManager.java`, `AndroidUiController`):** `MediaSessionCompat` + `NotificationCompat.MediaStyle` (`setOngoing(true)`), Prev/Play-Pause/Next/Close, `ACTION_AUDIO_BECOMING_NOISY` (автопауза), аппаратные кнопки гарнитуры отключены (`onMediaButtonEvent` -> `false`), JNI-колбэки идут через `Qt::QueuedConnection`. `ProcessIntentExtras()` читает `vk_login/pass/code/token`, `ya_token`.

### 3.4. Схема SQLite (`DatabaseManager`, `PathManager::GetDbPath()` -> `player_data.db`)
`WAL`, `synchronous=NORMAL`, `busy_timeout=5000`, `cache_size=-2000` (2 МБ), `foreign_keys=ON`. Параметризованные `QSqlQuery`, транзакции для `SaveTracks`. Миграции при `Init()`: `loudness_schema_v2`, `vk_orphan_catalog_fav_cleanup_v1`, `vk_clean_library_order_v3`.

| Таблица | Схема | Репозиторий |
| :--- | :--- | :--- |
| `Settings` | `key PK, value` | `DatabaseManager` |
| `Tracks` | `id PK, source, external_id, artist, title, duration INT, cover_url, lyrics_id, lyrics, is_library, position, UNIQUE(source, external_id)` | `TrackRepository` |
| `Playlists` | `id PK, name UNIQUE, created_at` | `PlaylistRepository` |
| `PlaylistTracks` | `playlist_id, position, track_id, PK(playlist_id, position), FK CASCADE` | `PlaylistRepository` |
| `SourceSessions` | `source PK, track_id, track_index, position_seconds, shuffle_queue JSON, standard_queue JSON, updated_at` | `SessionRepository` |
| `TrackLoudness` | `track_key PK, gain, rms, updated_at` | `DatabaseManager` |

### 3.5. Пути, конфиги, секреты и логи
- **`PathManager`:** `QDir::currentPath()` (portable desktop) vs `QStandardPaths::AppDataLocation` (Android/iOS); `.nomedia` в `cache/covers` и `cache/audio`; честный LRU через `QFile::setFileTime(..., FileModificationTime)` при чтении (обход `noatime` на Android).
- **`ConfigurationService`:** `QSettings` поверх `config.ini` (+ `ultimate.ini` для CLI).
- **`OAuthManager` + `qt6keychain`:** асинхронно хранит `oauth_token`, `oauth_secret`, `session_cookies`, `user_id`.
- **`Logger::Log`:** консоль отключена в `ApplicationCore::Initialize` (защита TUI); Android -> `__android_log_print`; `#undef ERROR` против Win32-макроса.

---

## 4. Сборка и тестирование

- **Windows Desktop (`build_helper.bat`, MSVC 2022):**
  ```bat
  build_helper.bat debug
  build_helper.bat release
  ```
  Загружает `vcvars64.bat`, собирает `cmake-build-<debug|release>` цель `VKAudioPlayer`.
- **Windows / Linux полная сборка (как CI `.github/workflows/build-and-release.yml`):**
  ```bash
  cmake -B build -G "Ninja" -DCMAKE_BUILD_TYPE=Release -DENABLE_FTXUI=ON
  cmake --build build --config Release --parallel
  cmake --install build --prefix dist --config Release
  ```
  Для CLI-only: `-DENABLE_FTXUI=OFF`. Флаги: MSVC `/O2 /arch:AVX2 /fp:fast`; GCC/Clang `-O3 -ffast-math` (+ `-mavx2` на non-MSVC Win32); Release LTO/LTCG. Автопоиск Qt: `QTDIR`/`Qt6_DIR`/`C:/Qt/{6.11.1,6.8.0,6.7.2}/msvc2022_64`.
- **Conan / FetchContent / vendored:** `conanfile.txt` (`ftxui/5.0.0`, `libfdk_aac/2.0.3`). При отсутствии Conan `CMakeLists.txt` использует `add_subdirectory(libs/fdk-aac)` и `FetchContent` (static) для `qt6keychain` (`0.17.0`) и `ftxui` (`v5.0.0`). `libs/tiny-aes/aes.c` собирается напрямую; `minimp3.h`/`miniaudio.h` header-only. Win32-библиотеки `Dbghelp`, `crypt32`, `bcrypt`, `winmm`, `comdlg32`, `ole32` линкуются через MSVC `#pragma comment(lib, ...)` в `.cpp`-файлах (не через `target_link_libraries` в `CMakeLists.txt`).
- **Android (Qt `6.11.1`, NDK `30.0.16248370`, AGP `9.0.0`, Kotlin `2.3.0`, Java 17, `androidx.core:1.15.0`, `androidx.media:1.7.0`, KDAB OpenSSL 3 `libssl_3.so`/`libcrypto_3.so`):**
  ```bat
  build_android.bat x86_64 debug
  build_android.bat arm64 release
  build_android_mobile.bat debug --no-pause
  build_android_mobile.bat release --install
  ```
  Скрипты автоклонируют `3rdparty/android_openssl`, запускают `qt-cmake.bat -B cmake-build-android-<ARCH> -S . -G Ninja -DCMAKE_BUILD_TYPE=<Debug|Release> -DANDROID_SDK_ROOT=... -DANDROID_NDK_ROOT=... -DENABLE_FTXUI=OFF`, собирают `--target VKAudioPlayer_make_apk`. Мобильный скрипт собирает `arm64_v8a` с `--parallel 1` и копирует APK в `dist\VKAudioPlayer-mobile-arm64-<cfg>.apk`.
- **Rust `shazam_ffi`:** `cd shazam_ffi && cargo build --release` (`Rust 1.87+`, `cdylib`). Win32 CMake линкует `shazam_ffi/target/release/shazam_ffi.dll.lib` (если собран) и копирует `shazam_ffi.dll` post-build. На Linux/Android не интегрирован (`shazamio-core` тянет `rodio 0.22.2` + `pyo3 0.29.2`).
- **Профилировщик и тесты (`scripts/profiler/`, `tests/profiler/`):**
  ```bash
  python -m scripts.profiler.cli devices
  python -m scripts.profiler.cli --device auto snapshot
  python -m scripts.profiler.cli --device usb monitor --duration 30 --interval 1
  python -m scripts.profiler.cli --device emulator benchmark --duration 30 --interval 1
  python -m scripts.profiler.cli --device auto logs --lines 50
  pytest tests/profiler
  ```
  Использует kernel UID `dumpsys netstats detail` + `dumpsys meminfo` без root; симуляция обходит левый верхний угол и зоны логина/выхода.
- **Workaround `Qt6::WebEngineQuick` (`CMakeLists.txt:35-43`, CI `build-and-release.yml:65-71`):** Qt 6.8 Windows `Qt6WebView` ложно требует `Qt6WebEngineQuick`. Обойдено dummy-таргетом `Qt6::WebEngineQuick INTERFACE IMPORTED` и патчем `Qt6WebViewDependencies.cmake` в CI — не удалять.
- **Устаревший `release.bat`:** не использовать (ищет удалённые `libs\bass\bass.dll`/`basshls.dll` и хардкодит CLion CMake).

---

## 5. Жёсткие правила и ограничения разработки

### Зависимости, память, аудио и потоки (`AGENTS.md`)
- **NEVER:** `QtWebEngine`, встроенный Python (`Python.h`, `pybind11`), Electron, веб-обёртки, Boost, полный FFmpeg.
- **MUST:** только нативный C++20 + Qt6 (без `QtWebEngine`) + `miniaudio` + OpenSSL + `libs/`. YouTube `po_token` — только `QJSEngine` с минимальными полифилами.
- **NEVER:** писать целые треки на диск как буфер воспроизведения; включать `CacheSaveControlAttribute = true` для аудиопотоков.
- **NEVER:** аллоцировать память, блокироваться на мьютексах, делать I/O или вызывать Qt/UI внутри `MiniaudioEngine::DataCallback`.
- **MUST:** в `DataCallback` — только `std::try_to_lock`, преаллоцированные буферы, lock-free SPSC `RingBuffer`, атомарные флаги -> `PollEvents()` (20 мс).
- **MUST:** во всех async/фоновых колбэках захватывать `QPointer<Self>` + generation counter и маршалить через `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`. Никакого raw `this` в `QThreadPool`.
- **MUST:** изолировать Win32 API и Android JNI за `#ifdef _WIN32` / `#if defined(Q_OS_ANDROID)` и интерфейсами; пути только через `PathManager`.
- **NEVER:** вызывать `QFileDialog` и другие Qt Widgets напрямую: `src/main.cpp` создаёт `QGuiApplication` (не `QApplication`) — падение на non-Windows.

### UI / QML и дизайн (`AGENTS.md`, `DESIGN.md`, `qt-ui-design`, `unslop`, `apple-design`)
- **MUST (GPU-анимации):** анимировать только `opacity` и `transform` (`scale`, `Translate`). **NEVER** анимировать геометрию (`width`, `height`, `anchors`, `x`, `y`). Бюджеты: микроэлементы `100–150 мс`, карточки/панели `200–300 мс`, экраны `300–400 мс`, предел `500 мс`; учитывать reduced-motion.
- **MUST (Эргономика и WCAG 2.2):** touch target на мобильных **>= 48 px**; контрастность **>= 4.5:1** обычный текст (`>= 3:1` крупный/UI); не кодировать состояние только цветом; использовать семантические токены `window.col*`; 4px сетка; 3–4 размера шрифта на экран (body `>= 14–16px`).
- **NEVER (QML `on`-префикс):** не называть свойства `onSurface`/`onPrimary` рядом с `surface`/`primary` — QML парсит `on<Cap>` как signal handler и падает при загрузке (`Cannot assign a value to a signal`). Использовать `textOnSurface`/`surfaceForeground`.
- **NEVER (Zero-Emoji и Anti-Slop):** строгий запрет на любые эмодзи в UI, QML, CLI, логах и документации. В QML — векторные `ArgonIcon`/SVG; в TUI — монохромный `\u2699\uFE0E` и ASCII (`[+]`, `[x]`, `[liked]`). Без неоновых свечений, градиентного текста, ALL-CAPS с трекингом, восклицательных знаков, бесконечных пульсаций; спокойный хром, фокус на обложках.
- **MUST (Apple HIG):** safe areas, thumb reach, одиночные шторки с grabber и свайп-закрытием, тактильные haptics, glass/blur только на плавающем хроме.

### Продуктовые и юридические границы
- **MUST (Spotify):** любой вход (PKCE/`sp_dc`/`librespot`/`spotifyd`) обязан требовать подтверждения экрана предупреждения о рисках блокировки аккаунта (`AuthDialog.qml`).
- **NEVER (Кнопки гарнитуры Android):** не включать `onMediaButtonEvent` в `MediaNotificationManager.java` (`return false` — явное требование пользователя).
- **MUST (Обходы/прокси и ребрендинг):** сетевые обходы блокировок и проксирование требуют предварительной правовой оценки; не привязывать новые протоколы/данные к временному имени `VKAudioPlayer`.

---

## 6. Текущее состояние: реализовано vs заглушки, известные баги и подводные камни

### 6.1. Реализовано
VK (нативный вход/2FA/капча/refresh, MD5 `sig`, библиотека, поиск, избранное, волна, миксы), Yandex (OAuth, лайки, поиск, MP3 XML+MD5, Rotor-волна + feedback, миксы), SoundCloud (автоскрейп `client_id`, кэш transcoding, лайки, поиск, related, миксы, fMP4), YouTube (`WEB_REMIX` `SAPISIDHASH`, лайки, поиск, радио `RDMM`/`RDAMVM`, миксы, `YouTubeExtractor` VisionOS/Web HLS), `UnifiedSearchAggregator` (round-robin VK/Yandex/YouTube/SoundCloud), `TrackDownloader` (ID3v2 `TIT2`/`TPE1`/`APIC`), `LyricsFetcher` (LRCLIB), `CoverCacheService` (миниатюры `140x140` + полноразмерные обложки в исходном разрешении `JPG` q=85, LRU), кроссфейд, 10-band EQ, `TrackLoudness`, Android `MediaSession` + `AUDIO_BECOMING_NOISY` + haptics + 18 QML, FTXUI TUI, CLI/CLI-Light.

### 6.2. Заглушки и мёртвый код
1. **`SpotifyClient::FetchTrackUrl` (`src/core/api/spotify/SpotifyClient.cpp:49-51`):** заглушка `callback("", false)`. Работают только PKCE/`sp_dc` и `/v1/me/tracks`; воспроизведение/поиск/лайки/рекомендации не реализованы. Исключён из `UnifiedSearchAggregator`, Настроек и `sourceDropdownMenu`; `AndroidPlayerBridge.cpp:1442` передаёт в `SpotifyClient::StartAuthPkce` `clientId` Яндекса (`23cabbbdc6cd418abb4b39c32c41195d`).
2. **`NetworkStreamer::SeekTo` (`NetworkStreamer.cpp:743-745`):** seek для `StreamType::EncryptedMonolith` не реализован.
3. **`PlaybackController::MaybeCacheTrack` (`PlaybackController.cpp:546-561`):** мёртвый код — не вызывается (`Audio/DiskCacheEnabled` не действует при воспроизведении).
4. **Shazam вне Windows:** `ShazamFFI.h` / `AudioCaptureService.cpp` работают только под Win32 (MCI + `shazam_ffi.dll`). Linux возвращает `nullptr`/`false`; Android (`AndroidPlayerBridge.cpp:2209-2228`) возвращает мок через `QTimer::singleShot` (текущий трек или `"Minor"` / `"Miyagi & Andy Panda"`).
5. **`WebViewCookieReader.cpp`:** только Windows (DPAPI + BCrypt AES-GCM над `EBWebView/Default/Network/Cookies`), иначе `""`.
6. **`DialogService.cpp`:** non-Windows откатывается к `QFileDialog` -> краш под `QGuiApplication`.
7. **`AndroidPlayerBridge::pickCustomDefaultCover` (`AndroidPlayerBridge.cpp:2348`, `Main.qml:2421`):** no-op лог-заглушка без `FileDialog`.
8. **Неиспользуемое:** `previewTrackModel` (`AndroidUiController`) и `ShazamDialog.qml` (в `resources.qrc`, не инстанцирован в `Main.qml`).

### 6.3. Подтверждённые технические баги и нарушения правил
- **`MiniaudioEngine::{Save,Load}EqualizerConfig` (`MiniaudioEngine.cpp:1181,1194`):** относительный `"config.ini"` вместо `PathManager::GetConfigPath()` — ломает сохранение EQ на Android.
- **`YouTubeExtractor::m_currentReply`:** не присваивается в `fetchBaseJs`/`sendVisionOsRequest`/`sendWebRequest`/HLS fetch -> `cancelExtraction()` не обрывает сетевые ответы (колбэки режутся только по `m_currentExtractionGen`). `m_tokenGen->generateToken("", ...)` уходит в синтетический 96-символьный fallback вместо BotGuard JS.
- **Гонка потоков (`AndroidPlayerBridge.cpp:613`):** raw `this` в `QThreadPool::start` вызывает `updateMediaNotification()`, читая несинхронизированные поля вне UI-потока.
- **Битые QML -> C++ связки:** `Main.qml:79` -> `player.setActiveTab(0)` (реально `setActiveTabIndex`); `Main.qml:3486` -> `onCurrentTitleChanged()` (реально `currentTrackChanged`).
- **Рассинхрон QML/C++:** чипы `window.libraryFilter` (`Main.qml:1590-1630`) игнорируются `playlistListView`; кроссфейд в QML `1..12с` (`Main.qml:2556`) vs C++ `0..10с` (`AndroidPlayerBridge.cpp:1928`); слайдеры кэша в QML `200 МБ / 2 ГБ` vs `AndroidPlayerBridge` `3 ГБ / 5 ГБ`, при этом `CoverCacheService::SetMaxCacheMb` (`CoverCacheService.cpp:168`) по-прежнему режет лимит обложек диапазоном `10..2000` МБ (блокирует 3 ГБ).
- **Техдолг UI (нарушения `AGENTS.md`/скиллов):**
  - *Геометрия:* `Main.qml:2749` (`Behavior on width`), `SubScreen.qml:12` (`Behavior on x`), `ShazamDialog.qml:112-116` (`width`/`height`), шторки анимируют `y` вместо `Translate`; пульсация `1500 мс` (`Main.qml:1405,1425`).
  - *Touch < 48px:* кнопки `24–44 px` в `Main.qml`, `TrackDelegate` (`38x44`), `NowPlayingSheet` (`32–44`), `AuthDialog` (`24–32`), `SubScreen` (`36`), `QueueSheet` (`32`).
  - *WCAG < 4.5:1:* `colTextSubdued` `#5C5C66` (`3.01:1` на `#09090C` / `2.72:1` на `#16161D`); белый текст на VK `#2787F5` (`3.58:1`), SC `#FF5500` (`3.21:1`), YT `#FF3333` (`3.64:1`), Spotify `#1DB954` (`2.59:1`).
  - *Хардкод цветов вместо `window.col*`:* `SubScreen`, `EqualizerSheet`, `QueueSheet`, `SortSheet`, `TrackActionSheet`, `LogsDialog`, `NetworkPlaylistModal`, `Toast` хардкодят `#09090C`/`#16161D`/`#47B881`.
  - *Остатки эмодзи/slop:* неиспользуемый `ShazamDialog.qml:34,130,243` (`U+26A1`, `U+FE0F`); `SystemCommands.cpp:180` (`\xF0\x9F\x8E\xA4`); ALL-CAPS кнопки (`ВОЙТИ`, `СЕЙЧАС ИГРАЕТ`, `ВЫЙТИ ИЗ АККАУНТА`) и `[ТЕКСТ]`/`[ПУСТО]` в `Main.qml` и `NowPlayingSheet.qml`.

### 6.4. Особенности провайдеров и платформы
- **VK:** `api.vk.ru`, Android `client_id=2274003`, 3 версии `VKAndroidApp` UA, MD5 `sig` через `auth.getExchangeToken` (`common_token`), `execute` fallback при пустом `audio.getById`/`audio_api_unavailable.mp3` и алгоритмических плейлистах (`v=5.127`), 15 с cooldown `OnVkTokenExpired`, `UserBlocked`.
- **Yandex:** `/download-info` (mp3) -> XML -> MD5 с солью `XGRlBW9FXlekgbPrRHuAle`; `EnsureUserId` кэширует UID в Keychain.
- **SoundCloud:** скрейп 32-символьного `client_id` из последнего `a-v2.sndcdn.com/assets/*.js` + кэш в `config.ini`; методы кроме `FetchTrackUrl` ретраят слепым 1 с `QTimer`; 401 обновляет `client_id` только без авторизации.
- **YouTube:** `SAPISIDHASH` SHA-1 cookies для `WEB_REMIX`; экстрактор сперва пробует `VISIONOS` (без BotGuard, HLS AAC itag 234/233 или прямой itag 140), затем `WEB`; itag 18 переписывается в `&itag=140` / `mime=audio`; desktop логин читает HttpOnly cookies через `WebViewCookieReader` (до `8x300 мс` в `TryFinalizeYouTubeAuth`).
- **Android громкость (`MiniaudioEngine.cpp:609-614`):** `SetVolume()` зафиксирован на `1.0f` под `#ifdef __ANDROID__`; на десктопе `pow(v, 3)`.
- **Fallback в `PlaybackController.cpp:42-78`:** при первой `DownloadError` делает `provider->SearchAudio(artist + " " + title, 5, 0)` в том же провайдере и берёт первый непустой URL != текущего (без фильтров).

---
## 8. Быстрый старт для нового чата

### 8.1. Маршрутизация «Задача -> Файлы»

| Задача | Основные файлы |
| :--- | :--- |
| API-провайдер / поиск / рекомендации | `src/core/api/IAudioProvider.h`, `BaseApiProvider.{h,cpp}`, `src/core/api/<provider>/*`, `src/core/auth/router/{SourceRouter,UnifiedSearchAggregator}.{h,cpp}` |
| Аудиодвижок, EQ, кроссфейд, нормализация, FFT | `src/core/audio/IAudioEngine.h`, `src/core/audio/miniaudio/MiniaudioEngine.{h,cpp}`, `src/core/audio/fourierTransform/FourierTransform.{h,cpp}`, `src/utils/buffer/RingBuffer.{h,cpp}` |
| Стриминг, HLS, AES, TS/fMP4 демуксер, seek | `src/services/network/NetworkStreamer.{h,cpp}`, `src/utils/parser/{MpegTsDemuxer.{h,cpp},Id3Utils.h}` |
| Переключение треков, пребуфер, Smart Bridge, очередь | `src/core/audio/playback/PlaybackController.{h,cpp}`, `src/core/playlist/PlaylistManager.{h,cpp}`, `src/core/ApplicationCore.{h,cpp}` |
| SQLite, миграции, плейлисты, сессии, история | `src/services/database/DatabaseManager.{h,cpp}`, `src/services/database/repositories/{Track,Playlist,Session}Repository.{h,cpp}`, `src/services/session/PlaybackSessionService.{h,cpp}` |
| Пути, кэш, `config.ini`, Keychain, OAuth | `src/utils/path/PathManager.{h,cpp}`, `src/services/cache/CoverCacheService.{h,cpp}`, `src/services/config/ConfigurationService.{h,cpp}`, `src/core/auth/oauth/{OAuthManager,WebViewCookieReader}.{h,cpp}` |
| Android QML + Bridge + модель списка | `src/ui/android/{AndroidUiController,AndroidPlayerBridge,TrackListModel}.{h,cpp}`, `src/ui/android/qml/*.qml`, `src/resources.qrc` |
| Android Java / MediaSession / Manifest | `android/AndroidManifest.xml`, `android/build.gradle`, `android/src/com/vkaudioplayer/MediaNotificationManager.java` |
| Desktop TUI (FTXUI) и CLI | `src/ui/IUiController.h`, `src/ui/UiFactory.cpp`, `src/ui/tui/*`, `src/ui/console/*`, `DESIGN.md` |
| Сборка, CI, Rust Shazam, профилировщик | `CMakeLists.txt`, `conanfile.txt`, `build_helper.bat`, `build_android*.bat`, `.github/workflows/build-and-release.yml`, `shazam_ffi/*`, `scripts/profiler/*` |

### 8.2. Чек-лист перед правкой (Pre-Edit)
1. Проверить `git status --short` и `git branch --show-current` (`feature/android` грязная — не затирать чужие правки).
2. Для UI прочитать `AGENTS.md`, `.agents/skills/{qt-ui-design,unslop,apple-design}/SKILL.md` и `DESIGN.md` (для TUI).
3. Для Core/Audio проверить: zero-disk streaming, lock-free `DataCallback`, `QPointer` + generation counter + `QueuedConnection`, `PathManager`, изоляция Win32/Android.
4. Для QML сверить точные имена `Q_PROPERTY`, слотов и сигналов в `src/ui/android/AndroidPlayerBridge.h` (см. §6.3).

### 8.3. Чек-лист после правки (Post-Edit)
1. Проверить дифф: 0 эмодзи, 0 `QtWebEngine`/`QFileDialog` под `QGuiApplication`, 0 raw `this` в `QThreadPool`/async, 0 свойств QML с `on`-префиксом, 0 геометрических анимаций (`width`/`height`/`x`/`y`/`anchors`), мобильные кнопки `>= 48 px`, цвета через `window.col*` и контраст `>= 4.5:1`.
2. При добавлении `.cpp`/`.h`/`.qml`/SVG обновить `CMakeLists.txt` и `src/resources.qrc`.
3. Собрать цель: `build_helper.bat debug` (Windows) и/или `build_android_mobile.bat debug --no-pause` / `build_android.bat x86_64 debug` (Android).
4. При правках Android UI/памяти/стриминга прогнать `python -m scripts.profiler.cli --device auto snapshot` / `benchmark` и `logs`.
