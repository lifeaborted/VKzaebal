#include "AudioCaptureService.h"
#include "utils/path/PathManager.h"
#include "utils/logger/Logger.h"

#include <QString>
#include <string>
#include <thread>
#include <chrono>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

bool AudioCaptureService::RecordToFile(const std::string& filePath, int durationSeconds) {
#ifdef _WIN32
    mciSendStringW(L"open new type waveaudio alias rec", NULL, 0, NULL);
    mciSendStringW(L"record rec", NULL, 0, NULL);
    std::this_thread::sleep_for(std::chrono::seconds(durationSeconds > 0 ? durationSeconds : 7));

    std::wstring saveCmd = L"save rec \"" + QString::fromStdString(filePath).toStdWString() + L"\"";
    MCIERROR err = mciSendStringW(saveCmd.c_str(), NULL, 0, NULL);
    mciSendStringW(L"close rec", NULL, 0, NULL);
    return (err == 0);
#else
    Logger::Log(LogLevel::WARNING, "AudioCaptureService: Microphone recording is currently only implemented for Windows.");
    return false;
#endif
}

std::string AudioCaptureService::GetDefaultRecordPath() {
    return (PathManager::GetTempDir() + "/shazam_mic_record.wav").toStdString();
}
