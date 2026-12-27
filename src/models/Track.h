#pragma once
#include <string>

struct Track {
    int64_t dbId = 0; // Локальный ID в SQLite (Tracks.id)
    std::string id;   // Внешний ID в сервисе (Tracks.external_id)
    std::string source;
    std::string ownerId;
    std::string artist;
    std::string title;
    std::string url;
    int duration = 0; // в секундах
    std::string coverUrl = "";
    std::string thumbnailUrl = "";
    std::string lyrics_id;
    std::string lyrics;
    bool isLibrary = false;

    std::string GetDisplayCoverUrl(bool fullRes = false) const {
        if (fullRes) {
            return !coverUrl.empty() ? coverUrl : thumbnailUrl;
        }
        return !thumbnailUrl.empty() ? thumbnailUrl : coverUrl;
    }

    // Вывод времени (ММ:СС)
    std::string GetFormattedDuration() const {
        int m = duration / 60;
        int s = duration % 60;
        std::string min = std::to_string(m);
        std::string sec = s < 10 ? "0" + std::to_string(s) : std::to_string(s);
        return min + ":" + sec;
    }

    std::string GetSafeFilename() const {
        std::string name = id + " - " + artist + " - " + title;
        const std::string invalidChars = "\\/:*?\"<>|";
        for (char& c : name) {
            if (invalidChars.find(c) != std::string::npos) {
                c = '_';
            }
        }
        return name;
    }
};

struct RecommendedMix {
    std::string id;
    std::string ownerId;
    std::string accessKey;
    std::string title;
    std::string subtitle;
    std::string source;
    std::string coverUrl;
};