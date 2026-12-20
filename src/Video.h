#pragma once
#include <atomic>
#include <condition_variable>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>
#include <cstdint>

namespace video {
namespace fs = std::filesystem;

// These IDs are persisted in the INI file. Values 0 through 3 are built-in scenes.
constexpr int live = 4;
constexpr int saved = 5;
constexpr int original = 6;
constexpr int maxSide = 320;

// A frame owns one buffer. ASCII uses a small RGB565 grid, original video uses RGB32.
struct Frame {
    int width = 0, height = 0;
    double time = 0; // Presentation time in seconds from the start of the clip.
    std::vector<uint16_t> pixels;
    std::vector<uint32_t> rgb;
};
using Picture = std::shared_ptr<const Frame>;
struct Glyph {
    char symbol;
    int color;
};
Glyph sample(const Frame &frame, int x, int y, int dx, int dy, int style, int contrast);
fs::path library();
std::vector<fs::path> list();

// Decode on a worker. The tray thread only requests a timestamp and reads the latest frame.
class Player {
    std::thread worker;
    std::mutex lock;
    Picture current;
    std::condition_variable wake;
    double requested = 0;
    std::atomic<bool> stop{false};
    std::atomic<bool> failed{false};

  public:
    ~Player() {
        close();
    }
    void open(fs::path path, bool cached, bool originalColors = false);
    void close();
    Picture at(double seconds);
    bool error() const {
        return failed.load();
    }
};

class Import {
    std::thread worker;
    std::atomic<bool> cancel{false};

  public:
    fs::path result;
    // 0..99 in progress, 100 succeeded, negative on failure/cancel/size limit.
    std::atomic<int> progress{0};
    ~Import() {
        abort();
        join();
    }
    void start(fs::path source, fs::path destination);
    void abort() {
        cancel = true;
    }
    void join() {
        if (worker.joinable()) {
            worker.join();
        }
    }
};
} // namespace video
