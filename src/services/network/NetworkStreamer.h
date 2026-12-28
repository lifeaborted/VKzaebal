#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QByteArray>
#include <QQueue>
#include <QUrl>
#include <QStringList>
#include <string>
#include <atomic>
#include <map>

extern "C" {
#include "aes.h"
}

enum class StreamType {
    Unknown,
    DirectHttp,         // Открытые MP3
    HlsUnencrypted,     // Обычный m3u8
    HlsEncrypted,       // Зашифрованный m3u8
    EncryptedMonolith   // Зашифрованный m3u8, 1 чанк
};

struct HlsChunk {
    QUrl url;
    double durationSec = 0.0;
    bool isEncrypted = false;
    QUrl keyUrl;
    QByteArray iv;
    uint64_t mediaSequence = 0;
    uint64_t emitSequence = 0;
};

class NetworkStreamer : public QObject {
    Q_OBJECT
public:
    explicit NetworkStreamer(QObject* parent = nullptr, QNetworkAccessManager* manager = nullptr);
    ~NetworkStreamer();

    void StartDownload(const std::string& url);
    void StartDownloadWithOffset(const std::string& url, qint64 startByteOffset);
    void StopDownload();
    void SeekTo(double targetSeconds);
    
    void SetTrackDuration(int durationSec) { m_trackDurationSec = durationSec; }
    void SetThrottlingEnabled(bool enabled) {
        m_throttlingEnabled = enabled;
        if (!enabled) m_isTimePaused = false;
    }
    bool IsPaused() const { return m_isBytePaused || m_isTimePaused; }
    void UpdatePlaybackPosition(double currentSeconds);

signals:
    void DataReceived(const QByteArray& data);
    void DownloadFinished();
    void DownloadError(const std::string& errorString);
    void ExactSeekOffset(double skipSeconds);
    void SeekStarted();

public slots:
    void PauseDownload();
    void ResumeDownload();

private slots:
    void OnReadyRead();
    void OnChunkFinished();
    void OnErrorOccurred(QNetworkReply::NetworkError code);

private:
    void ParseM3u8(const QString& manifestData, const QUrl& baseUrl);
    void DownloadNextChunk();
    void DownloadKey(const QUrl& keyUrl);
    void StartChunkDownload();
    void DeliverChunk(uint64_t seq, QByteArray data, uint64_t currentGen, bool wasEncrypted);
    void EmitMonolithSliceFrom(double targetSeconds);
    void AbortInFlightChunks();
    void TryResumeNetworkRead();

    bool m_isBytePaused = false;
    bool m_isTimePaused = false;
    bool m_throttlingEnabled = true;
    QNetworkAccessManager* m_manager;
    QNetworkReply* m_reply;

    // --- ПЕРЕМЕННЫЕ РОУТИНГА ---
    StreamType m_streamType = StreamType::Unknown;
    QUrl m_baseUrl;
    qint64 m_totalFileSize = 0;
    int m_trackDurationSec = 0;
    qint64 m_downloadedBytes = 0;
    qint64 m_bytesToSkip = 0;
    bool m_expectRangeResponse = false;
    double m_seekStartSec = 0.0;

    // --- ПЕРЕМЕННЫЕ ДЛЯ HLS ---
    QQueue<HlsChunk> m_chunkQueue;
    QVector<HlsChunk> m_hlsChunks;
    HlsChunk m_currentChunk;
    bool m_hasInitMap = false;
    bool m_initMapEmitted = false;
    HlsChunk m_initMapChunk;
    uint64_t m_baseMediaSequence = 0;
    QUrl m_loadedKeyUrl;
    QByteArray m_aesKey;
    QByteArray m_currentChunkData; // Буфер для накопления целого чанка
    double m_pendingSeekPos = -1.0;
    QByteArray m_decryptedMonolith;
    double m_monolithSeekTargetSec = -1.0;
    static constexpr qsizetype MAX_MONOLITH_CACHE_BYTES = 32 * 1024 * 1024;
    std::atomic<uint64_t> m_streamGeneration{0};

    // --- PIPELINING & REORDER BUFFER ---
    uint64_t m_nextEmitSequence = 0;
    std::map<uint64_t, QByteArray> m_readyChunks;
    int m_chunksInFlight = 0;
    int m_consecutiveChunkErrors = 0;

    // --- TIME-BASED BUFFER WINDOW THROTTLING ---
    double m_downloadedPositionSec = 0.0;
    double m_currentPlaybackSec = 0.0;
    static constexpr double BUFFER_AHEAD_MAX = 40.0; // Максимум 40 сек запаса вперед
    static constexpr double BUFFER_AHEAD_MIN = 15.0; // Порог возобновления скачивания
};