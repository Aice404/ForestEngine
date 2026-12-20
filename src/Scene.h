#pragma once
#include "Surface.h"
#include "Video.h"
#include <cstring>

struct Glyph {
    int x, y;
    char symbol;
};

// Build static scenery once per grid size. Only animated elements change between frames.
class Scene {
  public:
    Surface frame;
    int pixelWidth = 0, pixelHeight = 0;

  private:
    Surface background;
    Surface atlas;
    HFONT font = nullptr;
    int columns = 0, rows = 0, fireX = 0, fireY = 0;
    double scale = 1;
    uint32_t seed = 0;
    std::vector<Glyph> stars, reflections;
    // Fixed seeds keep the same trees and particle paths across redraws.
    int randomIndex(int count) {
        seed = seed * 1664525u + 1013904223u;
        return int((uint64_t(seed) * count) >> 32);
    }

    char pick(const char *s) {
        return s[randomIndex(int(strlen(s)))];
    }

    HDC target = nullptr;
    void drawCell(int x, int y, char symbol, int color, double alpha = 1) {
        int left = MulDiv(x, pixelWidth, columns), top = MulDiv(y, pixelHeight, rows);
        RECT rect{left, top, MulDiv(x + 1, pixelWidth, columns), MulDiv(y + 1, pixelHeight, rows)};
        SetTextColor(target, RGB(int((color >> 16) * alpha), int(((color >> 8) & 255) * alpha),
                                 int((color & 255) * alpha)));
        ExtTextOutA(target, left, top, ETO_OPAQUE | ETO_CLIPPED, &rect, &symbol, 1, nullptr);
    }

    void drawText(int x, int y, const char *s, int c) {
        while (*s) {
            drawCell(x++, y, *s++, c);
        }
    }

    void drawPine(int x, int y, int height, bool foregroundTree) {
        constexpr int colors[] = {0x276572, 0x164655, 0x215463, 0x176065, 0x26968a, 0x11424d};
        for (int row = 0; row < height; row++) {
            double depth = double(row) / height;
            int halfWidth =
                depth > .82 ? height / 35
                            : int(height * (.032 + .42 * depth) * (.48 + .52 * fmod(depth * 5, 1)));
            for (int offset = -halfWidth; offset <= halfWidth; offset++) {
                char symbol = row == 0               ? '^'
                              : depth > .82          ? pick("H||#")
                              : offset == 0          ? 'M'
                              : offset == -halfWidth ? '/'
                              : offset == halfWidth  ? '\\'
                                                     : pick("MW##AVXw%/\\*+");
                drawCell(x + offset, y - height + row, symbol,
                         colors[(foregroundTree ? 3 : 0) + randomIndex(3)]);
            }
        }
    }

    void reset() {
        atlas.clear();
        background.clear();
        frame.clear();
        if (font) {
            DeleteObject(font);
        }
        font = nullptr;
    }

  public:
    ~Scene() {
        reset();
    }

    void build(int width, int height, int size, int choice = 0) {
        wallpaper = choice;
        reset();
        pixelWidth = width;
        pixelHeight = height;
        seed = 4981;
        stars.clear();
        reflections.clear();
        rows = std::clamp(int(round(pixelHeight * 1.22 / size)), 40, 125);
        columns = std::max(20, int(round(rows * 16.0 / 9 * pixelWidth / pixelHeight)));
        // Positions are authored on a 60-row grid and scaled to the display.
        scale = rows / 60.;
        fireX = columns / 2;
        fireY = int(round(rows * .79));
        background.init(pixelWidth, pixelHeight);
        frame.init(pixelWidth, pixelHeight);
        if (choice == video::original) {
            target = frame.dc;
            SetStretchBltMode(target, HALFTONE);
            SetBrushOrgEx(target, 0, 0, nullptr);
            return;
        }
        font = CreateFontW(-MulDiv(pixelHeight, 17, rows * 16), MulDiv(pixelWidth, 1, columns), 0,
                           0, FW_BOLD, 0, 0, 0, ANSI_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                           FIXED_PITCH, L"Consolas");
        if (!font) {
            throw std::runtime_error("font");
        }
        SelectObject(background.dc, font);
        SelectObject(frame.dc, font);
        target = background.dc;
        PatBlt(target, 0, 0, pixelWidth, pixelHeight, BLACKNESS);
        if (wallpaper == 0) {
            drawLandscape();
            drawTrees();
            drawCampsite();
        } else if (wallpaper < video::live) {
            buildVista();
        } else {
            // Rasterize glyphs once. Video repaints every cell, so avoid thousands of
            // per-frame GDI calls and use the white glyphs as brightness masks.
            int w = (pixelWidth + columns - 1) / columns, h = (pixelHeight + rows - 1) / rows;
            atlas.init(w * 128, h);
            SelectObject(atlas.dc, font);
            SetTextColor(atlas.dc, RGB(255, 255, 255));
            for (char c = 32; c < 127; c++) {
                RECT r{w * c, 0, w * (c + 1), h};
                ExtTextOutA(atlas.dc, r.left, 0, ETO_CLIPPED | ETO_OPAQUE, &r, &c, 1, nullptr);
            }
            GdiFlush();
        }
        target = frame.dc;
    }

    void drawOriginal(const video::Frame &clip, bool fill) {
        if (clip.rgb.empty()) {
            return;
        }
        const double sx = double(pixelWidth) / clip.width, sy = double(pixelHeight) / clip.height;
        double ratio = fill ? std::max(sx, sy) : std::min(sx, sy);
        int w = std::max(1, int(round(ratio * clip.width)));
        int h = std::max(1, int(round(ratio * clip.height)));
        if (!fill) {
            PatBlt(target, 0, 0, pixelWidth, pixelHeight, BLACKNESS);
        }
        BITMAPINFO image{};
        image.bmiHeader = {sizeof(BITMAPINFOHEADER), clip.width, -clip.height, 1, 32, BI_RGB};
        StretchDIBits(target, (pixelWidth - w) / 2, (pixelHeight - h) / 2, w, h, 0, 0, clip.width,
                      clip.height, clip.rgb.data(), &image, DIB_RGB_COLORS, SRCCOPY);
    }

    void drawClip(const video::Frame &clip, int style, int contrast, bool fill, bool snow,
                  double time) {
        GdiFlush();
        DWORD *dst = static_cast<DWORD *>(frame.pixels);
        const DWORD *mask = static_cast<DWORD *>(atlas.pixels);
        std::fill_n(dst, size_t(pixelWidth) * pixelHeight, 0u);
        int glyphWidth = (pixelWidth + columns - 1) / columns;
        double sx = double(pixelWidth) / clip.width, sy = double(pixelHeight) / clip.height;
        double ratio = fill ? std::max(sx, sy) : std::min(sx, sy);
        double stepX = sx * clip.width / (columns * ratio),
               stepY = sy * clip.height / (rows * ratio);
        int dx = std::max(1, int(round(stepX * .5))), dy = std::max(1, int(round(stepY * .5)));
        for (int y = 0; y < rows; y++) {
            int v = int(floor(clip.height * .5 + (y + .5 - rows * .5) * stepY));
            if (v < 0 || v >= clip.height) {
                continue;
            }
            for (int x = 0; x < columns; x++) {
                int u = int(floor(clip.width * .5 + (x + .5 - columns * .5) * stepX));
                if (u < 0 || u >= clip.width) {
                    continue;
                }
                auto glyph = video::sample(clip, u, v, dx, dy, style, contrast);
                if (glyph.symbol == ' ') {
                    continue;
                }
                int x0 = x * pixelWidth / columns, x1 = (x + 1) * pixelWidth / columns;
                int y0 = y * pixelHeight / rows, y1 = (y + 1) * pixelHeight / rows;
                DWORD ink = glyph.color;
                for (int row = y0; row < y1; row++) {
                    auto src = mask + glyphWidth * (glyph.symbol + 128 * (row - y0));
                    auto out = dst + row * pixelWidth + x0;
                    for (int k = 0; k < x1 - x0; k++) {
                        DWORD alpha = src[k] & 255;
                        if (alpha) {
                            out[k] = (((ink & 0xff00ff) * alpha >> 8) & 0xff00ff) |
                                     (((ink & 0xff00) * alpha >> 8) & 0xff00);
                        }
                    }
                }
            }
        }
        if (snow) {
            seed = 597;
            drawSnow(time);
        }
    }

    void draw(double seconds, bool snow) {
        // The static layer is reused until resolution or symbol size changes.
        BitBlt(target, 0, 0, pixelWidth, pixelHeight, background.dc, 0, 0, SRCCOPY);
        seed = 597;
        if (wallpaper != 0) {
            animateVista(seconds);
            if (snow) {
                drawSnow(seconds);
            }
            return;
        }
        drawReflectionsAndStars(seconds);
        if (snow) {
            drawSnow(seconds);
        }
        drawFlames(seconds);
        drawEmbers(seconds);
    }

  private:
    int wallpaper = 0;
    void buildVista();
    void animateVista(double seconds);
    void breakingWave(double seconds);
    void drawLandscape() {
        int horizon = int(round(rows * .54));
        double moon = fireX + std::min(columns * .19, 21 * scale);
        for (int y = 0; y < rows; y++) {
            for (int x = 0; x < columns; x++) {
                double a = (x - fireX) / scale, b = (y - fireY) / scale,
                       moonOffsetX = (x - moon) / scale, moonOffsetY = y / scale - 11,
                       d = moonOffsetX * moonOffsetX * .3136 + moonOffsetY * moonOffsetY;
                if (y < horizon) {
                    if (d < 19 && (moonOffsetX - 3.6) * (moonOffsetX - 3.6) * .3136 +
                                          (moonOffsetY + 1.6) * (moonOffsetY + 1.6) >=
                                      15) {
                        drawCell(x, y, pick("@@%#8"), 0xfffbe4);
                    } else if (d > 22 && y < 16 * scale && !randomIndex(32)) {
                        stars.push_back({x, y, pick("...*+")});
                    }
                    for (int m = 0; m < 2; m++) {
                        double ridge = horizon - scale * (9 - 5 * m + 3 * sin(a * .08 + m * 5) +
                                                          2 * sin(a * .16 + 2 * m) +
                                                          1.3 * sin(a * .32) + .42 * sin(a * .82));
                        if (y >= ridge) {
                            drawCell(x, y, y - ridge < 1 ? pick("/\\AM") : pick("  .: /\\x^+"),
                                     m ? 0x204363 : 0x34587e);
                        }
                    }
                }
                if (b > -8 + 1.5 * sin(a * .08) - .002 * a * a + .35 * sin(a * .56)) {
                    char symbol = pick("   ,w.'  _- :v*");
                    drawCell(x, y, symbol, randomIndex(3) ? 0x18343c : 0x34616b);
                } else if (y >= horizon) {
                    drawCell(x, y, pick("  --_ =~. "), 0x29546c);
                    if (abs(moonOffsetX) < 10 && randomIndex(3)) {
                        reflections.push_back({x, y, '~'});
                    }
                }
            }
        }
    }

    void drawTrees() {
        int horizon = int(round(rows * .54));
        for (int x = 0; x < columns; x += 1 + randomIndex(4)) {
            drawPine(x, horizon + 1, int(round(scale * (2 + randomIndex(6)))), false);
        }
        for (int sign : {-1, 1}) {
            for (int k = 0; k < 36; k++) {
                bool foreground = k >= 24;
                int dist = (foreground ? 46 : 26) +
                           randomIndex(std::max(25, int(round(columns / scale * .55)) - 25));
                int y =
                    fireY +
                    int(round((foreground ? randomIndex(12) - 4 : -7 - randomIndex(4)) * scale));
                drawPine(fireX + int(round(sign * dist * scale)), y,
                         int(round(scale * (std::min(dist, 90) * (foreground ? .48 : .26) +
                                            randomIndex(16)))),
                         foreground);
            }
        }
    }

    void drawCampsite() {
        int halfWidth = int(round(10 * scale));
        for (int k = 0; k <= halfWidth; k++) {
            for (int j = -k; j <= k + halfWidth; j++) {
                bool door = abs(j) < k * .61;
                char symbol = j == -k                        ? '/'
                              : j == k || j == k + halfWidth ? '\\'
                              : !k || k == halfWidth         ? '_'
                              : door                         ? pick(".  :")
                                                             : pick("//M#=+X%");
                drawCell(fireX - int(round(30 * scale)) + j,
                         fireY - int(round(3 * scale)) - halfWidth + k, symbol,
                         door    ? 0xff9b36
                         : j > k ? 0xba5825
                                 : 0xffba54);
            }
        }
        for (int j = -halfWidth; j <= halfWidth; j++) {
            drawCell(fireX + j, fireY + int(round(j * .18)), '=', 0xff873a);
            drawCell(fireX + j, fireY - int(round(j * .18)), '#', 0xaf4926);
        }
        int by = fireY + int(round(halfWidth * .18));
        for (int s : {-1, 1}) {
            drawText(fireX + s * halfWidth - 1, by, "(@)", 0xf48d42);
        }
        for (int j = -halfWidth - 2; j <= halfWidth; j += 5) {
            drawText(fireX + j, by + 1, "(##)", 0x976452);
        }
    }

    void drawReflectionsAndStars(double seconds) {
        for (auto s : stars) {
            drawCell(s.x, s.y, s.symbol, 0xd3f3ff, .6 + .4 * sin(seconds * 1.5 + s.x * s.y));
        }
        for (auto s : reflections) {
            double moonOffsetX = (s.x - fireX - std::min(columns * .19, 21 * scale)) / scale;
            double a = (1 - abs(moonOffsetX + 3 * sin(s.y * 42 + seconds)) / 9) *
                       (.55 + .4 * sin(seconds * 2 + s.x * .7 + s.y * 32));
            if (a > .16) {
                drawCell(s.x, s.y, '~', 0xa5eaff, a);
            }
        }
    }

    void drawSnow(double seconds) {
        for (int j = 0; j < columns * rows / 48; j++) {
            int x =
                int(randomIndex(columns) + seconds * 2 + 4 * sin(j + seconds) + columns) % columns;
            int y0 = randomIndex(rows);
            int y = int(y0 + seconds * (2 + randomIndex(6))) % rows;
            drawCell(x, y, pick("..*+"), 0xbad8f2);
        }
    }
    // Flame width tapers with height. Two oscillations bend the axis and vary its edges.
    void drawFlames(double seconds) {
        for (int row = 1; row < 18 * scale; row++) {
            for (int column = -int(round(13 * scale)); column <= round(13 * scale); column++) {
                double height = row / scale, offset = column / scale, fraction = height / 16,
                       drift = offset + 2.4 * sin(height * .45 - seconds * 4) * fraction +
                               1.3 * sin(seconds * 3 + height * .31);
                double edge = std::max(2.6 - height * .18,
                                       9 * (1 - fraction) + 1.1 * sin(height * .55 - 5 * seconds) +
                                           1.6 * sin(offset * .97 + seconds * 4 + height * .32));
                double heat =
                    (edge - abs(drift)) * .14 + .15 * sin(offset * 2 - height + seconds * 7);
                if (heat > 0) {
                    drawCell(fireX + column, fireY - row,
                             heat > .52   ? pick("@@M#W8")
                             : heat > .22 ? pick("%W$#&")
                                          : pick("AX*^x"),
                             heat > .72   ? 0xfff5b0
                             : heat > .44 ? 0xffcb42
                             : heat > .2  ? 0xff8524
                                          : 0xff4820);
                }
            }
        }
    }

    void drawEmbers(double seconds) {
        for (int particle = 0; particle < 39; particle++) {
            double age = fmod(particle * .618 + seconds * (.18 + .03 * (particle % 6)), 1.);
            drawCell(fireX + int(round(scale *
                                       (6 * sin(particle * 72) +
                                        age * (4 * sin(seconds + particle + age * 6) + 7 * age)))),
                     fireY - int(round(scale * (4 + age * 21))), particle % 5 ? '.' : '*', 0xffce53,
                     1 - age);
        }
    }
};
#include "Vistas.inl"
