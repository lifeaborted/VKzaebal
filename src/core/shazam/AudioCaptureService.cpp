#include "AudioCaptureService.h"
#include "core/audio/miniaudio/miniaudio.h"
#include "utils/path/PathManager.h"
#include "utils/logger/Logger.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <string>
#include <thread>

namespace {

struct CaptureContext {
    ma_encoder encoder{};
    std::atomic<uint64_t> framesCaptured{0};
};

void CaptureDataCallback(ma_device* pDevice, void* /*pOutput*/, const void* pInput, ma_uint32 frameCount) {
    if (!pDevice || !pInput || frameCount == 0) return;
    auto* ctx = static_cast<CaptureContext*>(pDevice->pUserData);
    if (!ctx) return;
    ma_uint64 written = 0;
    if (ma_encoder_write_pcm_frames(&ctx->encoder, pInput, frameCount, &written) == MA_SUCCESS) {
        ctx->framesCaptured.fetch_add(written, std::memory_order_relaxed);
    }
}

} // namespace

bool AudioCaptureService::RecordToFile(const std::string& filePath, int durationSeconds) {
    const int clampedSec = std::clamp(durationSeconds > 0 ? durationSeconds : 7, 1, 20);
    const QString qPath = QString::fromStdString(filePath);
    QDir().mkpath(QFileInfo(qPath).absolutePath());
    QFile::remove(qPath);

    CaptureContext ctx;
    ma_encoder_config encCfg = ma_encoder_config_init(ma_encoding_format_wav, ma_format_s16, 1, 16000);
#ifdef _WIN32
    const std::wstring wPath = qPath.toStdWString();
    ma_result encRes = ma_encoder_init_file_w(wPath.c_str(), &encCfg, &ctx.encoder);
#else
    ma_result encRes = ma_encoder_init_file(filePath.c_str(), &encCfg, &ctx.encoder);
#endif
    if (encRes != MA_SUCCESS) {
        Logger::Log(LogLevel::ERROR, "AudioCaptureService: Failed to init WAV encoder (code " + std::to_string(encRes) + ")");
        return false;
    }

    ma_device_config devCfg = ma_device_config_init(ma_device_type_capture);
    devCfg.capture.format = ma_format_s16;
    devCfg.capture.channels = 1;
    devCfg.sampleRate = 16000;
    devCfg.dataCallback = CaptureDataCallback;
    devCfg.pUserData = &ctx;

    ma_device device{};
    ma_result initRes = ma_device_init(nullptr, &devCfg, &device);
    if (initRes != MA_SUCCESS) {
        Logger::Log(LogLevel::ERROR, "AudioCaptureService: Failed to init capture device (code " + std::to_string(initRes) + ")");
        ma_encoder_uninit(&ctx.encoder);
        QFile::remove(qPath);
        return false;
    }

    ma_result startRes = ma_device_start(&device);
    if (startRes != MA_SUCCESS) {
        Logger::Log(LogLevel::ERROR, "AudioCaptureService: Failed to start capture device (code " + std::to_string(startRes) + ")");
        ma_device_uninit(&device);
        ma_encoder_uninit(&ctx.encoder);
        QFile::remove(qPath);
        return false;
    }

    const int steps = clampedSec * 20;
    for (int i = 0; i < steps; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    // Stop and uninit capture device BEFORE finalizing encoder
    ma_device_stop(&device);
    ma_device_uninit(&device);
    ma_encoder_uninit(&ctx.encoder);

    const uint64_t frames = ctx.framesCaptured.load(std::memory_order_relaxed);
    if (frames == 0) {
        Logger::Log(LogLevel::WARNING, "AudioCaptureService: No audio frames captured.");
        QFile::remove(qPath);
        return false;
    }

    Logger::Log(LogLevel::INFO, "AudioCaptureService: Captured " + std::to_string(frames) + " frames to " + filePath);
    return true;
}

std::string AudioCaptureService::GetDefaultRecordPath() {
    return (PathManager::GetTempDir() + "/shazam_mic_record.wav").toStdString();
}
