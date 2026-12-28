#pragma once
#include "core/audio/IAudioEngine.h"
#include "miniaudio.h"
#include "minimp3.h"
#include "utils/buffer/RingBuffer.h"
#include "aacdecoder_lib.h"
#include "utils/parser/MpegTsDemuxer.h"
#include <core/audio/fourierTransform/FourierTransform.h>

#include <string>
#include <atomic>
#include <vector>
#include <array>
#include <mutex>
#include <memory>
#include <thread>
#include <condition_variable>


class MiniaudioEngine : public IAudioEngine {
public:
    MiniaudioEngine();
    ~MiniaudioEngine() override;

    bool Init() override;
    bool PlayStream(const std::string& url, int durationSec, bool crossfade, const std::string& trackId) override;
    void Pause() override;
    void Resume() override;
    void SetVolume(float volume) override;
    void SetPositionSeconds(double pos) override;

    float GetVolume() const override;
    bool IsPlaying() const override;
    double GetPositionSeconds() const override;
    double GetLengthSeconds() const override;
    std::vector<float> GetSpectrumData() override;

    // Метод, куда NetworkStreamer будет пушить скачанные байты AAC
    void PushNetworkData(const uint8_t* data, size_t size) override;
    void ClearBuffers(bool crossfade = false, int nextDurationSec = 0) override;
    void PollEvents() override;
    size_t GetNetworkBufferSize() const override;
    void SetBufferPaused(bool paused) override {
        m_wasBufferPaused.store(paused, std::memory_order_release);
    }

    void SetNetworkSkipSeconds(double seconds) override {
        m_networkDiscardFrames = static_cast<ma_uint64>(seconds * SAMPLE_RATE);
    }

    void SetNetworkStreamFinished() override {
        {
            std::lock_guard<std::mutex> lock(m_networkMutex);
            m_isNetworkFinished = true;
        }
        m_decodeCv.notify_all();
    }

    void SetCrossfadeEnabled(bool enabled) override { m_isCrossfadeEnabled.store(enabled, std::memory_order_release); }
    bool IsCrossfadeEnabled() const override { return m_isCrossfadeEnabled.load(std::memory_order_acquire); }
    void SetCrossfadeDurationMs(int ms) override { m_crossfadeDurationMs.store(ms, std::memory_order_release); }
    int GetCrossfadeDurationMs() const override { return m_crossfadeDurationMs.load(std::memory_order_acquire); }
    void PrepareCrossfade() override;

    void SetEqualizerEnabled(bool enabled) override;
    bool IsEqualizerEnabled() const override;
    void SetEqualizerBandGain(int bandIndex, float gainDb) override;
    float GetEqualizerBandGain(int bandIndex) const override;
    void SetEqualizerBands(const std::vector<float>& gainsDb) override;
    std::vector<float> GetEqualizerBands() const override;
    void SetEqualizerPreset(const std::string& presetName) override;
    std::string GetEqualizerPreset() const override;

    void SetNormalizationEnabled(bool enabled) override;
    bool IsNormalizationEnabled() const override;
    void SetTrackPrecalculatedGain(float gain) override;
    void ResetTrackNormalization(const std::string& trackId = "") override;
    float GetCurrentTrackCalculatedGain() const override;
    float GetCurrentTrackCalculatedRms() const override;

    static constexpr int SAMPLE_RATE = 44100;

private:
    struct DecoderDeleter {
        void operator()(ma_decoder* dec) const {
            if (dec) {
                ma_decoder_uninit(dec);
                delete dec;
            }
        }
    };

    static void DataCallback(ma_device* pDevice, void* pOutput, const void* pInput, ma_uint32 frameCount);
    void DecodeAACFrames();   // функция для декодирования ADTS пакетов
    void InitiateCrossfade(std::unique_ptr<ma_decoder, DecoderDeleter>& deferredDecoder); // Вспомогательный метод кроссфейда
    void StopFadeOut(std::unique_ptr<ma_decoder, DecoderDeleter>& deferredDecoder);       // Вспомогательный метод очистки затухания
    void DecodeLoop();

    ma_device m_device;
    std::thread m_decodeThread;
    std::atomic<bool> m_isDecoding{false};
    std::condition_variable m_decodeCv;
    std::vector<int16_t> m_mainBuffer;
    std::vector<int16_t> m_fadeOutBuffer;
    std::vector<float> m_mixBuffer;                                 // Буфер для микширования и 32-bit float DSP эквалайзера
    bool m_isDeviceInitialized = false;
    std::atomic<float> m_volume{1.0f};
    std::atomic<bool> m_isPlaying = false;
    std::unique_ptr<ma_decoder, DecoderDeleter> m_decoder;          // Декодер для чтения файлов
    bool m_isDecoderInitialized = false;                            // Флаг состояния декодера
    mutable std::mutex m_audioMutex;                                // Защита от конфликта потоков

    std::mutex m_decoderMutex;                                      // Защита декодеров (AAC/MP3) от одновременного ресета
    HANDLE_AACDECODER m_aacDecoder = nullptr;                       // Указатель на FDK-AAC декодер
    RingBuffer m_pcmBuffer;                                         // Потокобезопасный буфер для PCM
    std::vector<uint8_t> m_aacBuffer;                               // Временный буфер для сырых скачанных данных
    mutable std::mutex m_networkMutex;                              // Защита буфера скачивания
    std::atomic<size_t> m_atomicAacBufferSize{0};                   // Неблокирующий размер m_aacBuffer (под m_networkMutex)
    std::atomic<size_t> m_atomicMp3RemainingBytes{0};               // Неблокирующий остаток m_mp3Buffer (под m_decoderMutex)
    size_t GetTotalNetworkBufferBytes() const {
        return m_atomicAacBufferSize.load(std::memory_order_relaxed) +
               m_atomicMp3RemainingBytes.load(std::memory_order_relaxed);
    }
    std::atomic<ma_uint64> m_playbackFrameCount{0};
    std::atomic<uint64_t> m_seekGeneration{0};
    std::atomic<uint64_t> m_currentDecodeGen{0};
    std::atomic<bool> m_isPrebuffering{true};

    // --- ПЕРЕМЕННЫЕ КРОССФЕЙДА И ТАЙМИНГОВ ---
    std::atomic<bool> m_isCrossfadeEnabled{false};
    std::atomic<int> m_crossfadeDurationMs{3000};
    std::atomic<int> m_currentDurationSec{0};
    bool m_nearEndTriggered = false;
    bool m_finishedTriggered = false;
    std::atomic<bool> m_nearEndSignaled{false};
    std::atomic<bool> m_finishedSignaled{false};
    std::atomic<bool> m_seekedNearEnd{false};

    bool m_isCrossfading = false;
    bool m_crossfadeBlendStarted = false;
    float m_fadeOutStartScale = 1.0f;
    ma_uint32 m_crossfadeFramesTotal = 0;
    ma_uint32 m_crossfadeFramesRemaining = 0;

    bool m_fadeOutIsLocal = false;
    std::unique_ptr<ma_decoder, DecoderDeleter> m_fadeOutDecoder;
    std::vector<int16_t> m_fadeOutPcm;
    size_t m_fadeOutPcmReadPos = 0;
    std::atomic<bool> m_fadeOutCleanupPending{false};
    std::atomic<uint32_t> m_underflowCount{0};
    uint32_t m_loggedUnderflowCount{0};
    // -----------------------------------------

    void DecodeAacPayload(const uint8_t* payload, size_t payloadSize);
    void DecodeMp3Payload(const uint8_t* payload, size_t payloadSize);

    // --- РЕСЕМПЛЕР СЕТЕВОГО ПОТОКА ---
    void EnsureResampler(ma_uint32 inSampleRate);
    void CleanupResampler();
    ma_resampler m_resampler;
    bool m_isResamplerInitialized = false;
    ma_uint32 m_currentInputSampleRate = 0;
    std::mutex m_resamplerMutex;

    mp3dec_t m_mp3Decoder;
    std::vector<uint8_t> m_mp3Buffer;
    size_t m_mp3ReadOffset = 0;
    MpegTsDemuxer m_demuxer;
    std::atomic<bool> m_demuxerResetRequested{false};
    std::atomic<bool> m_demuxerPreserveFormat{false};

    // --- ПЕРЕМЕННЫЕ ВИЗУАЛИЗАТОРА ---
    static constexpr size_t FFT_SIZE = 256;
    mutable std::mutex m_spectrumMutex;
    std::vector<float> m_recentSamples = std::vector<float>(FFT_SIZE, 0.0f);
    std::array<double, FFT_SIZE> m_hannWindow{};
    std::vector<Complex> m_fftComplexData;

    std::string m_currentTrackId;
    std::atomic<ma_uint64> m_networkDiscardFrames{0};

    std::atomic<bool> m_isNetworkFinished{false};
    std::atomic<bool> m_isDecodeDrained{false};
    std::atomic<bool> m_wasBufferPaused{false};

    FastFourierTransform m_fft{FFT_SIZE};
    
    // --- ПЕРЕМЕННЫЕ ЭКВАЛАЙЗЕРА ---
    static constexpr size_t EQ_NUM_BANDS = 10;
    static constexpr double EQ_FREQUENCIES[EQ_NUM_BANDS] = {
        31.0, 62.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0, 16000.0
    };
    static constexpr double EQ_Q = 1.414;

    void InitEqualizer();
    void SaveEqualizerConfig(bool enabled, const std::string& preset, const std::array<float, EQ_NUM_BANDS>& gains);
    void LoadEqualizerConfig();
    float CalculateCurrentRmsUnlocked() const;

    std::atomic<bool> m_eqEnabled{false};
    std::string m_eqPreset = "Flat";
    std::array<float, EQ_NUM_BANDS> m_eqGains{};
    std::array<ma_peak2, EQ_NUM_BANDS> m_eqFilters{};
    bool m_eqFiltersInitialized = false;

    // --- ПЕРЕМЕННЫЕ ВЫРАВНИВАНИЯ ГРОМКОСТИ (НОРМАЛИЗАЦИЯ) ---
    std::atomic<bool> m_isNormalizationEnabled{true};
    std::atomic<float> m_currentTrackGain{1.0f};
    std::atomic<bool> m_gainLocked{false};
    float m_normGain{1.0f};
    float m_fadeOutNormGain{1.0f};
    float m_prevTrackNormGain{1.0f};
    bool m_hasPendingNormTransition{false};
    uint32_t m_analyzedFramesCount{0};
    double m_initialSumSq{0.0};
    uint64_t m_initialSamples{0};
    double m_totalTrackSumSq{0.0};
    uint64_t m_totalTrackSamples{0};
    std::string m_currentNormalizedTrackId;

#ifdef VKAP_CROSSFADE_DIAG
    // --- НЕБЛОКИРУЮЩАЯ ДИАГНОСТИКА КРОССФЕЙДА (VKAP_CROSSFADE_DIAG) ---
    struct DiagTransitionMetrics {
        const char* sourceCall = "none";
        uint32_t clearCallCount = 0;
        int64_t waitDecUs = 0;
        int64_t waitNetUs = 0;
        int64_t waitAudioUs = 0;
        int64_t holdAudioUs = 0;
        int64_t initiateXfadeUs = 0;
        int64_t aacReopenUs = 0;
        double fadeOutPcmMs = 0.0;
        float normGainBefore = 1.0f;
        float normGainAfter = 1.0f;
        bool normEnabled = false;
        bool hasMetrics = false;
    };

    void DiagRecordOutputLockFree(const int16_t* interleavedPcm, ma_uint32 frameCount);
    void DiagDumpCaptureWav();
    void DiagResetTransitionCounters();

    std::atomic<uint64_t> m_lockMissCount{0};
    std::atomic<uint64_t> m_lockMissFrames{0};
    std::atomic<uint32_t> m_consecutiveLockMisses{0};
    std::atomic<uint32_t> m_maxConsecutiveLockMisses{0};

    std::atomic<uint64_t> m_xfadePrebufZeroFrames{0};
    std::atomic<uint64_t> m_xfadeElapsedFrames{0};
    std::atomic<int64_t> m_xfadeFirstMainFrameOffset{-1};
    std::atomic<float> m_xfadeFirstMainVol{0.0f};
    std::atomic<uint64_t> m_xfadeOutUnderrunFrames{0};
    std::atomic<bool> m_xfadeDiagActive{false};
    std::atomic<bool> m_xfadeDiagReady{false};
    std::atomic<bool> m_xfadeInCallbackActive{false};

    DiagTransitionMetrics m_diagMetrics;

    static constexpr size_t DIAG_CAPTURE_SECONDS = 10;
    static constexpr size_t DIAG_CAPTURE_POST_SECONDS = 4;
    static constexpr size_t DIAG_CAPTURE_RING_SAMPLES = SAMPLE_RATE * 2 * DIAG_CAPTURE_SECONDS;
    std::vector<int16_t> m_diagCaptureRing;
    std::atomic<uint64_t> m_diagCaptureTotalSamples{0};
    std::atomic<int> m_diagCaptureState{0}; // 0=Recording, 1=PostTriggerCounting, 2=FrozenReadyToDump
    std::atomic<uint64_t> m_diagCaptureFreezeTarget{0};
#endif
};