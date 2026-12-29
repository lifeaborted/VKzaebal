#pragma once

#include <QString>
#include <string>

class ConfigurationService {
public:
    ConfigurationService();
    ~ConfigurationService() = default;

    void EnsureDefaultConfig();

    std::string GetActiveSource() const;
    void SetActiveSource(const std::string& source);

    bool GetShuffle() const;
    void SetShuffle(bool shuffle);

    int GetRepeatMode() const;
    void SetRepeatMode(int mode);

    float GetVolume() const;
    void SetVolume(float vol);

    bool GetAutoPlay() const;
    void SetAutoPlay(bool autoPlay);

    bool GetLoudnessNormalizationEnabled() const;
    void SetLoudnessNormalizationEnabled(bool enabled);

    bool GetCrossfadeEnabled() const;
    void SetCrossfadeEnabled(bool enabled);

    int GetCrossfadeDurationMs() const;
    void SetCrossfadeDurationMs(int ms);

    int GetSavePositionMode() const;
    void SetSavePositionMode(int mode);

    bool GetShowVisualizer() const;
    void SetShowVisualizer(bool show);

    QString GetDownloadsPath() const;
    void SetDownloadsPath(const QString& path);

    int GetDiskCacheSizeMb() const;
    void SetDiskCacheSizeMb(int mb);

    int GetCoversCacheMaxMb() const;
    void SetCoversCacheMaxMb(int mb);

    bool GetAudioDiskCacheEnabled() const;
    void SetAudioDiskCacheEnabled(bool enabled);

    int GetAudioDiskCacheMaxMb() const;
    void SetAudioDiskCacheMaxMb(int mb);

    int GetSeekStepSeconds() const;
    void SetSeekStepSeconds(int seconds);

    bool GetGaplessPlayback() const;
    void SetGaplessPlayback(bool enabled);

    bool GetAutoScroll() const;
    void SetAutoScroll(bool enabled);

    bool GetJumpToSourceTrack() const;
    void SetJumpToSourceTrack(bool enabled);

    QString GetThemeBaseColor() const;
    void SetThemeBaseColor(const QString& color);

    QString GetThemeSurfaceColor() const;
    void SetThemeSurfaceColor(const QString& color);

    QString GetThemeGlassColor() const;
    void SetThemeGlassColor(const QString& color);

    QString GetThemeAccentColor() const;
    void SetThemeAccentColor(const QString& color);

    bool GetAmbientGlowEnabled() const;
    void SetAmbientGlowEnabled(bool enabled);

    bool GetHapticFeedbackEnabled() const;
    void SetHapticFeedbackEnabled(bool enabled);

    bool GetSourceReactiveAccentEnabled() const;
    void SetSourceReactiveAccentEnabled(bool enabled);

    bool GetOnboardingCompleted() const;
    void SetOnboardingCompleted(bool completed);

    QString GetCustomDefaultCoverPath() const;
    void SetCustomDefaultCoverPath(const QString& path);
};

