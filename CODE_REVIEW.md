# Независимое код-ревью проекта VKAudioPlayer

## 1. Краткое резюме ревью

Проведено полное перекрёстное ревью живой кодовой базы `VKAudioPlayer` (ветка `feature/android`, C++20 / Qt6 / `miniaudio` / SQLite / QML / FTXUI / JNI / Rust FFI) в трёх контурах:
1. **Аудиоядро и потоковая подсистема:** `MiniaudioEngine`, `RingBuffer`, `FourierTransform`, `MpegTsDemuxer`, `Id3Utils`, `NetworkStreamer`, `PlaybackController`, `PlaylistManager`, `ApplicationCore`.
2. **Провайдеры API, авторизация, БД и сервисы:** `BaseApiProvider`, `VkClient`, `VkAuthService`, `VkDeviceManager`, `YandexClient`, `SoundCloudClient`, `SpotifyClient`, `YouTubeClient`, `YouTubeExtractor`, `YouTubePoTokenGenerator`, `SourceRouter`, `UnifiedSearchAggregator`, `OAuthManager`, `WebViewCookieReader`, `DatabaseManager` и репозитории, `CoverCacheService`, `TrackDownloader`, `LyricsFetcher`, `ConfigurationService`, `PlaybackSessionService`, `PathManager`, `shazam_ffi` / `AudioCaptureService`.
3. **Пользовательские интерфейсы, мосты и сборка:** `AndroidUiController`, `AndroidPlayerBridge`, `TrackListModel`, 18 QML-экранов/шторок Android, `MediaNotificationManager.java` и `AndroidManifest.xml`, десктопный `TuiController` и компоненты FTXUI, режимы `--cli` / `--cli-light`, `DialogService`, `Logger`, `main.cpp`, `CMakeLists.txt`.

Каждая гипотеза профильных ревьюеров прошла независимую верификацию по исходному коду с проверкой реальной достижимости call-path, потоковой принадлежности, счётчиков поколений (`generation`), `QPointer`, мьютексов и спецификации Qt6. Известные нереализованные заглушки из `state.md` (п. 6.2) не дублировались; пересекающиеся находки на стыке подсистем объединены без повторов.

**Итоговая сводка подтверждённых дефектов:**
- **Critical:** 11 (гонки данных C++20 UB, нарушение SPSC-контракта `RingBuffer`, кросс-поточный доступ к `QSqlDatabase` и контейнерам Qt, Stack Use-After-Return, Use-After-Free, integer underflow / OOB read в fMP4, падения на Linux и в холодном процессе Android).
- **High:** 18 (блокировки и аллокации в real-time `DataCallback`, срыв лимита RAM-буфера 2 МБ, зависания воспроизведения и HLS-стриминга, обход стрипа ID3v2, вечный цикл ретраев и 32-битное переполнение ID в SoundCloud, блокировка фонового рефреша токенов, удаление токенов из Keychain в оффлайне, порча пользовательских плейлистов, отсутствие `catch_unwind` и конфликт кодировок в Shazam FFI, сломанные сценарии Android UI и нарушения обязательных правил `AGENTS.md`).
- **Medium:** 12 (краевые логические ошибки очереди, пребуферизации, HTTP Range seek, кэша обложек, подписи VK `sig`, пагинации поиска, индексов SQLite, `WebViewCookieReader` и синхронизации настроек UI/C++).
- **Отклонено или существенно урезано при перепроверке:** 11 гипотез (полный перечень с доказательствами приведён в разделе 4).

---

### Проверенные модули без существенных дефектов

Следующие модули и подсистемы проверены построчно по живому коду и не содержат существенных дефектов:
- `src/core/audio/IAudioEngine.h`, `src/core/api/IAudioProvider.h`, `src/ui/IUiController.h`, `src/ui/UiFactory.{h,cpp}` — чистые полиморфные интерфейсы и платформенная фабрика UI с корректной изоляцией `#ifdef ENABLE_FTXUI`.
- `src/core/audio/miniaudio/miniaudio_impl.cpp` и `src/core/audio/fourierTransform/FourierTransform.{h,cpp}` — корректный итеративный 256-точечный FFT Кули-Тьюки с предрассчитанными LUT-таблицами и неблокирующим копированием окна Хеннинга через `std::try_to_lock`.
- `src/utils/buffer/RingBuffer.{h,cpp}` — корректная SPSC lock-free реализация кольцевого буфера (`alignas(64)` для изоляции кэш-линий, парные `memory_order_acquire`/`memory_order_release`, sentinel-слот `size + 1`, безопасный wrap-around `memcpy`); дефект `[C-1]` связан исключительно с нарушением внешнего SPSC-контракта со стороны `MiniaudioEngine`.
- `src/utils/parser/Id3Utils.h` и разбор 188-байтных MPEG-TS/PES пакетов в `MpegTsDemuxer::ProcessBytes` (`src/utils/parser/MpegTsDemuxer.cpp:348-436`) — корректная арифметика SyncSafe-заголовков и строгие проверки границ `afc`, `payloadOffset < 188`, `pesTotalOffset < payloadSize`.
- Управление временем жизни `QNetworkReply`, режим zero-disk streaming (`CacheSaveControlAttribute = false`, `AlwaysNetwork`) и фоновая AES-128-CBC расшифровка сегментов в `src/services/network/NetworkStreamer.cpp` — безопасная очистка `disconnect -> abort -> deleteLater`, захват `QPointer<NetworkStreamer>` и сверка `m_streamGeneration`.
- `src/core/api/vk/VkDeviceManager.{h,cpp}` — корректная генерация и хранение `device_id` и `trusted_hash` через `PathManager::GetAppDataDir()`.
- `src/core/api/youtube/YouTubePoTokenGenerator.{h,cpp}` — потокобезопасное создание изолированного `QJSEngine` на стеке рабочего потока `QThreadPool`, захват `QPointer` и возврат результата через `Qt::QueuedConnection`.
- `src/core/auth/oauth/OAuthManager.{h,cpp}` — корректная работа с асинхронными задачами `qt6keychain` (`setAutoDelete(true)`, обработка `EntryNotFound` без утечек `QKeychain::Job`).
- `src/services/database/repositories/SessionRepository.{h,cpp}` и `src/services/session/PlaybackSessionService.{h,cpp}` — параметризованные `ON CONFLICT(source) DO UPDATE` без затирания соседних колонок очередей и безопасная передача копии вектора в фоновый `ExportQueueToTxt`.
- `src/services/config/ConfigurationService.{h,cpp}`, `src/core/lyrics/LyricsFetcher.{h,cpp}`, `src/models/Track.h`, `src/utils/path/PathManager.{h,cpp}`, `src/utils/env/EnvParser.{h,cpp}` — чистая изоляция путей, `.nomedia`, честный LRU через обновление `FileModificationTime` и двухэтапный клиент LRCLIB без висячих ответов.
- `src/ui/android/TrackListModel.{h,cpp}` (индексация обложек `m_coverUrlToRowIndex`), `src/ui/tui/CoverArtRenderer.{h,cpp}` (защищённый `m_mutex` LRU-кэш на 8 миниатюр), `src/ui/tui/core/{TuiInputRouter,TuiModalManager,TuiCommandBar,TuiBottomBar}.{h,cpp}`, `src/ui/tui/utils/TuiStringUtils.{h,cpp}`, `src/ui/console/commands/{PlaybackCommands,VolumeCommands}.{h,cpp}`, `src/resources.qrc`, `src/ui/android/qml/{ArgonIcon,SourceBadge}.qml`.

---

## 2. Подтверждённые проблемы

### Уровень Critical

#### [C-1] Нарушение SPSC-контракта `RingBuffer` (`Clear`/`Read` против `Write`) и инверсия порядка мьютексов в `MiniaudioEngine`
- **Серьёзность:** `Critical`
- **Точное место:** `src/core/audio/miniaudio/MiniaudioEngine.cpp:99-105, 153-165` (`MiniaudioEngine::SetPositionSeconds`), `src/core/audio/miniaudio/MiniaudioEngine.cpp:554-573, 856, 953, 976-978, 1022-1046` (`PlayStream`, `DecodeAacPayload`, `DecodeMp3Payload`, `ClearBuffers`, `InitiateCrossfade`), `src/core/audio/playback/PlaybackController.cpp:374-381` (`PlaybackController::AttemptPlay`), `src/utils/buffer/RingBuffer.cpp:18-21, 41-66` (`RingBuffer::Clear`, `RingBuffer::Write`).
- **Доказательство (call-path):**
  1. При перемотке сетевого потока `SetPositionSeconds` вызывает `ma_device_stop` (`:99`, останавливая только `DataCallback`), затем захватывает один `m_audioMutex` (`:105`) и вызывает `m_pcmBuffer.Clear()` (`:153`), обнуляя `m_readPos` и `m_writePos` (`memory_order_relaxed`). Счётчик `m_seekGeneration` инкрементируется только на `:159`, а `m_decoderMutex` захватывается лишь на `:165` (причём в порядке `m_networkMutex -> m_decoderMutex`, инвертированном относительно `m_decoderMutex -> m_networkMutex` в `ClearBuffers` `:976-977`). В это окно поток `m_decodeThread` внутри `DecodeAacPayload` (`:856`) или `DecodeMp3Payload` (`:953`) удерживает `m_decoderMutex`, видит старый валидный `m_seekGeneration` и параллельно выполняет `m_pcmBuffer.Write(...)`, перезаписывая `m_writePos` старым смещением поверх `m_readPos == 0` без повторного `m_pcmBuffer.Clear()` под `m_decoderMutex`.
  2. При переключении с сетевого трека на скачанный локальный файл `PlaybackController::AttemptPlay` (`:374-381`) вызывает `m_audio.PlayStream(...)` без `ClearBuffers`. Внутри `PlayStream` (`:554-573`) захватывается только `m_audioMutex`, `m_seekGeneration` не инкрементируется, входные буферы не очищаются, и `InitiateCrossfade()` (`m_pcmBuffer.Read` + `Clear` на `:1042, :1045`) либо `m_pcmBuffer.Clear()` (`:571`) выполняются одновременно с `m_pcmBuffer.Write()` на продолжающем декодирование `m_decodeThread`.
- **Последствие:** Нарушение SPSC-инварианта lock-free буфера (конкурентная запись в `m_writePos` из двух потоков), мгновенный сброс `m_isPrebuffering` и воспроизведение до нескольких секунд мусорного/старого PCM-аудио после перемотки, риск взаимной блокировки из-за инверсии порядка `m_decoderMutex` и `m_networkMutex`.
- **Минимальный точечный фикс:** В `SetPositionSeconds` (для `!isLocalFile`) и в `PlayStream` сначала атомарно инкрементировать `m_seekGeneration`, затем захватывать мьютексы строго в едином порядке `m_decoderMutex -> m_networkMutex -> m_audioMutex` и внутри этой секции очищать `m_aacBuffer`/`m_mp3Buffer` и вызывать `InitiateCrossfade()` / `m_pcmBuffer.Clear()`.

#### [C-2] Межпоточные гонки данных (C++20 UB) в `MiniaudioEngine` на `m_aacBuffer`, `m_mp3Buffer`/`m_mp3ReadOffset`, статистике нормализации и полях эквалайзера/состояния
- **Серьёзность:** `Critical`
- **Точное место:** `src/core/audio/miniaudio/MiniaudioEngine.cpp:35, 86, 197, 398-399, 426, 440, 494, 616, 627-629, 685, 706, 876, 907-909, 957-965, 1125, 1172, 1177, 1218, 1253-1265` (`MiniaudioEngine` конструктор, `DataCallback`, `PushNetworkData`, `DecodeLoop`, `DecodeMp3Payload`, методы EQ и нормализации) и `src/core/audio/miniaudio/MiniaudioEngine.h:105, 114, 125, 154-155, 187-188, 196-201`.
- **Доказательство (call-path):**
  1. `std::vector<uint8_t> m_aacBuffer` модифицируется с реаллокацией в `PushNetworkData` (`:627`, главный поток под `m_networkMutex`), но читается без `m_networkMutex` в `DataCallback` (`:494`, `m_aacBuffer.size()` под `m_audioMutex`) и в `DecodeMp3Payload` (`:876`, `m_aacBuffer.empty()` под `m_decoderMutex`).
  2. `std::vector<uint8_t> m_mp3Buffer` и `m_mp3ReadOffset` модифицируются в колбэке `m_demuxer` (`:35`, вызывается из `DecodeLoop:706` на `m_decodeThread` без мьютексов после снятия `m_networkMutex` на `:685`) и в `DecodeMp3Payload` (`:957-965` под `m_decoderMutex`), но параллельно читаются в `PushNetworkData` (`:628` на главном потоке под `m_networkMutex`).
  3. Неатомарные `m_totalTrackSumSq`, `m_totalTrackSamples` и `m_normGain` обновляются на каждом аудио-колбэке в `DataCallback` (`:398-399, :426, :440`) под `m_audioMutex`, но читаются и пишутся на главном потоке без `m_audioMutex` при работающем аудиоустройстве в `GetCurrentTrackCalculatedGain()`/`Rms()` (`:1253-1265`, из `PlaybackController.cpp:140-141, 314-315`) и `SetNormalizationEnabled(false)` (`:1218`).
  4. В режиме TUI поток `m_tuiThread` напрямую читает и модифицирует несинхронизированный `std::string m_eqPreset` (`:1172, :1177`), пишет `m_eqGains[bandIndex]` (`:1125` до захвата `m_audioMutex` на `:1128`) и читает неатомарные `m_currentDurationSec` (`:197`) и `m_volume` (`:86`) параллельно с главным потоком Qt и `DataCallback`.
- **Последствие:** Undefined Behavior (чтение освобождённой памяти при реаллокации `std::vector`/`std::string`, спорадические падения процесса) и запись искажённого коэффициента громкости в таблицу `TrackLoudness`.
- **Минимальный точечный фикс:** В `DataCallback:494` читать `m_atomicNetworkBufferSize.load(std::memory_order_relaxed)`; вести атомарные счётчики непрочитанных байт для `m_aacBuffer` и `m_mp3Buffer` без перекрёстного чтения векторов из чужих мьютексов; захватывать `m_audioMutex` в `GetCurrentTrackCalculatedGain()`/`Rms()`, `SetNormalizationEnabled()` и вокруг доступа к `m_eqGains`/`m_eqPreset`; сделать `m_currentDurationSec` и `m_volume` `std::atomic`.

#### [C-3] Integer underflow (OOB read), бесконечный цикл, неконтролируемый `reserve` (`std::terminate`) и сломанный разбор `esds`/`mdat` в fMP4-парсере `MpegTsDemuxer`
- **Серьёзность:** `Critical`
- **Точное место:** `src/utils/parser/MpegTsDemuxer.cpp:90-123` (`MpegTsDemuxer::ParseMoov`), `src/utils/parser/MpegTsDemuxer.cpp:167-199` (`MpegTsDemuxer::ParseMoof`), `src/utils/parser/MpegTsDemuxer.cpp:207-302` (`MpegTsDemuxer::ProcessFmp4`), `src/services/network/NetworkStreamer.cpp:222` (`NetworkStreamer::ParseM3u8`).
- **Доказательство (call-path):**
  1. В `ProcessFmp4` (`:219-230`) после расчёта `headerSize` (`8` или `16`) и `totalBoxSize` нет проверки `totalBoxSize >= headerSize`. На повреждённом боксе с `boxSize` в `2..7` (или `boxSize == 1, largeSize < 16`) вычисление `totalBoxSize - headerSize` в `ParseMoof` (`:235`) и `ParseMoov` (`:293`) даёт беззнаковый underflow до `~SIZE_MAX`, вызывая чтение за пределами кучи в цикле `i + 8 <= size` (`:92`). При `boxSize == 1, largeSize == 0` ветка `:298-300` выполняет `cursor += 0`, навечно зацикливая `m_decodeThread` (зависание `join()` при выходе).
  2. В `ParseMoof` (`:171-198`) непроверенный 32-битный `sampleCount` из `trun` передаётся в `m_fmp4SampleSizes.reserve(sampleCount)` без ограничения по `subSize` (`std::bad_alloc -> std::terminate` в `m_decodeThread`), а цикл `for (uint32_t s = 0; s < sampleCount; ++s)` не делает `break` при выходе `trunPos` за `trafCursor + subSize`.
  3. В `ProcessFmp4` (`:278-286`) при `mdat > 64 КБ` частичное потребление перезаписывает 4 байта `m_buffer[cursor..cursor+3]` новым 32-битным размером, что при 64-битном заголовке (`boxSize == 1`, `headerSize == 16`) оставляет 8 байт `largeSize` внутри AAC-потока со сдвигом всех сэмплов.
  4. В `ParseMoov` (`:96-119`) условие `if (tag != 0x03 && tag != 0x04) p += len;` (без проверки `len <= size - p`) не пропускает 3 фиксированных байта `ES_Descriptor` (`0x03`) и 13 байт `DecoderConfigDescriptor` (`0x04`), читает `objectTypeIndication = 0x40` как тег, `streamType = 0x15` (`21`) как длину и прыгает `p += 21` мимо `DecSpecificInfoTag` (`0x05`); кроме того, `NetworkStreamer::ParseM3u8` (`:222`) пропускает `#EXT-X-MAP:URI=...` с init-сегментом `moov`.
- **Последствие:** Падение приложения (`SIGSEGV` или `std::terminate`), вечное зависание потока декодирования на повреждённых данных и искажение скорости/тональности на любых fMP4-потоках с частотой дискретизации или числом каналов, отличными от захардкоженных `44100 Hz / stereo`.
- **Минимальный точечный фикс:** В `ProcessFmp4` добавить проверку `if (totalBoxSize < headerSize) { m_buffer.clear(); return; }` и учитывать остаток `mdat` счётчиком `m_fmp4MdatRemaining` без мутации заголовка в `m_buffer`; в `ParseMoof` ограничить `sampleCount` физическим размером `(trafCursor + subSize - trunPos)` с `break` при выходе за `subSize`; в `ParseMoov` корректно сдвигать `p` на заголовок `0x03` (3 байта + флаги) и `0x04` (13 байт) с проверкой `len <= size - p`.

#### [C-4] Межпоточные гонки данных (UB) на полях UI-компонентов и кросс-поточный доступ к одному соединению `QSqlDatabase` между `m_tuiThread` и главным потоком Qt
- **Серьёзность:** `Critical`
- **Точное место:** `src/services/database/DatabaseManager.cpp:24-32, 40-53, 263-286`, `src/services/database/repositories/PlaylistRepository.cpp:56-77, 117-132`, `src/ui/tui/TuiController.cpp:123-128, 182-187, 235-287, 338-341, 368, 484, 488, 505, 528, 555, 656, 806, 861, 870-872, 915-968, 988-1003, 1009-1059, 1061-1092, 1132-1155`, `src/ui/console/commands/PlaylistCommands.cpp:127, 151, 160, 171`, `src/ui/tui/screens/NowPlayingScreen.cpp:96-145, 181, 204-206, 851`, `src/ui/tui/screens/SearchScreen.cpp:311, 371, 457-458`, `src/ui/tui/components/VkLoginModalComponent.cpp:113-130`.
- **Доказательство (call-path):**
  1. `DatabaseManager` создаёт и открывает единственное дефолтное соединение `m_db = QSqlDatabase::addDatabase("QSQLITE")` в главном потоке Qt (`ApplicationCore.cpp:94-95`). `TuiController::Start()` (`:870`) запускает `m_screen.Loop(m_mainComponent)` в отдельном потоке `std::thread m_tuiThread`, где выполняются все обработчики ввода, `Render()` и задачи `m_screen.Post(...)`.
  2. Прямо из `m_tuiThread` без маршалинга в Qt-поток вызываются `ReloadPlaylists()` (`:340, 505, 528, 555`), `OpenPlaylistManagerModal()` (`:368, 484, 488`), `OpenAddToPlaylistModal()` (`:656, 806`) и `m_dispatcher->Dispatch(cmd)` (`:338` -> `PlaylistCommands.cpp:127, 151, 160, 171`), создающие `QSqlQuery(m_db)` одновременно с транзакциями `SaveTracks` (`ApplicationCore.cpp:327`) и запросами `TrackLoudness` на главном потоке Qt.
  3. В обратном направлении главный поток Qt по таймеру `m_spectrumTimer` (33 мс, `:861 -> 1009-1059`) и слотам `SetStatusMessage` (`:125, 957`), `OnAudioFetched` (`:988-1003`) и `VkAuthService` (`:235-272`) без мьютексов перезаписывает `std::vector<float> m_spectrumPeaks`, `m_tickerTick`, `std::string m_statusMessage`, `std::unordered_set<std::string> m_favoriteTrackIds` и строки `VkLoginModalComponent` параллельно с их чтением в `Render()` на `m_tuiThread`.
- **Последствие:** Нарушение потокового контракта `QSqlDatabase` (гонка на `sqlite3*`, срыв транзакций синхронизации и падение в `QSQLiteDriver`), повреждение кучи и итераторов `std::string` / `std::unordered_set` во время рендера TUI.
- **Минимальный точечный фикс:** Все мутации полей компонентов FTXUI из слотов/таймеров главного потока передавать по значению через `m_screen.Post([=]{ ... })`; все обращения к `m_dbManager` и `m_dispatcher->Dispatch` из `m_tuiThread` выполнять на главном потоке через `QMetaObject::invokeMethod(QCoreApplication::instance(), ..., Qt::QueuedConnection)` с возвратом готовых структур через `m_screen.Post(...)`; в `DatabaseManager::{Set,Get,Clear}Setting` передавать `m_db` в `QSqlQuery query(m_db)`.

#### [C-5] Stack Use-After-Return в команде `ly` / `lyrics` (`CLI` и командная строка `TUI`)
- **Серьёзность:** `Critical`
- **Точное место:** `src/ui/console/commands/SystemCommands.cpp:126-162` (`LyricsCommand::Execute`) и `src/ui/console/commands/CommandDispatcher.cpp:70-91` (`CommandDispatcher::Dispatch`).
- **Доказательство (call-path):**
  1. `CommandDispatcher::Dispatch` создаёт на стеке локальный `CommandContext ctx` (`:70`) и вызывает `LyricsCommand::Execute(arg, ctx)`.
  2. `Execute` создаёт на стеке `Track currentTrack` (`:127`) и объявляет лямбду `auto showLyricsFile = [&ctx, &currentTrack](const std::string& text)` (`:133`), захватывающую оба стековых объекта по ссылке.
  3. Когда `currentTrack.lyrics` пуст, `showLyricsFile` передаётся в асинхронный `ctx.runInMainThread` (`Qt::QueuedConnection`, `:153`, где вдобавок выполняется `std::move(currentTrack)`) -> `LyricsFetcher::FetchLyrics`, после чего `Execute` и `Dispatch` немедленно завершаются, разрушая `currentTrack` и `ctx`.
  4. По завершении HTTP-запроса к LRCLIB колбэк вызывает `showLyricsFile(lyrics)` и читает уничтоженные стековые `currentTrack.artist`, `currentTrack.title` и `ctx.print`.
- **Последствие:** Гарантированный Undefined Behavior / `SIGSEGV` при вызове команды `ly` (`--cli`) или `:ly` (`--tui`) для любого трека без закэшированного текста.
- **Минимальный точечный фикс:** В `SystemCommands.cpp:133` захватывать нужные поля по значению до `std::move(currentTrack)`: `auto showLyricsFile = [print = ctx.print, artist = currentTrack.artist, title = currentTrack.title](const std::string& text) { ... };`.

#### [C-6] Гонка данных на `QHash`/`QSet` в `CoverCacheService::ClearCache()` и TOCTOU вызова `refreshStorageInfo()` из `QThreadPool`
- **Серьёзность:** `Critical`
- **Точное место:** `src/services/cache/CoverCacheService.h:48-50`, `src/services/cache/CoverCacheService.cpp:69-90, 136-142, 154-165` (`GetCoverUrl`, `StartDownload`, `ClearCache`) и `src/ui/android/AndroidPlayerBridge.cpp:2043, 2138-2148, 2164, 2187` (`setAudioCacheMaxMb`, `clearCoversCache`, `clearAudioCache`, `setCoversCacheLimitMb`).
- **Доказательство (call-path):**
  1. Поля `m_verifiedLocalUrls` (`QHash<QString, QString>`) и `m_activeAndPendingUrls` (`QSet<QString>`) в синглтоне `CoverCacheService` не защищены мьютексом и постоянно читаются/модифицируются на главном потоке Qt/QML в `GetCoverUrl()` (при скролле `TrackListModel::data` и биндингах обложек) и в `StartDownload` (`:140`).
  2. Слот `AndroidPlayerBridge::clearCoversCache()` (`:2140-2141`) запускает задачу в `QThreadPool::globalInstance()`, которая напрямую из рабочего потока вызывает `CoverCacheService::Instance().ClearCache()`, выполняющий `m_verifiedLocalUrls.clear()` и `m_activeAndPendingUrls.clear()`.
  3. Дополнительно в рабочих потоках `QThreadPool` на строках `:2043, 2143, 2164, 2187` после проверки `if (safeThis)` напрямую вызывается метод `safeThis->refreshStorageInfo()` вне потока владения `QObject` (конструируя новый `QPointer(this)` с гонкой разрушения).
- **Последствие:** Несинхронизированная конкурентная модификация `QHash`/`QSet` из двух потоков — повреждение кучи и падение приложения на Android при очистке кэша обложек.
- **Минимальный точечный фикс:** В `clearCoversCache()` очищать `m_verifiedLocalUrls` и `m_activeAndPendingUrls` строго на главном потоке до запуска удаления файлов в `QThreadPool` (либо защитить контейнеры через `QMutex`), а `refreshStorageInfo` из фоновых задач вызывать только через `QMetaObject::invokeMethod(safeThis, &AndroidPlayerBridge::refreshStorageInfo, Qt::QueuedConnection)`.

#### [C-7] Гонка данных по `QString`/полям состояния и захват сырого `this` в `QThreadPool` при обновлении медиа-уведомления Android
- **Серьёзность:** `Critical`
- **Точное место:** `src/ui/android/AndroidPlayerBridge.cpp:613-615` (`AndroidPlayerBridge::UpdateCurrentTrack`) и `src/ui/android/AndroidPlayerBridge.cpp:3436-3472` (`AndroidPlayerBridge::updateMediaNotification`).
- **Доказательство (call-path):**
  1. При каждой смене трека `UpdateCurrentTrack` вызывает `QThreadPool::globalInstance()->start([this]() { updateMediaNotification(); });` с захватом сырого `this` без `QPointer` (прямое нарушение `AGENTS.md` / конвенции async).
  2. В рабочем потоке `updateMediaNotification()` без синхронизации читает поля `m_currentCoverUrl`, `m_currentTitle`, `m_currentArtist` (`QString`), `m_isPlaying`, `m_durationMs`, `m_positionMs` (`:3444-3463`), в то время как главный поток Qt каждые 250 мс перезаписывает их в `pollAudioState()` (`:1849, 1857, 1865`), в `CoverCached` (`:100`), в `play()`/`pause()` и при следующем переключении трека (`:597-604`).
- **Последствие:** Конкурентное чтение и присваивание `QString` между потоками (повреждение atomic refcount `QArrayData` и краш при быстром перелистывании треков на Android), а также риск Use-After-Free при выходе по истечении `waitForDone(2000)`.
- **Минимальный точечный фикс:** На главном потоке формировать иммутабельный снимок параметров (`title`, `artist`, `coverPath`, `isPlaying`, `durationMs`, `positionMs`) и передавать их по значению в статическую функцию JNI-обновления уведомления в `QThreadPool` без захвата и чтения полей `this`.

#### [C-8] Use-After-Free в отсоединённом потоке чтения `std::cin` при завершении `--cli-light`
- **Серьёзность:** `Critical`
- **Точное место:** `src/ui/console/light/LightConsoleController.cpp:48-58, 169-192` (`Start`, `Stop`, `InputLoop`) и `src/main.cpp:161`.
- **Доказательство (call-path):**
  1. `LightConsoleController::Start()` запускает `m_inputThread = std::thread(&LightConsoleController::InputLoop, this)`.
  2. При завершении работы `Stop()` (`:53-57`) ставит `m_isRunning = false` и вызывает `m_inputThread.detach()`, после чего `appCore.reset()` (`src/main.cpp:161`) уничтожает `LightConsoleController`.
  3. Когда `std::getline(std::cin, line)` возвращает управление (после ввода `q`, при наличии следующих строк в пайпе `stdin` или при закрытии потока на выходе из процесса), отсоединённый поток обращается к уже освобождённому `this->m_isRunning` (`:173`) и вызывает `QMetaObject::invokeMethod(this, ...)` (`:187`).
- **Последствие:** Use-After-Free и аварийное падение процесса при выходе из режима `--cli-light`.
- **Минимальный точечный фикс:** Передавать в поток по значению `std::shared_ptr<std::atomic<bool>> alive` и созданный на главном потоке `QPointer<LightConsoleController> safeThis(this)`, проверяя `!*alive` сразу после `std::getline` без обращения к полям `this`.

#### [C-9] Гонка на `std::ofstream` в `Logger::Close()`, риск дедлока в `CrashHandler` до записи дампа и сырой `this` в `Logger::SetLogCallback`
- **Серьёзность:** `Critical`
- **Точное место:** `src/utils/logger/Logger.cpp:89-108, 122-124, 131-139` (`Logger::Log`, `Logger::Close`), `src/main.cpp:21-39` (`CrashHandler`), `src/ui/android/AndroidPlayerBridge.cpp:127-141, 279`.
- **Доказательство (call-path):**
  1. В `Logger::Close()` вызов `if (logFile.is_open()) logFile.close();` (`:136-138`) расположен вне блока `std::lock_guard<std::mutex> lock(s_mutex)` (`:132-135`), гоняясь с записью `logFile << fullMessage` (`:102-104`) из любого фонового потока (`QThreadPool`, `m_decodeThread`, поток ввода).
  2. На Windows обработчик `CrashHandler` (`src/main.cpp:26-27`) вызывает аллоцирующий `Logger::Log` и `Logger::Close` до вызова `MiniDumpWriteDump` (`:35`): при падении с уже захваченным `s_mutex` или повреждённой кучей процесс зависает на мьютексе или получает повторное исключение до создания `crash.dmp`.
  3. `Logger::Log` копирует `cb = s_callback` под мьютексом и вызывает `cb(level, message)` уже вне `s_mutex` (`:123`), а `AndroidPlayerBridge` (`:127`) регистрирует `[this]` без `QPointer` и сбрасывает колбэк лишь в конце деструктора (`:279`).
- **Последствие:** Гонка данных на `std::ofstream` при завершении, потеря `crash.dmp` при аварийном падении на Windows и потенциальный Use-After-Free при разрушении `AndroidPlayerBridge`.
- **Минимальный точечный фикс:** Перенести `logFile.close()` внутрь `std::lock_guard<std::mutex> lock(s_mutex)`; в `CrashHandler` сначала записывать `MiniDumpWriteDump` без вызовов `Logger`; в `AndroidPlayerBridge.cpp:127` захватывать `QPointer<AndroidPlayerBridge> safeThis(this)`.

#### [C-10] Аварийное падение (`qFatal`) при вызове `QFileDialog` под `QGuiApplication` на Linux и лишняя зависимость от `Qt6::Widgets` на Android
- **Серьёзность:** `Critical`
- **Точное место:** `src/utils/platform/DialogService.cpp:13, 16, 35, 40, 70` (`DialogService::OpenAudioFileDialog`, `DialogService::ChooseFolderDialog`), `src/main.cpp:86`, `CMakeLists.txt:46, 343`, `src/ui/android/AndroidPlayerBridge.cpp:50`.
- **Доказательство (call-path):**
  1. `src/main.cpp:86` создаёт `QGuiApplication` (использование тяжёлого `QApplication` для работы без виджетов не предусмотрено архитектурой).
  2. На Linux при вызове команд `df <N>` (`PlaylistCommands.cpp:524`), `dl` при пустом `CustomDownloadsDir` (`SystemCommands.cpp:83`) или `shazam file` без аргумента (`SystemCommands.cpp:170-171`) управление попадает в `#else`-ветки `DialogService.cpp:35, 70` (причём из фонового потока ввода/TUI) и вызывает `QFileDialog::getOpenFileName` / `getExistingDirectory`.
  3. Создание `QWidget` без `QApplication` вызывает внутри Qt `qFatal("QWidget: Cannot create a QWidget without QApplication")` -> немедленный `abort()`. Кроме того, `CMakeLists.txt:46, 343` безусловно линкует `Qt6::Widgets` даже для Android APK, а `AndroidPlayerBridge.cpp:50` включает неиспользуемый `<QFileDialog>`.
- **Последствие:** Гарантированный краш приложения на Linux при обращении к диалогу выбора файла/папки и лишний модуль `Qt6::Widgets` в сборке Android.
- **Минимальный точечный фикс:** Удалить `QFileDialog` из `DialogService.cpp` (в `#else` возвращать пустую строку, чтобы команды штатно использовали аргумент пути или `PathManager::GetDownloadsDir()`), убрать `#include <QFileDialog>` из `AndroidPlayerBridge.cpp` и отвязать `Qt6::Widgets` из `CMakeLists.txt`.

#### [C-11] Неперехваченный `UnsatisfiedLinkError` и незакрываемое уведомление при `ACTION_DISMISS` в холодном процессе Android
- **Серьёзность:** `Critical`
- **Точное место:** `android/src/com/vkaudioplayer/MediaNotificationManager.java:98-114, 296, 322-327, 450-454` (`ActionReceiver.onReceive`, `updatePlaybackInternal`, `dismiss`) и `android/AndroidManifest.xml:26-28, 43-45`.
- **Доказательство (call-path):**
  1. Уведомление публикуется с `builder.setOngoing(true)` (`:296`, без Foreground Service), а `MediaNotificationManager$ActionReceiver` зарегистрирован статически в `AndroidManifest.xml:26-28` (тогда как `android.app.lib_name = VKAudioPlayer` объявлена только внутри `QtActivity` на `:43-45`).
  2. Если ОС выгружает свёрнутый процесс по памяти, уведомление `NOTIFICATION_ID = 1001` остаётся в шторке. При нажатии кнопки «Закрыть» (`ACTION_DISMISS`) Android создаёт холодный процесс без запуска `QtActivity` и без загрузки `libVKAudioPlayer.so`, вызывая `ActionReceiver.onReceive`.
  3. В отличие от `ACTION_PLAY`/`PAUSE`/`NEXT`/`PREV` (`:98-109`), ветка `case ACTION_DISMISS:` (`:111`) вызывает `onNativeMediaPause()` без `try / catch (Throwable)` -> мгновенное падение с `UnsatisfiedLinkError` до вызова `dismiss()`. При этом сам статический `dismiss()` (`:450-454`) проверяет `if (sInstance != null)`, который в новом процессе равен `null`, и не отменяет уведомление.
- **Последствие:** Краш фонового процесса Android с системным диалогом сбоя и невозможность закрыть зависшее в шторке ongoing-уведомление.
- **Минимальный точечный фикс:** В `case ACTION_DISMISS:` обернуть `onNativeMediaPause()` в `try { ... } catch (Throwable t) { ... }` и вызывать `dismiss(context)`, внутри которого безусловно выполнять `NotificationManagerCompat.from(context).cancel(NOTIFICATION_ID)` даже при `sInstance == null`.

---

### Уровень High

#### [H-1] Аллокации/освобождение памяти, закрытие файлов и блокирующий дисковый `Logger::Log` внутри real-time `MiniaudioEngine::DataCallback` + удержание `m_audioMutex` на время дискового I/O
- **Серьёзность:** `High`
- **Точное место:** `src/core/audio/miniaudio/MiniaudioEngine.cpp:269-274, 313, 325, 347, 358, 488-495, 554-590, 978-1013, 1061-1066, 1147-1165` и `src/utils/logger/Logger.cpp:89, 102-105`.
- **Доказательство (call-path):**
  1. На завершении кроссфейда прямо внутри real-time `DataCallback` вызывается `StopFadeOut()` (`:313, 325, 347, 358`), выполняющий `m_fadeOutDecoder.reset()` (системный вызов закрытия файла в `ma_decoder_uninit` + `delete`) и `m_fadeOutPcm.shrink_to_fit()` (`free` буфера до ~2.1 МБ).
  2. На первых 5 опустошениях буфера или EOF локального файла `DataCallback` (`:489-495`) аллоцирует `std::string` и вызывает `Logger::Log`, который блокируется на глобальном `Logger::s_mutex` (`Logger.cpp:89`) и делает синхронный `logFile.flush()` на диск (`:104`), нарушая правила real-time аудиопотока (`AGENTS.md` п. 2).
  3. Параллельно `SetEqualizerBands` (`:1148-1165`) вызывает запись INI через `QSettings` (`SaveEqualizerConfig`) под захваченным `m_audioMutex`, а `PlayStream` (`:554-590`) и `ClearBuffers` (`:978-1013`) удерживают `m_audioMutex` во время `ma_decoder_init_file*`, ресайза `m_fadeOutPcm` и `Logger::Log`, из-за чего `DataCallback` проваливает `std::try_to_lock` (`:269-274`) и пишет нули в аудиовыход.
- **Последствие:** Акустические щелчки, микропропуски звука (dropouts) при переключении пресетов эквалайзера, на границах кроссфейда и при смене локальных треков.
- **Минимальный точечный фикс:** Убрать `Logger::Log` из `DataCallback` (передавать событие атомарным счётчиком в `PollEvents()`); в `DataCallback` при завершении кроссфейда сбрасывать только `m_isCrossfading = false`, освобождая `m_fadeOutDecoder` в `PollEvents()` без `shrink_to_fit()`; вынести `SaveEqualizerConfig()` из-под `m_audioMutex` в `SetEqualizerBands` и открывать `ma_decoder` во временный указатель до захвата `m_audioMutex` в `PlayStream`.

#### [H-2] Вечное зависание плеера в тишине при возврате на неполный RAM-кэш `m_prevTrackData` и на треках/превью короче метаданных более чем на 5 секунд
- **Серьёзность:** `High`
- **Точное место:** `src/core/audio/playback/PlaybackController.cpp:35-40, 58-65, 349-371` (`PlaybackController::AttemptPlay`) и `src/core/audio/miniaudio/MiniaudioEngine.cpp:304, 487-530` (`MiniaudioEngine::DataCallback`).
- **Доказательство (call-path):**
  1. Слот `DataReceived` (`PlaybackController.cpp:35-40`) копит поток в `m_currentStreamBuffer` до 6 МБ без проверки `DownloadFinished` и без сброса при `SeekTo`, а при переходе к следующему треку (`:365-369`) сохраняет этот неполный буфер в `m_prevTrackData`.
  2. При нажатии `Previous` ветка `:349-362` останавливает стример, пропускает `ApplyTrackNormalization(track)`, пушит обрезанный `m_prevTrackData` и сразу вызывает `m_audio.SetNetworkStreamFinished()` без докачки хвоста трека.
  3. Когда неполный `m_prevTrackData` (либо 30-секундное превью подписочного трека при `track.duration == 180+` с, либо более короткий трек из `SearchAudio`-фолбэка на `:61`) доигрывает до конца буфера, эвристика `if (totalSec <= 0.0 || currentSec >= totalSec - 5.0)` в `DataCallback` (`:500`) возвращает `false`. При `framesRead == 0` счётчик `m_playbackFrameCount` (`:304`) перестаёт расти, и `m_finishedSignaled` не выставляется никогда.
- **Последствие:** Воспроизведение навсегда замирает в тишине посреди трека без срабатывания автоперехода к следующему треку.
- **Минимальный точечный фикс:** Сохранять `m_prevTrackData` только если загрузка трека завершилась по `DownloadFinished` без усечения лимитом 6 МБ и без перемоток (и вызывать `ApplyTrackNormalization` в ветке `0`); в `MiniaudioEngine` выставлять атомарный флаг `m_isDecodeDrained = true` в `DecodeLoop` при `m_isNetworkFinished` и пустых входных буферах, фиксируя EOF в `DataCallback:499` по `m_isDecodeDrained && m_pcmBuffer.GetAvailableRead() == 0` без порога `totalSec - 5.0`.

#### [H-3] Заклинивание реордер-буфера HLS (`m_readyChunks`) в RAM при сбое одного сегмента, сброс песни на `0:00` случайного трека из поиска и зависание при ошибке загрузки AES-ключа
- **Серьёзность:** `High`
- **Точное место:** `src/services/network/NetworkStreamer.cpp:263-299, 391-414, 584-614, 660-666` (`DownloadKey`, `OnChunkFinished`, `DeliverChunk`, `OnErrorOccurred`) и `src/core/audio/playback/PlaybackController.cpp:35-36, 42-78`.
- **Доказательство (call-path):**
  1. В `DownloadKey` (`:263-299`) не подключён `errorOccurred`, а при сетевой ошибке в `finished` (`:291-297`) не эмитятся ни `DownloadError`, ни `DownloadFinished` при уже записанном `m_loadedKeyUrl = keyUrl` и пустом `m_aesKey` — трек зависает навсегда.
  2. При сетевой ошибке HLS-сегмента `K` обработчик `OnChunkFinished` (`:402-413`) не вызывает `DeliverChunk(K, QByteArray(), ...)` и не сдвигает `m_nextEmitSequence`, но на `:408` запускает загрузку `K+1, K+2, ...`; последующие расшифрованные сегменты складываются в `m_readyChunks` (`:594`) и никогда не выдаются в аудиодвижок из-за пропуска `K`.
  3. Одновременно `OnErrorOccurred` эмитит `DownloadError`, и `PlaybackController` (`:49-73`, из-за сброса `m_streamErrorCount = 0` на каждом чанке `:36`) посреди играющей песни делает `SearchAudio(artist + " " + title, 5, 0)` и перезапускает воспроизведение с `0:00` первого другого URL из выдачи.
- **Последствие:** Вечное зависание при сбое AES-ключа, накопление HLS-сегментов в RAM при потере одного чанка либо внезапный перезапуск другой версии песни с `0:00` при одиночном сетевом сбое в середине трека.
- **Минимальный точечный фикс:** В `DownloadKey` при ошибке очищать `m_loadedKeyUrl` и эмитить `DownloadError`; в `OnChunkFinished` для HLS делать 1–2 ретрая упавшего `m_currentChunk`, а при окончательной неудаче вызывать `DeliverChunk(seq, QByteArray(), currentGen, false)` для продвижения `m_nextEmitSequence`; запускать `SearchAudio`-фолбэк в `PlaybackController` только если ошибка произошла до получения первых аудиоданных трека (`m_currentStreamBuffer.isEmpty()`).

#### [H-4] Срыв лимита RAM-буфера 2 МБ на всех `DirectHttp`-потоках и вечная блокировка `OnBufferLowWatermark` на потоковых MP3
- **Серьёзность:** `High`
- **Точное место:** `src/services/network/NetworkStreamer.cpp:346-389, 616-631` (`OnReadyRead`, `UpdatePlaybackPosition`), `src/core/ApplicationCore.cpp:143-145, 163-169`, `src/core/audio/miniaudio/MiniaudioEngine.cpp:670-690, 867-967, 1081-1089` (`DecodeLoop`, `DecodeMp3Payload`, `PollEvents`).
- **Доказательство (call-path):**
  1. При накоплении `>= 2 МБ` в сетевом буфере `ApplicationCore` (`:165-168`) ставит `SetBufferPaused(true)` и вызывает `m_streamer->PauseDownload()`. Однако в `NetworkStreamer::OnReadyRead` для `DirectHttp` поле `m_downloadedPositionSec` никогда не обновляется и остаётся `0.0`. Уже через 20 мс таймер `m_audioPollTimer` (`ApplicationCore.cpp:144`) вызывает `UpdatePlaybackPosition(currentSec)` (`:620-623`), который при `m_totalFileSize > 0 && m_trackDurationSec > 0` видит `0.0 - currentSec <= 15.0` и тут же вызывает `ResumeDownload()`, выкачивая весь `DirectHttp`-файл (десятки и сотни МБ на длинных треках/миксах) целиком в `m_aacBuffer` в RAM (нарушение `AGENTS.md` п. 1).
  2. На MP3-потоках без `Content-Length` или `duration` (`m_totalFileSize == 0 || m_trackDurationSec <= 0`) все 2 МБ перетекают чанками по 64 КБ из `m_aacBuffer` в `m_mp3Buffer`, после чего при пустом `m_aacBuffer` чтение и очистка `m_mp3Buffer` в `DecodeMp3Payload` (`:867-967`) нигде не обновляют `m_atomicNetworkBufferSize`: счётчик замирает `>= 512 КБ`, и `OnBufferLowWatermark` (`:1083`) никогда не срабатывает.
- **Последствие:** Неконтролируемое потребление оперативной памяти на `DirectHttp`-потоках (Яндекс Музыка, прогрессивные MP3/AAC) и обрыв воспроизведения на chunked MP3-стримах.
- **Минимальный точечный фикс:** Разделить в `NetworkStreamer` флаги паузы по байтовому watermark и по временному окну (и обновлять `m_downloadedBytes` / `m_downloadedPositionSec` в `OnReadyRead`); обновлять `m_atomicNetworkBufferSize` при сдвиге/очистке `m_mp3Buffer` в `DecodeMp3Payload` и не перекладывать новые 64 КБ из `m_aacBuffer`, пока непрочитанный остаток `m_mp3Buffer` превышает 64 КБ.

#### [H-5] Обход стрипа ID3v2-заголовков (`APIC`), ложный детект `AAC_ADTS` вместо `MP3` и потеря первого чанка из-за внешних вызовов `DetermineStreamType`
- **Серьёзность:** `High`
- **Точное место:** `src/core/audio/miniaudio/MiniaudioEngine.cpp:671-673, 702-706` (`MiniaudioEngine::DecodeLoop`) и `src/utils/parser/MpegTsDemuxer.cpp:25-41, 43-88, 312-343` (`DetectAudioFormat`, `DetermineStreamType`, `ProcessBytes`).
- **Доказательство (call-path):**
  1. `DecodeLoop` вызывает `m_demuxer.DetermineStreamType(...)` напрямую на `m_aacBuffer` (`:672`) и `localChunk` (`:703`) до вызова `m_demuxer.ProcessBytes(...)` (`:706`).
  2. На `DirectHttp` MP3/AAC потоке внешний `DetermineStreamType` сразу выставляет `m_isTsStreamDetermined = true` и `m_isTsStream = false`, из-за чего первый же вызов `ProcessBytes` (`:312`) обходит блок `:312-334` (единственное место стрипа ID3v2 для non-TS) и переходит в `:339-342` (а если первый чанк был меньше `id3Size + 376` байт и лёг в `m_demuxer.m_buffer` на `:313`, второй чанк выставляет флаг на `:672` и навсегда теряет первый чанк в `m_buffer`).
  3. Неотрезанный ID3v2-тег с бинарной обложкой `APIC` подаётся в `DetectAudioFormat` (`:340`): любое совпадение двух байт `0xFF` и `(b1 & 0xF6) == 0xF0` внутри обложки необратимо фиксирует `AudioFormat::AAC_ADTS` для MP3-файла (весь поток уходит в `FDK-AAC` в полной тишине), а при `MP3` обложка подаётся в `minimp3` с артефактами на старте; кроме того, `:326` (`id3Size < rawSize`) не пропускает ID3v2 крупнее одного 64 КБ чанка.
- **Последствие:** Полная тишина на MP3-треках со встроенной обложкой при ложном срабатывании ADTS-синхрослова в ID3v2, щелчки в начале трека или потеря первого чанка аудио.
- **Минимальный точечный фикс:** Удалить внешние вызовы `m_demuxer.DetermineStreamType` из `MiniaudioEngine::DecodeLoop` (`:671-673, :702-704`), а в `MpegTsDemuxer::ProcessBytes` для non-TS потоков пропускать `id3Size` через счётчик `m_id3BytesToSkip` между чанками до вызова `DetectAudioFormat` и `m_callback`.

#### [H-6] Хардкод относительного пути `"config.ini"` вместо `PathManager::GetConfigPath()` в `MiniaudioEngine::{Save,Load}EqualizerConfig`
- **Серьёзность:** `High`
- **Точное место:** `src/core/audio/miniaudio/MiniaudioEngine.cpp:229, 1181, 1194` (`Init`, `SaveEqualizerConfig`, `LoadEqualizerConfig`).
- **Доказательство (call-path):** В отличие от `MiniaudioEngine::Init()` (`:229`), открывающего `PathManager::GetConfigPath()`, методы `SaveEqualizerConfig()` (`:1181`) и `LoadEqualizerConfig()` (`:1194`) конструируют `QSettings settings("config.ini", QSettings::IniFormat)` в текущем рабочем каталоге процесса. На Android рабочим каталогом является доступный только для чтения корень `"/"` вместо `QStandardPaths::AppDataLocation` (нарушение `AGENTS.md` п. 3).
- **Последствие:** Все настройки 10-полосного эквалайзера (состояние, пресет, полосы усиления) теряются после каждого перезапуска приложения на Android и расходятся с основным `config.ini` при запуске десктопного бинарника из другой директории.
- **Минимальный точечный фикс:** Заменить `"config.ini"` на `PathManager::GetConfigPath()` в `MiniaudioEngine.cpp:1181` и `1194`.

#### [H-7] Бесконечный цикл 1-секундных ретраев в `SoundCloudClient`, навсегда блокирующий агрегированные «Мою волну» и «Персональные миксы» в режиме `"All"`
- **Серьёзность:** `High`
- **Точное место:** `src/core/api/soundcloud/SoundCloudClient.cpp:405-410, 531-537, 563-567, 620-624` (`FetchRecommendations`, `FetchWaveTracks`, `FetchPersonalMixes`, `FetchMixTracks`) и `src/core/auth/router/SourceRouter.cpp:1082, 1148`.
- **Доказательство (call-path):**
  1. При пустом `m_clientId` и неудаче `FetchClientId()` (недоступность/блокировка `soundcloud.com`, отсутствие сети или изменение шаблона JS-бандла, после чего `m_isFetchingClientId` сбрасывается в `false`) все 4 метода рекурсивно планируют `QTimer::singleShot(1000, this, ...)` без лимита попыток и никогда не вызывают `callback`.
  2. В `SourceRouter::FetchWaveTracks` (`:1082`) и `FetchPersonalMixes` (`:1148`) для режима `"All"` провайдер `"SoundCloud"` безусловно добавляется в `activeProvs` даже без авторизации, а барьер агрегации ждёт `*remaining == 0`.
- **Последствие:** При недоступности `soundcloud.com` агрегированные «Моя волна» и «Персональные миксы» на Главной зависают в вечной загрузке (даже когда VK и Yandex успешно ответили), а приложение бесконечно отправляет фоновые HTTP-запросы к `soundcloud.com` каждую секунду.
- **Минимальный точечный фикс:** Перевести ожидание `client_id` в `SoundCloudClient` на очередь колбэков (по аналогии с `m_pendingTrackRequests`), завершая все ожидающие колбэки с ошибкой при провале `FetchClientId()` без бесконечного таймера.

#### [H-8] 32-битное переполнение `QJsonValue::toInt()` в `SoundCloudClient` молча отбрасывает все современные треки SoundCloud (`id > 2147483647`)
- **Серьёзность:** `High`
- **Точное место:** `src/core/api/soundcloud/SoundCloudClient.cpp:135, 178-179, 184, 443, 478` (`FetchMe`, `ParseSoundCloudTracks`, `FetchRecommendations`).
- **Доказательство (call-path):** Современные ID треков SoundCloud превысили предел знакового 32-битного `int` (`2,147,483,647`, из-за чего на строках `:588, :654` того же файла уже используется `toLongLong()`). В Qt6 `QJsonValue::toInt(0)` для чисел `> INT_MAX` возвращает `0`, поэтому `int trackIdInt = trackObj["id"].toInt(); if (trackIdInt == 0) continue;` (`:178-179`) и сборка `mixed-selections` (`:478`) молча отбрасывают трек.
- **Последствие:** Все новые релизы на SoundCloud с 64-битными ID полностью пропадают из поиска, лайков, рекомендаций, волны и плейлистов.
- **Минимальный точечный фикс:** Заменить `.toInt()` на 64-битный `.toInteger()` (`qint64`) на строках `135, 178, 184, 443, 478` в `SoundCloudClient.cpp`.

#### [H-9] Залипание `SourceRouter::m_isAuthFlowActive = true` навсегда блокирует фоновый рефреш токена VK и переавторизацию YouTube
- **Серьёзность:** `High`
- **Точное место:** `src/core/auth/router/SourceRouter.cpp:91-138, 216, 263-283, 331-345, 370-374, 765-775` (`SourceRouter`, `StartAuthFlow`, `OnVkTokenExpired`, `Logout`).
- **Доказательство (call-path):**
  1. `StartAuthFlow` устанавливает `m_isAuthFlowActive = true` (`:268`).
  2. На Android (`#if defined(Q_OS_ANDROID)`, `:280-282`) метод сразу делает `return` с `m_isAuthFlowActive == true`. На десктопе при успешном входе в `SoundCloud` (`:95`), `Yandex` (`:109`), `YouTube` (`:129`) и в `Logout` (`:772`) флаг не сбрасывается, а предварительное обнуление `m_authEngine = nullptr` перед `deleteLater()` блокирует сброс флага и в обработчике `QWindow::visibleChanged` (`:332`, проверяющем `&& m_authEngine`); кроме того, не останавливается `m_silentAuthTimer`.
  3. Обработчики `OnVkTokenExpired()` (`:371`) и `YouTubeClient::TokenExpired` (`:216`) немедленно выходят по `if (m_isAuthFlowActive) return;`.
- **Последствие:** После любого входа через WebView на десктопе или открытия WebView-авторизации на Android фоновое продление токена VK через `secret` (`OnVkTokenExpired`) перестаёт работать до перезапуска приложения.
- **Минимальный точечный фикс:** Сбрасывать `m_isAuthFlowActive = false` и останавливать `m_silentAuthTimer` во всех ветках `TokenReceived`, `YtAuthSucceeded`, `Logout`, а на Android — при закрытии `AuthWebViewSheet` (`setWebViewAuthOpen(false)`).

#### [H-10] Стирание валидного токена VK и Spotify из системного Keychain при запуске без сети и пропуск синхронизации медиатеки после `RefreshToken`
- **Серьёзность:** `High`
- **Точное место:** `src/core/auth/router/SourceRouter.cpp:387-409, 423-456, 495-509, 520-534, 1247-1275`, `src/core/api/vk/VkClient.cpp:106-124`, `src/core/api/vk/VkAuthService.cpp:481-484`.
- **Доказательство (call-path):**
  1. При запуске приложения без интернета (или временном сбое сети) `StartVkService()` вызывает `VkClient::ValidateToken()`, который при сетевой ошибке в `onFail` возвращает `callback(false)` (`VkClient.cpp:121-124`).
  2. `StartVkService()` (`:450`) вызывает `OnVkTokenExpired()` -> `VkAuthService::RefreshToken()`, который без сети также возвращает `callback(false, ...)` (`VkAuthService.cpp:481-484`).
  3. `SourceRouter.cpp:405-406` вызывает `ClearSavedToken("VK")` (а на следующем запуске `StartVkService` `:427`, видя пустой `savedToken`, даже не проверяет оставшийся в Keychain `secret`). Аналогично `StartSpotifyService` и `RevalidateCurrentSource` (`:504, 529, 1271`) удаляют токен Spotify при любой ошибке сети.
  4. Обратный дефект на `:389-399`: при успешном `RefreshToken` на старте код эмитит `ProviderReady(true)`, но не эмитит `SourceAuthSuccess("VK")` и не запускает синхронизацию `vk->FetchAllUserAudio(0, 200)`.
- **Последствие:** Запуск плеера в оффлайне для прослушивания скачанных треков безвозвратно удаляет сохранённую авторизацию пользователя из Keychain, а после утреннего фонового рефреша токена медиатека VK не обновляется с сервера.
- **Минимальный точечный фикс:** Передавать в колбэки `ValidateToken` и `RefreshToken` признак сетевой ошибки (`isAuthInvalid` vs `isNetworkError`) и вызывать `ClearSavedToken` только при явном отказе авторизации от сервера; в ветке успеха `RefreshToken` (`:397`) эмитить `SourceAuthSuccess("VK")` и вызывать `vk->FetchAllUserAudio(0, 200)` при активном источнике VK.

#### [H-11] Запись `TrackDownloader::Download` напрямую в финальный путь `downloads/<track>.mp3` и синхронный `InjectID3v2` в главном потоке
- **Серьёзность:** `High`
- **Точное место:** `src/services/downloader/TrackDownloader.cpp:60-120, 131-153, 178-212` и `src/core/audio/playback/PlaybackController.cpp:336-346, 374-394`.
- **Доказательство (call-path):**
  1. `TrackDownloader::Download` открывает `QFile` сразу по финальному пути `downloads/<safeName>.mp3` (`:131, 148`) вместо временного `.part`-файла.
  2. Пока идёт загрузка (или навсегда, если приложение закрыли во время скачивания — деструктор не удаляет недокачанный файл), `QFile::exists(localPath)` в `PlaybackController::AttemptPlay` (`:346`) возвращает `true` и запускает `PlayStream` на 0-байтном или обрезанном файле.
  3. На Windows открытый `ma_decoder` блокирует файл, срывая `QFile::rename` в `.aac` (`:187`) и `QFile::remove` в `InjectID3v2` (`:116`), а сам `InjectID3v2` (`:96-108`) синхронно переписывает 10–15 МБ на главном потоке UI.
- **Последствие:** Обрыв воспроизведения скачиваемых/оборванных треков, потеря ID3v2-тегов/обложки и микрофриз интерфейса в момент завершения загрузки.
- **Минимальный точечный фикс:** Писать поток в `filePath + ".part"`, удалять `*.part` при ошибке/старте, а `InjectID3v2` и финальное переименование `.part -> .mp3/.aac` выполнять в `QThreadPool` только после `DownloadFinished`.

#### [H-12] Потеря онлайн-треков и искажение порядка/статуса лайков в пользовательских плейлистах (`TrackRepository`, `PlaylistRepository`, `Android`, `CLI`) и отказ меню `...` в `NowPlayingSheet`
- **Серьёзность:** `High`
- **Точное место:** `src/services/database/repositories/TrackRepository.cpp:25-53, 81-85`, `src/services/database/repositories/PlaylistRepository.cpp:151-170`, `src/ui/android/AndroidPlayerBridge.cpp:533-545, 1038, 1074`, `src/ui/console/core/ConsoleController.cpp:358-361, 412-419`, `src/ui/android/qml/Main.qml:3803-3816, 3994-3999, 4040-4049`.
- **Доказательство (call-path):**
  1. `PlaylistRepository::LoadPlaylistTracks` (`:157-161`) делает `JOIN Tracks t ON pt.track_id = t.external_id`, но `AndroidPlayerBridge::addTrackToPlaylist` (`:533-545`, не инвалидирующий также `m_sourceCache["Custom:..."]`) и `--cli` (`af <num>` в `ConsoleController.cpp:360, 416`) вызывают `AddTrackToPlaylist` без `SaveTracks` — онлайн-треки из поиска, миксов и альбомов не попадают в `Tracks` и бесследно исчезают при открытии плейлиста.
  2. Когда `SaveTracks` вызывается для одиночного трека с дефолтным `startPosition = 0` (`TuiController.cpp:546`, `AndroidPlayerBridge.cpp:3171`), выражение `ON CONFLICT(source, external_id) DO UPDATE SET ... position = excluded.position` (`TrackRepository.cpp:36`) затирает библиотечную позицию трека нулём, ломая сортировку медиатеки.
  3. `LoadPlaylistTracks` (`PlaylistRepository.cpp:157`) запрашивает 9 колонок без `t.is_library`, из-за чего `TrackFromSqlRecord` (`TrackRepository.cpp:81-85`) при `count() <= 9` принудительно выставляет всем трекам плейлиста `t.isLibrary = true`.
  4. Кнопка `...` в полноэкранном плеере `NowPlayingSheet` (`Main.qml:4040-4049`) открывает `TrackActionSheet` с `trackIndex = -1, recIndex = -1`: `addTrackToPlaylist(modelData, -1)` тихо выходит по `GetTrackAt(-1) == nullptr`, а в `onQueueToggled` (`:3803-3816`) ветка для `index < 0 && recIdx < 0` отсутствует.
- **Последствие:** Пропажа добавленных из поиска/миксов треков из пользовательских плейлистов на Android и в CLI, перемешивание порядка медиатеки, ложный статус «В избранном» у нелайкнутых треков плейлиста и неработающие действия «Добавить в плейлист / в очередь» из полноэкранного плеера.
- **Минимальный точечный фикс:** Вызывать `SaveTracks({track}, track.isLibrary)` и очищать `m_sourceCache.erase("Custom:" + ...)` в `addTrackToPlaylist` (при `trackIndex < 0` брать `GetPlaylist().GetCurrentTrack()`) и `ConsoleController`; добавить обработку `index < 0` в `Main.qml:3807`; в `TrackRepository::SaveTracks` обновлять `position` только при явном флаге синхронизации библиотеки; в `LoadPlaylistTracks` (`PlaylistRepository.cpp:157`) добавить 10-й столбец `, t.is_library`.

#### [H-13] Отсутствие `catch_unwind` на границе Rust/C++ FFI в `shazam_ffi` и конфликт кодировок UTF-8 vs Win32 ANSI в `AudioCaptureService`
- **Серьёзность:** `High`
- **Точное место:** `shazam_ffi/src/lib.rs:7-41` (`generate_shazam_signature`, `free_shazam_string`) и `src/core/shazam/AudioCaptureService.cpp:14-32` (`RecordToFile`, `GetDefaultRecordPath`).
- **Доказательство (call-path):**
  1. Экспортируемые `extern "C"` функции в `shazam_ffi/src/lib.rs` вызывают декодер и DSP `shazamio_core` без `std::panic::catch_unwind`: любая паника внутри стороннего крейта на битом/пустом аудиофайле приводит к немедленному `abort` всего C++ процесса на границе ABI.
  2. `AudioCaptureService::GetDefaultRecordPath()` (`:31`) возвращает UTF-8 строку `QString::toStdString()`, которую `RecordToFile` (`:21`) передаёт в Win32 ANSI-функцию `mciSendStringA` (ожидающую однобайтовую системную кодировку Windows ACP, например CP1251), тогда как `generate_shazam_signature` (`lib.rs:13`) требует строго UTF-8 (`CStr::to_str()`), а удаление файла делается через ANSI `std::remove`.
- **Последствие:** Полный отказ записи с микрофона и распознавания локальных файлов Shazam на Windows-системах с кириллицей в имени пользователя или пути к папке плеера, а также риск аварийного завершения процесса при подаче повреждённого файла.
- **Минимальный точечный фикс:** Обернуть тело `generate_shazam_signature` в `std::panic::catch_unwind(|| { ... }).unwrap_or(std::ptr::null_mut())`; в `AudioCaptureService::RecordToFile` использовать `mciSendStringW` с `QString::fromStdString(filePath).toStdWString()`, а временный файл удалять через `QFile::remove(QString::fromStdString(filePath))`.

#### [H-14] Вызов несуществующего `player.setActiveTab(0)` и залипание `m_activeTabIndex = 1` после первого поиска ломают открытие плейлистов на Android
- **Серьёзность:** `High`
- **Точное место:** `src/ui/android/qml/Main.qml:79, 116-125, 1703-1707, 3547-3671, 3743`, `src/ui/android/AndroidPlayerBridge.h:45, 243`, `src/ui/android/AndroidPlayerBridge.cpp:547-549, 794, 1090, 1099, 1132`.
- **Доказательство (call-path):**
  1. Обработчик кнопки «Назад» в `Main.qml:79` вызывает несуществующий метод `player.setActiveTab(0)` вместо `setActiveTabIndex(0)` (`TypeError` в QML).
  2. Ни `onCurrentTabChanged` (`Main.qml:116`), ни кнопки нижней панели (`:3547-3671`) не вызывают `player.setActiveTabIndex(window.currentTab)`.
  3. Первый же вызов `AndroidPlayerBridge::search` (`:794`) ставит `m_activeTabIndex = 1`, после чего это значение остаётся `1` до закрытия приложения. При последующем открытии любого пользовательского плейлиста в «Медиатеке» (`playCustomPlaylist -> switchSource("Custom:...") -> loadTracksForSourceAsync`, `:1090, 1099`) или смене источника в открытом `SubScreen` (`:3743`) проверка `if (m_activeTabIndex == 0)` ложна, `m_trackModel.SetTracks(m_myTracks)` пропускается (а при повторном тапе по тому же плейлисту `switchSource` на `:1132` вообще не вызывается из-за `m_currentSource == norm`), и `SubScreen` показывает старую поисковую выдачу.
- **Последствие:** Невозможность просмотреть треки пользовательского плейлиста на Android после первого использования вкладки «Поиск» и ошибка `TypeError` по системной кнопке «Назад».
- **Минимальный точечный фикс:** В `Main.qml:79` вызывать `player.setActiveTabIndex(0)`, в `Main.qml:116` (`onCurrentTabChanged`) синхронизировать `if (player) player.setActiveTabIndex(currentTab)`, а в `playCustomPlaylist` и `loadTracksForSourceAsync` безусловно обновлять `m_trackModel` для `"Custom:..."`.

#### [H-15] Неработоспособный импорт сетевого плейлиста по URL на Android (`importNetworkPlaylist`)
- **Серьёзность:** `High`
- **Точное место:** `src/ui/android/qml/Main.qml:1134, 1284, 4070-4076` (`NetworkPlaylistModal.onImportRequested`) и `src/ui/android/AndroidPlayerBridge.cpp:3209-3221` (`importNetworkPlaylist`).
- **Доказательство (call-path):** Ввод ссылки на плейлист в модалке на вкладке 3 («Медиатека») вызывает `player.importNetworkPlaylist(url)`, который выставляет `setSearchSource(src)` и запускает `search(trimmed)`. Однако `window.currentTab` остаётся равен `3`, `SubScreen` не открывается, а `searchTextInput.text` на вкладке 1 остаётся пустым `""`, из-за чего даже при ручном переключении на вкладку 1 список результатов скрыт условием `visible: searchTextInput.text.trim() !== ""` (`Main.qml:1284`).
- **Последствие:** Импорт сетевого плейлиста по ссылке на Android показывает тост `"Импорт: <url>"`, но загруженные треки нигде не отображаются пользователю.
- **Минимальный точечный фикс:** В `Main.qml:4072-4075` после определения `searchSource` переводить UI на вкладку поиска с заполнением поля ввода через `window.activateSearchTab(url)` (либо открывать `SubScreen` с загруженными треками).

#### [H-16] Неполный выход из аккаунта на Android (`logout`) и срыв входа через WebView (`AuthWebViewSheet.qml`)
- **Серьёзность:** `High`
- **Точное место:** `src/ui/android/AndroidPlayerBridge.cpp:1700-1740, 3229-3254` (`logout`, `refreshAllSourceAuth`, `getWebViewCookies`) и `src/ui/android/qml/AuthWebViewSheet.qml:132-169` (`sniperTimer`).
- **Доказательство (call-path):**
  1. `AndroidPlayerBridge::logout(service)` не очищает таблицы `Tracks` и `SourceSessions` в SQLite, не инвалидирует `m_sourceCache`, не останавливает играющий трек этого сервиса, безусловно сбрасывает `m_isAuthorized = false` (даже при выходе из неактивного сервиса в Настройках, где `refreshAllSourceAuth` на `:1723` не восстановит `true`) и при `m_activeTabIndex != 0` (`:1712`) не очищает `m_myTracks`/`m_trackModel`.
  2. Системный `android.webkit.CookieManager` при логауте не очищается (`removeAllCookies` отсутствует), поэтому при повторном открытии `AuthWebViewSheet` для смены аккаунта YouTube или SoundCloud таймер `sniperTimer` (350 мс) сразу считывает старые `SAPISID=` / `oauth_token=` и мгновенно закрывает шторку со старой сессией.
  3. При первичном чистом входе в YouTube `AuthWebViewSheet.qml:159` каждые 350 мс читает куки с `https://accounts.google.com` без проверки текущего домена `webView.url`, прерывая авторизацию сразу после логина в Google до редиректа и инициализации сессии на `music.youtube.com`.
- **Последствие:** Сохранение приватной медиатеки в UI после выхода из аккаунта, невозможность сменить аккаунт YouTube/SoundCloud на Android и срыв первичного входа в YouTube Music.
- **Минимальный точечный фикс:** В `AndroidPlayerBridge::logout` очищать `ClearTracksForSource`, `ClearSourceSession`, `m_sourceCache` (сервис и `"All"`), останавливать активный трек вышедшего сервиса, обновлять `m_isAuthorized` только для `m_currentSource` и вызывать через JNI `CookieManager.getInstance().removeAllCookies(null)`; в `AuthWebViewSheet.qml:153-169` проверять куки YouTube только когда `webView.url` начинается с `https://music.youtube.com`.

#### [H-17] Зависание `--cli` при выходе на Linux (`ConsoleController::Stop`) и сломанный `cmake --install` вне Windows
- **Серьёзность:** `High`
- **Точное место:** `src/ui/console/core/ConsoleController.cpp:194-223, 244-265` (`Stop`, `InputLoop`) и `CMakeLists.txt:432-451, 477-482`.
- **Доказательство (call-path):**
  1. После ввода `q` в `--cli` поток `InputLoop` ставит `ProcessInput` в очередь главного потока (`:260`) и немедленно возвращается в блокирующий `std::getline(std::cin, rawInput)` (`:248`). В `ConsoleController::Stop()` разблокировка консоли реализована только под `#ifdef _WIN32` (`WriteConsoleInputW`), поэтому на Linux (и при перенаправленном `stdin`) вызов `m_inputThread.join()` (`:221`) блокирует выход навсегда.
  2. В `CMakeLists.txt:432-451` `include(GNUInstallDirs)`, `CMAKE_INSTALL_BINDIR` и `install(TARGETS ${PROJECT_NAME} ...)` обёрнуты в `if(WIN32)`, а на строках `:477-482` вне `if(WIN32)` используется пустая некавыченная `${CMAKE_INSTALL_BINDIR}` — на Linux бинарник не устанавливается, `OPTIONAL` трактуется как имя папки назначения, а `install(DIRECTORY .../covers DESTINATION ${CMAKE_INSTALL_BINDIR})` падает с ошибкой CMake при наличии папки `covers/`.
- **Последствие:** Вечное зависание процесса при выходе из `--cli` на Linux и отказ `cmake --install` на Linux.
- **Минимальный точечный фикс:** На POSIX в `ConsoleController::InputLoop` мультиплексировать `STDIN_FILENO` с `pipe`/`eventfd` завершения через `poll()` перед вызовом `std::getline`; в `CMakeLists.txt` вынести `include(GNUInstallDirs)` и `install(TARGETS ...)` за пределы `if(WIN32)` и заключить `"${CMAKE_INSTALL_BINDIR}"` в кавычки.

#### [H-18] Системные нарушения обязательных правил `AGENTS.md`: блокирующий 7-секундный таск с сырым `this` в `QThreadPool`, эмодзи в активном коде, анимации геометрии QML, touch targets < 48 px, контраст WCAG < 4.5:1 и обход токенов темы
- **Серьёзность:** `High`
- **Точное место:** `src/ui/android/AndroidPlayerBridge.cpp:2230-2315` (`startShazamRecognition`); `src/ui/console/commands/SystemCommands.cpp:180`; `src/ui/tui/components/HelpModalComponent.cpp:173`; `src/ui/android/qml/Main.qml:173, 1108-1126, 1400-1426, 2749-2751, 3321-3409`; `SubScreen.qml:12-14, 42-50`; `NowPlayingSheet.qml:16, 32, 35, 62, 556, 562, 565`; `QueueSheet.qml:17-26, 49, 58`; `TrackActionSheet.qml:33-39, 48, 51`; `SortSheet.qml:19-25, 34, 37`; `EqualizerSheet.qml:17-22, 45, 48`; `TrackDelegate.qml:12, 38, 86, 121-154`; `AuthDialog.qml:75-79, 222`; `OnboardingScreen.qml:11-15, 221`; `ColorPickerSheet.qml:247-392, 434`.
- **Доказательство (call-path):**
  1. `AndroidPlayerBridge::startShazamRecognition` (`:2230`, ветка `#if !defined(Q_OS_ANDROID)`) запускает в `QThreadPool` блокирующую 7-секундную запись с захватом сырого `[this]` при таймауте ожидания `waitForDone(2000)` в `~ApplicationCore()` (`ApplicationCore.cpp:49`).
  2. В активном C++ UI остались символы эмодзи: `U+1F3A4` (`\xF0\x9F\x8E\xA4`) в `SystemCommands.cpp:180` (`shazam mic`) и `U+1F6C8` (`\xF0\x9F\x9B\x88`) в `HelpModalComponent.cpp:173`.
  3. В QML анимируются геометрические свойства вместо GPU-композитных `opacity`/`scale`/`Translate`: `Behavior on width` (`Main.qml:2749`), `Behavior on x` (`SubScreen.qml:12`), `NumberAnimation { property: "y" }` во всех 5 шторках (`NowPlayingSheet`, `QueueSheet`, `TrackActionSheet`, `SortSheet`, `EqualizerSheet`), плюс бесконечная пульсация `1500` мс (`Main.qml:1400-1426`).
  4. Интерактивные зоны касания меньше обязательных `48x48` px: `Main.qml:1108-1126` (`24x24`), кнопки мини-плеера `Main.qml:3321-3409` (`32x32`, `36x36`), кнопки действий `TrackDelegate.qml:121-154` (`38x44`), слайдеры `ColorPickerSheet.qml:247-392` (высота `18` px).
  5. Контрастность ниже WCAG 2.2 `4.5:1` и обход `window.col*`: `colTextSubdued` `#5C5C66` (`Main.qml:173`) даёт `3.01:1` на `#09090C` и `2.72:1` на `#16161D`; белый текст `#FFFFFF` на кнопках брендов в `AuthDialog.qml` / `OnboardingScreen.qml` даёт `2.59:1..3.64:1`, а на кнопке «Применить» в `ColorPickerSheet.qml:434` при `V=1, S>=0.7` падает до `1.07:1`; шторки и `TrackDelegate` хардкодят `#09090C`/`#16161D`/`#47B881` вместо `window.col*`, игнорируя пользовательскую тему.
- **Последствие:** Риск UAF при закрытии во время записи Shazam, релейауты и просадки FPS при анимациях шторок на мобильных GPU, частые промахи по мелким кнопкам, низкая читаемость вторичного текста и игнорирование кастомной цветовой темы во всплывающих экранах.
- **Минимальный точечный фикс:** Использовать `QPointer<AndroidPlayerBridge>` в `startShazamRecognition`; заменить оба эмодзи в C++ на текстовые метки; перевести шторки и `SubScreen` на `transform: Translate`, а индикатор памяти на `scale`; расширить `MouseArea` контролов до `>= 48x48`; поднять `colTextSubdued` до `#8A8A96`, вычислять цвет текста кнопок по относительной яркости WCAG и заменить хардкод `#09090C`/`#16161D`/`#47B881` на `window.col*`.

---

### Уровень Medium

#### [M-1] Залипание `PlaylistManager::IsLibraryQueue() == false` после воспроизведения из поиска/волны/shuffle и смены источника
- **Серьёзность:** `Medium`
- **Точное место:** `src/core/playlist/PlaylistManager.cpp:422-438` (`Clear`, `ClearKeepActive`), `src/core/ApplicationCore.cpp:232-272, 308-353` (`WireConnections`, `OnAudioFetched`, `OnFinishedFetching`), `src/services/session/PlaybackSessionService.cpp:38`.
- **Доказательство (call-path):** Запуск трека из поиска, рекомендаций, волны или `shuffleTracks` (`AndroidPlayerBridge.cpp:1026, 2537, 2827, 2904, 3034, 3121`) выставляет `m_playlist.SetIsLibraryQueue(false)`. При последующем переключении источника ни `Clear()`/`ClearKeepActive()`, ни обработчики `SourceChanged`/`ProviderReady` в `ApplicationCore` не возвращают `SetIsLibraryQueue(true)`, из-за чего `OnAudioFetched` (`:310`) перестаёт догружать треки в живую очередь медиатеки, а `OnFinishedFetching` (`:342`) и `SaveSessionState` (`PlaybackSessionService.cpp:38`) перестают сохранять очередь и позицию сессии.
- **Последствие:** Отказ сохранения позиции воспроизведения между сессиями и отсутствие обновления очереди медиатеки после любого запуска трека из поиска или волны.
- **Минимальный точечный фикс:** Сбрасывать `m_isLibraryQueue = true` в `PlaylistManager::Clear()` и явно вызывать `m_playlist->SetIsLibraryQueue(true)` в обработчике `SourceRouter::ProviderReady` (`ApplicationCore.cpp:261`).

#### [M-2] Преждевременный запуск `HandleTrackNearEnd()` на `0:00` старта трека, протухание `m_cachedNextUrl`, попадание HTTP-ошибок в `m_preloadedAudioChunk` и неполная отмена `CancelProviderFetch()`
- **Серьёзность:** `Medium`
- **Точное место:** `src/core/audio/playback/PlaybackController.cpp:102-106, 163-247, 260-303, 360, 389, 422-431, 444, 527` (`CancelProviderFetch`, `StartPreload`, `HandleTrackNearEnd`, `AttemptPlay`, `ExecuteAttemptPlay`).
- **Доказательство (call-path):** `HandleTrackNearEnd()` вызывается синхронно на `0:00` старта каждого трека (`:360, 389, 444, 527`), конкурируя за сеть и экстрактор с текущим пребуферингом и блокируя обновление протухшего после долгой паузы `m_cachedNextUrl` за 10 с до конца трека из-за раннего `return` на `:264`. В `StartPreload` слот `readyRead` (`:200-230`) не проверяет HTTP-статус `200`/`206` и записывает HTML/JSON-ответы ошибок в `m_preloadedAudioChunk`, которые затем на `:426-430` пушатся в декодер со сдвигом `Range: bytes=<chunkSize>-`; кроме того, `CancelProviderFetch()` (`:102-106`) отменяет запрос только у `m_currentProvider`, игнорируя провайдера из `m_providerResolver`.
- **Последствие:** Лишняя задержка старта текущего трека на медленной сети, ошибка перехода на следующий трек после длительной паузы и порча начала трека при HTTP-ошибке пребуферизации.
- **Минимальный точечный фикс:** Убрать вызовы `HandleTrackNearEnd()` из точек старта трека (`:360, 389, 444, 527`), оставив предзагрузку сигналу `OnTrackNearEnd` (`-10` с); в `StartPreload` проверять HTTP-код `200`/`206` и очищать `m_preloadedAudioChunk`/`m_cachedNextUrl` при любой ошибке; сохранять `m_activeFetchProvider` для адресной отмены в `CancelProviderFetch()`.

#### [M-3] Отсутствие пропуска начальных байт (`m_bytesToSkip`) при откате сервера к HTTP `200 OK` во время `NetworkStreamer::SeekTo` для `DirectHttp`
- **Серьёзность:** `Medium`
- **Точное место:** `src/services/network/NetworkStreamer.cpp:144, 350-388, 674-700` (`AbortInFlightChunks`, `OnReadyRead`, `SeekTo`).
- **Доказательство (call-path):** В отличие от `StartDownloadWithOffset` (`:65`), метод `SeekTo` для `DirectHttp` (`:674-700`) после `AbortInFlightChunks()` оставляет `m_bytesToSkip = 0`, а проверка `statusCode == 206` в `OnReadyRead` (`:350`) обёрнута в `m_totalFileSize == 0` и при перемотке не выполняется. Если сервер игнорирует `Range` и отвечает `200 OK` с начала файла, байты с `0:00` подаются в декодер при уже сдвинутом на `targetSeconds` счётчике `m_playbackFrameCount`.
- **Последствие:** На серверах без поддержки `Range` перемотка перезапускает звук с начала песни при сдвинутом таймере позиции и обрывает трек раньше конца.
- **Минимальный точечный фикс:** В `NetworkStreamer::SeekTo` (`:684`) выставлять `m_bytesToSkip = targetByte` и флаг проверки первого ответа, сбрасывая `m_bytesToSkip = 0` в `OnReadyRead` только при подтверждённом статусе `206 Partial Content`.

#### [M-4] Дефекты `CoverCacheService`, обход кэша обложек в шторке очереди (`upNextTracks`) и рассинхрон фильтров/диапазонов настроек QML и C++
- **Серьёзность:** `Medium`
- **Точное место:** `src/services/cache/CoverCacheService.cpp:69-90, 113-151, 167-169`, `src/ui/android/AndroidPlayerBridge.cpp:1927-1936, 2035-2036, 2176-2181, 2656`, `src/ui/android/qml/Main.qml:90, 1590-1630, 2553-2562, 2841-2851, 3018-3028`.
- **Доказательство (call-path):**
  1. `CoverCacheService::GetCoverUrl` (`:70-75`) возвращает путь из `m_verifiedLocalUrls` без проверки `QFile::exists(localPath)` после LRU-удаления старых файлов в `EnforceCacheLimit` (`:132`), а при ошибке сети/декодирования (`:117-148`) никогда не удаляет `dedupeKey` из `m_activeAndPendingUrls`, блокируя повторную загрузку обложки до перезапуска.
  2. `AndroidPlayerBridge::upNextTracks()` (`:2656`) отдаёт в `QueueSheet` сырой удалённый full-res URL `t.GetDisplayCoverUrl(true)` в обход `CoverCacheService::Instance().GetCoverUrl(..., true)`.
  3. Диапазоны и фильтры UI расходятся с C++: чипы `window.libraryFilter` (`Main.qml:1590-1618`) не подключены к `playlistListView` (`:1623`); слайдер кроссфейда допускает `1..12` с (`Main.qml:2556`) при `std::clamp(seconds, 0, 10)` в `setCrossfadeDuration` (`:1928`); лимит обложек задан `20..200` МБ в QML (`:2845`), `10..3072` МБ в `setCoversCacheLimitMb` (`:2177`, который пишет его в чужой ключ HTTP-кэша `SetDiskCacheSizeMb`) и `10..2000` МБ в `CoverCacheService::SetMaxCacheMb` (`:168`).
- **Последствие:** Пропавшие обложки после LRU-очистки или временного сбоя сети, повторное скачивание до 50 полноразмерных обложек при открытии очереди, неработающие чипы фильтрации медиатеки и искажение настроек кроссфейда/кэша.
- **Минимальный точечный фикс:** Проверять `QFile::exists(localPath)` при попадании в `m_verifiedLocalUrls` и удалять `dedupeKey` из `m_activeAndPendingUrls` при ошибке; обернуть `coverUrl` в `upNextTracks()` через `CoverCacheService::Instance().GetCoverUrl(..., true)`; выровнять границы слайдеров QML/C++, выделить отдельный ключ `Cache/CoversMaxMb` и подключить `window.libraryFilter` к модели списка.

#### [M-5] Расхождение подписи `sig` на символе `+` в `VkClient`, отсутствие проверки сетевой ошибки и сброс шага капчи в `VkAuthService`, двойная синхронизация `AuthSuccess` в `TuiController`
- **Серьёзность:** `Medium`
- **Точное место:** `src/core/api/vk/VkClient.cpp:48-85`, `src/core/api/vk/VkAuthService.cpp:153-228, 257-264, 336-386, 425, 478`, `src/ui/tui/TuiController.cpp:242-260`.
- **Доказательство (call-path):**
  1. `VkClient::CalculateSig` хеширует сырой `+`, а `BuildSignedPostRequest` (`:83`) отправляет `application/x-www-form-urlencoded` тело через `query.query(QUrl::FullyEncoded).toUtf8()` без `.replace("+", "%2B")` — сервер VK декодирует `+` как пробел и отклоняет запрос с ошибкой подписи `sig`.
  2. `VkAuthService::ValidateAccount` (`:153`) и `RequestToken` (`:336`) не проверяют `reply->error() != QNetworkReply::NoError` (при отсутствии сети `ValidateAccount` эмитит ложный `PasswordRequired("")` на `:224`), а `SubmitCaptcha` (`:263`) всегда перезапускает `ValidateAccount()`, даже если капча пришла на шаге `RequestToken()` (`:354`).
  3. При логине в TUI сигнал `VkAuthService::AuthSuccess` обрабатывается одновременно в `SourceRouter.cpp:36-56` и `TuiController.cpp:242-260`, запуская два параллельных цикла `FetchAllUserAudio(0, 200)` (причём `:253` перезаписывает `vk->SetSecret(secret)` без проверки `!secret.empty()`).
- **Последствие:** Отказ поиска в VK по запросам со знаком `+` (например, `"C++"`), ложный запрос пароля без интернета, сбой ввода капчи на шаге `/oauth/token` и двойная конкурентная синхронизация библиотеки VK в TUI.
- **Минимальный точечный фикс:** Добавить `outBody.replace("+", "%2B")` в `VkClient.cpp:83` (и `VkAuthService.cpp:425, 478`), проверять `reply->error()` в `ValidateAccount`/`RequestToken`, сохранять шаг возврата капчи и оставить в `TuiController.cpp:242-260` только закрытие модалки и обновление UI.

#### [M-6] Кэширование невалидного `m_userId = "0"` в `YandexClient::EnsureUserId`, потеря сигнала `TokenExpired()` при HTTP 401 с JSON-телом и протухание `SoundCloud/ClientId`
- **Серьёзность:** `Medium`
- **Точное место:** `src/core/api/yandex/YandexClient.cpp:19-28, 63-75`, `src/core/api/BaseApiProvider.cpp:40-45`, `src/core/api/soundcloud/SoundCloudClient.cpp:22-36, 330-347, 371-376`.
- **Доказательство (call-path):**
  1. При ответе `/account/status` без поля `account.uid` (невалидный/ограниченный токен) ветка `else` в `YandexClient::EnsureUserId` (`:70`) записывает `m_userId = std::to_string(uidVal.toInt())` -> `"0"`, сохраняя `"0"` в Keychain через `emit UserIdFetched("0")` и вызывая `callback(true)`.
  2. В `BaseApiProvider::SendJsonRequest` (`:40-45`) сигнал `TokenExpired()` эмитится только при `json.isNull()`, а `YandexClient::HandleApiError` и `SoundCloudClient::HandleApiError` (при непустом `m_accessToken`) игнорируют `httpStatusCode == 401`: при ротации веб-`client_id` на стороне SoundCloud авторизованный клиент не сбрасывает протухший `SoundCloud/ClientId` из `config.ini`, а `RequestCdnUrl` (`:330-347`) не инвалидирует `m_trackTranscodings[trackId]` при ошибке.
- **Последствие:** Запросы к `/users/0/...` при неполном ответе статуса Яндекса, отсутствие реакции на истечение токена Yandex и вечные ошибки 401 у авторизованных пользователей SoundCloud после ротации `client_id`.
- **Минимальный точечный фикс:** В `YandexClient::EnsureUserId` отклонять пустой или равный `"0"` `uid`; эмитить `TokenExpired()` при `httpStatusCode == 401` в `YandexClient::HandleApiError`; в `SoundCloudClient` при первом 401 переобновлять `m_clientId` даже при наличии `m_accessToken` и очищать `m_trackTranscodings[trackId]` при отказе `RequestCdnUrl`.

#### [M-7] Неотменяемые сетевые запросы (`m_currentReply`) и дамп ~100 КБ JSON в лог в `YouTubeExtractor`, отсутствие пагинации `YouTubeClient::SearchAudio` и пропуск страниц в `UnifiedSearchAggregator`
- **Серьёзность:** `Medium`
- **Точное место:** `src/core/api/youtube/YouTubeExtractor.cpp:21-29, 84, 127, 188, 262, 275, 327, 460, 808-824`, `src/core/api/youtube/YouTubeClient.cpp:431-486`, `src/core/auth/router/UnifiedSearchAggregator.cpp:31-78`.
- **Доказательство (call-path):**
  1. Ни один из 5 вызовов `m_manager->get/post` в `YouTubeExtractor` не присваивает `m_currentReply`, поэтому при быстром перелистывании треков `cancelExtraction()` не обрывает скачивание `base.js` (~3 МБ) и `/player`, а устаревшие ответы всё равно запускают фоновый JS/regex-разбор в `QThreadPool` (`:460`, хотя финальный `callback` отсекается по `m_currentExtractionGen`). Дополнительно `sendWebRequest` (`:275`) дампит весь JSON `/player` (50–150 КБ) в `Logger::Log(INFO)`, а `transformNToken` (`:808-819`) считает `{`/`}` без пропуска строковых литералов JS.
  2. `YouTubeClient::SearchAudio` (`:433-434`) игнорирует `offset` (`Q_UNUSED`), возвращая первую страницу повторно при infinite scroll, а `UnifiedSearchAggregator::Search("All")` (`:48`) передаёт суммарный `offset` слитого списка (например, `100`) в каждый из 4 провайдеров, пропуская результаты `25..99` у VK, Yandex и SoundCloud.
- **Последствие:** Задержка старта YouTube-треков при быстром переключении, раздувание логов, дубликаты выдачи YouTube и потеря ~75% результатов других сервисов на второй и последующих страницах поиска `"All"`.
- **Минимальный точечный фикс:** Присваивать `m_currentReply` во всех запросах `YouTubeExtractor` и проверять `gen == m_currentExtractionGen` перед `parsePlayerResponse`/`QThreadPool`, убрать тело ответа из лога `:275`; хранить `continuation`-токен последнего поиска в `YouTubeClient` и передавать `offset / numSources` в `UnifiedSearchAggregator`.

#### [M-8] Гонка холодного старта при асинхронном чтении токенов из `qt6keychain` в `SourceRouter::FetchWaveTracks` и `FetchPersonalMixes`
- **Серьёзность:** `Medium`
- **Точное место:** `src/core/auth/router/SourceRouter.cpp:900-1018, 1061-1090, 1127-1156` (`EnsureAllProvidersInitialized`, `FetchWaveTracks`, `FetchPersonalMixes`).
- **Доказательство (call-path):** `EnsureAllProvidersInitialized()` запускает асинхронные цепочки `QKeychain::ReadPasswordJob` (`token -> secret -> userId`), но `FetchWaveTracks` (`:1082`) и `FetchPersonalMixes` (`:1148`) сразу же синхронно проверяют `!p->GetAccessToken().empty()`. При запросе миксов и рекомендаций сразу на холодном старте приложения провайдеры, чьи задачи Keychain ещё не завершились, пропускаются в `activeProvs`.
- **Последствие:** На холодном запуске блок персональных миксов и рекомендаций в режиме `"All"` может отобразить только не требующий токена SoundCloud, пропустив авторизованные VK, Yandex и YouTube до ручного обновления.
- **Минимальный точечный фикс:** Отслеживать завершение первичной загрузки ключей в `EnsureAllProvidersInitialized` и откладывать выполнение `FetchWaveTracks` / `FetchPersonalMixes` в очередь колбэков до готовности `OAuthManager`.

#### [M-9] Удаление индекса `PlaylistTracks(track_id)` (`N+1` full-scan при поиске в TUI) и отсутствие фильтра по `source` в `PlaylistTracks` / `SetTrackIsLibrary` / `UpdateTrackLyrics`
- **Серьёзность:** `Medium`
- **Точное место:** `src/services/database/DatabaseManager.cpp:216-223`, `src/services/database/repositories/TrackRepository.cpp:62, 162, 176, 180`, `src/services/database/repositories/PlaylistRepository.cpp:124, 159`, `src/ui/tui/services/TuiTrackService.cpp:64-66`.
- **Доказательство (call-path):** `DatabaseManager::CreateTables` (`:223`) выполняет `DROP INDEX IF EXISTS idx_playlist_tracks_lookup`, оставляя `PlaylistTracks` без индекса по `track_id`, тогда как `TuiTrackService::GetTrackPlaylistMap` (`:64-66`) на каждый поисковый запрос выполняет 50 отдельных `SELECT DISTINCT playlist_id FROM PlaylistTracks WHERE track_id = :tid` на главном потоке. Кроме того, при ключе `UNIQUE(source, external_id)` в `Tracks` запросы `SetTrackIsLibrary`, `UpdateTrackLyrics` и `JOIN` в `PlaylistTracks` связывают записи только по `external_id` без `source`.
- **Последствие:** Лишние `O(N * M)` полных сканирований `PlaylistTracks` на главном потоке при каждом поиске и риск коллизий одинаковых числовых `external_id` между разными сервисами.
- **Минимальный точечный фикс:** Заменить `DROP INDEX` в `DatabaseManager.cpp:223` на `CREATE INDEX IF NOT EXISTS idx_playlist_tracks_track_id ON PlaylistTracks(track_id)` и добавить фильтр `AND source = :source` в `SetTrackIsLibrary` и `UpdateTrackLyrics`.

#### [M-10] Игнорирование `cppForceVisible` в `auth.qml`, снос общего `Default/Local Storage` в `WebViewCookieReader::ClearServiceCache` и UB `std::tolower(char)` на UTF-8 строках
- **Серьёзность:** `Medium`
- **Точное место:** `src/core/auth/auth.qml:13`, `src/core/auth/router/SourceRouter.cpp:290-346, 771-783, 791`, `src/core/ApplicationCore.cpp:363`, `src/ui/tui/TuiController.cpp:726`, `src/core/auth/oauth/WebViewCookieReader.cpp:368-389, 424-428`.
- **Доказательство (call-path):**
  1. `auth.qml:13` хардкодит `visible: true` вместо переданного `cppForceVisible` (`SourceRouter.cpp:314`), показывая окно 900x700 даже при тихом фоновом рефреше, а `visibleChanged` (`:332`) игнорирует закрытие окна при `!forceVisible`.
  2. `SourceRouter::Logout` (`:772, 782`) вызывает отложенный `m_authEngine->deleteLater()` и сразу синхронно открывает живую БД `Default/Network/Cookies` без `busy_timeout`, а при выходе из одного только SoundCloud (`WebViewCookieReader.cpp:424`) рекурсивно удаляет общие папки `Default/Local Storage`, `Session Storage` и `Service Worker` всех сервисов.
  3. В `SourceRouter.cpp:791`, `ApplicationCore.cpp:363` и особенно в `TuiController.cpp:726` (на локализованных русских строках ошибок Qt `QNetworkReply::errorString()`) вызывается `std::tolower(c)` от знакового `char` без `static_cast<unsigned char>(c)` — C++ UB и падение по `assert` в MSVC Debug CRT на любом UTF-8 байте `< 0`.
- **Последствие:** Всплытие окна браузера при тихом рефреше, сброс `Local Storage` всех сервисов при выходе из SoundCloud и падение Debug-сборки на Windows при сетевой ошибке поиска в TUI.
- **Минимальный точечный фикс:** В `auth.qml:13` поставить `visible: cppForceVisible`; обернуть аргумент `std::tolower` в `static_cast<unsigned char>(c)` во всех трёх файлах; в `ClearServiceCache` задать `QSQLITE_BUSY_TIMEOUT=3000` и удалять общий `Local Storage` только при `svc == "all"`.

#### [M-11] Ложная подсветка чужого трека как играющего в `UpdateCurrentTrack`, рассинхрон очереди после `sortTracks` и гонки поколений общего `m_trackModel` / поиска
- **Серьёзность:** `Medium`
- **Точное место:** `src/ui/android/AndroidPlayerBridge.cpp:629-640, 804-855, 891, 1018-1031, 2522-2530, 2545-2615, 3073-3112, 3283-3334`, `src/ui/android/TrackListModel.cpp:175-205`, `src/ui/android/qml/Main.qml:3746`, `src/ui/tui/TuiController.cpp:686-768`.
- **Доказательство (call-path):**
  1. `UpdateCurrentTrack` (`:629-632`) вызывает `m_trackModel.SetPlayingIndex(currentIdx)` по индексу из `PlaylistManager` без проверки совпадения `id` трека (и не сбрасывает индекс в `-1` при отсутствии трека в списке), подсвечивая чужую строку при воспроизведении Волны/Рекомендаций; `TrackListModel::Sort` (`:195`) сбрасывает `m_playingIndex = -1`, а `playTrackAtIndex` (`:1019-1024`) пропускает обновление очереди, если выбранный после сортировки трек остался на старой позиции.
  2. Методы `openFavoritesForSource`, `openRecommendedMix`, `openAlbum` и Offline-ветка `search()` не инкрементируют `m_currentSearchGen` (а первые три не сбрасывают `m_canLoadMore = false`), поэтому запоздавший ответ онлайн-поиска перезаписывает открытый `SubScreen`, а возврат на вкладку «Поиск» при скролле дописывает 2-ю страницу старого поиска в конец списка Избранного. Смена сервиса поиска в `Main.qml:3746` не перезапускает `player.search(...)`, а в `TuiController` отсутствует generation-счётчик поиска.
- **Последствие:** Неверная индикация играющего трека, старый порядок `Next/Prev` после сортировки и перемешивание поисковой выдачи с треками миксов/избранного при быстрой навигации.
- **Минимальный точечный фикс:** Искать активный трек в `m_trackModel` строго по `id` + `source` (иначе `-1`) и хранить ревизию сортировки модели; инкрементировать `m_currentSearchGen` и сбрасывать `m_canLoadMore = false` при каждом переключении содержимого `m_trackModel`; перезапускать поиск при смене `searchSource` в `Main.qml:3746` и добавить `m_searchGen` в `TuiController`.

#### [M-12] Захардкоженный путь `C:/others/Codes/audio player/ftxui.cfg` в `TuiThemeConfig`, перезапись `OnSettingsChanged` в `TuiController`, игнорирование команды `vis` и создание `QSettings` 60 раз/сек в `--cli`
- **Серьёзность:** `Medium`
- **Точное место:** `src/ui/tui/TuiThemeConfig.cpp:206, 214, 221-222, 233-235, 442, 562`, `src/ui/tui/components/HelpModalComponent.cpp:86`, `src/ui/tui/TuiController.cpp:203-208, 576-584`, `src/ui/tui/modals/settings/PlaybackSettingsTab.cpp:70-100`, `src/ui/console/view/ConsoleRenderer.cpp:22-28`, `src/ui/console/core/ConsoleController.cpp:452`.
- **Доказательство (call-path):**
  1. `TuiThemeConfig` в 4 методах обращается к захардкоженному абсолютному пути ПК разработчика `"C:/others/Codes/audio player/ftxui.cfg"`, а справка `HelpModalComponent.cpp:86` для `ftxui.cfg` выводит путь к `ultimate.ini` (`GetUltimateConfigPath()`).
  2. `TuiController::WireCallbacks()` (`:576-584`) перезаписывает `m_settingsModal->OnSettingsChanged`, назначенный в `SetupComponents()` (`:203-208`), теряя `SetAutoScroll`, а `PlaybackSettingsTab::ChangeValue` пишет `crossfade`, `repeat` и `shuffle` только в `config.ini`, не применяя их к живым `m_audio`, `m_playbackCtrl` и `m_playlist`.
  3. В `--cli` `ConsoleRenderer::Render()` (`:27`) игнорирует флаг `m_showVisualizer` от команды `vis`, а таймер `ConsoleController::OnUiTick()` (`:452`, 60 Гц) на каждом кадре создаёт неиспользуемый объект `QSettings`.
- **Последствие:** Утечка локального пути разработчика и неверная справка путей в TUI, неприменение настроек плеера до перезапуска в TUI, неработающая команда `vis` и лишние обращения к `QSettings` 60 раз в секунду в CLI.
- **Минимальный точечный фикс:** Заменить хардкод `ftxui.cfg` единым методом `PathManager`; объединить оба колбэка `OnSettingsChanged` в `TuiController::WireCallbacks` с применением настроек к `m_audio`/`m_playlist`; пробросить `m_showVisualizer` в `UltimateRenderer::Render` и удалить неиспользуемый `QSettings` из `ConsoleController.cpp:452`.

---

## 3. Приоритетный план исправлений (Топ-10 по соотношению польза/риск)

1. **Единый порядок блокировок и защита SPSC `RingBuffer` + буферов `MiniaudioEngine` (`[C-1]`, `[C-2]`, `[H-6]`):** зафиксировать порядок `m_decoderMutex -> m_networkMutex -> m_audioMutex` и предварительный инкремент `m_seekGeneration` в `SetPositionSeconds` и `PlayStream`, перевести чтение размеров буферов и параметров на атомики и заменить `"config.ini"` на `PathManager::GetConfigPath()` в EQ — устраняет гонки аудиоядра, мусорный звук после перемотки и потерю настроек EQ на Android при минимальном объёме правок.
2. **Проверки границ в fMP4-демуксере и удаление внешних `DetermineStreamType` (`[C-3]`, `[H-5]`):** добавить проверку `totalBoxSize >= headerSize`, лимит `sampleCount` по `subSize` и корректные сдвиги дескрипторов `0x03`/`0x04` в `MpegTsDemuxer.cpp`, убрав дублирующие вызовы `DetermineStreamType` из `DecodeLoop` — закрывает SIGSEGV/вечный цикл на fMP4 и тишину на MP3 с ID3v2 `APIC`.
3. **Устранение межпоточных гонок в Android Bridge и `CoverCacheService` (`[C-6]`, `[C-7]`, `[C-11]`):** передавать снимок метаданных по значению в `updateMediaNotification` без захвата `this`, очищать `QHash`/`QSet` кэша обложек на главном потоке и обернуть `ACTION_DISMISS` в `MediaNotificationManager.java` в `try/catch` с `NotificationManagerCompat.from(context).cancel(1001)` — устраняет главные причины спорадических падений Android-приложения.
4. **Восстановление backpressure 2 МБ для `DirectHttp` и точного детектора EOF (`[H-4]`, `[H-2]`):** разделить паузу по байтам и по времени в `NetworkStreamer` (обновляя `m_atomicNetworkBufferSize` в `DecodeMp3Payload`) и фиксировать EOF по флагу полного опустошения декодера вместо `totalSec - 5.0` — предотвращает выкачивание длинных потоков целиком в RAM и вечные зависания на превью и `Previous`.
5. **Изоляция потоков `m_tuiThread` и Qt/SQLite + фикс Stack UAR в `ly` (`[C-4]`, `[C-5]`):** маршалить запросы к `DatabaseManager` из TUI в главный поток через `Qt::QueuedConnection`, мутации UI-полей TUI — через `m_screen.Post`, а в `LyricsCommand::Execute` захватывать данные по значению — полностью устраняет падения десктопных режимов TUI и CLI.
6. **Исправление `SoundCloudClient`: 64-битные ID треков и отказ от бесконечного ретрая (`[H-7]`, `[H-8]`):** заменить `.toInt()` на `.toInteger()` для `id` и перевести ожидание `client_id` на конечную очередь колбэков — возвращает все современные релизы SoundCloud и разблокирует «Мою волну» / «Миксы» на Главной при недоступности `soundcloud.com`.
7. **Сохранность авторизации и фонового рефреша в `SourceRouter` и на Android (`[H-9]`, `[H-10]`, `[H-16]`):** сбрасывать `m_isAuthFlowActive = false` при завершении любого входа/выхода, не вызывать `ClearSavedToken` при сетевых ошибках без интернета, очищать БД/`CookieManager` в `AndroidPlayerBridge::logout` и проверять домен `music.youtube.com` в `AuthWebViewSheet.qml`.
8. **Целостность пользовательских плейлистов и синхронизация `activeTabIndex` на Android (`[H-12]`, `[H-14]`, `[H-15]`):** вызывать `SaveTracks` перед `AddTrackToPlaylist` (без затирания библиотечного `position`), добавить `t.is_library` в `LoadPlaylistTracks`, заменить `setActiveTab(0)` на `setActiveTabIndex(0)` с синхронизацией в `onCurrentTabChanged` и починить `importNetworkPlaylist`.
9. **Безопасное скачивание в `.part` и защита границы Shazam FFI (`[H-11]`, `[H-13]`):** вести загрузку `TrackDownloader` во временный `.part`-файл с фоновым `InjectID3v2`, добавить `std::panic::catch_unwind` в `shazam_ffi/src/lib.rs` и перевести `AudioCaptureService` на `mciSendStringW`.
10. **Вынос I/O из `DataCallback`, потокобезопасное закрытие логгера и совместимость с Linux (`[H-1]`, `[C-8]`, `[C-9]`, `[C-10]`, `[H-17]`):** убрать `Logger::Log` и `StopFadeOut` из real-time аудиоколбэка, закрывать `logFile` под `s_mutex`, убрать `QFileDialog` под `QGuiApplication`, защитить выход из `--cli`/`--cli-light` и исправить `install()` в `CMakeLists.txt`.

---

## 4. Отклонено при перепроверке

- **`audio-reviewer` (`C-4`) — `PlaylistManager::{GetCurrentAbsoluteIndex,Next,Previous}` (`src/core/playlist/PlaylistManager.cpp:95-98, 159-234, 286-318, 440-448`):** заявленный краш по пустому `m_playQueue` при непустом `m_tracks` недостижим в живом коде, так как единственный вызов `removeQueueTrack` из `QueueSheet.qml:340` использует модель `upNextTracks()` (`:2640-2658`), отдающую индексы строго `i >= currentIdx + 1 >= 1` и пустой список сразу после `clearUpNextQueue()`.
- **`audio-reviewer` (`C-1`, подпункт) — `MiniaudioEngine::PrepareCrossfade` (`src/core/audio/miniaudio/MiniaudioEngine.cpp:1017-1020`):** метод не имеет ни одного вызова во всей кодовой базе (мёртвый код), поэтому гонка на `RingBuffer` воспроизводится только через живые `SetPositionSeconds` и `PlayStream`.
- **`ui-bridge-reviewer` (`H-2`) — `Connections.onCurrentTitleChanged` (`src/ui/android/qml/Main.qml:3486`, `src/ui/android/AndroidPlayerBridge.h:37`):** ложное срабатывание (в том числе из `state.md` п. 6.3) — согласно спецификации Qt6 QML (`QQmlPropertyPrivate::findSignalByName`), для любого `Q_PROPERTY` с `NOTIFY` движок автоматически связывает обработчик `on<Property>Changed` с его `notifySignal()` независимо от имени C++-сигнала (`currentTrackChanged`).
- **`ui-bridge-reviewer` (`C-1`, подпункт) — `TuiController` -> `SearchScreen::SetSearchLoading` (`src/ui/tui/TuiController.cpp:689, 697`):** данные вызовы выполняются внутри `OnPerformSearch` на самом потоке `m_tuiThread`, поэтому межпоточной гонки на поле `m_isLoading` в этих строках нет.
- **`ui-bridge-reviewer` (`H-7`, подпункт) — `TuiThemeConfig::CreateDefaultConfigFile` (`src/ui/tui/TuiThemeConfig.cpp:233-241`):** утверждение о вызове `QDir().mkpath(...)` и создании папок `C:/others/Codes/audio player` на диске `C:` пользователей ложно — функция вызывает только `QFile::open(QIODevice::WriteOnly)` без `mkpath` и тихо возвращает `false` (серьёзность понижена до `Medium`).
- **`ui-bridge-reviewer` (`H-9`, подпункт 1) — захват `this` в `AndroidPlayerBridge::{fetchLyrics,downloadCurrentTrack,downloadTrack,saveToken,refreshAllSourceAuth,checkCurrentSourceAuth}` (`src/ui/android/AndroidPlayerBridge.cpp:392, 437, 461, 1617, 1721, 1835`):** все 6 колбэков выполняются исключительно на главном потоке Qt (`QNetworkReply` / `QKeychain::Job`) и не работают в `QThreadPool` после выхода из `QGuiApplication::exec()`.
- **`ui-bridge-reviewer` (`H-9`, подпункты 2–3) — эмодзи и `Behavior on width/height` в `ShazamDialog.qml` (`src/ui/android/qml/ShazamDialog.qml:34, 112-117, 130, 243`):** компонент нигде не инстанцируется и уже задокументирован в `state.md` п. 6.2 как неиспользуемый мёртвый файл.
- **`ui-bridge-reviewer` (`H-6`) — `AndroidPlayerBridge::{UpdateCurrentTrack,sortTracks}` (`src/ui/android/AndroidPlayerBridge.cpp:629-640, 1018-1031, 2522-2530`):** серьёзность понижена с `High` до `Medium`, так как рассинхрон визуальной подсветки строки и порядка очереди в краевом случае после сортировки не вызывает потери данных, зависания или отказа воспроизведения.
- **`api-db-reviewer` (`H-5`) — `YandexClient::EnsureUserId` (`src/core/api/yandex/YandexClient.cpp:63-75`):** серьёзность понижена с `High` до `Medium`, поскольку валидный OAuth-токен Яндекса штатно возвращает числовой `account.uid`, а повторная авторизация на десктопе и Android явно вызывает `ClearSavedUserId("Yandex")`.
- **`api-db-reviewer` (`H-6`, подпункт) — сигналы `YouTubeExtractor::{extractionFinished,extractionFailed}` (`src/core/api/youtube/YouTubeExtractor.cpp:269, 282, 336, 477, 510`):** к этим сигналам не подключён ни один потребитель в проекте, а рабочий `callback` в `YouTubeClient` защищён проверкой `gen != m_currentExtractionGen` (серьёзность проблемы неотменённых ответов `m_currentReply` понижена до `Medium`).
- **`api-db-reviewer` (`H-9`, подпункт) — отсутствие `EnsureAllProvidersInitialized()` при поиске и лайках в середине сессии (`src/core/auth/router/SourceRouter.cpp:32-34, 1020-1052`):** опровергнуто для штатной работы после запуска, так как `ApplicationCore::Start()` (`src/core/ApplicationCore.cpp:154`) вызывает `EnsureAllProvidersInitialized()` сразу на старте (подтверждена только гонка холодного старта до ответа `QKeychain`, серьёзность понижена до `Medium`).
