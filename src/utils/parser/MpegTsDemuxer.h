#pragma once
#include <vector>
#include <cstdint>
#include <functional>

enum class AudioFormat { Unknown, AAC_ADTS, MP3 };

class MpegTsDemuxer {
public:
    using PayloadCallback = std::function<void(const uint8_t* payload, size_t payloadSize, AudioFormat format)>;

    explicit MpegTsDemuxer(PayloadCallback callback);

    void ProcessBytes(const uint8_t* data, size_t size);
    void Reset(bool preserveFormat = false);

    void DetermineStreamType(const uint8_t* data, size_t size);

    bool IsTsStream() const { return m_isTsStream; }
    bool IsTsStreamDetermined() const { return m_isTsStreamDetermined; }
    bool IsFmp4Stream() const { return m_isFmp4Stream; }

    void SetAudioFormat(AudioFormat format) { m_format = format; }
    AudioFormat GetAudioFormat() const { return m_format; }

private:
    AudioFormat DetectAudioFormat(const uint8_t* data, size_t size);
    void ProcessFmp4();
    void ParseMoof(const uint8_t* data, size_t size);
    void ParseMoov(const uint8_t* data, size_t size);

    PayloadCallback m_callback;
    std::vector<uint8_t> m_buffer;
    uint16_t m_audioPid = 0x1FFF;
    size_t m_id3BytesToSkip = 0;
    bool m_leadingId3Checked = false;
    AudioFormat m_format = AudioFormat::Unknown;
    
    bool m_isTsStreamDetermined = false;
    bool m_isTsStream = false;
    bool m_isFmp4Stream = false;

    // fMP4 (SoundCloud HLS) parameters
    std::vector<uint32_t> m_fmp4SampleSizes;
    size_t m_fmp4SampleIdx = 0;
    size_t m_fmp4MdatRemaining = 0;
    std::vector<uint8_t> m_fmp4AdtsFrame;
    uint32_t m_fmp4DefaultSampleSize = 0;
    uint8_t m_fmp4Profile = 2;       // AAC LC
    uint8_t m_fmp4FreqIdx = 4;       // 44100 Hz
    uint8_t m_fmp4Channels = 2;      // Stereo
};
