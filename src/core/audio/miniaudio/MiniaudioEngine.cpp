#include "MiniaudioEngine.h"
#include "utils/logger/Logger.h"
#include "minimp3.h"
#include "utils/path/PathManager.h"

#include <QFile>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <chrono>
#include <QSettings>
#include <complex>
#include <cmath>
#include <numbers>

typedef std::complex<double> Complex;

static void ConfigureAacDecoder(HANDLE_AACDECODER dec) {
    if (!dec) return;
    aacDecoder_SetParam(dec, AAC_CONCEAL_METHOD, 0);
    // Отключаем встроенное занижение громкости FDK-AAC до -24 dBFS (TV DRC default = 96)
    // и внутренний лимитер декодера для сохранения полного динамического диапазона (0 dBFS, как в VK)
    aacDecoder_SetParam(dec, AAC_DRC_REFERENCE_LEVEL, -1);
    aacDecoder_SetParam(dec, AAC_DRC_ATTENUATION_FACTOR, 0);
    aacDecoder_SetParam(dec, AAC_DRC_BOOST_FACTOR, 0);
    aacDecoder_SetParam(dec, AAC_PCM_LIMITER_ENABLE, 0);
}


MiniaudioEngine::MiniaudioEngine() : m_demuxer([this](const uint8_t* payload, size_t size, AudioFormat format) {
    if (format == AudioFormat::AAC_ADTS) {
        DecodeAacPayload(payload, size);
    } else {
        if (payload && size > 0) {
            std::lock_guard<std::mutex> decLock(m_decoderMutex);
            m_mp3Buffer.insert(m_mp3Buffer.end(), payload, payload + size);
            size_t rem = (m_mp3Buffer.size() > m_mp3ReadOffset) ? (m_mp3Buffer.size() - m_mp3ReadOffset) : 0;
            m_atomicMp3RemainingBytes.store(rem, std::memory_order_release);
        }
    }
}) {
    m_isDeviceInitialized = false;
    m_isDecoderInitialized = false;
    m_isPlaying = false;
    m_volume.store(1.0f, std::memory_order_relaxed);
    m_mainBuffer.resize(16384, 0);
    m_fadeOutBuffer.resize(16384, 0);
    m_mixBuffer.resize(16384, 0.0f);

    m_fftComplexData.resize(FFT_SIZE);
    for (size_t i = 0; i < FFT_SIZE; ++i) {
        m_hannWindow[i] = 0.5 * (1.0 - std::cos(2.0 * std::numbers::pi * i / (FFT_SIZE - 1)));
    }

    m_isDecoding = true;
    m_decodeThread = std::thread(&MiniaudioEngine::DecodeLoop, this);
}

MiniaudioEngine::~MiniaudioEngine() {
    if (m_isDeviceInitialized) {
        ma_device_stop(&m_device);
    }
    m_isDecoding = false;
    m_decodeCv.notify_all();

    if (m_decodeThread.joinable()) {
        m_decodeThread.join();
    }
    if (m_isDeviceInitialized) {
        ma_device_uninit(&m_device);
        m_isDeviceInitialized = false;
    }
    StopFadeOut();
    m_decoder.reset();
    CleanupResampler();
    if (m_aacDecoder) {
        aacDecoder_Close(m_aacDecoder);
        m_aacDecoder = nullptr;
    }
    if (m_eqFiltersInitialized) {
        for (size_t b = 0; b < EQ_NUM_BANDS; ++b) {
            ma_peak2_uninit(&m_eqFilters[b], nullptr);
        }
        m_eqFiltersInitialized = false;
    }
    m_pcmBuffer.Clear();
}

float MiniaudioEngine::GetVolume() const { return m_volume.load(std::memory_order_relaxed); }

bool MiniaudioEngine::IsPlaying() const { return m_isPlaying; }

void MiniaudioEngine::SetPositionSeconds(double pos) {
    const int dur = m_currentDurationSec.load(std::memory_order_acquire);
    if (dur <= 0) return;
    if (pos < 0.0) pos = 0.0;
    if (pos > static_cast<double>(dur)) pos = static_cast<double>(dur);

    bool wasPlaying = m_isPlaying;
    if (wasPlaying && m_isDeviceInitialized) {
        m_isPlaying = false;
        ma_device_stop(&m_device);
    }

    // Инкрементируем поколение ДО захвата m_decoderMutex, чтобы DecodeLoop/DecodeAacPayload
    // не застревали в ожидании места в m_pcmBuffer.
    m_seekGeneration.fetch_add(1, std::memory_order_release);

    bool isLocalFile = false;
    {
        // Единый порядок блокировок: m_decoderMutex -> m_networkMutex -> m_audioMutex
        std::lock_guard<std::mutex> decLock(m_decoderMutex);
        std::lock_guard<std::mutex> netLock(m_networkMutex);
        std::lock_guard<std::mutex> lock(m_audioMutex);
        if (m_decoder) {
            isLocalFile = true;
            ma_uint64 targetFrame = static_cast<ma_uint64>(pos * static_cast<double>(SAMPLE_RATE));

            ma_uint64 seekFrame = (targetFrame > SAMPLE_RATE) ? (targetFrame - SAMPLE_RATE) : 0;
            ma_decoder_seek_to_pcm_frame(m_decoder.get(), seekFrame);

            ma_uint64 framesToRead = targetFrame - seekFrame;
            if (framesToRead > 0) {
                std::vector<int16_t> dumpBuf(framesToRead * 2);
                ma_uint64 framesReadTotal = 0;

                while (framesReadTotal < framesToRead) {
                    ma_uint64 toRead = framesToRead - framesReadTotal;
                    ma_uint64 read = 0;
                    ma_result result = ma_decoder_read_pcm_frames(m_decoder.get(),
                                                                  dumpBuf.data() + (framesReadTotal * 2),
                                                                  toRead, &read);
                    if (result != MA_SUCCESS || read == 0) {
                        break;
                    }
                    framesReadTotal += read;
                }
                m_playbackFrameCount = seekFrame + framesReadTotal;
            } else {
                m_playbackFrameCount = targetFrame;
            }

            m_nearEndTriggered = false;
            m_finishedTriggered = false;
            m_nearEndSignaled.store(false, std::memory_order_release);
            m_finishedSignaled.store(false, std::memory_order_release);
            StopFadeOut();
            double crossfadeSec = m_crossfadeDurationMs.load(std::memory_order_relaxed) / 1000.0;
            m_seekedNearEnd.store(pos >= static_cast<double>(dur) - crossfadeSec - 1.5, std::memory_order_release);
            std::memset(m_mainBuffer.data(), 0, m_mainBuffer.size() * sizeof(int16_t));
            Logger::Log(LogLevel::INFO, "Miniaudio: Exact seeked to " + std::to_string(m_playbackFrameCount.load() / static_cast<double>(SAMPLE_RATE)) + "s");
        } else {
            m_isNetworkFinished = false;
            m_isDecodeDrained.store(false, std::memory_order_release);
            m_isPrebuffering.store(true, std::memory_order_release);
            m_networkDiscardFrames = 0;
            m_playbackFrameCount = static_cast<ma_uint64>(pos * static_cast<double>(SAMPLE_RATE));
            m_nearEndTriggered = false;
            m_finishedTriggered = false;
            m_nearEndSignaled.store(false, std::memory_order_release);
            m_finishedSignaled.store(false, std::memory_order_release);
            StopFadeOut();
            double crossfadeSec = m_crossfadeDurationMs.load(std::memory_order_relaxed) / 1000.0;
            m_seekedNearEnd.store(pos >= static_cast<double>(dur) - crossfadeSec - 1.5, std::memory_order_release);
            std::memset(m_mainBuffer.data(), 0, m_mainBuffer.size() * sizeof(int16_t));

            m_aacBuffer.clear();
            m_mp3Buffer.clear();
            m_mp3ReadOffset = 0;
            m_atomicAacBufferSize.store(0, std::memory_order_release);
            m_atomicMp3RemainingBytes.store(0, std::memory_order_release);
            m_demuxerPreserveFormat.store(true, std::memory_order_release);
            m_demuxerResetRequested.store(true, std::memory_order_release);
            if (m_aacDecoder) {
                aacDecoder_Close(m_aacDecoder);
                m_aacDecoder = aacDecoder_Open(TT_MP4_ADTS, 1);
                ConfigureAacDecoder(m_aacDecoder);
            }
            mp3dec_init(&m_mp3Decoder);
            CleanupResampler();
            m_pcmBuffer.Clear();
        }
    }

    if (!isLocalFile) {
        m_decodeCv.notify_all();
        if (OnNetworkSeekRequested) {
            OnNetworkSeekRequested(pos);
        }
    }

    if (wasPlaying && m_isDeviceInitialized) {
        m_isPlaying = true;
        ma_device_start(&m_device);
    }
}

double MiniaudioEngine::GetPositionSeconds() const {
    return static_cast<double>(m_playbackFrameCount.load()) / static_cast<double>(SAMPLE_RATE);
}

double MiniaudioEngine::GetLengthSeconds() const {
    return static_cast<double>(m_currentDurationSec.load(std::memory_order_acquire));
}

std::vector<float> MiniaudioEngine::GetSpectrumData() {
    std::vector<float> result(128, 0.0f);
    
    if (!m_isPlaying) return result;

    {
        // 1. Блокируем доступ и копируем последние 256 сэмплов из кэша с применением предрассчитанного окна Хеннинга
        std::unique_lock<std::mutex> specLock(m_spectrumMutex, std::try_to_lock);
        if (!specLock.owns_lock()) return result; // Если занято, отдаем нули

        // 2. Копирование с Окном Хеннинга (O(1) LUT без повторных вызовов std::cos)
        for (size_t i = 0; i < FFT_SIZE; ++i) {
            m_fftComplexData[i] = Complex(m_recentSamples[i] * m_hannWindow[i], 0.0);
        }
    }

    // 3. Вызов алгоритма Кули-Тьюки
    m_fft.compute(m_fftComplexData);

    // 4. Расчет итоговых амплитуд
    for (size_t i = 0; i < 128; ++i) {
        float mag = static_cast<float>(std::abs(m_fftComplexData[i]) / 128.0) * 2.5f;
        result[i] = mag;
    }

    return result;
}

bool MiniaudioEngine::Init() {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    m_crossfadeDurationMs.store(settings.value("Audio/CrossfadeDurationMs", 3000).toInt(), std::memory_order_relaxed);
    m_isNormalizationEnabled.store(settings.value("Audio/LoudnessNormalizationEnabled", false).toBool(), std::memory_order_relaxed);

    m_pcmBuffer.Init(SAMPLE_RATE * 2 * sizeof(int16_t) * 12);
    ma_device_config deviceConfig = ma_device_config_init(ma_device_type_playback);
    deviceConfig.playback.format    = ma_format_s16;
    deviceConfig.playback.channels  = 2;
    deviceConfig.sampleRate         = SAMPLE_RATE;
    deviceConfig.dataCallback       = DataCallback;
    deviceConfig.pUserData          = this;
    deviceConfig.aaudio.usage       = ma_aaudio_usage_media;
    deviceConfig.aaudio.contentType = ma_aaudio_content_type_music;
    deviceConfig.opensl.streamType  = ma_opensl_stream_type_media;

    m_aacDecoder = aacDecoder_Open(TT_MP4_ADTS, 1);
    if (!m_aacDecoder) {
        Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to open FDK-AAC decoder.");
        return false;
    }
    ConfigureAacDecoder(m_aacDecoder);

    mp3dec_init(&m_mp3Decoder);

    if (ma_device_init(NULL, &deviceConfig, &m_device) != MA_SUCCESS) {
        Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to init playback device.");
        return false;
    }

    m_isDeviceInitialized = true;
    InitEqualizer();
    Logger::Log(LogLevel::INFO, "Miniaudio: Device initialized successfully.");
    return true;
}

void MiniaudioEngine::DataCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount) {
    MiniaudioEngine* engine = static_cast<MiniaudioEngine*>(pDevice->pUserData);
    if (!engine) return;

    {
        std::unique_lock<std::mutex> lock(engine->m_audioMutex, std::try_to_lock);

        if (!lock.owns_lock()) {
            std::memset(pOutput, 0, frameCount * 2 * sizeof(int16_t));
            return;
        }

        const size_t maxElements = std::min(engine->m_mainBuffer.size(), engine->m_mixBuffer.size());
        if (frameCount * 2 > maxElements) {
            frameCount = static_cast<ma_uint32>(maxElements / 2);
        }

        std::memset(engine->m_mainBuffer.data(), 0, frameCount * 2 * sizeof(int16_t));
        std::memset(engine->m_fadeOutBuffer.data(), 0, frameCount * 2 * sizeof(int16_t));

        ma_uint32 framesRead = 0;

        if (engine->m_decoder) {
            ma_uint64 read = 0;
            ma_decoder_read_pcm_frames(engine->m_decoder.get(), engine->m_mainBuffer.data(), frameCount, &read);
            framesRead = read;
        } else {
            if (engine->m_isPrebuffering.load(std::memory_order_acquire)) {
                // Пребуферизация: ждем пока наберется хотя бы 0.5 сек (88200 байт) или поток завершится
                if (engine->m_pcmBuffer.GetAvailableRead() >= 88200 || engine->m_isNetworkFinished) {
                    engine->m_isPrebuffering.store(false, std::memory_order_release);
                }
            }

            if (!engine->m_isPrebuffering.load(std::memory_order_acquire)) {
                ma_uint32 bytesToRead = frameCount * 2 * sizeof(int16_t);
                size_t bytesRead = engine->m_pcmBuffer.Read(reinterpret_cast<uint8_t*>(engine->m_mainBuffer.data()), bytesToRead);
                framesRead = bytesRead / (2 * sizeof(int16_t));
            }
        }

        engine->m_playbackFrameCount += framesRead;
        ma_uint32 fadeOutFramesRead = 0;

        if (engine->m_isCrossfading) {
            if (engine->m_fadeOutIsLocal && engine->m_fadeOutDecoder) {
                ma_uint64 read = 0;
                ma_decoder_read_pcm_frames(engine->m_fadeOutDecoder.get(), engine->m_fadeOutBuffer.data(), frameCount, &read);
                fadeOutFramesRead = read;
                if (read == 0) {
                    engine->m_isCrossfading = false;
                    engine->m_fadeOutCleanupPending.store(true, std::memory_order_release);
                }
            } else {
                size_t elementsAvail = engine->m_fadeOutPcm.size() - engine->m_fadeOutPcmReadPos;
                size_t elementsToRead = frameCount * 2;
                if (elementsToRead > elementsAvail) elementsToRead = elementsAvail;

                if (elementsToRead > 0) {
                    std::memcpy(engine->m_fadeOutBuffer.data(), engine->m_fadeOutPcm.data() + engine->m_fadeOutPcmReadPos, elementsToRead * sizeof(int16_t));
                    engine->m_fadeOutPcmReadPos += elementsToRead;
                    fadeOutFramesRead = elementsToRead / 2;
                } else {
                    engine->m_isCrossfading = false;
                    engine->m_fadeOutCleanupPending.store(true, std::memory_order_release);
                }
            }
        }

        for (ma_uint32 i = 0; i < frameCount; ++i) {
            float mainVol = 1.0f;
            float fadeOutVol = 0.0f;

            if (engine->m_isCrossfading) {
                if (framesRead > 0 && engine->m_crossfadeFramesTotal > 0) {
                    if (engine->m_crossfadeFramesRemaining > 0) {
                        float progress = 1.0f - (static_cast<float>(engine->m_crossfadeFramesRemaining) / engine->m_crossfadeFramesTotal);
                        float angle = progress * 1.57079632679f;
                        mainVol = std::sin(angle);
                        fadeOutVol = std::cos(angle);
                        engine->m_crossfadeFramesRemaining--;
                    } else {
                        engine->m_isCrossfading = false;
                        engine->m_fadeOutCleanupPending.store(true, std::memory_order_release);
                    }
                } else {
                    // New track is prebuffering: fade out residue gently to 0 instead of blasting at 100% volume
                    if (engine->m_crossfadeFramesTotal > 0 && engine->m_crossfadeFramesRemaining > 0) {
                        float progress = 1.0f - (static_cast<float>(engine->m_crossfadeFramesRemaining) / engine->m_crossfadeFramesTotal);
                        float angle = progress * 1.57079632679f;
                        fadeOutVol = std::cos(angle);
                        engine->m_crossfadeFramesRemaining--;
                    } else {
                        fadeOutVol = 0.0f;
                        engine->m_isCrossfading = false;
                        engine->m_fadeOutCleanupPending.store(true, std::memory_order_release);
                    }
                    mainVol = 0.0f;
                }
            }

            for (int c = 0; c < 2; ++c) {
                int idx = i * 2 + c;
                float s1 = (i < framesRead) ? (static_cast<float>(engine->m_mainBuffer[idx]) / 32768.0f) * mainVol : 0.0f;
                float s2 = 0.0f;
                if (i < fadeOutFramesRead) {
                    float sampleFade = fadeOutVol;
                    // Микросглаживание последних 128 сэмплов для устранения акустического щелчка при обрыве буфера
                    if (fadeOutFramesRead < frameCount && (fadeOutFramesRead - i) < 128) {
                        sampleFade *= static_cast<float>(fadeOutFramesRead - i) / 128.0f;
                    }
                    s2 = (static_cast<float>(engine->m_fadeOutBuffer[idx]) / 32768.0f) * sampleFade;
                }
                engine->m_mixBuffer[idx] = s1 + s2;
            }
        }

        // --- ЭКВАЛАЙЗЕР (32-bit float DSP Biquad in-place [-1.0f, 1.0f]) ---
        if (engine->m_eqEnabled.load(std::memory_order_relaxed) && engine->m_eqFiltersInitialized) {
            for (size_t b = 0; b < EQ_NUM_BANDS; ++b) {
                ma_peak2_process_pcm_frames(&engine->m_eqFilters[b], engine->m_mixBuffer.data(), engine->m_mixBuffer.data(), frameCount);
            }
        }

        // --- ВЫРАВНИВАНИЕ ГРОМКОСТИ / COMBINED PER-TRACK LOUDNESS NORMALIZATION & SOFT LIMITER ---
        const ma_uint32 totalSamples = frameCount * 2;
        if (engine->m_isNormalizationEnabled.load(std::memory_order_acquire)) {
            if (totalSamples > 0 && framesRead > 0) {
                float sumSq = 0.0f;
                for (ma_uint32 i = 0; i < totalSamples; ++i) {
                    float s = engine->m_mixBuffer[i];
                    sumSq += s * s;
                }

                // Накапливаем статистику для всего трека
                engine->m_totalTrackSumSq += sumSq;
                engine->m_totalTrackSamples += totalSamples;

                // Если гейн еще не зафиксирован (первое прослушивание нового стрима)
                if (!engine->m_gainLocked.load(std::memory_order_acquire)) {
                    engine->m_initialSumSq += sumSq;
                    engine->m_initialSamples += totalSamples;
                    engine->m_analyzedFramesCount += framesRead;

                    // Анализируем первые ~2.5 секунды аудио (SAMPLE_RATE * 2.5 frames)
                    if (engine->m_analyzedFramesCount >= static_cast<uint32_t>(SAMPLE_RATE * 2.5)) {
                        float measuredRms = std::sqrt(engine->m_initialSumSq / static_cast<double>(engine->m_initialSamples));
                        constexpr float targetRms = 0.28f; // ~ -11 LUFS (мобильный референс без потери максимальной громкости)

                        if (measuredRms > 0.02f) {
                            float targetGain = targetRms / measuredRms;
                            targetGain = std::clamp(targetGain, 0.80f, 1.08f);
                            engine->m_currentTrackGain.store(targetGain, std::memory_order_release);
                        } else {
                            engine->m_currentTrackGain.store(1.0f, std::memory_order_release);
                        }
                        engine->m_gainLocked.store(true, std::memory_order_release);
                    }
                }

                // Плавное следование к зафиксированному целевому значению трека
                float target = engine->m_currentTrackGain.load(std::memory_order_relaxed);
                constexpr float alphaSettle = 0.05f;
                engine->m_normGain += alphaSettle * (target - engine->m_normGain);

                // Применяем выравнивание и прозрачный soft-clip пик-лимитер на tanh
                for (ma_uint32 i = 0; i < totalSamples; ++i) {
                    float s = engine->m_mixBuffer[i] * engine->m_normGain;
                    if (s > 0.97f) {
                        s = 0.97f + 0.03f * std::tanh((s - 0.97f) / 0.03f);
                    } else if (s < -0.97f) {
                        s = -0.97f + 0.03f * std::tanh((s + 0.97f) / 0.03f);
                    }
                    engine->m_mixBuffer[i] = s;
                }
            }
        } else {
            engine->m_normGain = 1.0f;
            for (ma_uint32 i = 0; i < totalSamples; ++i) {
                float s = engine->m_mixBuffer[i];
                if (s > 0.99f) {
                    s = 0.99f + 0.01f * std::tanh((s - 0.99f) / 0.01f);
                } else if (s < -0.99f) {
                    s = -0.99f + 0.01f * std::tanh((s + 0.99f) / 0.01f);
                }
                engine->m_mixBuffer[i] = s;
            }
        }

        int16_t* pOut = static_cast<int16_t*>(pOutput);
        for (ma_uint32 i = 0; i < frameCount * 2; ++i) {
            float val = engine->m_mixBuffer[i] * 32767.0f;
            if (val > 32767.0f) val = 32767.0f;
            if (val < -32768.0f) val = -32768.0f;
            pOut[i] = static_cast<int16_t>(val);
        }

        {
            // Блокировка спектрограммы тоже стала NON-BLOCKING
            std::unique_lock<std::mutex> specLock(engine->m_spectrumMutex, std::try_to_lock);
            if (specLock.owns_lock()) {
                size_t samplesToCopy = std::min(static_cast<size_t>(frameCount), static_cast<size_t>(256));

                if (samplesToCopy > 0 && samplesToCopy < 256) {
                    std::memmove(engine->m_recentSamples.data(),
                                 engine->m_recentSamples.data() + samplesToCopy,
                                 (256 - samplesToCopy) * sizeof(float));
                }

                size_t startIdx = 256 - samplesToCopy;
                size_t pOutStart = frameCount - samplesToCopy;
                for (size_t i = 0; i < samplesToCopy; ++i) {
                    float left = engine->m_mixBuffer[(pOutStart + i) * 2];
                    float right = engine->m_mixBuffer[(pOutStart + i) * 2 + 1];
                    engine->m_recentSamples[startIdx + i] = (left + right) / 2.0f;
                }
            }
        }

        double currentSec = static_cast<double>(engine->m_playbackFrameCount.load()) / static_cast<double>(SAMPLE_RATE);
        double totalSec = static_cast<double>(engine->m_currentDurationSec.load(std::memory_order_relaxed));
        double crossfadeSec = engine->m_crossfadeDurationMs.load(std::memory_order_relaxed) / 1000.0;

        // --- ДЕТЕКТОР EOF ---
        bool isEof = false;
        if (framesRead == 0 && frameCount > 0 && !engine->m_isPrebuffering.load(std::memory_order_relaxed)) {
            engine->m_underflowCount.fetch_add(1, std::memory_order_relaxed);
            if (engine->m_decoder) {
                isEof = true;
            } else if (engine->m_isDecodeDrained.load(std::memory_order_acquire) &&
                       engine->m_pcmBuffer.GetAvailableRead() == 0) {
                isEof = true;
            }

            if (isEof && totalSec > 0.0) {
                engine->m_playbackFrameCount = static_cast<ma_uint64>(totalSec * static_cast<double>(SAMPLE_RATE));
                currentSec = totalSec;
            }
        }

        if (totalSec > 0.0 || isEof) {
            if (totalSec > 0.0 && !engine->m_nearEndTriggered && currentSec >= totalSec - 10.0) {
                engine->m_nearEndTriggered = true;
                engine->m_nearEndSignaled.store(true, std::memory_order_release);
            }

            double endTriggerSec = totalSec;
            if (engine->m_isCrossfadeEnabled.load(std::memory_order_relaxed) && engine->m_crossfadeDurationMs.load(std::memory_order_relaxed) > 0 && totalSec > 0.0) {
                if (!engine->m_seekedNearEnd.load(std::memory_order_acquire)) {
                    // 1.5s lead time ensures next network track prebuffers without cutting into crossfade duration
                    endTriggerSec = totalSec - crossfadeSec - 1.5;
                    if (endTriggerSec < 0.0) endTriggerSec = 0.0;
                }
            }

            if (!engine->m_finishedTriggered && (isEof || currentSec >= endTriggerSec)) {
                engine->m_finishedTriggered = true;
                engine->m_finishedSignaled.store(true, std::memory_order_release);
            }
        }
    }
}

bool MiniaudioEngine::PlayStream(const std::string& url, int durationSec, bool crossfade, const std::string& trackId) {
    (void)url;
    QString localPath = PathManager::GetDownloadFilePath(trackId, "mp3");

    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetDownloadFilePath(trackId, "aac");
    }

    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(trackId) + ".mp3";
    }
    if (!QFile::exists(localPath)) {
        localPath = PathManager::GetAudioCacheDir() + "/" + QString::fromStdString(trackId) + ".aac";
    }

    if (trackId.empty() || !QFile::exists(localPath)) {
        return false;
    }

    // Открываем локальный декодер вне мьютексов, чтобы не блокировать DataCallback дисковым I/O
    ma_decoder_config decoderConfig = ma_decoder_config_init(ma_format_s16, 2, SAMPLE_RATE);
    std::unique_ptr<ma_decoder, DecoderDeleter> newDecoder(new ma_decoder);

#ifdef _WIN32
    std::wstring wPath = localPath.toStdWString();
    if (ma_decoder_init_file_w(wPath.c_str(), &decoderConfig, newDecoder.get()) != MA_SUCCESS) {
#else
    if (ma_decoder_init_file(localPath.toStdString().c_str(), &decoderConfig, newDecoder.get()) != MA_SUCCESS) {
#endif
        Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to init decoder for file: " + localPath.toStdString());
        return false;
    }

    // Инкрементируем поколение ДО захвата m_decoderMutex для корректного прерывания DecodeLoop
    m_seekGeneration.fetch_add(1, std::memory_order_release);
    m_isNetworkFinished = false;
    m_isDecodeDrained.store(false, std::memory_order_release);
    m_wasBufferPaused.store(false, std::memory_order_release);

    {
        // Единый порядок блокировок: m_decoderMutex -> m_networkMutex -> m_audioMutex
        std::lock_guard<std::mutex> decLock(m_decoderMutex);
        std::lock_guard<std::mutex> netLock(m_networkMutex);
        std::lock_guard<std::mutex> lock(m_audioMutex);

        m_currentTrackId = trackId;
        m_currentDurationSec.store(durationSec, std::memory_order_release);
        m_nearEndTriggered = false;
        m_finishedTriggered = false;
        m_nearEndSignaled.store(false, std::memory_order_release);
        m_finishedSignaled.store(false, std::memory_order_release);
        m_playbackFrameCount = 0;
        m_networkDiscardFrames = 0;
        m_seekedNearEnd.store(false, std::memory_order_release);
        m_isPrebuffering.store(false, std::memory_order_release);
        m_normGain = m_currentTrackGain.load(std::memory_order_relaxed);

        if (crossfade && m_crossfadeDurationMs > 0) {
            InitiateCrossfade();
        } else {
            StopFadeOut();
            m_decoder.reset();
            m_pcmBuffer.Clear();
        }

        m_aacBuffer.clear();
        m_mp3Buffer.clear();
        m_mp3ReadOffset = 0;
        m_atomicAacBufferSize.store(0, std::memory_order_release);
        m_atomicMp3RemainingBytes.store(0, std::memory_order_release);
        m_demuxerPreserveFormat.store(false, std::memory_order_release);
        m_demuxerResetRequested.store(true, std::memory_order_release);
        CleanupResampler();

        m_decoder = std::move(newDecoder);
        m_isPlaying = true;
    }

    m_decodeCv.notify_all();
    ma_device_start(&m_device);
    Logger::Log(LogLevel::INFO, "Miniaudio: Playing local file -> " + localPath.toStdString());
    return true;
}

void MiniaudioEngine::Pause() {
    if (m_isDeviceInitialized && m_isPlaying) {
        m_isPlaying = false;
        ma_device_stop(&m_device);
    }
}

void MiniaudioEngine::Resume() {
    if (m_isDeviceInitialized && !m_isPlaying) {
        m_isPlaying = true;
        ma_device_start(&m_device);
    }
}

void MiniaudioEngine::SetVolume(float volume) {
#if defined(__ANDROID__)
    (void)volume;
    m_volume.store(1.0f, std::memory_order_relaxed);
    if (m_isDeviceInitialized) {
        ma_device_set_master_volume(&m_device, 1.0f);
    }
#else
    float clampedVol = std::clamp(volume, 0.0f, 1.0f);
    m_volume.store(clampedVol, std::memory_order_relaxed);
    if (m_isDeviceInitialized) {
        float actualVolume = std::pow(clampedVol, 3.0f);
        ma_device_set_master_volume(&m_device, actualVolume);
    }
#endif
}

void MiniaudioEngine::PushNetworkData(const uint8_t* data, size_t size) {
    {
        std::lock_guard<std::mutex> lock(m_networkMutex);
        m_isDecodeDrained.store(false, std::memory_order_release);
        m_aacBuffer.insert(m_aacBuffer.end(), data, data + size);
        m_atomicAacBufferSize.store(m_aacBuffer.size(), std::memory_order_release);
    }
    m_decodeCv.notify_one();
}

size_t MiniaudioEngine::GetNetworkBufferSize() const {
    return GetTotalNetworkBufferBytes();
}

void MiniaudioEngine::DecodeLoop() {
    std::vector<uint8_t> localChunk;

    while (m_isDecoding) {
        if (m_demuxerResetRequested.exchange(false, std::memory_order_acq_rel)) {
            m_demuxer.Reset(m_demuxerPreserveFormat.load(std::memory_order_acquire));
        }

        uint64_t chunkGen = 0;
        {
            std::unique_lock<std::mutex> lock(m_networkMutex);
            m_decodeCv.wait(lock, [this]() {
                size_t mp3Rem = m_atomicMp3RemainingBytes.load(std::memory_order_acquire);
                bool canFeedDemuxer = (mp3Rem < 65536);
                bool hasAac = canFeedDemuxer && ((m_aacBuffer.size() >= 188) || (m_isNetworkFinished && !m_aacBuffer.empty()));
                bool hasMp3 = (mp3Rem >= 8192) || (m_isNetworkFinished && mp3Rem > 0);
                bool resetReq = m_demuxerResetRequested.load(std::memory_order_acquire);
                bool canDrainEof = m_isNetworkFinished && !m_isDecodeDrained.load(std::memory_order_acquire);
                return !m_isDecoding || hasAac || hasMp3 || resetReq || canDrainEof;
            });

            if (!m_isDecoding) break;

            if (m_demuxerResetRequested.exchange(false, std::memory_order_acq_rel)) {
                m_demuxer.Reset(m_demuxerPreserveFormat.load(std::memory_order_acquire));
            }

            size_t mp3Rem = m_atomicMp3RemainingBytes.load(std::memory_order_acquire);
            if (m_aacBuffer.empty() && mp3Rem == 0) {
                if (m_isNetworkFinished) {
                    m_isDecodeDrained.store(true, std::memory_order_release);
                }
                continue;
            }

            if (!m_aacBuffer.empty() && mp3Rem < 65536) {
                size_t take = std::min(m_aacBuffer.size(), static_cast<size_t>(65536));
                if (m_demuxer.IsTsStream() && m_aacBuffer.size() > take) {
                    take -= (take % 188);
                    if (take == 0) take = 188;
                }
                localChunk.assign(m_aacBuffer.begin(), m_aacBuffer.begin() + take);
                m_aacBuffer.erase(m_aacBuffer.begin(), m_aacBuffer.begin() + take);
                m_atomicAacBufferSize.store(m_aacBuffer.size(), std::memory_order_release);
            }
            // Фиксируем поколение внутри m_networkMutex до освобождения блокировки
            chunkGen = m_seekGeneration.load(std::memory_order_acquire);
        } // m_networkMutex unlocked

        m_currentDecodeGen.store(chunkGen, std::memory_order_release);

        while (m_isDecoding && m_pcmBuffer.GetAvailableWrite() < 176400) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            if (m_seekGeneration.load(std::memory_order_acquire) != chunkGen) break;
        }
        if (!m_isDecoding) break;
        if (m_seekGeneration.load(std::memory_order_acquire) != chunkGen) {
            localChunk.clear();
            m_demuxer.Reset(true);
            continue;
        }

        if (!localChunk.empty()) {
            m_demuxer.ProcessBytes(localChunk.data(), localChunk.size());

            if (m_demuxer.IsTsStreamDetermined() && !m_demuxer.IsTsStream()) {
                if (m_seekGeneration.load(std::memory_order_acquire) == chunkGen) {
                    DecodeMp3Payload(nullptr, 0);
                }
            }
            localChunk.clear();
        }

        if (m_seekGeneration.load(std::memory_order_acquire) == chunkGen) {
            DecodeMp3Payload(nullptr, 0);
        }
    }
}

void MiniaudioEngine::EnsureResampler(ma_uint32 inSampleRate) {
    std::lock_guard<std::mutex> lock(m_resamplerMutex);
    if (inSampleRate == 0 || inSampleRate == SAMPLE_RATE) {
        if (m_isResamplerInitialized) {
            ma_resampler_uninit(&m_resampler, NULL);
            m_isResamplerInitialized = false;
            m_currentInputSampleRate = 0;
        }
        return;
    }

    if (m_isResamplerInitialized && m_currentInputSampleRate == inSampleRate) {
        return;
    }

    if (m_isResamplerInitialized) {
        ma_resampler_uninit(&m_resampler, NULL);
        m_isResamplerInitialized = false;
        m_currentInputSampleRate = 0;
    }

    ma_resampler_config config = ma_resampler_config_init(
        ma_format_s16,
        2,
        inSampleRate,
        SAMPLE_RATE,
        ma_resample_algorithm_linear
    );

    if (ma_resampler_init(&config, NULL, &m_resampler) == MA_SUCCESS) {
        m_isResamplerInitialized = true;
        m_currentInputSampleRate = inSampleRate;
        Logger::Log(LogLevel::INFO, "Miniaudio: Initialized resampler: " +
                    std::to_string(inSampleRate) + "Hz -> " + std::to_string(SAMPLE_RATE) + "Hz");
    } else {
        Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to init resampler for " +
                    std::to_string(inSampleRate) + "Hz");
    }
}

void MiniaudioEngine::CleanupResampler() {
    std::lock_guard<std::mutex> lock(m_resamplerMutex);
    if (m_isResamplerInitialized) {
        ma_resampler_uninit(&m_resampler, NULL);
        m_isResamplerInitialized = false;
        m_currentInputSampleRate = 0;
    }
}

void MiniaudioEngine::DecodeAACFrames() {
    // Вся логика декодирования теперь работает в неблокирующем цикле DecodeLoop
}

void MiniaudioEngine::DecodeAacPayload(const uint8_t* payload, size_t payloadSize) {
    if (!payload || payloadSize == 0) return;
    std::lock_guard<std::mutex> decLock(m_decoderMutex);
    if (!m_aacDecoder) return;

    UCHAR* pBuffer = const_cast<UCHAR*>(payload);
    UINT bufferSize = static_cast<UINT>(payloadSize);
    UINT bytesValid = bufferSize;

    int16_t pcmBuf[4096];
    int16_t stereoBuf[4096 * 2];
    int16_t resampledBuf[8192 * 2];

    while (bytesValid > 0) {
        UINT prevBytesValid = bytesValid;
        AAC_DECODER_ERROR fillErr = aacDecoder_Fill(m_aacDecoder, &pBuffer, &bufferSize, &bytesValid);
        if (fillErr != AAC_DEC_OK) {
            Logger::Log(LogLevel::ERROR, "aacDecoder_Fill error: 0x" + QString::number(fillErr, 16).toStdString());
            break;
        }

        bool decodedAny = false;
        while (true) {
            AAC_DECODER_ERROR err = aacDecoder_DecodeFrame(m_aacDecoder, pcmBuf, 4096, 0);

            if (err == AAC_DEC_NOT_ENOUGH_BITS) break;
            if (err != AAC_DEC_OK) {
                static int s_errCount = 0;
                if (++s_errCount <= 10) {
                    Logger::Log(LogLevel::ERROR, "aacDecoder_DecodeFrame error: 0x" + QString::number(err, 16).toStdString());
                }
                break;
            }

            decodedAny = true;
            CStreamInfo* info = aacDecoder_GetStreamInfo(m_aacDecoder);
            if (info && info->numChannels > 0) {
                ma_uint32 framesToOutput = info->frameSize;
                int16_t* pcmDataPtr = nullptr;

                if (info->numChannels == 1) {
                    int count = std::min<int>(info->frameSize, 4096);
                    for (int i = 0; i < count; ++i) {
                        stereoBuf[i * 2]     = pcmBuf[i];
                        stereoBuf[i * 2 + 1] = pcmBuf[i];
                    }
                    pcmDataPtr = stereoBuf;
                } else {
                    pcmDataPtr = pcmBuf;
                }

                ma_uint32 aacRate = (info->sampleRate > 0) ? static_cast<ma_uint32>(info->sampleRate) : SAMPLE_RATE;
                EnsureResampler(aacRate);

                if (m_isResamplerInitialized) {
                    std::lock_guard<std::mutex> resLock(m_resamplerMutex);
                    ma_uint64 inFrames = framesToOutput;
                    ma_uint64 outFrames = 8192;
                    ma_result r = ma_resampler_process_pcm_frames(&m_resampler, pcmDataPtr, &inFrames, resampledBuf, &outFrames);
                    if (r == MA_SUCCESS) {
                        framesToOutput = static_cast<ma_uint32>(outFrames);
                        pcmDataPtr = resampledBuf;
                    }
                }

                ma_uint64 discard = m_networkDiscardFrames.load();
                if (discard > 0) {
                    ma_uint64 framesToDrop = std::min<ma_uint64>(discard, framesToOutput);
                    m_networkDiscardFrames -= framesToDrop;
                    framesToOutput -= framesToDrop;
                    pcmDataPtr += (framesToDrop * 2);
                }

                if (framesToOutput > 0) {
                    if (m_seekGeneration.load(std::memory_order_acquire) != m_currentDecodeGen.load(std::memory_order_acquire)) break;
                    size_t bytesToOutput = framesToOutput * 2 * sizeof(int16_t);
                    while (m_isDecoding && m_pcmBuffer.GetAvailableWrite() < bytesToOutput) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                        if (m_seekGeneration.load(std::memory_order_acquire) != m_currentDecodeGen.load(std::memory_order_acquire)) break;
                    }
                    if (!m_isDecoding || m_seekGeneration.load(std::memory_order_acquire) != m_currentDecodeGen.load(std::memory_order_acquire)) break;
                    m_pcmBuffer.Write(reinterpret_cast<uint8_t*>(pcmDataPtr), bytesToOutput);
                }
            }
        }

        if (bytesValid == prevBytesValid && !decodedAny) {
            break;
        }
    }
}

void MiniaudioEngine::DecodeMp3Payload(const uint8_t* payload, size_t payloadSize) {
    std::lock_guard<std::mutex> decLock(m_decoderMutex);
    if (payload && payloadSize > 0) {
        m_mp3Buffer.insert(m_mp3Buffer.end(), payload, payload + payloadSize);
        size_t rem = (m_mp3Buffer.size() > m_mp3ReadOffset) ? (m_mp3Buffer.size() - m_mp3ReadOffset) : 0;
        m_atomicMp3RemainingBytes.store(rem, std::memory_order_release);
    }

    static constexpr size_t kMinBufferForDecode = 8192;
    static constexpr size_t kMaxFrameSize = 2048;

    bool isEof = m_isNetworkFinished && (m_atomicAacBufferSize.load(std::memory_order_acquire) == 0);

    if (!isEof && (m_mp3Buffer.size() - m_mp3ReadOffset < kMinBufferForDecode)) {
        return;
    }

    int16_t pcmBuf[MINIMP3_MAX_SAMPLES_PER_FRAME];
    int16_t stereoBuf[MINIMP3_MAX_SAMPLES_PER_FRAME * 2];
    int16_t resampledBuf[8192 * 2];
    mp3dec_frame_info_t info;

    while (m_mp3Buffer.size() - m_mp3ReadOffset > 0) {
        if (m_seekGeneration.load(std::memory_order_acquire) != m_currentDecodeGen.load(std::memory_order_acquire)) {
            break;
        }
        if (m_pcmBuffer.GetAvailableWrite() < 176400) {
            break;
        }

        if (!isEof && (m_mp3Buffer.size() - m_mp3ReadOffset < kMaxFrameSize)) {
            break;
        }

        int samples = mp3dec_decode_frame(&m_mp3Decoder,
                                          m_mp3Buffer.data() + m_mp3ReadOffset,
                                          static_cast<int>(m_mp3Buffer.size() - m_mp3ReadOffset),
                                          pcmBuf, &info);

        if (info.frame_bytes == 0) {
            if (isEof) {
                m_mp3ReadOffset = m_mp3Buffer.size();
            }
            break;
        }

        if (samples == 0) {
            if (info.frame_bytes <= (m_mp3Buffer.size() - m_mp3ReadOffset)) {
                m_mp3ReadOffset += info.frame_bytes;
            } else {
                m_mp3ReadOffset = m_mp3Buffer.size();
            }
            continue;
        }

        if (info.channels > 0) {
            ma_uint32 framesToOutput = samples;
            int16_t* pcmDataPtr = nullptr;

            if (info.channels == 1) {
                int count = std::min<int>(samples, MINIMP3_MAX_SAMPLES_PER_FRAME);
                for (int i = 0; i < count; ++i) {
                    stereoBuf[i * 2]     = pcmBuf[i];
                    stereoBuf[i * 2 + 1] = pcmBuf[i];
                }
                pcmDataPtr = stereoBuf;
            } else {
                pcmDataPtr = pcmBuf;
            }

            ma_uint32 mp3Rate = (info.hz > 0) ? static_cast<ma_uint32>(info.hz) : SAMPLE_RATE;
            EnsureResampler(mp3Rate);

            if (m_isResamplerInitialized) {
                std::lock_guard<std::mutex> resLock(m_resamplerMutex);
                ma_uint64 inFrames = framesToOutput;
                ma_uint64 outFrames = 8192;
                ma_result r = ma_resampler_process_pcm_frames(&m_resampler, pcmDataPtr, &inFrames, resampledBuf, &outFrames);
                if (r == MA_SUCCESS) {
                    framesToOutput = static_cast<ma_uint32>(outFrames);
                    pcmDataPtr = resampledBuf;
                }
            }

            ma_uint64 discard = m_networkDiscardFrames.load();
            if (discard > 0) {
                ma_uint64 framesToDrop = std::min<ma_uint64>(discard, framesToOutput);
                m_networkDiscardFrames -= framesToDrop;
                framesToOutput -= framesToDrop;
                pcmDataPtr += (framesToDrop * 2);
            }

            if (framesToOutput > 0 && m_seekGeneration.load(std::memory_order_acquire) == m_currentDecodeGen.load(std::memory_order_acquire)) {
                size_t bytesToOutput = framesToOutput * 2 * sizeof(int16_t);
                m_pcmBuffer.Write(reinterpret_cast<uint8_t*>(pcmDataPtr), bytesToOutput);
            }
        }

        m_mp3ReadOffset += info.frame_bytes;
    }

    if (m_mp3ReadOffset >= m_mp3Buffer.size()) {
        m_mp3Buffer.clear();
        m_mp3ReadOffset = 0;
    } else if (m_mp3ReadOffset >= 32768) {
        m_mp3Buffer.erase(m_mp3Buffer.begin(), m_mp3Buffer.begin() + m_mp3ReadOffset);
        m_mp3ReadOffset = 0;
    }

    size_t rem = (m_mp3Buffer.size() > m_mp3ReadOffset) ? (m_mp3Buffer.size() - m_mp3ReadOffset) : 0;
    m_atomicMp3RemainingBytes.store(rem, std::memory_order_release);
}

void MiniaudioEngine::ClearBuffers(bool crossfade, int nextDurationSec) {
    m_seekGeneration.fetch_add(1, std::memory_order_release);
    m_isNetworkFinished = false;
    m_isDecodeDrained.store(false, std::memory_order_release);
    m_wasBufferPaused.store(false, std::memory_order_release);
    m_isPrebuffering.store(true, std::memory_order_release);

    {
        std::lock_guard<std::mutex> decLock(m_decoderMutex);
        std::lock_guard<std::mutex> netLock(m_networkMutex);
        std::lock_guard<std::mutex> lock(m_audioMutex);

        m_currentDurationSec.store(nextDurationSec, std::memory_order_release);
        m_nearEndTriggered = false;
        m_finishedTriggered = false;
        m_nearEndSignaled.store(false, std::memory_order_release);
        m_finishedSignaled.store(false, std::memory_order_release);
        m_seekedNearEnd.store(false, std::memory_order_release);
        m_playbackFrameCount = 0;
        m_networkDiscardFrames = 0;
        m_normGain = m_currentTrackGain.load(std::memory_order_relaxed);

        if (crossfade && m_crossfadeDurationMs > 0) {
            InitiateCrossfade();
        } else {
            StopFadeOut();
            m_decoder.reset();
            m_pcmBuffer.Clear();
        }

        m_aacBuffer.clear();
        m_aacBuffer.shrink_to_fit();
        m_mp3Buffer.clear();
        m_mp3Buffer.shrink_to_fit();
        m_mp3ReadOffset = 0;
        m_demuxerPreserveFormat.store(false, std::memory_order_release);
        m_demuxerResetRequested.store(true, std::memory_order_release);
        m_atomicAacBufferSize.store(0, std::memory_order_release);
        m_atomicMp3RemainingBytes.store(0, std::memory_order_release);
        if (m_aacDecoder) {
            aacDecoder_Close(m_aacDecoder);
            m_aacDecoder = aacDecoder_Open(TT_MP4_ADTS, 1);
            ConfigureAacDecoder(m_aacDecoder);
        }
        mp3dec_init(&m_mp3Decoder);
        CleanupResampler();
    }
    m_decodeCv.notify_all();
}

void MiniaudioEngine::PrepareCrossfade() {
    m_seekGeneration.fetch_add(1, std::memory_order_release);
    std::lock_guard<std::mutex> decLock(m_decoderMutex);
    std::lock_guard<std::mutex> netLock(m_networkMutex);
    std::lock_guard<std::mutex> lock(m_audioMutex);
    InitiateCrossfade();
}

void MiniaudioEngine::InitiateCrossfade() {
    if (m_isCrossfading && (!m_fadeOutPcm.empty() || m_fadeOutDecoder)) {
        m_pcmBuffer.Clear();
        return;
    }

    StopFadeOut();

    if (m_decoder) {
        m_fadeOutDecoder = std::move(m_decoder);
        m_fadeOutIsLocal = true;
    } else {
        m_fadeOutIsLocal = false;
        m_fadeOutPcm.clear();
        m_fadeOutPcmReadPos = 0;
        size_t avail = m_pcmBuffer.GetAvailableRead();
        size_t frameBytes = 2 * sizeof(int16_t);
        size_t safeBytesToRead = (avail / frameBytes) * frameBytes;
        if (safeBytesToRead > 0) {
            m_fadeOutPcm.resize(safeBytesToRead / sizeof(int16_t));
            m_pcmBuffer.Read(reinterpret_cast<uint8_t*>(m_fadeOutPcm.data()), safeBytesToRead);
        }
    }
    m_pcmBuffer.Clear();

    if (m_fadeOutDecoder || !m_fadeOutPcm.empty()) {
        ma_uint32 targetFrames = static_cast<ma_uint32>((m_crossfadeDurationMs.load(std::memory_order_relaxed) / 1000.0) * SAMPLE_RATE);
        m_crossfadeFramesTotal = targetFrames;
        m_crossfadeFramesRemaining = targetFrames;
        m_isCrossfading = (targetFrames > 0);
    } else {
        m_isCrossfading = false;
    }
}

void MiniaudioEngine::StopFadeOut() {
    m_fadeOutDecoder.reset();
    m_fadeOutPcm.clear();
    m_fadeOutPcmReadPos = 0;
    m_isCrossfading = false;
}

void MiniaudioEngine::PollEvents() {
    if (m_fadeOutCleanupPending.exchange(false, std::memory_order_acq_rel)) {
        std::unique_ptr<ma_decoder, DecoderDeleter> oldFadeOutDecoder;
        {
            std::lock_guard<std::mutex> lock(m_audioMutex);
            if (!m_isCrossfading) {
                oldFadeOutDecoder = std::move(m_fadeOutDecoder);
                m_fadeOutPcm.clear();
                m_fadeOutPcmReadPos = 0;
            }
        }
    }

    uint32_t uCount = m_underflowCount.load(std::memory_order_relaxed);
    if (uCount > m_loggedUnderflowCount && m_loggedUnderflowCount < 5) {
        m_loggedUnderflowCount = uCount;
        Logger::Log(LogLevel::WARNING, "MiniaudioEngine: Audio underflow detected (count=" +
                    std::to_string(uCount) +
                    ", isNetFin=" + std::to_string(m_isNetworkFinished.load(std::memory_order_relaxed)) +
                    ", isDrained=" + std::to_string(m_isDecodeDrained.load(std::memory_order_relaxed)) +
                    ", pcmAvailRead=" + std::to_string(m_pcmBuffer.GetAvailableRead()) +
                    ", netBufSize=" + std::to_string(GetNetworkBufferSize()) + ")");
    }
    if (m_nearEndSignaled.exchange(false, std::memory_order_acq_rel)) {
        if (OnTrackNearEnd) {
            OnTrackNearEnd();
        }
    }

    if (m_finishedSignaled.exchange(false, std::memory_order_acq_rel)) {
        if (OnTrackFinished) {
            OnTrackFinished();
        }
    }

    if (m_wasBufferPaused.load(std::memory_order_relaxed)) {
        size_t currentBuf = GetTotalNetworkBufferBytes();
        if (currentBuf < 512 * 1024) {
            m_wasBufferPaused.store(false, std::memory_order_release);
            if (OnBufferLowWatermark) {
                OnBufferLowWatermark();
            }
        }
    }
}

void MiniaudioEngine::InitEqualizer() {
    LoadEqualizerConfig();

    for (size_t b = 0; b < EQ_NUM_BANDS; ++b) {
        ma_peak2_config config = ma_peak2_config_init(
            ma_format_f32,
            2,
            SAMPLE_RATE,
            static_cast<double>(m_eqGains[b]),
            EQ_Q,
            EQ_FREQUENCIES[b]
        );
        ma_result res = ma_peak2_init(&config, nullptr, &m_eqFilters[b]);
        if (res != MA_SUCCESS) {
            Logger::Log(LogLevel::ERROR, "Miniaudio: Failed to init EQ filter for band " + std::to_string(b));
        }
    }
    m_eqFiltersInitialized = true;
    Logger::Log(LogLevel::INFO, "Miniaudio: 10-band equalizer initialized (f32 DSP).");
}

void MiniaudioEngine::SetEqualizerEnabled(bool enabled) {
    std::string preset;
    std::array<float, EQ_NUM_BANDS> gains{};
    {
        std::lock_guard<std::mutex> lock(m_audioMutex);
        m_eqEnabled.store(enabled, std::memory_order_relaxed);
        preset = m_eqPreset;
        gains = m_eqGains;
    }
    SaveEqualizerConfig(enabled, preset, gains);
}

bool MiniaudioEngine::IsEqualizerEnabled() const {
    return m_eqEnabled.load(std::memory_order_relaxed);
}

void MiniaudioEngine::SetEqualizerBandGain(int bandIndex, float gainDb) {
    if (bandIndex < 0 || bandIndex >= static_cast<int>(EQ_NUM_BANDS)) return;
    gainDb = std::clamp(gainDb, -12.0f, 12.0f);

    bool enabled = false;
    std::string preset;
    std::array<float, EQ_NUM_BANDS> gains{};
    {
        std::lock_guard<std::mutex> lock(m_audioMutex);
        m_eqGains[bandIndex] = gainDb;

        if (m_eqFiltersInitialized) {
            ma_peak2_config config = ma_peak2_config_init(
                ma_format_f32,
                2,
                SAMPLE_RATE,
                static_cast<double>(gainDb),
                EQ_Q,
                EQ_FREQUENCIES[bandIndex]
            );
            ma_peak2_reinit(&config, &m_eqFilters[bandIndex]);
        }
        enabled = m_eqEnabled.load(std::memory_order_relaxed);
        preset = m_eqPreset;
        gains = m_eqGains;
    }
    SaveEqualizerConfig(enabled, preset, gains);
}

float MiniaudioEngine::GetEqualizerBandGain(int bandIndex) const {
    if (bandIndex < 0 || bandIndex >= static_cast<int>(EQ_NUM_BANDS)) return 0.0f;
    std::lock_guard<std::mutex> lock(m_audioMutex);
    return m_eqGains[bandIndex];
}

void MiniaudioEngine::SetEqualizerBands(const std::vector<float>& gainsDb) {
    bool enabled = false;
    std::string preset;
    std::array<float, EQ_NUM_BANDS> gains{};
    {
        std::lock_guard<std::mutex> lock(m_audioMutex);
        for (size_t b = 0; b < EQ_NUM_BANDS && b < gainsDb.size(); ++b) {
            float gain = std::clamp(gainsDb[b], -12.0f, 12.0f);
            m_eqGains[b] = gain;
            if (m_eqFiltersInitialized) {
                ma_peak2_config config = ma_peak2_config_init(
                    ma_format_f32,
                    2,
                    SAMPLE_RATE,
                    static_cast<double>(gain),
                    EQ_Q,
                    EQ_FREQUENCIES[b]
                );
                ma_peak2_reinit(&config, &m_eqFilters[b]);
            }
        }
        enabled = m_eqEnabled.load(std::memory_order_relaxed);
        preset = m_eqPreset;
        gains = m_eqGains;
    }
    SaveEqualizerConfig(enabled, preset, gains);
}

std::vector<float> MiniaudioEngine::GetEqualizerBands() const {
    std::lock_guard<std::mutex> lock(m_audioMutex);
    return std::vector<float>(m_eqGains.begin(), m_eqGains.end());
}

void MiniaudioEngine::SetEqualizerPreset(const std::string& presetName) {
    bool enabled = false;
    std::string preset;
    std::array<float, EQ_NUM_BANDS> gains{};
    {
        std::lock_guard<std::mutex> lock(m_audioMutex);
        m_eqPreset = presetName;
        enabled = m_eqEnabled.load(std::memory_order_relaxed);
        preset = m_eqPreset;
        gains = m_eqGains;
    }
    SaveEqualizerConfig(enabled, preset, gains);
}

std::string MiniaudioEngine::GetEqualizerPreset() const {
    std::lock_guard<std::mutex> lock(m_audioMutex);
    return m_eqPreset;
}

void MiniaudioEngine::SaveEqualizerConfig(bool enabled, const std::string& preset, const std::array<float, EQ_NUM_BANDS>& gains) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.beginGroup("Equalizer");
    settings.setValue("Enabled", enabled);
    settings.setValue("Preset", QString::fromStdString(preset));
    QStringList gainsList;
    for (size_t b = 0; b < EQ_NUM_BANDS; ++b) {
        gainsList.append(QString::number(gains[b], 'f', 1));
    }
    settings.setValue("Bands", gainsList.join(","));
    settings.endGroup();
}

void MiniaudioEngine::LoadEqualizerConfig() {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.beginGroup("Equalizer");
    m_eqEnabled.store(settings.value("Enabled", false).toBool(), std::memory_order_relaxed);
    m_eqPreset = settings.value("Preset", "Flat").toString().toStdString();
    QString bandsStr = settings.value("Bands", "").toString();
    settings.endGroup();

    if (!bandsStr.isEmpty()) {
        QStringList parts = bandsStr.split(",");
        for (int i = 0; i < parts.size() && i < static_cast<int>(EQ_NUM_BANDS); ++i) {
            bool ok = false;
            float val = parts[i].trimmed().toFloat(&ok);
            if (ok) {
                m_eqGains[i] = std::clamp(val, -12.0f, 12.0f);
            }
        }
    } else {
        m_eqGains.fill(0.0f);
    }
}

void MiniaudioEngine::SetNormalizationEnabled(bool enabled) {
    m_isNormalizationEnabled.store(enabled, std::memory_order_release);
    if (!enabled) {
        std::lock_guard<std::mutex> lock(m_audioMutex);
        m_normGain = 1.0f;
        m_currentTrackGain.store(1.0f, std::memory_order_release);
    }
}

bool MiniaudioEngine::IsNormalizationEnabled() const {
    return m_isNormalizationEnabled.load(std::memory_order_acquire);
}

void MiniaudioEngine::SetTrackPrecalculatedGain(float gain) {
    std::lock_guard<std::mutex> lock(m_audioMutex);
    float clamped = std::clamp(gain, 0.80f, 1.35f);
    m_currentTrackGain.store(clamped, std::memory_order_release);
    m_normGain = clamped;
    m_gainLocked.store(true, std::memory_order_release);
    m_analyzedFramesCount = 0;
    m_initialSumSq = 0.0;
    m_initialSamples = 0;
    m_totalTrackSumSq = 0.0;
    m_totalTrackSamples = 0;
}

void MiniaudioEngine::ResetTrackNormalization(const std::string& trackId) {
    std::lock_guard<std::mutex> lock(m_audioMutex);
    m_currentNormalizedTrackId = trackId;
    m_currentTrackGain.store(1.0f, std::memory_order_release);
    m_normGain = 1.0f;
    m_gainLocked.store(false, std::memory_order_release);
    m_analyzedFramesCount = 0;
    m_initialSumSq = 0.0;
    m_initialSamples = 0;
    m_totalTrackSumSq = 0.0;
    m_totalTrackSamples = 0;
}

float MiniaudioEngine::CalculateCurrentRmsUnlocked() const {
    if (m_totalTrackSamples == 0) return 0.0f;
    return static_cast<float>(std::sqrt(m_totalTrackSumSq / static_cast<double>(m_totalTrackSamples)));
}

float MiniaudioEngine::GetCurrentTrackCalculatedGain() const {
    std::lock_guard<std::mutex> lock(m_audioMutex);
    if (m_totalTrackSamples == 0) return 1.0f;
    float rms = CalculateCurrentRmsUnlocked();
    if (rms <= 0.01f) return 1.0f;
    constexpr float targetRms = 0.28f; // ~ -11 LUFS
    float gain = targetRms / rms;
    return std::clamp(gain, 0.80f, 1.35f);
}

float MiniaudioEngine::GetCurrentTrackCalculatedRms() const {
    std::lock_guard<std::mutex> lock(m_audioMutex);
    return CalculateCurrentRmsUnlocked();
}
