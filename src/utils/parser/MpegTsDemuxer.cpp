#include "MpegTsDemuxer.h"
#include "Id3Utils.h"
#include "utils/logger/Logger.h"
#include <algorithm>
#include <cstring>
#include <limits>
#include <QString>

MpegTsDemuxer::MpegTsDemuxer(PayloadCallback callback) : m_callback(callback) {}

void MpegTsDemuxer::Reset(bool preserveFormat) {
    m_buffer.clear();
    m_audioPid = 0x1FFF;
    m_id3BytesToSkip = 0;
    m_leadingId3Checked = false;
    m_fmp4SampleSizes.clear();
    m_fmp4SampleIdx = 0;
    m_fmp4MdatRemaining = 0;
    m_fmp4DefaultSampleSize = 0;
    if (!preserveFormat) {
        m_format = AudioFormat::Unknown;
        m_isTsStreamDetermined = false;
        m_isTsStream = false;
        m_isFmp4Stream = false;
        m_fmp4Profile = 2;
        m_fmp4FreqIdx = 4;
        m_fmp4Channels = 2;
    }
}

AudioFormat MpegTsDemuxer::DetectAudioFormat(const uint8_t* data, size_t size) {
    if (!data || size < 2) return AudioFormat::Unknown;
    for (size_t i = 0; i + 1 < size; ++i) {
        if (data[i] == 0xFF) {
            uint8_t b1 = data[i + 1];
            // MP3: check standard sync words (MPEG-1 / MPEG-2 Layer III: bits 2..1 are 01)
            if ((b1 & 0xE0) == 0xE0 && ((b1 >> 1) & 0x03) == 0x01) {
                return AudioFormat::MP3;
            }
            // ADTS (AAC): 12-bit sync (b1 & 0xF6) == 0xF0 (Layer == 00)
            if ((b1 & 0xF6) == 0xF0) {
                return AudioFormat::AAC_ADTS;
            }
        }
    }
    return AudioFormat::Unknown;
}

void MpegTsDemuxer::DetermineStreamType(const uint8_t* data, size_t size) {
    if (!m_isTsStreamDetermined && data && size >= 8) {
        // 1. Проверяем сигнатуры боксов ISO BMFF / fMP4 (SoundCloud HLS)
        uint32_t boxType = (static_cast<uint32_t>(data[4]) << 24) |
                           (static_cast<uint32_t>(data[5]) << 16) |
                           (static_cast<uint32_t>(data[6]) << 8)  |
                            static_cast<uint32_t>(data[7]);
        if (boxType == 0x73747970 /* styp */ ||
            boxType == 0x6D6F6F66 /* moof */ ||
            boxType == 0x66747970 /* ftyp */) {
            m_isFmp4Stream = true;
            m_isTsStream = false;
            m_format = AudioFormat::AAC_ADTS;
            m_isTsStreamDetermined = true;
            Logger::Log(LogLevel::INFO, "Demuxer: Detected fMP4 stream (SoundCloud HLS)");
            return;
        }

        // 2. Проверяем сигнатуры пакетов MPEG-TS (байт синхронизации 0x47 с шагом 188)
        size_t id3Size = Id3Utils::ParseHeaderTotalSize(data, size);
        const uint8_t* checkPtr = data + id3Size;
        size_t checkSize = (size > id3Size) ? (size - id3Size) : 0;
        if (checkSize >= 188 * 3) {
            bool found = false;
            for (size_t offset = 0; offset < std::min<size_t>(checkSize - 188 * 2, 188); ++offset) {
                if (checkPtr[offset] == 0x47 && checkPtr[offset + 188] == 0x47 &&
                    (offset + 376 >= checkSize || checkPtr[offset + 376] == 0x47)) {
                    found = true;
                    break;
                }
            }
            m_isTsStream = found;
            m_isTsStreamDetermined = true;
        } else if (checkSize >= 188 * 2) {
            bool found = false;
            for (size_t offset = 0; offset < std::min<size_t>(checkSize - 188, 188); ++offset) {
                if (checkPtr[offset] == 0x47 && checkPtr[offset + 188] == 0x47) {
                    found = true;
                    break;
                }
            }
            m_isTsStream = found;
            m_isTsStreamDetermined = true;
        }
    }
}

void MpegTsDemuxer::ParseMoov(const uint8_t* data, size_t size) {
    if (!data || size < 8) return;
    for (size_t i = 0; i + 8 <= size; ++i) {
        if (data[i] == 'e' && data[i+1] == 's' && data[i+2] == 'd' && data[i+3] == 's') {
            size_t p = i + 4;
            if (size - p < 4) break;
            p += 4; // Пропускаем версию и флаги esds
            while (p < size) {
                uint8_t tag = data[p++];
                uint32_t len = 0;
                bool lenOk = false;
                for (int b = 0; b < 4; ++b) {
                    if (p >= size) {
                        lenOk = false;
                        break;
                    }
                    uint8_t c = data[p++];
                    len = (len << 7) | (c & 0x7F);
                    if (!(c & 0x80)) {
                        lenOk = true;
                        break;
                    }
                }
                if (!lenOk) break;

                if (tag == 0x05) { // DecSpecificInfoTag (AudioSpecificConfig)
                    if (len >= 2 && size - p >= 2) {
                        uint8_t b0 = data[p];
                        uint8_t b1 = data[p+1];
                        m_fmp4Profile = (b0 >> 3) & 0x1F;
                        m_fmp4FreqIdx = ((b0 & 0x07) << 1) | ((b1 >> 7) & 0x01);
                        m_fmp4Channels = (b1 >> 3) & 0x0F;
                        Logger::Log(LogLevel::INFO, "Demuxer: Parsed AAC config from esds: profile=" +
                                    std::to_string(m_fmp4Profile) + " freqIdx=" +
                                    std::to_string(m_fmp4FreqIdx) + " channels=" +
                                    std::to_string(m_fmp4Channels));
                        return;
                    }
                    break;
                } else if (tag == 0x03) { // ES_Descriptor: ES_ID(2) + flags(1) + опциональные поля
                    if (size - p < 3) break;
                    uint8_t esFlags = data[p + 2];
                    p += 3;
                    if (esFlags & 0x80) { // streamDependenceFlag
                        if (size - p < 2) break;
                        p += 2;
                    }
                    if (esFlags & 0x40) { // URL_Flag
                        if (size - p < 1) break;
                        uint8_t urlLen = data[p++];
                        if (size - p < urlLen) break;
                        p += urlLen;
                    }
                    if (esFlags & 0x20) { // OCRstreamFlag
                        if (size - p < 2) break;
                        p += 2;
                    }
                } else if (tag == 0x04) { // DecoderConfigDescriptor: 13 фиксированных байт до вложенного 0x05
                    if (size - p < 13) break;
                    p += 13;
                } else {
                    if (len > size - p) break;
                    p += len;
                }
            }
            break;
        }
    }
}

void MpegTsDemuxer::ParseMoof(const uint8_t* data, size_t size) {
    if (!data || size < 8) return;
    size_t cursor = 0;
    while (size - cursor >= 8) {
        uint32_t bSize = (static_cast<uint32_t>(data[cursor]) << 24) |
                         (static_cast<uint32_t>(data[cursor+1]) << 16) |
                         (static_cast<uint32_t>(data[cursor+2]) << 8) |
                          static_cast<uint32_t>(data[cursor+3]);
        uint32_t bType = (static_cast<uint32_t>(data[cursor+4]) << 24) |
                         (static_cast<uint32_t>(data[cursor+5]) << 16) |
                         (static_cast<uint32_t>(data[cursor+6]) << 8) |
                          static_cast<uint32_t>(data[cursor+7]);
        if (bSize < 8 || bSize > size - cursor) break;

        if (bType == 0x74726166 /* traf */) {
            size_t trafCursor = cursor + 8;
            size_t trafEnd = cursor + bSize;
            while (trafEnd - trafCursor >= 8) {
                uint32_t subSize = (static_cast<uint32_t>(data[trafCursor]) << 24) |
                                   (static_cast<uint32_t>(data[trafCursor+1]) << 16) |
                                   (static_cast<uint32_t>(data[trafCursor+2]) << 8) |
                                    static_cast<uint32_t>(data[trafCursor+3]);
                uint32_t subType = (static_cast<uint32_t>(data[trafCursor+4]) << 24) |
                                   (static_cast<uint32_t>(data[trafCursor+5]) << 16) |
                                   (static_cast<uint32_t>(data[trafCursor+6]) << 8) |
                                    static_cast<uint32_t>(data[trafCursor+7]);
                if (subSize < 8 || subSize > trafEnd - trafCursor) break;

                if (subType == 0x74666864 /* tfhd */ && subSize >= 16) {
                    uint32_t flags = (static_cast<uint32_t>(data[trafCursor+9]) << 16) |
                                     (static_cast<uint32_t>(data[trafCursor+10]) << 8) |
                                      static_cast<uint32_t>(data[trafCursor+11]);
                    size_t tfhdEnd = trafCursor + subSize;
                    size_t tfhdPos = trafCursor + 16;
                    if ((flags & 0x01) && tfhdEnd - tfhdPos >= 8) tfhdPos += 8;
                    if ((flags & 0x02) && tfhdEnd - tfhdPos >= 4) tfhdPos += 4;
                    if ((flags & 0x08) && tfhdEnd - tfhdPos >= 4) tfhdPos += 4;
                    if ((flags & 0x10) && tfhdEnd - tfhdPos >= 4) {
                        m_fmp4DefaultSampleSize = (static_cast<uint32_t>(data[tfhdPos]) << 24) |
                                                  (static_cast<uint32_t>(data[tfhdPos+1]) << 16) |
                                                  (static_cast<uint32_t>(data[tfhdPos+2]) << 8) |
                                                   static_cast<uint32_t>(data[tfhdPos+3]);
                    }
                }
                else if (subType == 0x7472756E /* trun */ && subSize >= 16) {
                    uint32_t flags = (static_cast<uint32_t>(data[trafCursor+9]) << 16) |
                                     (static_cast<uint32_t>(data[trafCursor+10]) << 8) |
                                      static_cast<uint32_t>(data[trafCursor+11]);
                    uint32_t sampleCount = (static_cast<uint32_t>(data[trafCursor+12]) << 24) |
                                           (static_cast<uint32_t>(data[trafCursor+13]) << 16) |
                                           (static_cast<uint32_t>(data[trafCursor+14]) << 8) |
                                            static_cast<uint32_t>(data[trafCursor+15]);
                    size_t trunEnd = trafCursor + subSize;
                    size_t trunPos = trafCursor + 16;
                    if (flags & 0x01) {
                        if (trunEnd - trunPos < 4) break;
                        trunPos += 4;
                    }
                    if (flags & 0x04) {
                        if (trunEnd - trunPos < 4) break;
                        trunPos += 4;
                    }

                    size_t perSampleBytes = 0;
                    if (flags & 0x100) perSampleBytes += 4;
                    if (flags & 0x200) perSampleBytes += 4;
                    if (flags & 0x400) perSampleBytes += 4;
                    if (flags & 0x800) perSampleBytes += 4;

                    size_t maxPossibleSamples = (perSampleBytes > 0)
                        ? ((trunEnd - trunPos) / perSampleBytes)
                        : std::min<size_t>(sampleCount, 65536);
                    size_t safeSampleCount = std::min<size_t>(sampleCount, maxPossibleSamples);

                    m_fmp4SampleSizes.clear();
                    m_fmp4SampleSizes.reserve(safeSampleCount);
                    m_fmp4SampleIdx = 0;

                    for (size_t s = 0; s < safeSampleCount; ++s) {
                        if (perSampleBytes > trunEnd - trunPos) break;
                        if (flags & 0x100) trunPos += 4;
                        uint32_t sSize = m_fmp4DefaultSampleSize;
                        if (flags & 0x200) {
                            sSize = (static_cast<uint32_t>(data[trunPos]) << 24) |
                                    (static_cast<uint32_t>(data[trunPos+1]) << 16) |
                                    (static_cast<uint32_t>(data[trunPos+2]) << 8) |
                                     static_cast<uint32_t>(data[trunPos+3]);
                            trunPos += 4;
                        }
                        if (flags & 0x400) trunPos += 4;
                        if (flags & 0x800) trunPos += 4;
                        m_fmp4SampleSizes.push_back(sSize);
                    }
                }
                trafCursor += subSize;
            }
        }
        cursor += bSize;
    }
}

void MpegTsDemuxer::ProcessFmp4() {
    size_t cursor = 0;
    while (true) {
        if (m_fmp4MdatRemaining > 0) {
            bool needMoreData = false;
            while (m_fmp4MdatRemaining > 0 && m_fmp4SampleIdx < m_fmp4SampleSizes.size()) {
                uint32_t sSize = m_fmp4SampleSizes[m_fmp4SampleIdx];
                if (sSize == 0) {
                    m_fmp4SampleIdx++;
                    continue;
                }
                if (sSize > m_fmp4MdatRemaining) {
                    Logger::Log(LogLevel::WARNING, "Demuxer: fMP4 sample size exceeds remaining mdat bytes");
                    m_fmp4SampleSizes.clear();
                    m_fmp4SampleIdx = 0;
                    break;
                }
                if (sSize > m_buffer.size() - cursor) {
                    needMoreData = true;
                    break;
                }

                // Формируем стандартный 7-байтный ADTS заголовок для декодера AAC
                if (sSize <= (0x1FFF - 7)) {
                    uint32_t frameLen = sSize + 7;
                    uint8_t profile = (m_fmp4Profile > 0) ? (m_fmp4Profile - 1) : 1;
                    uint8_t freqIdx = m_fmp4FreqIdx;
                    uint8_t channels = (m_fmp4Channels > 0) ? m_fmp4Channels : 2;

                    m_fmp4AdtsFrame.resize(frameLen);
                    m_fmp4AdtsFrame[0] = 0xFF;
                    m_fmp4AdtsFrame[1] = 0xF1; // MPEG-4, Layer 0, no CRC
                    m_fmp4AdtsFrame[2] = ((profile & 3) << 6) | ((freqIdx & 0x0F) << 2) | ((channels >> 2) & 1);
                    m_fmp4AdtsFrame[3] = ((channels & 3) << 6) | ((frameLen >> 11) & 3);
                    m_fmp4AdtsFrame[4] = (frameLen >> 3) & 0xFF;
                    m_fmp4AdtsFrame[5] = ((frameLen & 7) << 5) | 0x1F;
                    m_fmp4AdtsFrame[6] = 0xFC;
                    std::memcpy(m_fmp4AdtsFrame.data() + 7, m_buffer.data() + cursor, sSize);

                    m_callback(m_fmp4AdtsFrame.data(), m_fmp4AdtsFrame.size(), AudioFormat::AAC_ADTS);
                }

                cursor += sSize;
                m_fmp4MdatRemaining -= sSize;
                m_fmp4SampleIdx++;
            }

            if (needMoreData) {
                break;
            }
            if (m_fmp4MdatRemaining > 0 && m_fmp4SampleIdx >= m_fmp4SampleSizes.size()) {
                size_t skip = std::min(m_fmp4MdatRemaining, m_buffer.size() - cursor);
                cursor += skip;
                m_fmp4MdatRemaining -= skip;
                if (m_fmp4MdatRemaining > 0) {
                    break;
                }
            }
            if (m_fmp4MdatRemaining == 0) {
                m_fmp4SampleSizes.clear();
                m_fmp4SampleIdx = 0;
            }
        }

        if (m_buffer.size() - cursor < 8) break;

        uint32_t boxSize = (static_cast<uint32_t>(m_buffer[cursor]) << 24) |
                           (static_cast<uint32_t>(m_buffer[cursor+1]) << 16) |
                           (static_cast<uint32_t>(m_buffer[cursor+2]) << 8) |
                            static_cast<uint32_t>(m_buffer[cursor+3]);
        uint32_t boxType = (static_cast<uint32_t>(m_buffer[cursor+4]) << 24) |
                           (static_cast<uint32_t>(m_buffer[cursor+5]) << 16) |
                           (static_cast<uint32_t>(m_buffer[cursor+6]) << 8) |
                            static_cast<uint32_t>(m_buffer[cursor+7]);

        size_t headerSize = 8;
        size_t totalBoxSize = boxSize;
        if (boxSize == 1) {
            if (m_buffer.size() - cursor < 16) break;
            uint64_t largeSize = 0;
            for (int i = 0; i < 8; ++i) largeSize = (largeSize << 8) | m_buffer[cursor + 8 + i];
            if (largeSize < 16 || largeSize > static_cast<uint64_t>(std::numeric_limits<size_t>::max())) {
                Logger::Log(LogLevel::WARNING, "Demuxer: Invalid fMP4 large box size");
                m_buffer.clear();
                m_fmp4MdatRemaining = 0;
                return;
            }
            totalBoxSize = static_cast<size_t>(largeSize);
            headerSize = 16;
        } else if (boxSize == 0) {
            totalBoxSize = m_buffer.size() - cursor;
        }

        if (totalBoxSize < headerSize) {
            Logger::Log(LogLevel::WARNING, "Demuxer: Invalid fMP4 box size < headerSize");
            m_buffer.clear();
            m_fmp4MdatRemaining = 0;
            return;
        }

        if (boxType == 0x6D6F6F66 /* moof */) {
            if (totalBoxSize > m_buffer.size() - cursor) {
                break; // Ждем полный moof бокс
            }
            ParseMoof(m_buffer.data() + cursor + headerSize, totalBoxSize - headerSize);
            cursor += totalBoxSize;
            continue;
        }
        else if (boxType == 0x6D646174 /* mdat */) {
            cursor += headerSize;
            m_fmp4MdatRemaining = totalBoxSize - headerSize;
            continue;
        }
        else if (boxType == 0x6D6F6F76 /* moov */) {
            if (totalBoxSize > m_buffer.size() - cursor) break;
            ParseMoov(m_buffer.data() + cursor + headerSize, totalBoxSize - headerSize);
            cursor += totalBoxSize;
            continue;
        }
        else {
            if (totalBoxSize > m_buffer.size() - cursor) break;
            cursor += totalBoxSize;
            continue;
        }
    }

    if (cursor > 0) {
        m_buffer.erase(m_buffer.begin(), m_buffer.begin() + cursor);
    }
}

void MpegTsDemuxer::ProcessBytes(const uint8_t* data, size_t size) {
    if (!data || size == 0) return;

    if (!m_isTsStreamDetermined) {
        if (m_id3BytesToSkip > 0) {
            size_t toSkip = std::min(m_id3BytesToSkip, size);
            data += toSkip;
            size -= toSkip;
            m_id3BytesToSkip -= toSkip;
            if (size == 0) return;
        }

        m_buffer.insert(m_buffer.end(), data, data + size);

        while (!m_leadingId3Checked && m_buffer.size() >= 10) {
            size_t id3Size = Id3Utils::ParseHeaderTotalSize(m_buffer.data(), m_buffer.size());
            if (id3Size == 0) {
                m_leadingId3Checked = true;
                break;
            }
            if (id3Size <= m_buffer.size()) {
                m_buffer.erase(m_buffer.begin(), m_buffer.begin() + id3Size);
            } else {
                m_id3BytesToSkip = id3Size - m_buffer.size();
                m_buffer.clear();
                return;
            }
        }
        if (!m_leadingId3Checked) {
            return;
        }

        DetermineStreamType(m_buffer.data(), m_buffer.size());
        if (!m_isTsStreamDetermined) {
            return;
        }
        if (m_isFmp4Stream) {
            ProcessFmp4();
            return;
        }
        if (!m_isTsStream) {
            if (m_format == AudioFormat::Unknown) m_format = DetectAudioFormat(m_buffer.data(), m_buffer.size());
            m_callback(m_buffer.data(), m_buffer.size(), m_format);
            m_buffer.clear();
            return;
        }
    } else if (m_isFmp4Stream) {
        m_buffer.insert(m_buffer.end(), data, data + size);
        ProcessFmp4();
        return;
    } else if (!m_isTsStream) {
        if (m_id3BytesToSkip > 0) {
            size_t toSkip = std::min(m_id3BytesToSkip, size);
            data += toSkip;
            size -= toSkip;
            m_id3BytesToSkip -= toSkip;
            if (size == 0) return;
        }
        if (!m_leadingId3Checked) {
            m_buffer.insert(m_buffer.end(), data, data + size);
            while (!m_leadingId3Checked && m_buffer.size() >= 10) {
                size_t id3Size = Id3Utils::ParseHeaderTotalSize(m_buffer.data(), m_buffer.size());
                if (id3Size == 0) {
                    m_leadingId3Checked = true;
                    break;
                }
                if (id3Size <= m_buffer.size()) {
                    m_buffer.erase(m_buffer.begin(), m_buffer.begin() + id3Size);
                } else {
                    m_id3BytesToSkip = id3Size - m_buffer.size();
                    m_buffer.clear();
                    return;
                }
            }
            if (!m_leadingId3Checked) {
                return;
            }
            if (!m_buffer.empty()) {
                if (m_format == AudioFormat::Unknown) m_format = DetectAudioFormat(m_buffer.data(), m_buffer.size());
                m_callback(m_buffer.data(), m_buffer.size(), m_format);
                m_buffer.clear();
            }
            return;
        }
        if (m_format == AudioFormat::Unknown) m_format = DetectAudioFormat(data, size);
        m_callback(data, size, m_format);
        return;
    } else {
        m_buffer.insert(m_buffer.end(), data, data + size);
    }
    size_t bytesConsumed = 0;

    while (m_buffer.size() - bytesConsumed >= 188) {
        const uint8_t* tsPacket = m_buffer.data() + bytesConsumed;

        if (tsPacket[0] != 0x47) {
            size_t syncPos = bytesConsumed + 1;
            bool foundSync = false;
            while (syncPos < m_buffer.size()) {
                if (m_buffer[syncPos] == 0x47) {
                    if (m_buffer.size() - syncPos >= 188 * 2) {
                        if (m_buffer[syncPos + 188] == 0x47) {
                            bytesConsumed = syncPos;
                            foundSync = true;
                            break;
                        }
                    } else {
                        bytesConsumed = syncPos;
                        foundSync = true;
                        break;
                    }
                }
                syncPos++;
            }
            if (!foundSync) {
                bytesConsumed = m_buffer.size();
                break;
            }
            continue;
        }

        uint16_t pid = ((tsPacket[1] & 0x1F) << 8) | tsPacket[2];
        uint8_t pusi = (tsPacket[1] & 0x40) >> 6;
        uint8_t afc  = (tsPacket[3] & 0x30) >> 4;

        size_t payloadOffset = 4;
        if (afc == 2 || afc == 3) payloadOffset += 1 + tsPacket[4];

        if ((afc == 1 || afc == 3) && payloadOffset < 188) {
            size_t payloadSize = 188 - payloadOffset;
            const uint8_t* payload = tsPacket + payloadOffset;

            if (pusi == 1 && payloadSize >= 9 && payload[0] == 0x00 && payload[1] == 0x00 && payload[2] == 0x01) {
                uint8_t streamId = payload[3];
                static int s_pusiCount = 0;
                if (++s_pusiCount <= 10) {
                    Logger::Log(LogLevel::INFO, "Demuxer PUSI: pid=" + std::to_string(pid) + " streamId=0x" + QString::number(streamId, 16).toStdString());
                }

                if (m_audioPid == 0x1FFF && streamId >= 0xC0 && streamId <= 0xDF) {
                    m_audioPid = pid;
                    Logger::Log(LogLevel::INFO, "Demuxer: Locked to AUDIO PID -> " + std::to_string(pid));
                }

                if (pid == m_audioPid) {
                    uint8_t pesHeaderLen = payload[8];
                    size_t pesTotalOffset = 9 + pesHeaderLen;
                    if (pesTotalOffset < payloadSize) {
                        payload += pesTotalOffset;
                        payloadSize -= pesTotalOffset;
                    } else {
                        payloadSize = 0;
                    }

                    size_t id3Size = Id3Utils::ParseHeaderTotalSize(payload, payloadSize);
                    if (id3Size > 0) {
                        m_id3BytesToSkip = id3Size;
                    }
                }
            }

            if (pid == m_audioPid && m_id3BytesToSkip > 0 && payloadSize > 0) {
                size_t toSkip = std::min(m_id3BytesToSkip, payloadSize);
                payload += toSkip;
                payloadSize -= toSkip;
                m_id3BytesToSkip -= toSkip;
            }

            if (payloadSize > 0 && pid == m_audioPid) {
                if (m_format == AudioFormat::Unknown) m_format = DetectAudioFormat(payload, payloadSize);
                m_callback(payload, payloadSize, m_format);
            }
        }
        bytesConsumed += 188;
    }

    if (bytesConsumed >= m_buffer.size()) {
        m_buffer.clear();
    } else if (bytesConsumed > 0) {
        m_buffer.erase(m_buffer.begin(), m_buffer.begin() + bytesConsumed);
    }
}
