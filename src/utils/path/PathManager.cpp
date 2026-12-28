#include "PathManager.h"
#include <QStandardPaths>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QDateTime>
#include <QRegularExpression>
#include <QCoreApplication>
#include <QSettings>

QString PathManager::s_appDataDir;
QString PathManager::s_downloadsDir;
QString PathManager::s_sessionDownloadsDir;
QString PathManager::s_lyricsDir;
QString PathManager::s_logsDir;
QString PathManager::s_tempDir;
QString PathManager::s_cacheDir;
QString PathManager::s_coversDir;
QString PathManager::s_audioCacheDir;
QString PathManager::s_cachedCustomDownloadsDir;
bool PathManager::s_customDownloadsDirCached = false;
bool PathManager::s_initialized = false;

void PathManager::Init() {
    if (s_initialized) return;

#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    s_appDataDir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (s_appDataDir.isEmpty()) {
        s_appDataDir = QDir::currentPath() + "/VKAudioPlayer";
    }
#else
    // На десктопе сохраняем портативность: работаем в текущей директории приложения
    s_appDataDir = QDir::currentPath();
#endif

    QDir appDir(s_appDataDir);
    if (!appDir.exists()) {
        appDir.mkpath(".");
    }

    s_downloadsDir = s_appDataDir + "/downloads";
    s_lyricsDir = s_appDataDir + "/lyrics";
    s_logsDir = s_appDataDir + "/logs";
    s_tempDir = s_appDataDir + "/temp";
    s_cacheDir = s_appDataDir + "/cache";
    s_coversDir = s_cacheDir + "/covers";
    s_audioCacheDir = s_cacheDir + "/audio";

    QDir().mkpath(s_downloadsDir);
    QDir().mkpath(s_lyricsDir);
    QDir().mkpath(s_logsDir);
    QDir().mkpath(s_tempDir);
    QDir().mkpath(s_cacheDir);
    QDir().mkpath(s_coversDir);
    QDir().mkpath(s_audioCacheDir);

    // Скрываем кэш от системного медиа-сканера Android через .nomedia
    QFile noMediaCovers(s_coversDir + "/.nomedia");
    if (!noMediaCovers.exists()) {
        if (noMediaCovers.open(QIODevice::WriteOnly)) {
            noMediaCovers.close();
        }
    }
    QFile noMediaAudio(s_audioCacheDir + "/.nomedia");
    if (!noMediaAudio.exists()) {
        if (noMediaAudio.open(QIODevice::WriteOnly)) {
            noMediaAudio.close();
        }
    }

    s_initialized = true;
}

QString PathManager::GetAppDataDir() {
    if (!s_initialized) Init();
    return s_appDataDir;
}

QString PathManager::GetCustomDownloadsDir() {
    if (s_customDownloadsDirCached) {
        return s_cachedCustomDownloadsDir;
    }
    QSettings settings(GetConfigPath(), QSettings::IniFormat);
    QString path = settings.value("Downloads/Path", "").toString().trimmed();
    if (!path.isEmpty()) {
        s_cachedCustomDownloadsDir = QDir::cleanPath(path);
    } else {
        s_cachedCustomDownloadsDir.clear();
    }
    s_customDownloadsDirCached = true;
    return s_cachedCustomDownloadsDir;
}

void PathManager::InvalidateConfigCache() {
    s_customDownloadsDirCached = false;
    s_cachedCustomDownloadsDir.clear();
}

void PathManager::SetSessionDownloadsDir(const QString& dir) {
    if (!dir.isEmpty()) {
        s_sessionDownloadsDir = QDir::cleanPath(dir.trimmed());
    } else {
        s_sessionDownloadsDir.clear();
    }
}

QString PathManager::GetDownloadsDir() {
    if (!s_initialized) Init();
    QString custom = GetCustomDownloadsDir();
    if (!custom.isEmpty()) {
        QDir().mkpath(custom);
        return custom;
    }
    if (!s_sessionDownloadsDir.isEmpty()) {
        QDir().mkpath(s_sessionDownloadsDir);
        return s_sessionDownloadsDir;
    }
    return s_downloadsDir;
}

QString PathManager::GetLyricsDir() {
    if (!s_initialized) Init();
    return s_lyricsDir;
}

QString PathManager::GetLogsDir() {
    if (!s_initialized) Init();
    return s_logsDir;
}

QString PathManager::GetTempDir() {
    if (!s_initialized) Init();
    return s_tempDir;
}

QString PathManager::GetCacheDir() {
    if (!s_initialized) Init();
    return s_cacheDir;
}

QString PathManager::GetCoversDir() {
    if (!s_initialized) Init();
    return s_coversDir;
}

QString PathManager::GetAudioCacheDir() {
    if (!s_initialized) Init();
    return s_audioCacheDir;
}

void PathManager::EnforceCacheLimit(const QString& dirPath, int maxMb) {
    if (maxMb <= 0) return;
    QDir dir(dirPath);
    if (!dir.exists()) return;

    QFileInfoList list = dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot, QDir::Time | QDir::Reversed);
    qint64 totalBytes = 0;
    for (const QFileInfo& fi : list) {
        if (fi.fileName() == ".nomedia") continue;
        totalBytes += fi.size();
    }
    qint64 maxBytes = static_cast<qint64>(maxMb) * 1024 * 1024;
    for (const QFileInfo& fi : list) {
        if (totalBytes <= maxBytes) break;
        if (fi.fileName() == ".nomedia") continue;
        qint64 sz = fi.size();
        if (QFile::remove(fi.absoluteFilePath())) {
            totalBytes -= sz;
        }
    }
}

bool PathManager::TouchFile(const QString& filePath) {
    if (filePath.isEmpty() || !QFile::exists(filePath)) return false;
    QFile file(filePath);
    return file.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
}

qint64 PathManager::GetDirectorySizeBytes(const QString& dirPath) {
    QDir dir(dirPath);
    if (!dir.exists()) return 0;
    qint64 total = 0;
    QDirIterator it(dirPath, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        if (it.fileName() == ".nomedia") continue;
        total += it.fileInfo().size();
    }
    return total;
}

QString PathManager::GetDbPath() {
    return GetAppDataDir() + "/player_data.db";
}

QString PathManager::GetConfigPath() {
    return GetAppDataDir() + "/config.ini";
}

QString PathManager::GetPlaylistExportPath(const QString& filename) {
    QString fname = filename.isEmpty() ? "playlist.txt" : filename;
    return GetAppDataDir() + "/" + fname;
}

QString PathManager::GetLogFilePath() {
    return GetLogsDir() + "/app.log";
}

QString PathManager::GetDownloadFilePath(const std::string& safeFilename, const QString& ext, const QString& customDir) {
    QString extension = ext.startsWith('.') ? ext : ("." + ext);
    if (!customDir.isEmpty()) {
        return QDir::cleanPath(customDir) + "/" + QString::fromStdString(safeFilename) + extension;
    }

    QString cfgDir = GetCustomDownloadsDir();
    if (!cfgDir.isEmpty()) {
        return cfgDir + "/" + QString::fromStdString(safeFilename) + extension;
    }

    if (!s_sessionDownloadsDir.isEmpty()) {
        QString sessionPath = s_sessionDownloadsDir + "/" + QString::fromStdString(safeFilename) + extension;
        if (QFile::exists(sessionPath)) {
            return sessionPath;
        }
    }

    QString defaultPath = s_downloadsDir + "/" + QString::fromStdString(safeFilename) + extension;
    if (QFile::exists(defaultPath)) {
        return defaultPath;
    }

    return GetDownloadsDir() + "/" + QString::fromStdString(safeFilename) + extension;
}

QString PathManager::GetLyricsFilePath(const std::string& artist, const std::string& title, bool isNewFile) {
    if (isNewFile) {
        QString safeArtist = QString::fromStdString(artist).replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_");
        QString safeTitle = QString::fromStdString(title).replace(QRegularExpression("[\\\\/:*?\"<>|]"), "_");
        return GetLyricsDir() + "/" + safeArtist + " - " + safeTitle + ".txt";
    }
    return GetLyricsDir() + "/lyric.txt";
}

QString PathManager::GetUltimateConfigPath() {
    return GetAppDataDir() + "/ultimate.ini";
}

QString PathManager::GetTuiThemeConfigPath() {
    QString localPath = QDir::currentPath() + "/ftxui.cfg";
    if (QFile::exists(localPath)) {
        return localPath;
    }
    QString appDirPath = QCoreApplication::applicationDirPath() + "/ftxui.cfg";
    if (QFile::exists(appDirPath)) {
        return appDirPath;
    }
    return GetAppDataDir() + "/ftxui.cfg";
}