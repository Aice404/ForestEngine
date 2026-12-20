# ForestEngine

**Live ASCII and video wallpapers for Windows** · [Русский](README.md)

A campfire flickers by a lake, sparks rise above the tent and the moon shimmers on the water. ForestEngine draws the entire scene with colored characters on a black background. Switch landscapes or play a local video in its original colors or as ASCII art.

![Animated ASCII campfire](assets/forest.gif)

The engine runs behind your desktop icons. It uses C++17, Win32 GDI and Windows Media Foundation. No browser, Lively or external player is required. The tray menu is in Russian.

## Build and run

On Windows x64, install Visual Studio 2022 or newer or the standalone Build Tools with **Desktop development with C++**, MSVC and the Windows SDK. [Download the source](https://github.com/Aice404/ForestEngine/archive/refs/heads/main.zip), extract it and open PowerShell in the folder containing `build.cmd`.

```powershell
.\build.cmd
.\build\ForestEngine.exe
```

Close other live wallpaper apps before starting. Click the campfire in the notification area or launch the EXE again to open the menu. Under **Выбрать обои**, pick Forest Campfire, Great Wave, Mountain Lake or Northern Lights. Choose **Выход** to quit.

![Four animated landscapes](assets/gallery.png)

## Try a video

Use [the included H.264 sample](assets/gates.mp4) to try the three playback options. Video loops silently. All processing is local. Supported formats depend on your Windows codecs.

| Tray command | Result |
| --- | --- |
| Поставить обычное видео… | Play the original video. Toggle cropping to fit the full frame. |
| Открыть видео в ASCII… | Convert frames to glyphs during playback. Keep the source file available. |
| Преобразовать видео в ASCII… | Save a standalone copy to **Мои обои**. Once saved, this copy works without the source. |
| Стиль ASCII | Choose color, monochrome, Matrix or edges. Adjust contrast and cropping. |
| Восстановить обои | Reattach the wallpaper if Explorer changes the desktop window order. |

![Four ASCII styles applied to the same frame](assets/video-styles.png)

The three playback modes have independent speed and frame rate settings, up to 60 fps. Cached videos store timestamped RGB565 frames up to 320 pixels on the long side. A minute at 320 × 180 and 60 fps takes about 396 MiB. Each cache is limited to 512 MiB. Use direct playback for longer clips.

## Files and limitations

- The engine targets the primary monitor. It relies on Explorer's internal desktop windows, which can vary across Windows builds. It leaves the lock screen unchanged.
- Choose a writable folder for the EXE. Settings and the selected video path are stored alongside it in `ForestEngine.exe.ini`. Saved clips live in `%LOCALAPPDATA%\ForestEngine\Wallpapers`.
- Startup is opt-in for the current Windows user. To uninstall, uncheck **Запускать вместе с Windows**, quit and remove the EXE and INI. Keep or remove your saved clips separately.

## Tests

Run `.\build.cmd test` to build the app and check all four scenes. Run `.\build.cmd all` for the full suite including video playback, scaling, caching and settings. The video test needs a Windows H.264 encoder and decoder. Use `.\test-scenes.cmd` to run both tests without replacing the app executable. Tests run off-screen and write to `build`. Explorer integration requires a manual check.
