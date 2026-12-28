#include "DialogService.h"
#include "utils/logger/Logger.h"

#include <QString>

#ifdef _WIN32
#include <windows.h>
#include <commdlg.h>
#include <shobjidl.h>
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "ole32.lib")
#include <vector>
#endif

std::string DialogService::OpenAudioFileDialog() {
#ifdef _WIN32
    OPENFILENAMEW ofn;
    WCHAR szFile[MAX_PATH] = {0};

    ZeroMemory(&ofn, sizeof(OPENFILENAMEW));
    ofn.lStructSize = sizeof(OPENFILENAMEW);
    ofn.hwndOwner = NULL;
    ofn.lpstrFile = szFile;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"Audio Files\0*.mp3;*.wav;*.aac;*.flac;*.ogg;*.m4a\0All Files\0*.*\0";
    ofn.nFilterIndex = 1;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR;

    if (GetOpenFileNameW(&ofn) == TRUE) {
        return QString::fromWCharArray(ofn.lpstrFile).toStdString();
    }
    return "";
#else
    Logger::Log(LogLevel::INFO, "DialogService: File open dialog is unavailable under QGuiApplication on this platform.");
    return "";
#endif
}

std::string DialogService::ChooseFolderDialog(const std::string& title) {
#ifdef _WIN32
    std::string result;
    HRESULT hr = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IFileOpenDialog *pFileDialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_ALL, IID_IFileOpenDialog, reinterpret_cast<void**>(&pFileDialog)))) {
        DWORD dwOptions;
        if (SUCCEEDED(pFileDialog->GetOptions(&dwOptions))) {
            pFileDialog->SetOptions(dwOptions | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
        }
        std::wstring wTitle = title.empty() ? L"Выберите папку для сохранения аудио" : QString::fromStdString(title).toStdWString();
        pFileDialog->SetTitle(wTitle.c_str());
        if (SUCCEEDED(pFileDialog->Show(NULL))) {
            IShellItem *pItem = nullptr;
            if (SUCCEEDED(pFileDialog->GetResult(&pItem))) {
                PWSTR pszFilePath = nullptr;
                if (SUCCEEDED(pItem->GetDisplayName(SIGDN_FILESYSPATH, &pszFilePath))) {
                    result = QString::fromWCharArray(pszFilePath).toStdString();
                    CoTaskMemFree(pszFilePath);
                }
                pItem->Release();
            }
        }
        pFileDialog->Release();
    }
    if (hr == S_OK) {
        CoUninitialize();
    }
    return result;
#else
    Q_UNUSED(title);
    Logger::Log(LogLevel::INFO, "DialogService: Folder picker dialog is unavailable under QGuiApplication on this platform.");
    return "";
#endif
}
