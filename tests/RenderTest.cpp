#include "../src/Scene.h"
#include <fstream>
using namespace std;
// Render without touching Explorer, startup settings or a running wallpaper.
int testScene(Scene &scene, int id) {
    scene.build(1920, 1080, 18, id);
    scene.draw(0, false);
    GdiFlush();
    auto pixels = (DWORD *)scene.frame.pixels;
    size_t pixelCount = size_t(scene.pixelWidth) * scene.pixelHeight;
    vector<DWORD> initialFrame(pixels, pixels + pixelCount);
    for (int i = 1; i <= 40; i++) {
        scene.draw(i * .05, false);
    }
    GdiFlush();
    int changedPixels = 0;
    for (size_t i = 0; i < pixelCount; i++) {
        if (initialFrame[i] != pixels[i]) {
            changedPixels++;
        }
    }
    BITMAPFILEHEADER header{};
    header.bfType = 0x4d42;
    header.bfOffBits = sizeof(header) + sizeof(BITMAPINFOHEADER);
    header.bfSize = header.bfOffBits + DWORD(pixelCount * 4);
    ofstream output("scene-" + to_string(id) + ".bmp", ios::binary);
    output.write((char *)&header, sizeof(header));
    output.write((char *)&scene.frame.info.bmiHeader, sizeof(BITMAPINFOHEADER));
    output.write((char *)pixels, pixelCount * 4);
    if (!output || changedPixels < 1000) {
        return 1;
    }
    for (int size : {14, 23, 18}) {
        scene.build(1366, 768, size, id);
        scene.draw(.5, true);
    }
    return 0;
}
int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    Scene scene;
    for (int id = 0; id < 4; id++) {
        if (testScene(scene, id)) {
            return id + 1;
        }
    }
    return 0;
}
