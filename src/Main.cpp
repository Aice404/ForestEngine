#include "Scene.h"
#include <shellapi.h>
#include <commdlg.h>
#include <wtsapi32.h>
#pragma comment(lib, "Wtsapi32.lib")
#include "Settings.h"
#include <chrono>

namespace {
using namespace std;
Settings config;
HINSTANCE instance;
HWND controller, wallpaper, desktopHost, iconLayer;
Scene scene;
double animationSeconds = 0;
bool paused = false, rebuildNeeded = true;
using Clock = std::chrono::steady_clock;
Clock::time_point lastTick{}, nextTick{};
Clock::time_point nextLayerCheck{};
bool layeredDesktop = false, sessionNotifications = false;
int pendingRefreshes = 0;

void requestDesktopRefresh() {
    // Explorer can rebuild its background several times during wake/unlock.
    pendingRefreshes = 3;
    nextLayerCheck = nextTick = lastTick = {};
}

int &speed() {
    if (config.wallpaper == video::original) {
        return config.originalSpeed;
    }
    return config.wallpaper >= video::live ? config.videoSpeed : config.speedPercent;
}

int &frameRate() {
    if (config.wallpaper == video::original) {
        return config.originalFps;
    }
    return config.wallpaper >= video::live ? config.videoFps : config.fps;
}

UINT taskbarCreated;
constexpr UINT trayMessage = WM_APP + 5;
NOTIFYICONDATAW trayIcon{};
video::Player player;
video::Import conversion;
video::Picture shown;
bool importing = false, menuOpen = false;
bool applyAfterImport = false;

void notice(const wchar_t *text) {
    trayIcon.uFlags = NIF_INFO;
    wcscpy_s(trayIcon.szInfoTitle, L"ForestEngine");
    wcscpy_s(trayIcon.szInfo, text);
    Shell_NotifyIcon(NIM_MODIFY, &trayIcon);
}

void selectScene(int id, const std::wstring &file = L"") {
    // A later manual choice takes priority over a pending conversion.
    applyAfterImport = false;
    player.close();
    shown.reset();
    if (config.wallpaper < video::live) {
        config.fallback = config.wallpaper;
    }
    config.videoPath = file;
    config.wallpaper = id;
    if (id >= video::live) {
        player.open(file, id == video::saved, id == video::original);
        paused = false;
    }
    animationSeconds = 0;
    lastTick = nextTick = {};
    rebuildNeeded = true;
    config.sync(true);
}

void saveVideo(const std::wstring &source, bool apply);
void chooseVideo(int mode) {
    wchar_t path[4096]{};
    OPENFILENAMEW dialog{sizeof(OPENFILENAMEW)};
    dialog.hwndOwner = controller;
    dialog.lpstrTitle = mode == video::original ? L"Поставить обычное видео на рабочий стол"
                        : mode == video::saved  ? L"Загрузить видео и преобразовать в ASCII-обои"
                                                : L"Открыть видео в ASCII";
    dialog.lpstrFilter = L"Видео (MP4, MOV, M4V, AVI, WMV, MKV, "
                         L"WebM)\0*.mp4;*.mov;*.m4v;*.avi;*.wmv;*.mkv;*.webm\0\0";
    dialog.lpstrFile = path;
    dialog.nMaxFile = 4096;
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_EXPLORER;
    if (GetOpenFileNameW(&dialog)) {
        if (mode == video::saved) {
            saveVideo(path, true);
        } else {
            selectScene(mode, path);
        }
    } else if (CommDlgExtendedError()) {
        notice(L"Не удалось открыть окно выбора видео.");
    }
}

void saveVideo(const std::wstring &source, bool apply) {
    auto dir = video::library();
    if (dir.empty()) {
        notice(L"Не найдена папка библиотеки.");
        return;
    }
    auto name = filesystem::path(source).stem().wstring().substr(0, 100);
    auto path = dir / (name + L".asciiwall");
    std::error_code ec;
    for (int n = 2; filesystem::exists(path, ec) && !ec; n++) {
        path = dir / (name + L" (" + to_wstring(n) + L").asciiwall");
    }
    if (ec) {
        notice(L"Не удалось открыть библиотеку.");
        return;
    }
    conversion.start(source, path);
    applyAfterImport = apply;
    importing = true;
    notice(apply ? L"Преобразование началось. Готовые обои включатся автоматически."
                 : L"Подготовка копии. Процент выполнения виден в меню.");
}

void drawCurrent() {
    if (config.wallpaper < video::live) {
        scene.draw(animationSeconds, config.snow);
        return;
    }
    auto picture = player.at(animationSeconds);
    if (!picture) {
        PatBlt(scene.frame.dc, 0, 0, scene.pixelWidth, scene.pixelHeight, BLACKNESS);
        return;
    }
    if (config.wallpaper == video::original) {
        scene.drawOriginal(*picture, config.originalFill);
    } else {
        scene.drawClip(*picture, config.style, config.contrast, config.fill, config.snow,
                       animationSeconds);
    }
    shown = picture;
}

void installTrayIcon() {
    trayIcon.cbSize = sizeof(trayIcon);
    trayIcon.hWnd = controller;
    trayIcon.uID = 1;
    trayIcon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    trayIcon.uCallbackMessage = trayMessage;
    if (!trayIcon.hIcon) {
        BYTE mask[128]{};
        DWORD pixel[1024]{};
        for (int y = 0; y < 32; y++) {
            for (int x = 0; x < 32; x++) {
                int a = x - 16, b = 28 - y;
                if (a * a + (y - 16) * (y - 16) < 246) {
                    pixel[y * 32 + x] = 0xff081c21;
                }
                if (b >= 0 && b < 25 && abs(a - int(2 * sin(b * .32))) < 11 - b * .41) {
                    pixel[y * 32 + x] = (b < 13 && abs(a) < 6 - b * .42) ? 0xffffdf65 : 0xffff6823;
                }
            }
        }
        trayIcon.hIcon = CreateIcon(instance, 32, 32, 1, 32, mask, (BYTE *)pixel);
    }
    wcscpy_s(trayIcon.szTip, L"ForestEngine • Выбор обоев");
    Shell_NotifyIcon(NIM_ADD, &trayIcon);
}

void renderFrame() {
    drawCurrent();
    InvalidateRect(wallpaper, nullptr, FALSE);
    UpdateWindow(wallpaper);
}

// Fixed actions use a single ID. Ranges encode the selected value or list index.
namespace tray {
enum Action {
    togglePause = 1,
    toggleSnow,
    toggleAutoPause,
    toggleStartup,
    exitApp,
    restoreDesktop,
    sceneBase = 10,
    openAscii = 20,
    saveCurrent,
    cancelImport,
    openLibrary,
    convertVideo,
    openOriginal,
    toggleVideoMode,
    toggleOriginalFill,
    styleBase = 30,
    contrastBase = 40,
    toggleAsciiFill = 45,
    symbolBase = 100,
    speedBase = 200,
    fpsBase = 500,
    libraryBase = 1000
};
using Library = vector<filesystem::path>;
} // namespace tray

HMENU buildTrayMenu(const tray::Library &files) {
    using namespace tray;
    const bool original = config.wallpaper == video::original;
    HMENU menu = CreatePopupMenu();
    auto add = [&](int id, const wstring &text, bool check = false) {
        AppendMenuW(menu, MF_STRING | (check ? MF_CHECKED : 0), id, text.c_str());
    };
    auto sep = [&]() { AppendMenuW(menu, MF_SEPARATOR, 0, nullptr); };
    auto importAction = [&](HMENU target) {
        if (importing) {
            auto label = L"Отменить преобразование · " +
                         to_wstring(max(0, conversion.progress.load())) + L"%";
            AppendMenuW(target, MF_STRING, cancelImport, label.c_str());
        } else {
            AppendMenuW(target, MF_STRING, convertVideo, L"Преобразовать видео в ASCII…");
            SetMenuDefaultItem(target, convertVideo, FALSE);
        }
        AppendMenuW(target, MF_SEPARATOR, 0, nullptr);
    };
    add(openOriginal, L"Поставить обычное видео…", original);
    add(openAscii, L"Открыть видео в ASCII…", config.wallpaper == video::live);
    importAction(menu);
    if (original || config.wallpaper == video::live) {
        add(toggleVideoMode,
            original ? L"Показать этот ролик в ASCII" : L"Показать оригинал без ASCII");
        if (original) {
            add(toggleOriginalFill, L"Заполнить экран с обрезкой", config.originalFill);
        }
        sep();
    }
    const wchar_t *titles[] = {L"Лесной костёр", L"Великая волна", L"Горное озеро",
                               L"Северное сияние"};
    HMENU gallery = CreatePopupMenu();
    for (int i = 0; i < 4; ++i) {
        AppendMenuW(gallery, MF_STRING, sceneBase + i, titles[i]);
    }
    if (config.wallpaper < video::live) {
        CheckMenuRadioItem(gallery, sceneBase, sceneBase + 3, sceneBase + config.wallpaper,
                           MF_BYCOMMAND);
    }
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(gallery), L"Выбрать обои");
    HMENU libraryMenu = CreatePopupMenu();
    AppendMenuW(libraryMenu, MF_STRING, openOriginal, L"Поставить обычное видео…");
    importAction(libraryMenu);
    if (files.empty()) {
        AppendMenuW(libraryMenu, MF_GRAYED, 0, L"Здесь появятся сохранённые видео");
    }
    for (size_t i = 0; i < files.size(); ++i) {
        wstring title = files[i].stem().wstring();
        for (size_t position = 0; (position = title.find(L'&', position)) != wstring::npos;
             position += 2) {
            title.insert(position, L"&");
        }
        AppendMenuW(libraryMenu, MF_STRING | (files[i] == config.videoPath ? MF_CHECKED : 0),
                    libraryBase + i, title.c_str());
    }
    AppendMenuW(libraryMenu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(libraryMenu, MF_STRING, openLibrary, L"Открыть папку");
    AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(libraryMenu), L"Мои обои");
    if (!importing && config.wallpaper == video::live && shown) {
        add(saveCurrent, L"Сохранить в мои обои");
    }
    if (!original) {
        HMENU styles = CreatePopupMenu();
        const wchar_t *colors[] = {L"Цветной", L"Монохромный", L"Матрица", L"Контуры"};
        for (int i = 0; i < 4; i++) {
            AppendMenuW(styles, MF_STRING, styleBase + i, colors[i]);
        }
        CheckMenuRadioItem(styles, styleBase, styleBase + 3, styleBase + config.style,
                           MF_BYCOMMAND);
        AppendMenuW(styles, MF_SEPARATOR, 0, nullptr);
        for (int i = 0; i < 3; i++) {
            AppendMenuW(styles, MF_STRING, contrastBase + i,
                        (L"Контраст " + to_wstring(75 + 25 * i) + L"%").c_str());
        }
        CheckMenuRadioItem(styles, contrastBase, contrastBase + 2,
                           contrastBase + (config.contrast - 75) / 25, MF_BYCOMMAND);
        AppendMenuW(styles, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(styles, MF_STRING | (config.fill ? MF_CHECKED : 0), toggleAsciiFill,
                    L"Заполнить экран с обрезкой");
        AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(styles), L"Стиль ASCII");
    }
    sep();
    add(togglePause, paused ? L"Продолжить" : L"Пауза");
    if (!original) {
        add(toggleSnow, L"Снег", config.snow);
    }
    add(toggleAutoPause, L"Пауза под развёрнутым окном", config.autoPause);
    sep();
    if (!original) {
        for (int i : {14, 18, 23}) {
            add(symbolBase + i, L"Символы  " + to_wstring(i), config.symbolSize == i);
        }
        sep();
    }
    for (int i : {50, 100, 150, 200}) {
        add(speedBase + i, L"Скорость  " + to_wstring(i) + L"%", speed() == i);
    }
    sep();
    for (int i : {10, 15, 20, 30, 60}) {
        add(fpsBase + i, to_wstring(i) + L" кадров/с", frameRate() == i);
    }
    sep();
    add(restoreDesktop, L"Восстановить обои");
    add(toggleStartup, L"Запускать вместе с Windows", config.startsWithWindows());
    add(exitApp, L"Выход");
    return menu;
}

void handleTrayCommand(int command, const tray::Library &files) {
    using namespace tray;
    if (!command) {
        return;
    }
    if (command == exitApp) {
        PostMessage(controller, WM_CLOSE, 0, 0);
        return;
    }
    if (command >= libraryBase) {
        const auto index = size_t(command - libraryBase);
        if (index < files.size()) {
            selectScene(video::saved, files[index].wstring());
        }
        return;
    }
    if (command >= sceneBase && command < sceneBase + 4) {
        selectScene(command - sceneBase);
        return;
    }
    switch (command) {
    case openAscii:
        chooseVideo(video::live);
        return;
    case convertVideo:
        chooseVideo(video::saved);
        return;
    case openOriginal:
        chooseVideo(video::original);
        return;
    }
    if (command == toggleVideoMode) {
        auto path = config.videoPath;
        selectScene(config.wallpaper == video::original ? video::live : video::original, path);
        return;
    }
    if (command == toggleOriginalFill) {
        config.originalFill = !config.originalFill;
    }
    if (command == saveCurrent) {
        saveVideo(config.videoPath, false);
        return;
    }
    if (command == cancelImport) {
        conversion.abort();
        return;
    }
    if (command == openLibrary) {
        auto dir = video::library();
        if (!dir.empty()) {
            filesystem::create_directories(dir);
            ShellExecuteW(controller, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return;
    }
    if (command >= styleBase && command <= styleBase + 3) {
        config.style = command - styleBase;
    }
    if (command >= contrastBase && command <= contrastBase + 2) {
        config.contrast = 75 + 25 * (command - contrastBase);
    }
    if (command == restoreDesktop) {
        rebuildNeeded = true;
        requestDesktopRefresh();
        return;
    }
    if (command == toggleAsciiFill) {
        config.fill = !config.fill;
    }
    if (command == togglePause) {
        paused = !paused;
    }
    if (command == toggleSnow) {
        config.snow = !config.snow;
    }
    if (command == toggleAutoPause) {
        config.autoPause = !config.autoPause;
    }
    if (command == toggleStartup) {
        config.setStartup(!config.startsWithWindows());
    }
    if (command > fpsBase) {
        frameRate() = command - fpsBase;
    } else if (command > speedBase) {
        speed() = command - speedBase;
    } else if (command > symbolBase) {
        config.symbolSize = command - symbolBase;
        rebuildNeeded = true;
    }
    config.sync(true);
    lastTick = nextTick = {};
    if (IsWindow(wallpaper) && !rebuildNeeded) {
        renderFrame();
    }
}

void menuContents() {
    const auto files = video::list();
    HMENU menu = buildTrayMenu(files);
    POINT position;
    GetCursorPos(&position);
    SetForegroundWindow(controller);
    int command = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN,
                                 position.x, position.y, 0, controller, nullptr);
    DestroyMenu(menu);
    PostMessage(controller, WM_NULL, 0, 0);
    handleTrayCommand(command, files);
}

void showMenu() {
    if (menuOpen) {
        return;
    }
    menuOpen = true;
    try {
        menuContents();
    } catch (...) {
        notice(L"Ошибка работы с файлом. Проверьте доступ к папке.");
    }
    menuOpen = false;
}

bool desktopCovered() {
    HWND foreground = GetForegroundWindow();
    if (!foreground || foreground == controller || foreground == desktopHost ||
        foreground == GetShellWindow() || IsIconic(foreground)) {
        return false;
    }
    RECT r{}, work{};
    if (!GetWindowRect(foreground, &r) || !SystemParametersInfo(SPI_GETWORKAREA, 0, &work, 0)) {
        return false;
    }
    return r.left <= work.left + 1 && r.top <= work.top + 1 && r.right >= work.right - 1 &&
           r.bottom >= work.bottom - 1;
}

LRESULT CALLBACK wallpaperProc(HWND window, UINT msg, WPARAM a, LPARAM b) {
    if (msg == WM_NCHITTEST) {
        return HTTRANSPARENT;
    }
    if (msg == WM_ERASEBKGND) {
        return 1;
    }
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC h = BeginPaint(window, &ps);
        if (scene.frame.dc) {
            BitBlt(h, 0, 0, scene.pixelWidth, scene.pixelHeight, scene.frame.dc, 0, 0, SRCCOPY);
        }
        EndPaint(window, &ps);
        return 0;
    }
    if (msg == WM_DESTROY && wallpaper == window) {
        wallpaper = nullptr;
    }
    return DefWindowProc(window, msg, a, b);
}

bool attachToDesktop() {
    if (IsWindow(wallpaper)) {
        DestroyWindow(wallpaper);
    }
    HWND programManager = FindWindow(L"Progman", nullptr);
    if (!programManager) {
        return false;
    }
    DWORD_PTR result;
    // Ask Explorer to create the wallpaper host without blocking the tray indefinitely.
    constexpr UINT requestWallpaperHost = 0x052c;
    SendMessageTimeout(programManager, requestWallpaperHost, 13, 1, SMTO_ABORTIFHUNG, 800, &result);
    iconLayer = FindWindowEx(programManager, nullptr, L"SHELLDLL_DefView", nullptr);
    // Explorer either hosts the icons under Progman or uses a separate WorkerW.
    layeredDesktop =
        iconLayer && (GetWindowLongPtr(programManager, GWL_EXSTYLE) & WS_EX_NOREDIRECTIONBITMAP);
    desktopHost = layeredDesktop ? programManager : nullptr;
    if (!layeredDesktop) {
        HWND top = nullptr;
        while ((top = FindWindowEx(nullptr, top, nullptr, nullptr))) {
            if (FindWindowEx(top, nullptr, L"SHELLDLL_DefView", nullptr)) {
                desktopHost = FindWindowEx(nullptr, top, L"WorkerW", nullptr);
                break;
            }
        }
    }
    if (!desktopHost) {
        return false;
    }
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    POINT origin{};
    ScreenToClient(desktopHost, &origin);
    scene.build(w, h, config.symbolSize, config.wallpaper);
    drawCurrent();
    wallpaper =
        CreateWindowEx(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | (layeredDesktop ? WS_EX_LAYERED : 0),
                       L"ForestPixels", L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, origin.x,
                       origin.y, w, h, desktopHost, nullptr, instance, nullptr);
    if (!wallpaper) {
        return false;
    }
    if ((layeredDesktop && !SetLayeredWindowAttributes(wallpaper, 0, 255, LWA_ALPHA)) ||
        !SetWindowPos(wallpaper, layeredDesktop ? iconLayer : HWND_TOP, origin.x, origin.y, w, h,
                      SWP_NOACTIVATE | SWP_SHOWWINDOW)) {
        DestroyWindow(wallpaper);
        return false;
    }
    UpdateWindow(wallpaper);
    rebuildNeeded = false;
    return true;
}

// Keep the existing window and video decoder alive when only the stacking order changed.
bool refreshDesktopLayer(bool force) {
    if (GetParent(wallpaper) != desktopHost || scene.pixelWidth != GetSystemMetrics(SM_CXSCREEN) ||
        scene.pixelHeight != GetSystemMetrics(SM_CYSCREEN)) {
        return false;
    }
    HWND after = HWND_TOP;
    if (layeredDesktop) {
        if (FindWindow(L"Progman", nullptr) != desktopHost) {
            return false;
        }
        auto icons = FindWindowEx(desktopHost, nullptr, L"SHELLDLL_DefView", nullptr);
        if (!icons) {
            return false;
        }
        after = icons;
        // Ignore unrelated windows. Only the order of icons, wallpaper and WorkerW matters.
        bool seenIcons = false;
        auto background = FindWindowEx(desktopHost, nullptr, L"WorkerW", nullptr);
        for (HWND child = GetWindow(desktopHost, GW_CHILD); child;
             child = GetWindow(child, GW_HWNDNEXT)) {
            if (child == icons) {
                seenIcons = true;
            }
            if (child == background) {
                force = true;
                break;
            }
            if (child == wallpaper) {
                force = force || !seenIcons;
                break;
            }
        }
    } else if (!IsWindowVisible(desktopHost)) {
        return false;
    }
    if (!force && IsWindowVisible(wallpaper)) {
        return true;
    }
    POINT origin{};
    if (!ScreenToClient(desktopHost, &origin)) {
        return false;
    }
    if (layeredDesktop && !SetLayeredWindowAttributes(wallpaper, 0, 255, LWA_ALPHA)) {
        return false;
    }
    if (!SetWindowPos(wallpaper, after, origin.x, origin.y, scene.pixelWidth, scene.pixelHeight,
                      SWP_NOACTIVATE | SWP_SHOWWINDOW)) {
        return false;
    }
    RedrawWindow(wallpaper, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    return true;
}

void tick() {
    if (!menuOpen && importing) {
        const int state = conversion.progress.load();
        if (state < 0 || state == 100) {
            conversion.join();
            importing = false;
            if (state == 100) {
                if (applyAfterImport) {
                    selectScene(video::saved, conversion.result.wstring());
                    notice(L"Обои сохранены в «Мои обои» и включены.");
                } else {
                    notice(L"Копия готова. Выберите её в разделе «Мои обои».");
                }
            } else if (state == -3) {
                notice(L"Копия превышает 512 МБ. Выберите более короткий ролик.");
            } else if (state != -2) {
                notice(L"Ошибка сохранения. Проверьте формат и свободное место.");
            }
        }
    }
    if (!menuOpen && config.wallpaper >= video::live && player.error()) {
        selectScene(config.fallback);
        notice(L"Видео недоступно или формат не поддерживается. Попробуйте MP4 с H.264.");
    }
    if (Clock::now() >= nextLayerCheck) {
        if (!rebuildNeeded && IsWindow(wallpaper) && IsWindow(desktopHost) &&
            !refreshDesktopLayer(pendingRefreshes > 0)) {
            rebuildNeeded = true;
        }
        if (pendingRefreshes > 0) {
            --pendingRefreshes;
        }
        nextLayerCheck = Clock::now() + chrono::milliseconds(pendingRefreshes == 2 ? 400 : 2000);
    }
    if (rebuildNeeded || !IsWindow(wallpaper) || !IsWindow(desktopHost)) {
        if (!attachToDesktop()) {
            nextTick = Clock::now() + chrono::seconds(2);
            return;
        }
    }
    auto now = Clock::now();
    bool pauseRendering = paused || (config.autoPause && desktopCovered());
    if (!pauseRendering || (config.wallpaper >= video::live && !shown)) {
        if (lastTick != Clock::time_point{} && !pauseRendering &&
            (config.wallpaper < video::live || shown)) {
            const double elapsedSeconds = chrono::duration<double>(now - lastTick).count();
            if (elapsedSeconds < 2) {
                animationSeconds += elapsedSeconds * (speed() / 100.);
            }
        }
        renderFrame();
    }
    lastTick = pauseRendering ? Clock::time_point{} : now;
    if (pauseRendering) {
        nextTick = now + chrono::milliseconds(500);
        return;
    }
    // Schedule from the previous deadline, not from completion of a frame.
    const auto period = chrono::nanoseconds(1000000000 / frameRate());
    if (nextTick == Clock::time_point{} || nextTick + period < now) {
        nextTick = now;
    }
    nextTick += period;
}

LRESULT CALLBACK controllerProc(HWND window, UINT msg, WPARAM a, LPARAM b) {
    if (msg == taskbarCreated) {
        installTrayIcon();
        rebuildNeeded = true;
        requestDesktopRefresh();
        return 0;
    }
    switch (msg) {
    case WM_POWERBROADCAST:
        if (a == PBT_APMRESUMEAUTOMATIC || a == PBT_APMRESUMESUSPEND ||
            a == PBT_APMRESUMECRITICAL) {
            requestDesktopRefresh();
        }
        return TRUE;
    case WM_WTSSESSION_CHANGE:
        if (a == WTS_SESSION_UNLOCK || a == WTS_CONSOLE_CONNECT || a == WTS_REMOTE_CONNECT) {
            requestDesktopRefresh();
        }
        return 0;
    case WM_DISPLAYCHANGE:
        requestDesktopRefresh();
        return 0;
    case trayMessage:
        if (b == WM_RBUTTONUP || b == WM_LBUTTONUP) {
            showMenu();
        }
        return 0;
    case WM_APP + 6:
        showMenu();
        return 0;
    case WM_DESTROY:
        if (sessionNotifications) {
            WTSUnRegisterSessionNotification(window);
        }
        conversion.abort();
        player.close();
        Shell_NotifyIcon(NIM_DELETE, &trayIcon);
        DestroyIcon(trayIcon.hIcon);
        if (IsWindow(wallpaper)) {
            DestroyWindow(wallpaper);
        }
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(window, msg, a, b);
}

} // namespace
int WINAPI wWinMain(HINSTANCE h, HINSTANCE, LPWSTR arg, int) {
    instance = h;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HWND running = FindWindow(L"ForestControl", nullptr);
    if (!wcscmp(arg, L"--quit")) {
        if (running) {
            PostMessage(running, WM_CLOSE, 0, 0);
        }
        return 0;
    }
    if (running) {
        PostMessage(running, WM_APP + 6, 0, 0);
        return 0;
    }
    wchar_t path[MAX_PATH];
    GetModuleFileName(nullptr, path, MAX_PATH);
    config.executablePath = path;
    config.settingsPath = config.executablePath + L".ini";
    config.sync(false);
    if (config.wallpaper >= video::live) {
        player.open(config.videoPath, config.wallpaper == video::saved,
                    config.wallpaper == video::original);
    }
    taskbarCreated = RegisterWindowMessage(L"TaskbarCreated");
    WNDCLASS wc{};
    wc.hInstance = h;
    wc.lpfnWndProc = wallpaperProc;
    wc.lpszClassName = L"ForestPixels";
    RegisterClass(&wc);
    wc.lpfnWndProc = controllerProc;
    wc.lpszClassName = L"ForestControl";
    RegisterClass(&wc);
    controller = CreateWindow(L"ForestControl", L"ASCII Forest", WS_POPUP, 0, 0, 0, 0, nullptr,
                              nullptr, h, nullptr);
    if (!controller) {
        return 2;
    }
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    sessionNotifications =
        WTSRegisterSessionNotification(controller, NOTIFY_FOR_THIS_SESSION) != FALSE;
    installTrayIcon();
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
                                          TIMER_MODIFY_STATE | SYNCHRONIZE);
    bool runningLoop = true;
    while (runningLoop) {
        MSG m;
        while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) {
                runningLoop = false;
                break;
            }
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        if (!runningLoop) {
            break;
        }
        auto remaining =
            chrono::duration_cast<chrono::nanoseconds>(nextTick - Clock::now()).count();
        if (remaining <= 0) {
            try {
                tick();
            } catch (...) {
                DestroyWindow(controller);
            }
            continue;
        }
        // Negative due times are relative, in 100 ns units. Messages can still wake the tray.
        LARGE_INTEGER due{};
        due.QuadPart = -max(1LL, remaining / 100);
        bool armed = timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE);
        MsgWaitForMultipleObjectsEx(armed ? 1 : 0, armed ? &timer : nullptr,
                                    armed ? INFINITE : DWORD(remaining / 1000000 + 1), QS_ALLINPUT,
                                    MWMO_INPUTAVAILABLE);
    }
    if (timer) {
        CloseHandle(timer);
    }
    CoUninitialize();
    return 0;
}
