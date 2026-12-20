#include "Settings.h"
#include <windows.h>
#include <algorithm>
using namespace std;

constexpr auto startupKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";

bool Settings::startsWithWindows() const {
    wchar_t value[1024];
    DWORD bytes = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, startupKey, L"ForestEngine", RRF_RT_REG_SZ, nullptr,
                        value, &bytes) == ERROR_SUCCESS;
}

void Settings::setStartup(bool on) const {
    wstring commandLine = L"\"" + executablePath + L"\"";
    HKEY runKey;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, startupKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr,
                        &runKey, nullptr) != 0) {
        return;
    }
    if (on) {
        RegSetValueExW(runKey, L"ForestEngine", 0, REG_SZ,
                       reinterpret_cast<const BYTE *>(commandLine.c_str()),
                       DWORD((commandLine.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(runKey, L"ForestEngine");
    }
    RegCloseKey(runKey);
}

void Settings::sync(bool save) {
    auto option = [&](const wchar_t *name, int value, int minimum, int maximum) {
        if (save) {
            WritePrivateProfileStringW(L"Scene", name, to_wstring(value).c_str(),
                                       settingsPath.c_str());
        } else {
            value = clamp(int(GetPrivateProfileIntW(L"Scene", name, value, settingsPath.c_str())),
                          minimum, maximum);
        }
        return value;
    };
    wallpaper = option(L"Wallpaper", wallpaper, 0, 6);
    originalSpeed = option(L"OriginalSpeed", originalSpeed, 25, 200);
    originalFps = option(L"OriginalFPS", originalFps, 5, 60);
    originalFill = option(L"OriginalFill", originalFill, 0, 1) != 0;
    fallback = option(L"PreviousScene", fallback, 0, 3);
    style = option(L"Style", style, 0, 3);
    contrast = option(L"Contrast", contrast, 50, 200);
    fill = option(L"Fill", fill, 0, 1) != 0;
    if (save) {
        // INI files created by older versions use the system code page.
        // Store UTF-16 code units as ASCII hex to preserve Unicode filenames.
        std::wstring encoded;
        for (wchar_t c : videoPath) {
            wchar_t unit[5];
            swprintf_s(unit, L"%04X", static_cast<unsigned>(c));
            encoded += unit;
        }
        WritePrivateProfileStringW(L"Scene", L"Video", encoded.c_str(), settingsPath.c_str());
    } else {
        wchar_t encoded[16385]{};
        DWORD n =
            GetPrivateProfileStringW(L"Scene", L"Video", L"", encoded, 16385, settingsPath.c_str());
        videoPath.clear();
        for (DWORD i = 0; i + 4 <= n; i += 4) {
            videoPath += wchar_t(wcstoul(std::wstring(encoded + i, 4).c_str(), nullptr, 16));
        }
    }
    symbolSize = option(L"Size", symbolSize, 12, 28);
    speedPercent = option(L"Speed", speedPercent, 25, 200);
    fps = option(L"FPS", fps, 5, 60);
    videoSpeed = option(L"VideoSpeed", videoSpeed, 25, 200);
    videoFps = option(L"VideoFPS", videoFps, 5, 60);
    snow = option(L"Snow", snow, 0, 1) != 0;
    autoPause = option(L"AutoPause", autoPause, 0, 1) != 0;
}
