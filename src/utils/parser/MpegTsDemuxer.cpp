#include "MpegTsDemuxer.h"
#include "Id3Utils.h"
#include "utils/logger/Logger.h"
#include <algorithm>
#include <cstring>
#include <QString>

MpegTsDemuxer::MpegTsDemuxer(PayloadCallback callback) : m_callback(callback) {}

void MpegTsDemuxer::Reset(bool preserveFormat) {
    m_buffer.clear();
    m_audioPid = 0x1FFF;
    m_id3BytesToSkip = 0;
    m_fmp4SampleSizes.clear();
    m_fmp4SampleIdx = 0;
    m_fmp4DefaultSampleSize = 0;
    if (!preserveFormat) {
        m_format = AudioFormat::Unknown;
        m_isTsStreamDetermined = false;
        m_isTsStream = false;
        m_isFmp4Stream = false;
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
            if (p + 4 <= size) p += 4; // Пропускаем версию и флаги esds
            while (p + 4 <= size) {
                uint8_t tag = data[p++];
                uint32_t len = 0;
                for (int b = 0; b < 4 && p < size; ++b) {
                    uint8_t c = data[p++];
                    len = (len << 7) | (c & 0x7F);
                    if (!(c & 0x80)) break;
                }
                if (tag == 0x05 && p + 2 <= size) { // DecSpecificInfoTag (AudioSpecificConfig)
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
                if (tag != 0x03 && tag != 0x04) {
                    p += len;
                }
            }
            break;
        }
    }
}

void MpegTsDemuxer::ParseMoof(const uint8_t* data, size_t size) {
    size_t cursor = 0;
    while (cursor + 8 <= size) {
        uint32_t bSize = (static_cast<uint32_t>(data[cursor]) << 24) |
                         (static_cast<uint32_t>(data[cursor+1]) << 16) |
                         (static_cast<uint32_t>(data[cursor+2]) << 8) |
                          static_cast<uint32_t>(data[cursor+3]);
        uint32_t bType = (static_cast<uint32_t>(data[cursor+4]) << 24) |
                         (static_cast<uint32_t>(data[cursor+5]) << 16) |
                         (static_cast<uint32_t>(data[cursor+6]) << 8) |
                          static_cast<uint32_t>(data[cursor+7]);
        if (bSize < 8 || cursor + bSize > size) break;

        if (bType == 0x74726166 /* traf */) {
            size_t trafCursor = cursor + 8;
            size_t trafEnd = cursor + bSize;
            while (trafCursor + 8 <= trafEnd) {
                uint32_t subSize = (static_cast<uint32_t>(data[trafCursor]) << 24) |
                                   (static_cast<uint32_t>(data[trafCursor+1]) << 16) |
                                   (static_cast<uint32_t>(data[trafCursor+2]) << 8) |
                                    static_cast<uint32_t>(data[trafCursor+3]);
                uint32_t subType = (static_cast<uint32_t>(data[trafCursor+4]) << 24) |
                                   (static_cast<uint32_t>(data[trafCursor+5]) << 16) |
                                   (static_cast<uint32_t>(data[trafCursor+6]) << 8) |
                                    static_cast<uint32_t>(data[trafCursor+7]);
                if (subSize < 8 || trafCursor + subSize > trafEnd) break;

                if (subType == 0x74666864 /* tfhd */ && subSize >= 16) {
                    uint32_t flags = (static_cast<uint32_t>(data[trafCursor+9]) << 16) |
                                     (static_cast<uint32_t>(data[trafCursor+10]) << 8) |
                                      static_cast<uint32_t>(data[trafCursor+11]);
                    size_t tfhdPos = trafCursor + 16;
                    if ((flags & 0x01) && tfhdPos + 8 <= trafCursor + subSize) tfhdPos += 8;
                    if ((flags & 0x02) && tfhdPos + 4 <= trafCursor + subSize) tfhdPos += 4;
                    if ((flags & 0x08) && tfhdPos + 4 <= trafCursor + subSize) tfhdPos += 4;
                    if ((flags & 0x10) && tfhdPos + 4 <= trafCursor + subSize) {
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
                    size_t trunPos = trafCursor + 16;
                    if ((flags & 0x01) && trunPos + 4 <= trafCursor + subSize) trunPos += 4;
                    if ((flags & 0x04) && trunPos + 4 <= trafCursor + subSize) trunPos += 4;

                    m_fmp4SampleSizes.clear();
                    m_fmp4SampleSizes.reserve(sampleCount);
                    m_fmp4SampleIdx = 0;

                    for (uint32_t s = 0; s < sampleCount; ++s) {
                        if (flags & 0x100) trunPos += 4;
                        uint32_t sSize = m_fmp4DefaultSampleSize;
                        if (flags & 0x200) {
                            if (trunPos + 4 <= trafCursor + subSize) {
                                sSize = (static_cast<uint32_t>(data[trunPos]) << 24) |
                                        (static_cast<uint32_t>(data[trunPos+1]) << 16) |
                                        (static_cast<uint32_t>(data[trunPos+2]) << 8) |
                                         static_cast<uint32_t>(data[trunPos+3]);
                                trunPos += 4;
                            }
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
    while (cursor + 8 <= m_buffer.size()) {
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
            if (cursor + 16 > m_buffer.size()) break;
            uint64_t largeSize = 0;
            for (int i = 0; i < 8; ++i) largeSize = (largeSize << 8) | m_buffer[cursor + 8 + i];
            totalBoxSize = static_cast<size_t>(largeSize);
            headerSize = 16;
        } else if (boxSize == 0) {
            totalBoxSize = m_buffer.size() - cursor;
        }

        if (boxType == 0x6D6F6F66 /* moof */) {
            if (cursor + totalBoxSize > m_buffer.size()) {
                break; // Ждем полный moof бокс
            }
            ParseMoof(m_buffer.data() + cursor + headerSize, totalBoxSize - headerSize);
            cursor += totalBoxSize;
            continue;
        }
        else if (boxType == 0x6D646174 /* mdat */) {
            size_t mdatPayloadStart = cursor + headerSize;

            while (m_fmp4SampleIdx < m_fmp4SampleSizes.size()) {
                uint32_t sSize = m_fmp4SampleSizes[m_fmp4SampleIdx];
                if (mdatPayloadStart + sSize > m_buffer.size()) {
                    break; // Ждем прибытия целого сэмпла
                }

                // Формируем стандартный 7-байтный ADTS заголовок для декодера AAC
                uint32_t frameLen = sSize + 7;
                uint8_t profile = (m_fmp4Profile > 0) ? (m_fmp4Profile - 1) : 1;
                uint8_t freqIdx = m_fmp4FreqIdx;
                uint8_t channels = (m_fmp4Channels > 0) ? m_fmp4Channels : 2;

                uint8_t adts[7];
                adts[0] = 0xFF;
                adts[1] = 0xF1; // MPEG-4, Layer 0, no CRC
                adts[2] = ((profile & 3) << 6) | ((freqIdx & 0x0F) << 2) | ((channels >> 2) & 1);
                adts[3] = ((channels & 3) << 6) | ((frameLen >> 11) & 3);
                adts[4] = (frameLen >> 3) & 0xFF;
                adts[5] = ((frameLen & 7) << 5) | 0x1F;
                adts[6] = 0xFC;

                std::vector<uint8_t> frame(7 + sSize);
                std::memcpy(frame.data(), adts, 7);
                std::memcpy(frame.data() + 7, m_buffer.data() + mdatPayloadStart, sSize);

                m_callback(frame.data(), frame.size(), AudioFormat::AAC_ADTS);

                mdatPayloadStart += sSize;
                m_fmp4SampleIdx++;
            }

            if (m_fmp4SampleIdx >= m_fmp4SampleSizes.size()) {
                m_fmp4SampleSizes.clear();
                m_fmp4SampleIdx = 0;
                cursor += totalBoxSize;
            } else {
                if (mdatPayloadStart > cursor + headerSize) {
                    size_t consumed = mdatPayloadStart - (cursor + headerSize);
                    size_t newTotalBoxSize = totalBoxSize - consumed;
                    m_buffer[cursor] = (newTotalBoxSize >> 24) & 0xFF;
                    m_buffer[cursor+1] = (newTotalBoxSize >> 16) & 0xFF;
                    m_buffer[cursor+2] = (newTotalBoxSize >> 8) & 0xFF;
                    m_buffer[cursor+3] = newTotalBoxSize & 0xFF;
                    m_buffer.erase(m_buffer.begin() + cursor + headerSize, m_buffer.begin() + mdatPayloadStart);
                }
                break;
            }
            continue;
        }
        else if (boxType == 0x6D6F6F76 /* moov */) {
            if (cursor + totalBoxSize > m_buffer.size()) break;
            ParseMoov(m_buffer.data() + cursor + headerSize, totalBoxSize - headerSize);
            cursor += totalBoxSize;
            continue;
        }
        else {
            if (cursor + totalBoxSize > m_buffer.size()) break;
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
        m_buffer.insert(m_buffer.end(), data, data + size);
        DetermineStreamType(m_buffer.data(), m_buffer.size());
        if (!m_isTsStreamDetermined) {
            return;
        }
        if (m_isFmp4Stream) {
            ProcessFmp4();
            return;
        }
        if (!m_isTsStream) {
            size_t id3Size = Id3Utils::ParseHeaderTotalSize(m_buffer.data(), m_buffer.size());
            const uint8_t* rawData = m_buffer.data();
            size_t rawSize = m_buffer.size();
            if (id3Size > 0 && id3Size < rawSize) {
                rawData += id3Size;
                rawSize -= id3Size;
            }
            if (m_format == AudioFormat::Unknown) m_format = DetectAudioFormat(rawData, rawSize);
            m_callback(rawData, rawSize, m_format);
            m_buffer.clear();
            return;
        }
    } else if (m_isFmp4Stream) {
        m_buffer.insert(m_buffer.end(), data, data + size);
        ProcessFmp4();
        return;
    } else if (!m_isTsStream) {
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
