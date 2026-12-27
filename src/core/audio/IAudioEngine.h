#pragma once
#include <string>
#include <vector>
#include <functional>

class IAudioEngine {
public:
    virtual ~IAudioEngine() = default;

    // Основные методы плеера
    virtual bool Init() = 0;
    virtual bool PlayStream(const std::string& url, int durationSec, bool crossfade, const std::string& trackId) = 0;
    virtual void Pause() = 0;
    virtual void Resume() = 0;
    virtual void SetVolume(float volume) = 0;
    virtual void SetPositionSeconds(double pos) = 0;

    // Геттеры
    virtual float GetVolume() const = 0;
    virtual bool IsPlaying() const = 0;
    virtual double GetPositionSeconds() const = 0;
    virtual double GetLengthSeconds() const = 0;
    virtual std::vector<float> GetSpectrumData() = 0;
    virtual void ClearBuffers(bool crossfade = false, int nextDurationSec = 0) = 0;
    virtual void SetNetworkSkipSeconds(double seconds) {}

    virtual void PushNetworkData(const uint8_t* data, size_t size) { (void)data; (void)size; }
    virtual void SetNetworkStreamFinished() {}
    virtual size_t GetNetworkBufferSize() const { return 0; }
    virtual void PollEvents() {}

    // Кроссфейд (плавный переход)
    virtual void SetCrossfadeEnabled(bool enabled) { (void)enabled; }
    virtual bool IsCrossfadeEnabled() const { return false; }
    virtual void SetCrossfadeDurationMs(int ms) { (void)ms; }
    virtual int GetCrossfadeDurationMs() const { return 3000; }
    virtual void PrepareCrossfade() {}

    // Эквалайзер (DSP biquad)
    virtual void SetEqualizerEnabled(bool enabled) { (void)enabled; }
    virtual bool IsEqualizerEnabled() const { return false; }
    virtual void SetEqualizerBandGain(int bandIndex, float gainDb) { (void)bandIndex; (void)gainDb; }
    virtual float GetEqualizerBandGain(int bandIndex) const { (void)bandIndex; return 0.0f; }
    virtual void SetEqualizerBands(const std::vector<float>& gainsDb) { (void)gainsDb; }
    virtual std::vector<float> GetEqualizerBands() const { return std::vector<float>(10, 0.0f); }
    virtual void SetEqualizerPreset(const std::string& presetName) { (void)presetName; }
    virtual std::string GetEqualizerPreset() const { return "Flat"; }

    // Выравнивание громкости (Нормализация)
    virtual void SetNormalizationEnabled(bool enabled) { (void)enabled; }
    virtual bool IsNormalizationEnabled() const { return false; }
    virtual void SetTrackPrecalculatedGain(float gain) { (void)gain; }
    virtual void ResetTrackNormalization(const std::string& trackId = "") { (void)trackId; }
    virtual float GetCurrentTrackCalculatedGain() const { return 1.0f; }
    virtual float GetCurrentTrackCalculatedRms() const { return 0.0f; }

    virtual void SetBufferPaused(bool paused) { (void)paused; }

    std::function<void()> OnTrackNearEnd;
    std::function<void()> OnTrackFinished;
    std::function<void()> OnBufferLowWatermark;
    std::function<void(double)> OnNetworkSeekRequested;

    std::function<void(const std::string&)> OnPlaybackError;
};