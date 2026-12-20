#pragma once
#include <windows.h>
#include <cmath>
#include <algorithm>
#include <vector>
#include <string>
#include <stdexcept>
#include <cstdint>

// A top-down DIB selected into a memory DC. GDI objects must be deselected before deletion.
struct Surface {
    Surface() = default;
    Surface(const Surface &) = delete;
    Surface &operator=(const Surface &) = delete;
    HDC dc = nullptr;
    HBITMAP image = nullptr;
    HGDIOBJ old = nullptr;
    void *pixels = nullptr;
    BITMAPINFO info{};
    void clear() {
        if (dc && old) {
            SelectObject(dc, old);
        }
        if (image) {
            DeleteObject(image);
        }
        if (dc) {
            DeleteDC(dc);
        }
        dc = nullptr;
        image = nullptr;
        old = nullptr;
        pixels = nullptr;
    }
    void init(int w, int h) {
        clear();
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB};
        dc = CreateCompatibleDC(nullptr);
        image = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (!dc || !image) {
            throw std::runtime_error("DIB");
        }
        old = SelectObject(dc, image);
        SetBkColor(dc, RGB(0, 0, 0));
        SetBkMode(dc, OPAQUE);
    }
    ~Surface() {
        clear();
    }
};
