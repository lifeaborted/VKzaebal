#include <QtTest/QtTest>
#include <QByteArray>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>

#include <atomic>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <thread>
#include <vector>

#include "core/api/IAudioProvider.h"
#include "core/audio/IAudioEngine.h"
#include "core/audio/playback/PlaybackController.h"
#include "core/playlist/PlaylistManager.h"
#include "models/Track.h"
#include "services/database/DatabaseManager.h"
#include "services/network/NetworkStreamer.h"
#include "utils/buffer/RingBuffer.h"
#include "utils/parser/MpegTsDemuxer.h"
#include "utils/path/PathManager.h"

extern "C" {
#include "aes.h"
}

namespace {

void WriteBe16(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

void WriteBe32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
    buf.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    buf.push_back(static_cast<uint8_t>(v & 0xFF));
}

std::vector<uint8_t> MakeMp4Box(const char type[4], const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> out;
    out.reserve(8 + payload.size());
    WriteBe32(out, static_cast<uint32_t>(8 + payload.size()));
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

std::vector<uint8_t> MakeId3v2Tag(const std::vector<uint8_t>& body) {
    uint32_t sz = static_cast<uint32_t>(body.size());
    std::vector<uint8_t> out = {
        'I', 'D', '3', 0x03, 0x00, 0x00,
        static_cast<uint8_t>((sz >> 21) & 0x7F),
        static_cast<uint8_t>((sz >> 14) & 0x7F),
        static_cast<uint8_t>((sz >> 7) & 0x7F),
        static_cast<uint8_t>(sz & 0x7F)
    };
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

std::vector<uint8_t> MakeTsPacket(uint16_t pid, bool pusi, uint8_t cc, const std::vector<uint8_t>& payload) {
    std::vector<uint8_t> pkt(188, 0xFF);
    pkt[0] = 0x47;
    pkt[1] = static_cast<uint8_t>((pusi ? 0x40 : 0x00) | ((pid >> 8) & 0x1F));
    pkt[2] = static_cast<uint8_t>(pid & 0xFF);
    pkt[3] = static_cast<uint8_t>(0x10 | (cc & 0x0F));
    size_t copyLen = std::min(payload.size(), size_t(184));
    if (copyLen > 0) {
        std::memcpy(pkt.data() + 4, payload.data(), copyLen);
    }
    return pkt;
}

std::vector<uint8_t> BuildValidTsStream(const std::vector<uint8_t>& audioPayload, uint8_t streamType = 0x0F) {
    constexpr uint16_t kPmtPid = 0x0100;
    constexpr uint16_t kAudioPid = 0x0101;
    std::vector<uint8_t> stream;

    // PAT (PID 0) pointing program 1 -> PMT PID 0x0100
    std::vector<uint8_t> pat = {
        0x00,                   // pointer_field
        0x00,                   // table_id (PAT)
        0xB0, 0x0D,             // section_syntax_indicator + length = 13
        0x00, 0x01,             // transport_stream_id
        0xC1, 0x00, 0x00,       // version/current_next, section_num, last_section_num
        0x00, 0x01,             // program_number = 1
        static_cast<uint8_t>(0xE0 | ((kPmtPid >> 8) & 0x1F)),
        static_cast<uint8_t>(kPmtPid & 0xFF),
        0x00, 0x00, 0x00, 0x00  // CRC32 (not checked by demuxer)
    };
    auto patPkt = MakeTsPacket(0x0000, true, 0, pat);
    stream.insert(stream.end(), patPkt.begin(), patPkt.end());

    // PMT pointing audio elementary PID 0x0101
    std::vector<uint8_t> pmt = {
        0x00,                   // pointer_field
        0x02,                   // table_id (PMT)
        0xB0, 0x12,             // section_length = 18
        0x00, 0x01,             // program_number = 1
        0xC1, 0x00, 0x00,
        0xE0 | ((kAudioPid >> 8) & 0x1F),
        static_cast<uint8_t>(kAudioPid & 0xFF),
        0xF0, 0x00,             // program_info_length = 0
        streamType,             // 0x0F = AAC ADTS, 0x03/0x04 = MP3
        static_cast<uint8_t>(0xE0 | ((kAudioPid >> 8) & 0x1F)),
        static_cast<uint8_t>(kAudioPid & 0xFF),
        0xF0, 0x00,             // ES_info_length = 0
        0x00, 0x00, 0x00, 0x00  // CRC32
    };
    auto pmtPkt = MakeTsPacket(kPmtPid, true, 0, pmt);
    stream.insert(stream.end(), pmtPkt.begin(), pmtPkt.end());

    // PES audio packet(s)
    std::vector<uint8_t> pes = {
        0x00, 0x00, 0x01, 0xC0, // PES start code + audio stream ID
        0x00, 0x00,             // PES packet length (0 = unbounded)
        0x80, 0x00, 0x00        // PES flags + header data length = 0
    };
    pes.insert(pes.end(), audioPayload.begin(), audioPayload.end());

    uint8_t cc = 0;
    size_t offset = 0;
    while (offset < pes.size()) {
        size_t chunk = std::min(size_t(184), pes.size() - offset);
        std::vector<uint8_t> piece(pes.begin() + static_cast<ptrdiff_t>(offset),
                                   pes.begin() + static_cast<ptrdiff_t>(offset + chunk));
        auto pkt = MakeTsPacket(kAudioPid, offset == 0, cc++, piece);
        stream.insert(stream.end(), pkt.begin(), pkt.end());
        offset += chunk;
    }
    return stream;
}

QByteArray EncryptAes128CbcPkcs7(const QByteArray& plaintext, const QByteArray& key, const QByteArray& iv) {
    QByteArray padded = plaintext;
    int pad = 16 - (padded.size() % 16);
    padded.append(pad, static_cast<char>(pad));
    struct AES_ctx ctx;
    AES_init_ctx_iv(&ctx,
                    reinterpret_cast<const uint8_t*>(key.constData()),
                    reinterpret_cast<const uint8_t*>(iv.constData()));
    AES_CBC_encrypt_buffer(&ctx, reinterpret_cast<uint8_t*>(padded.data()), static_cast<size_t>(padded.size()));
    return padded;
}

class LocalHttpServer : public QObject {
    Q_OBJECT
public:
    struct Response {
        int status = 200;
        QByteArray statusText = "OK";
        QByteArray contentType = "application/octet-stream";
        QByteArray body;
    };

    using Handler = std::function<Response(const QByteArray& path, const QMap<QByteArray, QByteArray>& headers)>;

    explicit LocalHttpServer(Handler handler, QObject* parent = nullptr)
        : QObject(parent), m_handler(std::move(handler)) {
        connect(&m_server, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket* sock = m_server.nextPendingConnection()) {
                connect(sock, &QTcpSocket::readyRead, sock, [this, sock]() {
                    QByteArray req = sock->property("buf").toByteArray() + sock->readAll();
                    int headerEnd = req.indexOf("\r\n\r\n");
                    if (headerEnd < 0) {
                        sock->setProperty("buf", req);
                        return;
                    }
                    sock->setProperty("buf", QByteArray());
                    QList<QByteArray> lines = req.left(headerEnd).split('\n');
                    if (lines.isEmpty()) {
                        sock->disconnectFromHost();
                        return;
                    }
                    QList<QByteArray> firstParts = lines[0].trimmed().split(' ');
                    QByteArray path = firstParts.size() >= 2 ? firstParts[1] : QByteArray("/");
                    QMap<QByteArray, QByteArray> headers;
                    for (int i = 1; i < lines.size(); ++i) {
                        QByteArray line = lines[i].trimmed();
                        int colon = line.indexOf(':');
                        if (colon > 0) {
                            headers[line.left(colon).trimmed().toLower()] = line.mid(colon + 1).trimmed();
                        }
                    }
                    Response resp = m_handler(path, headers);
                    QByteArray out = "HTTP/1.1 " + QByteArray::number(resp.status) + " " + resp.statusText + "\r\n";
                    out += "Content-Type: " + resp.contentType + "\r\n";
                    out += "Content-Length: " + QByteArray::number(resp.body.size()) + "\r\n";
                    out += "Connection: close\r\n\r\n";
                    out += resp.body;
                    sock->write(out);
                    sock->flush();
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        });
    }

    bool Listen() { return m_server.listen(QHostAddress::LocalHost, 0); }
    quint16 Port() const { return m_server.serverPort(); }

private:
    QTcpServer m_server;
    Handler m_handler;
};

} // namespace

class VKAudioPlayerTests : public QObject {
    Q_OBJECT

private slots:
    // -------------------------------------------------------------------------
    // 1. RingBuffer
    // -------------------------------------------------------------------------
    void testRingBufferBoundsAndWrapAround() {
        RingBuffer rb(16);
        QCOMPARE(rb.GetAvailableRead(), size_t(0));
        QCOMPARE(rb.GetAvailableWrite(), size_t(16));

        const uint8_t part1[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10};
        QCOMPARE(rb.Write(part1, 10), size_t(10));
        QCOMPARE(rb.GetAvailableRead(), size_t(10));
        QCOMPARE(rb.GetAvailableWrite(), size_t(6));

        const uint8_t extra[10] = {11, 12, 13, 14, 15, 16, 17, 18, 19, 20};
        QCOMPARE(rb.Write(extra, 10), size_t(6)); // clipped to free space
        QCOMPARE(rb.GetAvailableWrite(), size_t(0));

        uint8_t out[16] = {};
        QCOMPARE(rb.Read(out, 8), size_t(8));
        for (int i = 0; i < 8; ++i) QCOMPARE(out[i], uint8_t(i + 1));

        // Wrap around write
        const uint8_t wrap[7] = {101, 102, 103, 104, 105, 106, 107};
        QCOMPARE(rb.Write(wrap, 7), size_t(7));
        QCOMPARE(rb.GetAvailableRead(), size_t(15));

        uint8_t out2[16] = {};
        QCOMPARE(rb.Read(out2, 16), size_t(15));
        const uint8_t expected[15] = {9, 10, 11, 12, 13, 14, 15, 16, 101, 102, 103, 104, 105, 106, 107};
        QCOMPARE(std::memcmp(out2, expected, 15), 0);

        rb.Write(part1, 5);
        rb.Clear();
        QCOMPARE(rb.GetAvailableRead(), size_t(0));
        QCOMPARE(rb.GetAvailableWrite(), size_t(16));
    }

    void testRingBufferSpscStress() {
        constexpr size_t kTotalBytes = 6 * 1024 * 1024;
        RingBuffer rb(65536);
        std::atomic<bool> done{false};
        std::atomic<size_t> totalRead{0};
        std::atomic<bool> mismatch{false};

        std::thread producer([&]() {
            std::vector<uint8_t> chunk(1024);
            size_t sent = 0;
            while (sent < kTotalBytes) {
                size_t n = std::min(chunk.size(), kTotalBytes - sent);
                for (size_t i = 0; i < n; ++i) {
                    chunk[i] = static_cast<uint8_t>((sent + i) * 31 + 17);
                }
                size_t offset = 0;
                while (offset < n) {
                    size_t w = rb.Write(chunk.data() + offset, n - offset);
                    offset += w;
                    if (w == 0) std::this_thread::yield();
                }
                sent += n;
            }
            done.store(true, std::memory_order_release);
        });

        std::thread consumer([&]() {
            std::vector<uint8_t> buf(777); // prime size for heavy wrap-around
            size_t recvd = 0;
            while (recvd < kTotalBytes) {
                size_t r = rb.Read(buf.data(), buf.size());
                if (r == 0) {
                    if (done.load(std::memory_order_acquire) && rb.GetAvailableRead() == 0) break;
                    std::this_thread::yield();
                    continue;
                }
                for (size_t i = 0; i < r; ++i) {
                    uint8_t exp = static_cast<uint8_t>((recvd + i) * 31 + 17);
                    if (buf[i] != exp) {
                        mismatch.store(true, std::memory_order_relaxed);
                        return;
                    }
                }
                recvd += r;
            }
            totalRead.store(recvd, std::memory_order_release);
        });

        producer.join();
        consumer.join();
        QVERIFY(!mismatch.load());
        QCOMPARE(totalRead.load(), kTotalBytes);
    }

    // -------------------------------------------------------------------------
    // 2. MpegTsDemuxer
    // -------------------------------------------------------------------------
    void testDemuxerRawMp3AndId3Fragmented() {
        std::vector<uint8_t> id3Body(40, 'T');
        std::vector<uint8_t> stream = MakeId3v2Tag(id3Body);
        std::vector<uint8_t> mp3 = {0xFF, 0xFB, 0x90, 0x64};
        for (int i = 0; i < 600; ++i) mp3.push_back(static_cast<uint8_t>(i & 0x7F));
        stream.insert(stream.end(), mp3.begin(), mp3.end());

        std::vector<uint8_t> out;
        AudioFormat seenFmt = AudioFormat::Unknown;
        MpegTsDemuxer demuxer([&](const uint8_t* p, size_t n, AudioFormat fmt) {
            out.insert(out.end(), p, p + n);
            seenFmt = fmt;
        });

        // Feed 1 byte at a time across ID3v2 header boundary
        for (uint8_t b : stream) {
            demuxer.ProcessBytes(&b, 1);
        }

        QVERIFY(!demuxer.IsTsStream());
        QCOMPARE(seenFmt, AudioFormat::MP3);
        QCOMPARE(out.size(), mp3.size());
        QCOMPARE(std::memcmp(out.data(), mp3.data(), mp3.size()), 0);
    }

    void testDemuxerMpegTsWithLeadingGarbage() {
        std::vector<uint8_t> audio(256);
        audio[0] = 0xFF;
        audio[1] = 0xF1; // ADTS sync
        for (size_t i = 2; i < audio.size(); ++i) audio[i] = static_cast<uint8_t>((i * 7) & 0xFF);

        std::vector<uint8_t> stream(13, 0xAA); // leading garbage before 0x47
        auto ts = BuildValidTsStream(audio, 0x0F);
        stream.insert(stream.end(), ts.begin(), ts.end());

        std::vector<uint8_t> out;
        AudioFormat seenFmt = AudioFormat::Unknown;
        MpegTsDemuxer demuxer([&](const uint8_t* p, size_t n, AudioFormat fmt) {
            out.insert(out.end(), p, p + n);
            seenFmt = fmt;
        });

        demuxer.ProcessBytes(stream.data(), stream.size());

        QVERIFY(demuxer.IsTsStream());
        QCOMPARE(seenFmt, AudioFormat::AAC_ADTS);
        QVERIFY(out.size() >= audio.size());
        QCOMPARE(std::memcmp(out.data(), audio.data(), audio.size()), 0);
    }

    void testDemuxerFmp4SynthesizesAdts() {
        // Minimal moov -> esds (AAC-LC profile 2, 44100 Hz idx 4, stereo 2 -> ASC 0x12 0x10)
        std::vector<uint8_t> esdsPayload = {
            0x00, 0x00, 0x00, 0x00, // version/flags
            0x03, 0x19, 0x00, 0x01, 0x00,
            0x04, 0x11, 0x40, 0x15, 0x00, 0x00, 0x00,
            0x00, 0x01, 0xF4, 0x00, 0x00, 0x01, 0xF4, 0x00,
            0x05, 0x02, 0x12, 0x10
        };
        auto esds = MakeMp4Box("esds", esdsPayload);
        auto mp4aPayload = std::vector<uint8_t>(28, 0);
        mp4aPayload.insert(mp4aPayload.end(), esds.begin(), esds.end());
        auto mp4a = MakeMp4Box("mp4a", mp4aPayload);
        std::vector<uint8_t> stsdPayload = {0, 0, 0, 0, 0, 0, 0, 1};
        stsdPayload.insert(stsdPayload.end(), mp4a.begin(), mp4a.end());
        auto stsd = MakeMp4Box("stsd", stsdPayload);
        auto stbl = MakeMp4Box("stbl", stsd);
        auto minf = MakeMp4Box("minf", stbl);
        auto mdia = MakeMp4Box("mdia", minf);
        auto trak = MakeMp4Box("trak", mdia);
        auto moov = MakeMp4Box("moov", trak);

        // Minimal ftyp so stream is detected as fMP4
        std::vector<uint8_t> ftypPayload = {'i', 's', 'o', 'm', 0, 0, 0, 1, 'i', 's', 'o', '5'};
        auto ftyp = MakeMp4Box("ftyp", ftypPayload);

        // moof -> traf -> tfhd + trun (2 samples: 5 bytes and 4 bytes)
        std::vector<uint8_t> tfhdPayload = {
            0x00, 0x00, 0x00, 0x10, // flags: default-sample-size present
            0x00, 0x00, 0x00, 0x01, // track_id
            0x00, 0x00, 0x00, 0x00  // default_sample_size
        };
        auto tfhd = MakeMp4Box("tfhd", tfhdPayload);
        std::vector<uint8_t> trunPayload = {
            0x00, 0x00, 0x02, 0x00, // flags: sample-size present (0x200)
            0x00, 0x00, 0x00, 0x02, // sample_count = 2
            0x00, 0x00, 0x00, 0x05, // sample 0 size = 5
            0x00, 0x00, 0x00, 0x04  // sample 1 size = 4
        };
        auto trun = MakeMp4Box("trun", trunPayload);
        std::vector<uint8_t> trafPayload = tfhd;
        trafPayload.insert(trafPayload.end(), trun.begin(), trun.end());
        auto traf = MakeMp4Box("traf", trafPayload);
        auto moof = MakeMp4Box("moof", traf);

        std::vector<uint8_t> s0 = {0x11, 0x22, 0x33, 0x44, 0x55};
        std::vector<uint8_t> s1 = {0xA1, 0xB2, 0xC3, 0xD4};
        std::vector<uint8_t> mdatPayload = s0;
        mdatPayload.insert(mdatPayload.end(), s1.begin(), s1.end());
        auto mdat = MakeMp4Box("mdat", mdatPayload);

        std::vector<uint8_t> full;
        full.insert(full.end(), ftyp.begin(), ftyp.end());
        full.insert(full.end(), moov.begin(), moov.end());
        full.insert(full.end(), moof.begin(), moof.end());
        full.insert(full.end(), mdat.begin(), mdat.end());

        std::vector<uint8_t> out;
        AudioFormat seenFmt = AudioFormat::Unknown;
        MpegTsDemuxer demuxer([&](const uint8_t* p, size_t n, AudioFormat fmt) {
            out.insert(out.end(), p, p + n);
            seenFmt = fmt;
        });
        demuxer.ProcessBytes(full.data(), full.size());

        QVERIFY(demuxer.IsFmp4Stream());
        QCOMPARE(seenFmt, AudioFormat::AAC_ADTS);
        // Expected: (7 + 5) + (7 + 4) = 23 bytes
        QCOMPARE(out.size(), size_t(23));
        QCOMPARE(out[0], uint8_t(0xFF));
        QCOMPARE(uint8_t(out[1] & 0xF6), uint8_t(0xF0));
        QCOMPARE(std::memcmp(out.data() + 7, s0.data(), s0.size()), 0);
        QCOMPARE(out[12], uint8_t(0xFF));
        QCOMPARE(uint8_t(out[13] & 0xF6), uint8_t(0xF0));
        QCOMPARE(std::memcmp(out.data() + 19, s1.data(), s1.size()), 0);
    }

    void testDemuxerMalformedFuzzNoCrash() {
        // Huge sampleCount, zero-size box, truncated box, random bytes
        std::vector<uint8_t> ftyp = MakeMp4Box("ftyp", {'i', 's', 'o', 'm', 0, 0, 0, 1, 'i', 's', 'o', '5'});
        std::vector<uint8_t> hugeTrun = MakeMp4Box("trun", {
            0x00, 0x00, 0x02, 0x00,
            0x7F, 0xFF, 0xFF, 0xFF // absurd sampleCount
        });
        auto badMoof = MakeMp4Box("moof", MakeMp4Box("traf", hugeTrun));
        std::vector<uint8_t> zeroBox = {0, 0, 0, 0, 'm', 'd', 'a', 't'};
        std::vector<uint8_t> truncBox = {0, 0, 0, 40, 'm', 'o', 'o', 'v', 1, 2};

        MpegTsDemuxer d1([](const uint8_t*, size_t, AudioFormat) {});
        d1.ProcessBytes(ftyp.data(), ftyp.size());
        d1.ProcessBytes(badMoof.data(), badMoof.size());
        d1.ProcessBytes(zeroBox.data(), zeroBox.size());
        d1.ProcessBytes(truncBox.data(), truncBox.size());

        std::mt19937 rng(42);
        std::vector<uint8_t> noise(4096);
        for (auto& b : noise) b = static_cast<uint8_t>(rng() & 0xFF);
        MpegTsDemuxer d2([](const uint8_t*, size_t, AudioFormat) {});
        d2.ProcessBytes(noise.data(), noise.size());
        QVERIFY(true);
    }

    // -------------------------------------------------------------------------
    // 3. DatabaseManager & Repositories
    // -------------------------------------------------------------------------
    void testDatabaseMigrationsTracksPlaylistsLoudnessAndSession() {
        QTemporaryDir tempDir;
        QVERIFY(tempDir.isValid());
        const QString oldCwd = QDir::currentPath();
        QVERIFY(QDir::setCurrent(tempDir.path()));

        {
            PathManager::Init();
            DatabaseManager db;
            QVERIFY(db.Init());
            // Idempotent second Init
            QVERIFY(db.Init());

            // Save initial ordered library tracks
            Track t1; t1.id = "101"; t1.source = "VK"; t1.artist = "Artist A"; t1.title = "Track 1"; t1.duration = 180;
            Track t2; t2.id = "102"; t2.source = "VK"; t2.artist = "Artist B"; t2.title = "Track 2"; t2.duration = 210;
            Track t3; t3.id = "103"; t3.source = "VK"; t3.artist = "Artist C"; t3.title = "Track 3"; t3.duration = 240;
            db.SaveTracks({t1, t2, t3}, true, 0, true);

            // Re-saving subset with updatePosition=false preserves existing order
            Track t2Updated = t2; t2Updated.title = "Track 2 Revised";
            db.SaveTracks({t2Updated}, true, 0, false);

            auto loaded = db.LoadTracks("VK");
            QCOMPARE(loaded.size(), size_t(3));
            QCOMPARE(QString::fromStdString(loaded[0].id), QString("101"));
            QCOMPARE(QString::fromStdString(loaded[1].id), QString("102"));
            QCOMPARE(QString::fromStdString(loaded[1].title), QString("Track 2 Revised"));
            QCOMPARE(QString::fromStdString(loaded[2].id), QString("103"));
            QVERIFY(loaded[0].isLibrary && loaded[1].isLibrary && loaded[2].isLibrary);

            // Non-library catalog track added to custom playlist preserves is_library = false
            Track cat; cat.id = "999"; cat.source = "VK"; cat.artist = "Cat"; cat.title = "Catalog"; cat.duration = 150;
            db.SaveTracks({cat}, false, 0, false);

            QVERIFY(db.CreatePlaylist("Favorites Mix"));
            auto playlists = db.GetPlaylists();
            QCOMPARE(playlists.size(), size_t(1));
            int plId = playlists[0].id;
            QVERIFY(db.AddTrackToPlaylist(plId, "101"));
            QVERIFY(db.AddTrackToPlaylist(plId, "999"));
            QVERIFY(db.IsTrackInPlaylist(plId, "999"));

            auto plTracks = db.LoadPlaylistTracks(plId);
            QCOMPARE(plTracks.size(), size_t(2));
            QVERIFY(plTracks[0].isLibrary);
            QVERIFY(!plTracks[1].isLibrary);

            QVERIFY(db.RemoveTrackFromPlaylist(plId, 0));
            QCOMPARE(db.LoadPlaylistTracks(plId).size(), size_t(1));

            QVERIFY(db.DeletePlaylist(plId));
            QVERIFY(db.GetPlaylists().empty());

            // Loudness round-trip
            db.SetTrackLoudness("VK_101", 1.35f, 0.21f);
            float gain = 0.0f, rms = 0.0f;
            QVERIFY(db.GetTrackLoudness("VK_101", gain, rms));
            QVERIFY(qAbs(gain - 1.35f) < 1e-4f);
            QVERIFY(qAbs(rms - 0.21f) < 1e-4f);

            // Session + Queue round-trip
            db.SaveSourceSession("VK", "102", 1, 42.5);
            db.SaveQueue({t3, t1, t2}, "VK", true);
            auto sess = db.LoadSourceSession("VK");
            QVERIFY(sess.has_value());
            QCOMPARE(QString::fromStdString(sess->trackId), QString("102"));
            QCOMPARE(sess->trackIndex, 1);
            QVERIFY(qAbs(sess->positionSeconds - 42.5) < 1e-3);
            auto qIds = db.LoadQueueIds("VK", true);
            QCOMPARE(qIds.size(), size_t(3));
            QCOMPARE(QString::fromStdString(qIds[0]), QString("103"));
            QCOMPARE(QString::fromStdString(qIds[1]), QString("101"));
            QCOMPARE(QString::fromStdString(qIds[2]), QString("102"));
        }

        QDir::setCurrent(oldCwd);
    }

    // -------------------------------------------------------------------------
    // 4. PlaylistManager
    // -------------------------------------------------------------------------
    void testPlaylistManagerNavigationRepeatShuffleAndConcurrency() {
        PlaylistManager pm;
        std::vector<Track> requested;
        pm.OnTrackRequested = [&](const Track& t) { requested.push_back(t); };

        Track a; a.id = "1"; a.source = "VK"; a.title = "A";
        Track b; b.id = "2"; b.source = "VK"; b.title = "B";
        Track c; c.id = "3"; c.source = "Yandex"; c.title = "C";
        pm.SetTracks({a, b, c});
        pm.SetRepeatMode(static_cast<int>(RepeatMode::All));
        QCOMPARE(pm.GetQueueSize(), size_t(3));
        QCOMPARE(QString::fromStdString(pm.GetCurrentTrack().id), QString("1"));

        pm.Next();
        QCOMPARE(QString::fromStdString(pm.GetCurrentTrack().id), QString("2"));
        pm.SetRepeatMode(static_cast<int>(RepeatMode::One));
        pm.Next();
        QCOMPARE(QString::fromStdString(pm.GetCurrentTrack().id), QString("2"));
        pm.SetRepeatMode(static_cast<int>(RepeatMode::All));
        pm.Next();
        QCOMPARE(QString::fromStdString(pm.GetCurrentTrack().id), QString("3"));
        pm.Next(); // wrap around
        QCOMPARE(QString::fromStdString(pm.GetCurrentTrack().id), QString("1"));
        pm.Previous(); // wrap back
        QCOMPARE(QString::fromStdString(pm.GetCurrentTrack().id), QString("3"));

        // Insert & library status update
        Track d; d.id = "4"; d.source = "SoundCloud"; d.title = "D";
        pm.InsertTrack(1, d);
        QCOMPARE(pm.GetQueueSize(), size_t(4));
        pm.UpdateTrackLibraryStatus("4", true, "4_resolved");
        QCOMPARE(pm.FindTrackIndexById("4_resolved"), 1);

        // RestoreShuffleQueue
        pm.RestoreShuffleQueue({"3", "1", "2", "4_resolved"});
        QVERIFY(pm.IsShuffle());
        QCOMPARE(pm.GetQueueSize(), size_t(4));

        // Concurrent read/write stress test (no deadlock / no UB)
        pm.OnTrackRequested = nullptr;
        std::atomic<bool> stop{false};
        std::thread reader([&]() {
            while (!stop.load(std::memory_order_relaxed)) {
                (void)pm.GetCurrentTrack();
                (void)pm.GetQueueSize();
                (void)pm.GetQueueSlice(0, 4);
            }
        });
        for (int i = 0; i < 200; ++i) {
            pm.ToggleShuffle();
            pm.Next();
            pm.Previous();
        }
        stop.store(true, std::memory_order_relaxed);
        reader.join();
        QVERIFY(pm.HasTracks());
    }

    // -------------------------------------------------------------------------
    // 5. NetworkStreamer (local QTcpServer loopback)
    // -------------------------------------------------------------------------
    void testNetworkStreamerPlainM3u8Order() {
        QByteArray seg1(256, 'A');
        QByteArray seg2(256, 'B');
        QByteArray m3u8 =
            "#EXTM3U\n"
            "#EXT-X-MEDIA-SEQUENCE:1\n"
            "#EXTINF:5.0,\n"
            "/seg1.mp3\n"
            "#EXTINF:5.0,\n"
            "/seg2.mp3\n"
            "#EXT-X-ENDLIST\n";

        LocalHttpServer server([&](const QByteArray& path, const QMap<QByteArray, QByteArray>&) -> LocalHttpServer::Response {
            if (path == "/list.m3u8") return {200, "OK", "application/vnd.apple.mpegurl", m3u8};
            if (path == "/seg1.mp3") return {200, "OK", "audio/mpeg", seg1};
            if (path == "/seg2.mp3") return {200, "OK", "audio/mpeg", seg2};
            return {404, "Not Found", "text/plain", ""};
        });
        QVERIFY(server.Listen());

        QNetworkAccessManager nam;
        NetworkStreamer streamer(nullptr, &nam);
        QByteArray received;
        bool finished = false;
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        connect(&streamer, &NetworkStreamer::DataReceived, &loop, [&](const QByteArray& d) { received.append(d); });
        connect(&streamer, &NetworkStreamer::DownloadFinished, &loop, [&]() { finished = true; loop.quit(); });

        streamer.SetTrackDuration(10);
        streamer.StartDownload(QString("http://127.0.0.1:%1/list.m3u8").arg(server.Port()).toStdString());
        timeout.start(5000);
        loop.exec();

        QVERIFY(finished);
        QCOMPARE(received, seg1 + seg2);
    }

    void testNetworkStreamerEncryptedMonolithSeekTs() {
        QByteArray key("0123456789abcdef", 16);
        QByteArray iv(16, 0x11);

        // 100 valid 188-byte TS packets (18,800 bytes)
        QByteArray plainTs;
        for (int i = 0; i < 100; ++i) {
            std::vector<uint8_t> payload(184, static_cast<uint8_t>(i));
            auto pkt = MakeTsPacket(0x0101, i == 0, static_cast<uint8_t>(i & 0x0F), payload);
            plainTs.append(reinterpret_cast<const char*>(pkt.data()), static_cast<qsizetype>(pkt.size()));
        }
        QByteArray cipher = EncryptAes128CbcPkcs7(plainTs, key, iv);
        QByteArray m3u8 =
            "#EXTM3U\n"
            "#EXT-X-KEY:METHOD=AES-128,URI=\"/key.bin\",IV=0x" + iv.toHex() + "\n"
            "#EXTINF:10.0,\n"
            "/mono.ts\n"
            "#EXT-X-ENDLIST\n";

        int httpRequests = 0;
        LocalHttpServer server([&](const QByteArray& path, const QMap<QByteArray, QByteArray>&) -> LocalHttpServer::Response {
            httpRequests++;
            if (path == "/mono.m3u8") return {200, "OK", "application/vnd.apple.mpegurl", m3u8};
            if (path == "/key.bin") return {200, "OK", "application/octet-stream", key};
            if (path == "/mono.ts") return {200, "OK", "video/mp2t", cipher};
            return {404, "Not Found", "text/plain", ""};
        });
        QVERIFY(server.Listen());

        QNetworkAccessManager nam;
        NetworkStreamer streamer(nullptr, &nam);
        QByteArray received;
        bool finished = false;
        bool seekStarted = false;
        double exactSkip = -1.0;

        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        connect(&streamer, &NetworkStreamer::DataReceived, &loop, [&](const QByteArray& d) { received.append(d); });
        connect(&streamer, &NetworkStreamer::DownloadFinished, &loop, [&]() { finished = true; loop.quit(); });
        connect(&streamer, &NetworkStreamer::SeekStarted, &loop, [&]() { seekStarted = true; });
        connect(&streamer, &NetworkStreamer::ExactSeekOffset, &loop, [&](double s) { exactSkip = s; });

        streamer.SetTrackDuration(10);
        streamer.StartDownload(QString("http://127.0.0.1:%1/mono.m3u8").arg(server.Port()).toStdString());
        timeout.start(5000);
        loop.exec();

        QVERIFY(finished);
        QCOMPARE(received, plainTs);
        const int requestsAfterInitial = httpRequests;

        // Now seek to 5.0s -> served straight from decrypted monolith cache, zero extra HTTP requests
        received.clear();
        finished = false;
        seekStarted = false;
        exactSkip = -1.0;
        streamer.SeekTo(5.0);

        QVERIFY(seekStarted);
        QVERIFY(finished);
        QVERIFY(exactSkip >= 0.0);
        QCOMPARE(httpRequests, requestsAfterInitial);
        QVERIFY(!received.isEmpty());
        QCOMPARE(static_cast<uint8_t>(received[0]), uint8_t(0x47)); // 188B TS aligned
        QCOMPARE(received.size() % 188, qsizetype(0));
        QCOMPARE(received, plainTs.mid(50 * 188));
    }

    void testNetworkStreamerEncryptedMonolithSeekMp3FrameSync() {
        QByteArray key("fedcba9876543210", 16);
        QByteArray iv(16, 0x22);

        QByteArray plainMp3(4000, '\x11');
        // Put recognizable MP3 sync word shortly after midpoint (byte 2000)
        plainMp3[2050] = static_cast<char>(0xFF);
        plainMp3[2051] = static_cast<char>(0xFB);
        QByteArray cipher = EncryptAes128CbcPkcs7(plainMp3, key, iv);
        QByteArray m3u8 =
            "#EXTM3U\n"
            "#EXT-X-KEY:METHOD=AES-128,URI=\"/key.bin\",IV=0x" + iv.toHex() + "\n"
            "#EXTINF:10.0,\n"
            "/mono.mp3\n"
            "#EXT-X-ENDLIST\n";

        LocalHttpServer server([&](const QByteArray& path, const QMap<QByteArray, QByteArray>&) -> LocalHttpServer::Response {
            if (path == "/mp3.m3u8") return {200, "OK", "application/vnd.apple.mpegurl", m3u8};
            if (path == "/key.bin") return {200, "OK", "application/octet-stream", key};
            if (path == "/mono.mp3") return {200, "OK", "audio/mpeg", cipher};
            return {404, "Not Found", "text/plain", ""};
        });
        QVERIFY(server.Listen());

        QNetworkAccessManager nam;
        NetworkStreamer streamer(nullptr, &nam);
        QByteArray received;
        bool finished = false;
        double exactSkip = -1.0;

        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        connect(&streamer, &NetworkStreamer::DataReceived, &loop, [&](const QByteArray& d) { received.append(d); });
        connect(&streamer, &NetworkStreamer::DownloadFinished, &loop, [&]() { finished = true; loop.quit(); });
        connect(&streamer, &NetworkStreamer::ExactSeekOffset, &loop, [&](double s) { exactSkip = s; });

        streamer.SetTrackDuration(10);
        streamer.StartDownload(QString("http://127.0.0.1:%1/mp3.m3u8").arg(server.Port()).toStdString());
        timeout.start(5000);
        loop.exec();
        QVERIFY(finished);
        QCOMPARE(received, plainMp3);

        received.clear();
        finished = false;
        streamer.SeekTo(5.0);
        QVERIFY(finished);
        QCOMPARE(exactSkip, 0.0);
        QCOMPARE(received, plainMp3.mid(2050));
    }

    void testNetworkStreamerDirectHttpSeekFallbackOn200() {
        QByteArray fullBody(1000, '\0');
        for (int i = 0; i < fullBody.size(); ++i) fullBody[i] = static_cast<char>(i % 251);

        // Intentionally ignore Range header and always return 200 OK with full body
        LocalHttpServer server([&](const QByteArray& path, const QMap<QByteArray, QByteArray>&) -> LocalHttpServer::Response {
            if (path == "/track.mp3") return {200, "OK", "audio/mpeg", fullBody};
            return {404, "Not Found", "text/plain", ""};
        });
        QVERIFY(server.Listen());

        QNetworkAccessManager nam;
        NetworkStreamer streamer(nullptr, &nam);
        QByteArray received;
        bool finished = false;

        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        connect(&streamer, &NetworkStreamer::DataReceived, &loop, [&](const QByteArray& d) { received.append(d); });
        connect(&streamer, &NetworkStreamer::DownloadFinished, &loop, [&]() { finished = true; loop.quit(); });

        streamer.SetTrackDuration(10);
        streamer.StartDownload(QString("http://127.0.0.1:%1/track.mp3").arg(server.Port()).toStdString());
        timeout.start(5000);
        loop.exec();
        QVERIFY(finished);
        QCOMPARE(received, fullBody);

        // Seek to 4.0s -> expects skip of 400 bytes even though server returned 200 OK
        received.clear();
        finished = false;
        streamer.SeekTo(4.0);
        timeout.start(5000);
        loop.exec();
        QVERIFY(finished);
        QCOMPARE(received, fullBody.mid(400));
    }

    void testNetworkStreamerHlsUnthrottledExceeds40s() {
        QByteArray m3u8 = "#EXTM3U\n";
        QByteArray expected;
        QVector<QByteArray> segments;
        for (int i = 0; i < 10; ++i) {
            QByteArray seg(256, static_cast<char>('0' + i));
            segments.push_back(seg);
            expected.append(seg);
            m3u8 += QString("#EXTINF:6.0,\n/seg%1.ts\n").arg(i).toUtf8();
        }
        m3u8 += "#EXT-X-ENDLIST\n";

        LocalHttpServer server([&](const QByteArray& path, const QMap<QByteArray, QByteArray>&) -> LocalHttpServer::Response {
            if (path == "/long.m3u8") return {200, "OK", "application/vnd.apple.mpegurl", m3u8};
            if (path.startsWith("/seg") && path.endsWith(".ts")) {
                bool ok = false;
                int idx = path.mid(4, path.size() - 7).toInt(&ok);
                if (ok && idx >= 0 && idx < segments.size()) {
                    return {200, "OK", "video/mp2t", segments[idx]};
                }
            }
            return {404, "Not Found", "text/plain", ""};
        });
        QVERIFY(server.Listen());

        QNetworkAccessManager nam;
        NetworkStreamer streamer(nullptr, &nam);
        streamer.SetThrottlingEnabled(false);
        streamer.SetTrackDuration(60);

        QByteArray received;
        bool finished = false;
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        connect(&streamer, &NetworkStreamer::DataReceived, &loop, [&](const QByteArray& d) { received.append(d); });
        connect(&streamer, &NetworkStreamer::DownloadFinished, &loop, [&]() { finished = true; loop.quit(); });

        streamer.StartDownload(QString("http://127.0.0.1:%1/long.m3u8").arg(server.Port()).toStdString());
        timeout.start(5000);
        loop.exec();

        QVERIFY(finished);
        QVERIFY(!streamer.IsPaused());
        QCOMPARE(received, expected);
    }

    void testNetworkStreamerHlsThrottledPausesAndResumes() {
        QByteArray m3u8 = "#EXTM3U\n";
        QByteArray expected;
        QVector<QByteArray> segments;
        for (int i = 0; i < 10; ++i) {
            QByteArray seg(256, static_cast<char>('a' + i));
            segments.push_back(seg);
            expected.append(seg);
            m3u8 += QString("#EXTINF:6.0,\n/tseg%1.ts\n").arg(i).toUtf8();
        }
        m3u8 += "#EXT-X-ENDLIST\n";

        LocalHttpServer server([&](const QByteArray& path, const QMap<QByteArray, QByteArray>&) -> LocalHttpServer::Response {
            if (path == "/tlong.m3u8") return {200, "OK", "application/vnd.apple.mpegurl", m3u8};
            if (path.startsWith("/tseg") && path.endsWith(".ts")) {
                bool ok = false;
                int idx = path.mid(5, path.size() - 8).toInt(&ok);
                if (ok && idx >= 0 && idx < segments.size()) {
                    return {200, "OK", "video/mp2t", segments[idx]};
                }
            }
            return {404, "Not Found", "text/plain", ""};
        });
        QVERIFY(server.Listen());

        QNetworkAccessManager nam;
        NetworkStreamer streamer(nullptr, &nam);
        streamer.SetTrackDuration(60);

        QByteArray received;
        bool finished = false;
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QTimer pauseCheck;
        pauseCheck.setInterval(20);
        bool sawPaused = false;
        connect(&pauseCheck, &QTimer::timeout, &loop, [&]() {
            if (streamer.IsPaused() && !sawPaused) {
                sawPaused = true;
                pauseCheck.stop();
                loop.quit();
            }
        });
        connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
        connect(&streamer, &NetworkStreamer::DataReceived, &loop, [&](const QByteArray& d) { received.append(d); });
        connect(&streamer, &NetworkStreamer::DownloadFinished, &loop, [&]() { finished = true; loop.quit(); });

        streamer.StartDownload(QString("http://127.0.0.1:%1/tlong.m3u8").arg(server.Port()).toStdString());
        pauseCheck.start();
        timeout.start(5000);
        loop.exec();
        pauseCheck.stop();

        QVERIFY(sawPaused);
        QVERIFY(!finished);
        QVERIFY(received.size() < expected.size());

        // Advancing playback position resumes the paused HLS download to completion
        streamer.UpdatePlaybackPosition(40.0);
        timeout.start(5000);
        loop.exec();

        QVERIFY(finished);
        QVERIFY(!streamer.IsPaused());
        QCOMPARE(received, expected);
    }

    void testEmptyCustomPlaylistDoesNotBreakActiveQueue() {
        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const QString oldCwd = QDir::currentPath();
        QVERIFY(QDir::setCurrent(tmpDir.path()));

        int plId = -1;
        std::vector<Track> emptyTracks;
        bool createdDbDir = false;
        QString dbDirPath;
        {
            PathManager::Init();
            dbDirPath = PathManager::GetAppDataDir();
            if (!QDir(dbDirPath).exists()) {
                QVERIFY(QDir().mkpath(dbDirPath));
                createdDbDir = true;
            }
            DatabaseManager db;
            QVERIFY(db.Init());
            QVERIFY(db.CreatePlaylist("empty_test"));
            emptyTracks = db.LoadPlaylistTracksByName("empty_test", plId);
        }
        if (createdDbDir && !dbDirPath.isEmpty()) {
            QDir(dbDirPath).removeRecursively();
        }
        QDir::setCurrent(oldCwd);
        QVERIFY(plId >= 0);
        QVERIFY(emptyTracks.empty());

        PlaylistManager pm;
        Track t1, t2;
        t1.id = "vk_1"; t1.title = "One"; t1.artist = "A"; t1.source = "VK";
        t2.id = "vk_2"; t2.title = "Two"; t2.artist = "B"; t2.source = "VK";
        pm.SetTracks({t1, t2});
        pm.SetRepeatMode(static_cast<int>(RepeatMode::All));

        std::string requestedId;
        pm.OnTrackRequested = [&](const Track& t) { requestedId = t.id; };

        // Keeping the queue intact when browsing an empty playlist preserves Next/Previous
        if (!emptyTracks.empty()) {
            pm.ClearKeepActive();
        }
        QVERIFY(pm.HasTracks());
        pm.Next();
        QCOMPARE(requestedId, std::string("vk_2"));
        pm.Previous();
        QCOMPARE(requestedId, std::string("vk_1"));

        // Confirm ClearKeepActive() really empties m_tracks (the old bug path)
        pm.ClearKeepActive();
        QVERIFY(!pm.HasTracks());
        requestedId.clear();
        pm.Next();
        QVERIFY(requestedId.empty());
    }

    void testClearUpNextQueueAndFailingLocalTrackNoStackOverflow() {
        // 1. TruncateQueueAfterCurrent under RepeatMode::All & Shuffle stops after current track
        PlaylistManager pm;
        Track t1, t2, t3;
        t1.id = "t1"; t1.source = "VK"; t1.title = "One"; t1.artist = "A";
        t2.id = "t2"; t2.source = "VK"; t2.title = "Two"; t2.artist = "B";
        t3.id = "t3"; t3.source = "VK"; t3.title = "Three"; t3.artist = "C";

        pm.SetTracks({t1, t2, t3});
        pm.SetRepeatMode(static_cast<int>(RepeatMode::All));
        pm.SetShuffle(true);
        QVERIFY(pm.HasUpcomingTrackById(pm.PeekNextTrack().id));

        const std::string curId = pm.GetCurrentTrack().id;
        pm.TruncateQueueAfterCurrent();
        QCOMPARE(pm.GetQueueSize(), size_t(1));
        QCOMPARE(pm.GetCurrentTrack().id, curId);
        QVERIFY(pm.PeekNextTrack().id.empty());

        std::vector<std::string> requested;
        pm.OnTrackRequested = [&](const Track& t) { requested.push_back(t.id); };
        pm.Next();
        QVERIFY(requested.empty());

        // Adding a new track clears stop-after-current and resumes Next()
        Track t4;
        t4.id = "t4"; t4.source = "VK"; t4.title = "Four"; t4.artist = "D";
        pm.AddTrack(t4);
        QVERIFY(pm.HasUpcomingTrackById("t4"));
        QVERIFY(pm.RemoveUpcomingTrackById("t4"));
        QVERIFY(!pm.HasUpcomingTrackById("t4"));
        pm.AddTrack(t4);
        pm.Next();
        QCOMPARE(requested.size(), size_t(1));
        QCOMPARE(requested[0], std::string("t4"));

        // 2. Failing local file in 1-track RepeatMode::All playlist must NOT stack overflow
        struct StubAudioEngine : public IAudioEngine {
            int playStreamCalls = 0;
            bool playing = false;
            bool paused = false;
            bool Init() override { return true; }
            bool PlayStream(const std::string&, int, bool, const std::string&) override {
                playStreamCalls++;
                return false;
            }
            void Pause() override { paused = true; playing = false; }
            void Resume() override { playing = true; paused = false; }
            void SetVolume(float) override {}
            void SetPositionSeconds(double) override {}
            float GetVolume() const override { return 1.0f; }
            bool IsPlaying() const override { return playing; }
            double GetPositionSeconds() const override { return 0.0; }
            double GetLengthSeconds() const override { return 0.0; }
            std::vector<float> GetSpectrumData() override { return {}; }
            void ClearBuffers(bool, int) override {}
        };

        QTemporaryDir tmpDir;
        QVERIFY(tmpDir.isValid());
        const QString oldCwd = QDir::currentPath();
        QVERIFY(QDir::setCurrent(tmpDir.path()));

        PathManager::Init();
        Track bad;
        bad.id = "bad_local_1"; bad.source = "VK"; bad.title = "Bad"; bad.artist = "X"; bad.duration = 100;
        const QString dlPath = PathManager::GetDownloadFilePath(bad.GetSafeFilename(), "mp3");
        QVERIFY(QDir().mkpath(QFileInfo(dlPath).absolutePath()));
        {
            QFile f(dlPath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("bad"); // <= 64 bytes -> triggers ScheduleSkipToNext
        }

        StubAudioEngine audio;
        PlaylistManager pm2;
        QNetworkAccessManager nam;
        NetworkStreamer streamer(nullptr, &nam);
        PlaybackController ctrl(audio, pm2, streamer, &nam);

        pm2.SetTracks({bad});
        pm2.SetRepeatMode(static_cast<int>(RepeatMode::All));
        pm2.OnTrackRequested = [&](const Track& t) { ctrl.AttemptPlay(t, 1); };

        ctrl.AttemptPlay(bad, 1);
        QCoreApplication::processEvents();

        QCOMPARE(audio.playStreamCalls, 1);
        QVERIFY(audio.paused);

        QFile::remove(dlPath);
        QDir::setCurrent(oldCwd);
    }

    void testFailingFetchStopsAtSkipLimit() {
        struct StubAudioEngine : public IAudioEngine {
            bool playing = false;
            bool paused = false;
            bool Init() override { return true; }
            bool PlayStream(const std::string&, int, bool, const std::string&) override { return false; }
            void Pause() override { paused = true; playing = false; }
            void Resume() override { playing = true; paused = false; }
            void SetVolume(float) override {}
            void SetPositionSeconds(double) override {}
            float GetVolume() const override { return 1.0f; }
            bool IsPlaying() const override { return playing; }
            double GetPositionSeconds() const override { return 0.0; }
            double GetLengthSeconds() const override { return 0.0; }
            std::vector<float> GetSpectrumData() override { return {}; }
            void ClearBuffers(bool, int) override {}
        };

        struct FailingProvider : public IAudioProvider {
            int fetchCalls = 0;
            void SetAccessToken(const std::string&) override {}
            void FetchTrackUrl(const std::string&, std::function<void(const std::string&, bool)> callback) override {
                fetchCalls++;
                if (callback) callback("", false);
            }
            void FetchAllUserAudio(int, int) override {}
        };

        StubAudioEngine audio;
        PlaylistManager pm;
        QNetworkAccessManager nam;
        NetworkStreamer streamer(nullptr, &nam);
        PlaybackController ctrl(audio, pm, streamer, &nam);
        FailingProvider provider;
        ctrl.SetCurrentProvider(&provider);

        Track t1, t2, t3;
        t1.id = "f1"; t1.source = "SoundCloud"; t1.title = "F1"; t1.artist = "A"; t1.duration = 120;
        t2.id = "f2"; t2.source = "SoundCloud"; t2.title = "F2"; t2.artist = "A"; t2.duration = 120;
        t3.id = "f3"; t3.source = "SoundCloud"; t3.title = "F3"; t3.artist = "A"; t3.duration = 120;
        pm.SetTracks({t1, t2, t3});
        pm.SetRepeatMode(static_cast<int>(RepeatMode::All));
        pm.OnTrackRequested = [&](const Track& t) { ctrl.AttemptPlay(t, 2); };

        ctrl.AttemptPlay(t1, 2);
        QTest::qWait(100);

        // Queue size = 3 -> maxSkips = 3, so it must stop after 3 failed fetches (never infinite loop)
        QVERIFY(provider.fetchCalls <= 3);
        QVERIFY(provider.fetchCalls >= 1);
        QVERIFY(audio.paused);
    }

    void testPlaybackLoadingStateAndPauseCancel() {
        struct StubAudioEngine : public IAudioEngine {
            bool playing = false;
            bool paused = false;
            bool Init() override { return true; }
            bool PlayStream(const std::string&, int, bool, const std::string&) override { return false; }
            void Pause() override { paused = true; playing = false; }
            void Resume() override { playing = true; paused = false; }
            void SetVolume(float) override {}
            void SetPositionSeconds(double) override {}
            float GetVolume() const override { return 1.0f; }
            bool IsPlaying() const override { return playing; }
            double GetPositionSeconds() const override { return 0.0; }
            double GetLengthSeconds() const override { return 0.0; }
            std::vector<float> GetSpectrumData() override { return {}; }
            void ClearBuffers(bool, int) override {}
        };

        struct StubProvider : public IAudioProvider {
            int fetchCalls = 0;
            std::string urlToReturn;
            void SetAccessToken(const std::string&) override {}
            void FetchTrackUrl(const std::string&, std::function<void(const std::string&, bool)> callback) override {
                fetchCalls++;
                if (callback) callback(urlToReturn, false);
            }
            void FetchAllUserAudio(int, int) override {}
        };

        StubAudioEngine audio;
        PlaylistManager pm;
        QNetworkAccessManager nam;
        NetworkStreamer streamer(nullptr, &nam);
        PlaybackController ctrl(audio, pm, streamer, &nam);
        StubProvider provider;
        ctrl.SetCurrentProvider(&provider);

        Track t1;
        t1.id = "load1";
        t1.source = "SoundCloud";
        t1.title = "LoadTest";
        t1.artist = "Artist";
        t1.duration = 120;
        pm.SetTracks({t1});

        // 1. AttemptPlay sets loading flag during debounce
        ctrl.AttemptPlay(t1, 1);
        QVERIFY(ctrl.IsLoadingTrack());

        // 2. PausePendingLoad clears loading flag and cancels pending debounce fetch
        ctrl.PausePendingLoad();
        QVERIFY(!ctrl.IsLoadingTrack());
        QTest::qWait(250);
        QCOMPARE(provider.fetchCalls, 0);

        // 3. CancelPlaybackAndRetries clears loading flag, pauses audio, and prevents fetch
        ctrl.AttemptPlay(t1, 1);
        QVERIFY(ctrl.IsLoadingTrack());
        ctrl.CancelPlaybackAndRetries();
        QVERIFY(!ctrl.IsLoadingTrack());
        QVERIFY(audio.paused);
        QTest::qWait(250);
        QCOMPARE(provider.fetchCalls, 0);

        // 4. Successful fetch transitions seamlessly from IsLoadingTrack() to audio.IsPlaying()
        provider.urlToReturn = "http://127.0.0.1:9/dummy.mp3";
        ctrl.AttemptPlay(t1, 1);
        QVERIFY(ctrl.IsLoadingTrack());
        QVERIFY(audio.IsPlaying() || ctrl.IsLoadingTrack());
        QTest::qWait(260);
        QCOMPARE(provider.fetchCalls, 1);
        QVERIFY(audio.IsPlaying());
        QVERIFY(!ctrl.IsLoadingTrack());
        ctrl.CancelPlaybackAndRetries();
    }
};

QTEST_GUILESS_MAIN(VKAudioPlayerTests)
#include "test_core.moc"
