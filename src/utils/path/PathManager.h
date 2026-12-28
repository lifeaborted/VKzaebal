#pragma once
#include <QString>
#include <string>

class PathManager {
public:
    static void Init();

    static QString GetAppDataDir();
    static QString GetDownloadsDir();
    static QString GetCustomDownloadsDir();
    static void SetSessionDownloadsDir(const QString& dir);
    static QString GetLyricsDir();
    static QString GetLogsDir();
    static QString GetTempDir();
    static QString GetCacheDir();
    static QString GetCoversDir();
    static QString GetAudioCacheDir();
    static void EnforceCacheLimit(const QString& dirPath, int maxMb);
    static bool TouchFile(const QString& filePath);
    static qint64 GetDirectorySizeBytes(const QString& dirPath);

    static QString GetDbPath();
    static QString GetConfigPath();
    static QString GetPlaylistExportPath(const QString& filename = QString());
    static QString GetLogFilePath();

    static QString GetDownloadFilePath(const std::string& safeFilename, const QString& ext, const QString& customDir = QString());
    static QString GetLyricsFilePath(const std::string& artist, const std::string& title, bool isNewFile = false);

    static QString GetUltimateConfigPath();
    static QString GetTuiThemeConfigPath();
    static void InvalidateConfigCache();

private:
    static QString s_appDataDir;
    static QString s_downloadsDir;
    static QString s_sessionDownloadsDir;
    static QString s_lyricsDir;
    static QString s_logsDir;
    static QString s_tempDir;
    static QString s_cacheDir;
    static QString s_coversDir;
    static QString s_audioCacheDir;
    static QString s_cachedCustomDownloadsDir;
    static bool s_customDownloadsDirCached;
    static bool s_initialized;
};
