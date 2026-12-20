#pragma once
#include <string>
struct Settings {
    int originalSpeed = 100, originalFps = 60;
    bool originalFill = true;
    int wallpaper = 0;
    int style = 0, contrast = 100, fallback = 0;
    bool fill = false;
    std::wstring videoPath;
    std::wstring executablePath, settingsPath;
    int symbolSize = 18, speedPercent = 100, fps = 20;
    int videoSpeed = 100, videoFps = 60;
    bool snow = false, autoPause = true;
    bool startsWithWindows() const;
    void setStartup(bool on) const;
    void sync(bool save);
};
