#include "ConfigurationService.h"
#include "utils/path/PathManager.h"

#include <QSettings>
#include <QFile>
#include <algorithm>

ConfigurationService::ConfigurationService() = default;

void ConfigurationService::EnsureDefaultConfig() {
    QString configPath = PathManager::GetConfigPath();
    bool fileExisted = QFile::exists(configPath);
    QSettings settings(configPath, QSettings::IniFormat);

    if (!fileExisted && settings.allKeys().isEmpty()) {
        settings.setValue("Audio/CrossfadeDurationMs", 3000);
        settings.setValue("Audio/CrossfadePlayback", false);
        settings.setValue("Audio/LoudnessNormalizationEnabled", false);
        settings.setValue("Audio/HeadroomV2Migrated", true);
        settings.setValue("Session/Volume", 1.0f);
        settings.setValue("Session/Shuffle", false);
        settings.setValue("Session/AutoPlay", false);
        settings.setValue("Session/Repeat", 1);
        settings.setValue("Playback/SavePosition", 2);
        settings.setValue("General/source", "VK");
        settings.setValue("Ui/ShowVisualizer", true);
        settings.setValue("Downloads/Path", "");
        settings.setValue("Network/DiskCacheSizeMb", 100);
        settings.setValue("Playback/SeekStepSeconds", 5);
        settings.setValue("UI/HapticFeedbackEnabled", true);
        settings.setValue("UI/SourceReactiveAccentEnabled", false);
        settings.setValue("UI/OnboardingCompleted", false);
        settings.sync();
    } else {
        if (!settings.contains("Session/Volume")) {
            settings.setValue("Session/Volume", 1.0f);
        }
        if (!settings.contains("Session/Shuffle")) {
            settings.setValue("Session/Shuffle", false);
        }
        if (!settings.contains("Network/DiskCacheSizeMb")) {
            settings.setValue("Network/DiskCacheSizeMb", 100);
        }
        if (!settings.contains("Downloads/Path")) {
            settings.setValue("Downloads/Path", "");
        }
        if (!settings.contains("Playback/SavePosition")) {
            settings.setValue("Playback/SavePosition", 2);
        }
        if (!settings.contains("Playback/AutoScroll")) {
            settings.setValue("Playback/AutoScroll", true);
        }
        if (!settings.contains("Playback/JumpToSourceTrack")) {
            settings.setValue("Playback/JumpToSourceTrack", true);
        }
        if (!settings.contains("Audio/CrossfadeDurationMs")) {
            settings.setValue("Audio/CrossfadeDurationMs", 3000);
        }
        if (!settings.contains("Audio/CrossfadePlayback")) {
            settings.setValue("Audio/CrossfadePlayback", false);
        }
        if (!settings.contains("Audio/LoudnessNormalizationEnabled")) {
            settings.setValue("Audio/LoudnessNormalizationEnabled", false);
        }
        if (!settings.value("Audio/HeadroomV2Migrated", false).toBool()) {
            settings.setValue("Audio/LoudnessNormalizationEnabled", false);
#if defined(Q_OS_ANDROID)
            settings.setValue("Session/Volume", 1.0f);
#endif
            settings.setValue("Audio/HeadroomV2Migrated", true);
        }
        if (!settings.contains("UI/HapticFeedbackEnabled")) {
            settings.setValue("UI/HapticFeedbackEnabled", true);
        }
        if (!settings.contains("UI/SourceReactiveAccentEnabled")) {
            settings.setValue("UI/SourceReactiveAccentEnabled", false);
        }
        if (!settings.contains("UI/OnboardingCompleted")) {
            settings.setValue("UI/OnboardingCompleted", false);
        }
        if (settings.contains("Session/Position")) {
            settings.remove("Session/Position");
        }
        if (settings.contains("Session/CurrentTrackIndex")) {
            settings.remove("Session/CurrentTrackIndex");
        }
        settings.sync();
    }

    QString ultimatePath = PathManager::GetUltimateConfigPath();
    if (!QFile::exists(ultimatePath)) {
        QSettings defaultUltimate(ultimatePath, QSettings::IniFormat);
        defaultUltimate.setValue("Visualizer/Height", 10);
        defaultUltimate.setValue("Visualizer/Width", 0);
        defaultUltimate.setValue("Visualizer/BarWidth", 2);
        defaultUltimate.setValue("Visualizer/BarSpacing", 1);
        defaultUltimate.setValue("Visualizer/BlockSpacing", 1);
        defaultUltimate.setValue("Visualizer/DrawBorders", true);
        defaultUltimate.setValue("Visualizer/Layout", "Visualizer,ProgressBar,TrackInfo");
        defaultUltimate.setValue("Visualizer/PaddingLeft", 2);
        defaultUltimate.setValue("Visualizer/Color", "gradient");
        defaultUltimate.setValue("Visualizer/GradientColors", "#32FF96,#F0B432,#FF5050");
        defaultUltimate.setValue("Background/Enabled", false);
        defaultUltimate.setValue("Background/Color", "gradient");
        defaultUltimate.setValue("Background/GradientColors", "#1E1E1E,#000000");
        defaultUltimate.setValue("Visualizer/Framerate", 30);
        defaultUltimate.setValue("Visualizer/Smoothing", 0.5);
        defaultUltimate.sync();
    }
}

std::string ConfigurationService::GetActiveSource() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("General/source", "All").toString().toStdString();
}

void ConfigurationService::SetActiveSource(const std::string& source) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("General/source", QString::fromStdString(source));
    settings.sync();
}

bool ConfigurationService::GetShuffle() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Session/Shuffle", false).toBool();
}

void ConfigurationService::SetShuffle(bool shuffle) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Session/Shuffle", shuffle);
    settings.sync();
}

int ConfigurationService::GetRepeatMode() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Session/Repeat", 1).toInt();
}

void ConfigurationService::SetRepeatMode(int mode) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Session/Repeat", mode);
    settings.sync();
}

float ConfigurationService::GetVolume() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Session/Volume", 1.0f).toFloat();
}

void ConfigurationService::SetVolume(float vol) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Session/Volume", vol);
    settings.sync();
}

bool ConfigurationService::GetAutoPlay() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Session/AutoPlay", false).toBool();
}

void ConfigurationService::SetAutoPlay(bool autoPlay) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Session/AutoPlay", autoPlay);
    settings.sync();
}

bool ConfigurationService::GetLoudnessNormalizationEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/LoudnessNormalizationEnabled", false).toBool();
}

void ConfigurationService::SetLoudnessNormalizationEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/LoudnessNormalizationEnabled", enabled);
    settings.sync();
}

bool ConfigurationService::GetCrossfadeEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/CrossfadePlayback", false).toBool();
}

void ConfigurationService::SetCrossfadeEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/CrossfadePlayback", enabled);
    settings.sync();
}

int ConfigurationService::GetCrossfadeDurationMs() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/CrossfadeDurationMs", 3000).toInt();
}

void ConfigurationService::SetCrossfadeDurationMs(int ms) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/CrossfadeDurationMs", ms);
    settings.sync();
}

int ConfigurationService::GetSavePositionMode() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    QVariant val = settings.value("Playback/SavePosition", 2);
    if (val.typeId() == QMetaType::Bool) {
        return val.toBool() ? 2 : 1;
    }
    bool ok = false;
    int m = val.toInt(&ok);
    if (ok) return std::clamp(m, 0, 2);
    return 2;
}

void ConfigurationService::SetSavePositionMode(int mode) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Playback/SavePosition", mode);
    settings.sync();
}

bool ConfigurationService::GetShowVisualizer() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/ShowVisualizer", true).toBool();
}

void ConfigurationService::SetShowVisualizer(bool show) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/ShowVisualizer", show);
    settings.sync();
}

QString ConfigurationService::GetDownloadsPath() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Downloads/Path", "").toString();
}

void ConfigurationService::SetDownloadsPath(const QString& path) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Downloads/Path", path);
    settings.sync();
    PathManager::InvalidateConfigCache();
}

int ConfigurationService::GetDiskCacheSizeMb() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    int mb = settings.value("Network/DiskCacheSizeMb", 100).toInt();
    return std::clamp(mb, 10, 10000);
}

void ConfigurationService::SetDiskCacheSizeMb(int mb) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Network/DiskCacheSizeMb", std::clamp(mb, 10, 10000));
    settings.sync();
}

int ConfigurationService::GetCoversCacheMaxMb() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    int mb = settings.value("Cache/CoversMaxMb", 50).toInt();
    return std::clamp(mb, 20, 200);
}

void ConfigurationService::SetCoversCacheMaxMb(int mb) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Cache/CoversMaxMb", std::clamp(mb, 20, 200));
    settings.sync();
}

bool ConfigurationService::GetAudioDiskCacheEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/DiskCacheEnabled", false).toBool();
}

void ConfigurationService::SetAudioDiskCacheEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/DiskCacheEnabled", enabled);
    settings.sync();
}

int ConfigurationService::GetAudioDiskCacheMaxMb() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    int mb = settings.value("Audio/DiskCacheMaxMb", 300).toInt();
    return std::clamp(mb, 50, 5000);
}

void ConfigurationService::SetAudioDiskCacheMaxMb(int mb) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/DiskCacheMaxMb", std::clamp(mb, 50, 5000));
    settings.sync();
}

int ConfigurationService::GetSeekStepSeconds() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    int step = settings.value("Playback/SeekStepSeconds", 5).toInt();
    return std::clamp(step, 1, 60);
}

void ConfigurationService::SetSeekStepSeconds(int seconds) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Playback/SeekStepSeconds", std::clamp(seconds, 1, 60));
    settings.sync();
}

bool ConfigurationService::GetGaplessPlayback() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Audio/GaplessPlayback", true).toBool();
}

void ConfigurationService::SetGaplessPlayback(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Audio/GaplessPlayback", enabled);
    settings.sync();
}

bool ConfigurationService::GetAutoScroll() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Playback/AutoScroll", true).toBool();
}

void ConfigurationService::SetAutoScroll(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Playback/AutoScroll", enabled);
    settings.sync();
}

bool ConfigurationService::GetJumpToSourceTrack() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Playback/JumpToSourceTrack", true).toBool();
}

void ConfigurationService::SetJumpToSourceTrack(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Playback/JumpToSourceTrack", enabled);
    settings.sync();
}

QString ConfigurationService::GetThemeBaseColor() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/ThemeBaseColor", "#0B0C10").toString();
}

void ConfigurationService::SetThemeBaseColor(const QString& color) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/ThemeBaseColor", color);
    settings.sync();
}

QString ConfigurationService::GetThemeSurfaceColor() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/ThemeSurfaceColor", "#15171E").toString();
}

void ConfigurationService::SetThemeSurfaceColor(const QString& color) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/ThemeSurfaceColor", color);
    settings.sync();
}

QString ConfigurationService::GetThemeGlassColor() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/ThemeGlassColor", "#181A22").toString();
}

void ConfigurationService::SetThemeGlassColor(const QString& color) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/ThemeGlassColor", color);
    settings.sync();
}

QString ConfigurationService::GetThemeAccentColor() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/ThemeAccentColor", "#47B881").toString();
}

void ConfigurationService::SetThemeAccentColor(const QString& color) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/ThemeAccentColor", color);
    settings.sync();
}

bool ConfigurationService::GetAmbientGlowEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("Ui/AmbientGlowEnabled", true).toBool();
}

void ConfigurationService::SetAmbientGlowEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("Ui/AmbientGlowEnabled", enabled);
    settings.sync();
}

bool ConfigurationService::GetHapticFeedbackEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("UI/HapticFeedbackEnabled", true).toBool();
}

void ConfigurationService::SetHapticFeedbackEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("UI/HapticFeedbackEnabled", enabled);
    settings.sync();
}

bool ConfigurationService::GetSourceReactiveAccentEnabled() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("UI/SourceReactiveAccentEnabled", false).toBool();
}

void ConfigurationService::SetSourceReactiveAccentEnabled(bool enabled) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("UI/SourceReactiveAccentEnabled", enabled);
    settings.sync();
}

bool ConfigurationService::GetOnboardingCompleted() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("UI/OnboardingCompleted", false).toBool();
}

void ConfigurationService::SetOnboardingCompleted(bool completed) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("UI/OnboardingCompleted", completed);
    settings.sync();
}

QString ConfigurationService::GetCustomDefaultCoverPath() const {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    return settings.value("UI/CustomDefaultCoverPath", "").toString();
}

void ConfigurationService::SetCustomDefaultCoverPath(const QString& path) {
    QSettings settings(PathManager::GetConfigPath(), QSettings::IniFormat);
    settings.setValue("UI/CustomDefaultCoverPath", path);
    settings.sync();
}


