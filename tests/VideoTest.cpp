#include "../src/Scene.h"
#include "../src/Settings.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <fstream>
#include <iostream>
#include <cassert>

using Microsoft::WRL::ComPtr;
namespace fs = std::filesystem;
void check(HRESULT hr) {
    if (FAILED(hr)) {
        std::cerr << "HRESULT: " << std::hex << hr << std::endl;
        exit(1);
    }
}

// Create a short original H.264 clip to test moving edges, color and vertical orientation.
void makeClip(const fs::path &file) {
    check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
    check(MFStartup(MF_VERSION));
    constexpr int w = 640, h = 360;
    ComPtr<IMFSinkWriter> writer;
    check(MFCreateSinkWriterFromURL(file.c_str(), nullptr, nullptr, &writer));
    auto format = [=](GUID codec) {
        ComPtr<IMFMediaType> type;
        check(MFCreateMediaType(&type));
        check(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
        check(type->SetGUID(MF_MT_SUBTYPE, codec));
        check(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
        check(MFSetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, w, h));
        check(MFSetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, 60, 1));
        check(MFSetAttributeRatio(type.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
        return type;
    };
    auto output = format(MFVideoFormat_H264);
    check(output->SetUINT32(MF_MT_AVG_BITRATE, 2000000));
    DWORD track = 0;
    check(writer->AddStream(output.Get(), &track));
    auto input = format(MFVideoFormat_RGB32);
    check(writer->SetInputMediaType(track, input.Get(), nullptr));
    check(writer->BeginWriting());
    for (int i = 0; i < 180; i++) {
        ComPtr<IMFMediaBuffer> buf;
        check(MFCreateMemoryBuffer(w * h * 4, &buf));
        BYTE *raw;
        check(buf->Lock(&raw, nullptr, nullptr));
        auto pixels = reinterpret_cast<DWORD *>(raw);
        double t = i / 180. * 6.283185;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int a = x - 320;
                DWORD c = 0x090919;
                if (hypot(a - 64 * sin(t), y - 144) < 109) {
                    c = y < 145 ? 0xffaf70 : 0xff505a;
                }
                if (y > 205 + 20 * sin(x * .021) + 9 * sin(x * .063)) {
                    c = 0x583473;
                }
                if (y > 232 + 21 * sin(x * .027) + 6 * sin(x * .111)) {
                    c = 0x241f46;
                }
                if (y > 273) {
                    c = sin(y * 2 + t + sin(x * .04 + t)) > .34 && abs(a - 64 * sin(t)) < 70
                            ? 0xf85171
                            : 0x121035;
                }
                if (abs(a) < 151 && abs(y - 102 + .0009 * a * a) < 10) {
                    c = 0xbd2337;
                }
                if (abs(a) < 123 && abs(y - 130) < 6) {
                    c = 0xe53b32;
                }
                if (abs(abs(a) - 75 - y * .046) < 10 && y > 96 && y < 281) {
                    c = 0xa61b2e;
                }
                if (abs(abs(a) - 78 - y * .046) < 4 && y > 96 && y < 281) {
                    c = 0x300d21;
                }
                pixels[(h - 1 - y) * w + x] = c;
            }
        }
        for (int j = 0; j < 95; j++) {
            int x = int(fmod(41 * j + 24 * sin(t + j) + 640, 630)),
                y = int(fmod(29 * j + i * 350. / 180, 350));
            for (int v = 0; v < 5; ++v) {
                for (int u = 0; u < 7; ++u) {
                    if (abs(u - 3) + abs(v - 2) < 4) {
                        pixels[(h - 1 - y - v) * w + x + u] = 0xffc8dc;
                    }
                }
            }
        }
        check(buf->Unlock());
        check(buf->SetCurrentLength(w * h * 4));
        ComPtr<IMFSample> sample;
        check(MFCreateSample(&sample));
        check(sample->AddBuffer(buf.Get()));
        check(sample->SetSampleTime(i * 10000000LL / 60));
        check(sample->SetSampleDuration(10000000 / 60));
        check(writer->WriteSample(track, sample.Get()));
    }
    check(writer->Finalize());
    writer.Reset();
    output.Reset();
    input.Reset();
    MFShutdown();
    CoUninitialize();
}

video::Picture waitFrame(video::Player &p, double time, double expected) {
    for (int i = 0; i < 500; i++) {
        auto f = p.at(time);
        if (f && abs(f->time - expected) < .005) {
            return f;
        }
        if (p.error()) {
            break;
        }
        Sleep(10);
    }
    std::cerr << "Frame timeout " << time << " expected " << expected << std::endl;
    exit(2);
}

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    auto dir = fs::current_path();
    auto clip = dir / L"Ворота.mp4", cache = dir / L"Ворота.asciiwall";
    makeClip(clip);
    std::cout << "MP4 created" << std::endl;
    video::Player p;
    p.open(clip, false);
    auto start = waitFrame(p, 0, 0), next = waitFrame(p, 1, 1);
    assert(start->width == 320 && start->height == 180);
    std::cout << start->width << "x" << start->height << " at " << next->time << std::endl;
    assert(start->pixels != next->pixels);
    auto wrap = waitFrame(p, 3.25, .25);
    assert(wrap->pixels != next->pixels);
    p.close();
    std::cout << "Live playback and loop passed" << std::endl;
    p.open(clip, false, true);
    auto raw = waitFrame(p, 0, 0);
    assert(raw->width == 640 && raw->height == 360 && raw->pixels.empty());
    assert(raw->rgb.size() == 640 * 360 && raw->rgb != waitFrame(p, 1, 1)->rgb);
    assert(!waitFrame(p, 3.25, .25)->rgb.empty());
    p.close();
    Scene normal;
    normal.build(640, 360, 14, video::original);
    normal.drawOriginal(*raw, true);
    GdiFlush();
    auto screen = static_cast<DWORD *>(normal.frame.pixels);
    for (size_t i = 0; i < raw->rgb.size(); ++i) {
        assert(((screen[i] ^ raw->rgb[i]) & 0xffffff) == 0);
    }
    normal.build(360, 360, 14, video::original);
    normal.drawOriginal(*raw, false);
    GdiFlush();
    screen = static_cast<DWORD *>(normal.frame.pixels);
    assert((screen[180] & 0xffffff) == 0 && (screen[180 * 360 + 180] & 0xffffff) != 0);
    normal.drawOriginal(*raw, true);
    GdiFlush();
    assert((screen[180] & 0xffffff) != 0);
    std::cout << "Original RGB playback, loop, fit and fill passed" << std::endl;
    video::Import save;
    if (fs::exists(cache)) {
        fs::remove(cache);
    }
    save.start(clip, cache);
    save.join();
    assert(save.progress == 100);
    {
        std::ifstream in(cache, std::ios::binary);
        in.seekg(12);
        uint32_t count = 0;
        double duration = 0;
        in.read(reinterpret_cast<char *>(&count), sizeof(count));
        in.read(reinterpret_cast<char *>(&duration), sizeof(duration));
        std::cout << "Cached " << count << " frames, " << duration << " seconds" << std::endl;
        assert(count == 180 && abs(duration - 3) < .001);
    }
    p.open(cache, true);
    assert(waitFrame(p, 0, 0)->pixels == start->pixels);
    assert(waitFrame(p, 1, 1)->pixels == next->pixels);
    assert(waitFrame(p, 3.25, .25)->pixels == wrap->pixels);
    p.close();
    std::cout << "Cache matches live frames" << std::endl;
    Scene scene;
    scene.build(1920, 1080, 14, video::live);
    auto tick = GetTickCount64();
    for (int style = 0; style < 4; ++style) {
        for (int k = 0; k < 5; k++) {
            scene.drawClip(*next, style, 100, false, false, 0);
        }
        GdiFlush();
        BITMAPFILEHEADER header{};
        header.bfType = 0x4d42;
        header.bfOffBits = sizeof(header) + sizeof(BITMAPINFOHEADER);
        header.bfSize = header.bfOffBits + 1920 * 1080 * 4;
        std::ofstream out("style-" + std::to_string(style) + ".bmp", std::ios::binary);
        out.write((char *)&header, sizeof(header));
        out.write((char *)&scene.frame.info.bmiHeader, sizeof(BITMAPINFOHEADER));
        out.write((char *)scene.frame.pixels, 1920 * 1080 * 4);
    }
    std::cout << "Mean render ms including BMP writes: " << (GetTickCount64() - tick) / 20.
              << std::endl;
    Settings a;
    a.settingsPath = (dir / L"video-test.ini").wstring();
    a.wallpaper = video::saved;
    a.videoPath = cache.wstring();
    a.style = 3;
    a.fill = true;
    a.sync(true);
    Settings b;
    b.settingsPath = a.settingsPath;
    b.sync(false);
    assert(b.wallpaper == video::saved && b.videoPath == a.videoPath && b.style == 3 && b.fill);
    a.wallpaper = video::original;
    a.videoPath = clip.wstring();
    a.originalFill = false;
    a.sync(true);
    b.sync(false);
    assert(b.wallpaper == video::original && b.videoPath == a.videoPath && !b.originalFill);
    p.open(dir / L"missing.mp4", false);
    for (int i = 0; i < 200 && !p.error(); i++) {
        Sleep(10);
    }
    assert(p.error());
    p.close();
    p.open(clip, true);
    for (int i = 0; i < 200 && !p.error(); i++) {
        Sleep(10);
    }
    assert(p.error());
    std::cout << "Invalid formats, missing input and settings passed" << std::endl;
}
