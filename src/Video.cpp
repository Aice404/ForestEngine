#include "Video.h"
#include <string>
#include <windows.h>
#include <shlobj.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>
#include <fstream>
#include <algorithm>
#include <cmath>
#include <chrono>
#include <stdexcept>

namespace video {
using Microsoft::WRL::ComPtr;
namespace {
void check(HRESULT hr) {
    if (FAILED(hr)) {
        throw std::runtime_error("Media Foundation HRESULT " + std::to_string(hr));
    }
}
struct MediaSession {
    MediaSession() {
        check(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        HRESULT hr = MFStartup(MF_VERSION);
        if (FAILED(hr)) {
            CoUninitialize();
            check(hr);
        }
    }
    ~MediaSession() {
        MFShutdown();
        CoUninitialize();
    }
};

constexpr DWORD stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
struct LockedBuffer {
    IMFMediaBuffer *buffer;
    ComPtr<IMF2DBuffer> plane;
    BYTE *top = nullptr;
    LONG stride = 0;
    LockedBuffer(IMFMediaBuffer *data, LONG pitch, unsigned width, unsigned height) : buffer(data) {
        if (SUCCEEDED(data->QueryInterface(IID_PPV_ARGS(&plane)))) {
            check(plane->Lock2D(&top, &stride));
        } else {
            DWORD bytes = 0;
            check(data->GetCurrentLength(&bytes));
            stride = pitch;
            if (bytes < uint64_t(std::abs(stride)) * height || std::abs(stride) < int(width) * 4) {
                throw std::runtime_error("Invalid RGB buffer");
            }
            check(data->Lock(&top, nullptr, nullptr));
            if (stride < 0) {
                top += size_t(-stride) * (height - 1);
            }
        }
    }
    ~LockedBuffer() {
        if (plane) {
            plane->Unlock2D();
        } else {
            buffer->Unlock();
        }
    }
};
struct Reader {
    ComPtr<IMFSourceReader> source;
    UINT32 width = 0, height = 0, visibleW = 0, visibleH = 0, rotation = 0;
    LONG pitch = 0;
    LONGLONG first = -1;
    double duration = 0, end = 0;
    bool fullFrame;
    explicit Reader(const fs::path &path, bool originalColors = false) : fullFrame(originalColors) {
        if (!fs::is_regular_file(path)) {
            throw std::runtime_error("Missing clip");
        }
        ComPtr<IMFAttributes> attrs;
        check(MFCreateAttributes(&attrs, 1));
        check(attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE));
        check(MFCreateSourceReaderFromURL(path.c_str(), attrs.Get(), &source));
        check(source->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE));
        check(source->SetStreamSelection(stream, TRUE));
        ComPtr<IMFMediaType> input;
        check(source->GetNativeMediaType(stream, 0, &input));
        check(MFGetAttributeSize(input.Get(), MF_MT_FRAME_SIZE, &visibleW, &visibleH));
        rotation = MFGetAttributeUINT32(input.Get(), MF_MT_VIDEO_ROTATION, 0);
        ComPtr<IMFMediaType> format;
        check(MFCreateMediaType(&format));
        check(format->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
        check(format->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32));
        check(source->SetCurrentMediaType(stream, nullptr, format.Get()));
        refreshFormat();
        PROPVARIANT value{};
        if (SUCCEEDED(source->GetPresentationAttribute(
                static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &value)) &&
            value.vt == VT_UI8) {
            duration = value.uhVal.QuadPart / 1.e7;
        }
        PropVariantClear(&value);
    }
    void refreshFormat() {
        ComPtr<IMFMediaType> actual;
        check(source->GetCurrentMediaType(stream, &actual));
        GUID subtype{};
        check(actual->GetGUID(MF_MT_SUBTYPE, &subtype));
        if (subtype != MFVideoFormat_RGB32) {
            throw std::runtime_error("Expected RGB32");
        }
        check(MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &width, &height));
        if (!width || !height || width > 8192 || height > 8192 || !visibleW || !visibleH) {
            throw std::runtime_error("Video size");
        }
        // Some H.264 decoders align the stride and the number of rows to 16.
        // Only sample the display rectangle, never the padding at the bottom.
        MFVideoArea area{};
        if (SUCCEEDED(actual->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE,
                                      reinterpret_cast<BYTE *>(&area), sizeof(area), nullptr)) &&
            area.Area.cx > 0 && area.Area.cy > 0) {
            visibleW = std::min(visibleW, UINT32(area.Area.cx));
            visibleH = std::min(visibleH, UINT32(area.Area.cy));
        }
        visibleW = std::min(width, visibleW);
        visibleH = std::min(height, visibleH);
        pitch = LONG(MFGetAttributeUINT32(actual.Get(), MF_MT_DEFAULT_STRIDE, width * 4));
    }
    Picture next(const std::atomic<bool> &stop) {
        while (!stop) {
            DWORD flags = 0;
            LONGLONG stamp = 0;
            ComPtr<IMFSample> sample;
            check(source->ReadSample(stream, 0, nullptr, &flags, &stamp, &sample));
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
                return {};
            }
            if (flags & MF_SOURCE_READERF_ERROR) {
                throw std::runtime_error("Decode error");
            }
            if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                refreshFormat();
            }
            if (!sample) {
                continue;
            }
            if (first == -1) {
                first = stamp;
            }
            double time = std::max(0., (stamp - first) / 1.e7);
            LONGLONG length = 0;
            sample->GetSampleDuration(&length);
            end = time + (length > 0 ? length / 1.e7 : 1. / 30);
            ComPtr<IMFMediaBuffer> buffer;
            check(sample->ConvertToContiguousBuffer(&buffer));
            LockedBuffer data(buffer.Get(), pitch, width, height);
            auto f = std::make_shared<Frame>();
            if (fullFrame) {
                // Copy just the visible rectangle, respecting negative pitch and phone rotation.
                f->time = time;
                f->width = int(visibleW);
                f->height = int(visibleH);
                f->rgb.resize(size_t(visibleW) * visibleH);
                for (unsigned y = 0; y < visibleH; y++) {
                    auto src = data.top + ptrdiff_t(y) * data.stride;
                    if (!rotation) {
                        memcpy(f->rgb.data() + size_t(y) * visibleW, src, visibleW * 4);
                        continue;
                    }
                    for (unsigned x = 0; x < visibleW; x++) {
                        size_t index = y * visibleW + x;
                        if (rotation == 90) {
                            index = x * visibleH + visibleH - 1 - y;
                        }
                        if (rotation == 180) {
                            index = f->rgb.size() - 1 - index;
                        }
                        if (rotation == 270) {
                            index = (visibleW - 1 - x) * visibleH + y;
                        }
                        memcpy(&f->rgb[index], src + 4 * x, 4);
                    }
                }
                if (rotation == 90 || rotation == 270) {
                    std::swap(f->width, f->height);
                }
                return f;
            }
            double scale = std::min(1., double(maxSide) / std::max(visibleW, visibleH));
            f->width = std::max(1, int(round(visibleW * scale)));
            f->height = std::max(1, int(round(visibleH * scale)));
            f->time = time;
            f->pixels.resize(f->width * f->height);
            // Four subpixel samples retain thin lines without scanning every pixel of a 4K frame.
            for (int y = 0; y < f->height; y++) {
                auto row = [&](int n) {
                    return data.top +
                           ptrdiff_t((4 * y + n) * visibleH / (4 * f->height)) * data.stride;
                };
                auto a = row(1), b = row(3);
                for (int x = 0; x < f->width; x++) {
                    int l = 4 * ((4 * x + 1) * visibleW / (4 * f->width)),
                        r = 4 * ((4 * x + 3) * visibleW / (4 * f->width));
                    auto avg = [&](int c) {
                        return (a[l + c] + a[r + c] + b[l + c] + b[r + c]) / 4;
                    };
                    int offset = y * f->width + x;
                    if (rotation == 90) {
                        offset = x * f->height + f->height - 1 - y;
                    }
                    if (rotation == 180) {
                        offset = int(f->pixels.size()) - 1 - offset;
                    }
                    if (rotation == 270) {
                        offset = (f->width - 1 - x) * f->height + y;
                    }
                    f->pixels[offset] =
                        uint16_t((avg(2) >> 3) << 11 | (avg(1) >> 2) << 5 | (avg(0) >> 3));
                }
            }
            if (rotation == 90 || rotation == 270) {
                std::swap(f->width, f->height);
            }
            return f;
        }
        return {};
    }
    void rewind() {
        PROPVARIANT pos{};
        pos.vt = VT_I8;
        pos.hVal.QuadPart = 0;
        check(source->SetCurrentPosition(GUID_NULL, pos));
    }
};

// File layout: fixed header followed by timestamped RGB565 grids. No audio or source paths.
struct Header {
    uint32_t magic = 0x31575341, width = 0, height = 0, count = 0;
    double duration = 0;
};
static_assert(sizeof(Header) == 24);
constexpr uint64_t limit = 512ull * 1024 * 1024;
class Cache {
    std::ifstream input;
    Header h;
    size_t bytes = 0;
    std::vector<double> times;
    int previous = -1;

  public:
    explicit Cache(const fs::path &path) : input(path, std::ios::binary) {
        input.exceptions(std::ios::badbit | std::ios::failbit);
        input.read(reinterpret_cast<char *>(&h), sizeof(h));
        if (h.magic != Header{}.magic || !h.width || !h.height || h.width > maxSide ||
            h.height > maxSide || !h.count || h.count > 1000000 || !std::isfinite(h.duration) ||
            h.duration <= 0) {
            throw std::runtime_error("Bad header");
        }
        bytes = 2 * h.width * h.height;
        auto expected = sizeof(h) + (sizeof(double) + bytes) * h.count;
        if (expected > limit || fs::file_size(path) != expected) {
            throw std::runtime_error("Bad size");
        }
        times.resize(h.count);
        double last = 0;
        for (double &t : times) {
            input.read(reinterpret_cast<char *>(&t), sizeof(t));
            if (!std::isfinite(t) || t < last || t >= h.duration) {
                throw std::runtime_error("Bad timestamp");
            }
            last = t;
            input.seekg(bytes, std::ios::cur);
        }
    }
    Picture read(double seconds) {
        double t = fmod(seconds, h.duration);
        int index =
            std::max(0, int(std::upper_bound(times.begin(), times.end(), t) - times.begin()) - 1);
        if (previous == index) {
            return {};
        }
        previous = index;
        auto f = std::make_shared<Frame>();
        f->width = h.width;
        f->height = h.height;
        f->time = times[index];
        f->pixels.resize(bytes / 2);
        input.seekg(sizeof(h) + index * (sizeof(double) + bytes) + sizeof(double));
        input.read(reinterpret_cast<char *>(f->pixels.data()), bytes);
        return f;
    }
};
} // namespace

fs::path library() {
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw))) {
        return {};
    }
    fs::path dir = fs::path(raw) / L"ForestEngine" / L"Wallpapers";
    CoTaskMemFree(raw);
    return dir;
}
std::vector<fs::path> list() {
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::directory_iterator it(library(), ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() == L".asciiwall" && it->is_regular_file(ec)) {
            files.push_back(it->path());
        }
        if (files.size() >= 200) {
            break;
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}
void Import::start(fs::path path, fs::path destination) {
    join();
    progress = 0;
    cancel = false;
    result = destination;
    worker = std::thread([this, path, destination] {
        auto tmp = destination;
        tmp += L".part";
        int status = -1;
        try {
            MediaSession session;
            Reader reader(path);
            fs::create_directories(destination.parent_path());
            std::ofstream out(tmp, std::ios::binary);
            out.exceptions(std::ios::failbit | std::ios::badbit);
            auto write = [&](const void *p, size_t bytes) {
                out.write(static_cast<const char *>(p), bytes);
            };
            Header h;
            write(&h, sizeof(h));
            double last = -1;
            while (auto f = reader.next(cancel)) {
                if (cancel) {
                    break;
                }
                // One sample per 60 Hz slot. Tolerate fractional timestamps and
                // avoid rounding 60 fps down to 30 or 90 fps down to 45.
                if (floor(f->time * 60 + .001) <= floor(last * 60 + .001)) {
                    continue;
                }
                last = f->time;
                if (h.count && (int(h.width) != f->width || int(h.height) != f->height)) {
                    throw std::runtime_error("Variable resolution");
                }
                h.width = f->width;
                h.height = f->height;
                size_t bytes = f->pixels.size() * 2;
                if (sizeof(h) + (bytes + sizeof(double)) * (h.count + 1) > limit ||
                    h.count >= 1000000) {
                    status = -3;
                    throw std::runtime_error("Cache limit");
                }
                write(&last, sizeof(last));
                write(f->pixels.data(), bytes);
                ++h.count;
                if (reader.duration > 0) {
                    progress = int(std::min(99., last * 100 / reader.duration));
                }
            }
            if (cancel || !h.count) {
                throw std::runtime_error("Empty clip");
            }
            h.duration = std::max(reader.end, last + .001);
            out.seekp(0);
            write(&h, sizeof(h));
            out.close();
            fs::rename(tmp, destination);
            status = 100;
        } catch (...) {
            std::error_code ec;
            fs::remove(tmp, ec);
            if (cancel) {
                status = -2;
            }
        }
        progress = status;
    });
}

void Player::close() {
    {
        std::lock_guard<std::mutex> guard(lock);
        stop = true;
    }
    wake.notify_one();
    if (worker.joinable()) {
        worker.join();
    }
    current.reset();
    requested = 0;
    failed = false;
}
void Player::open(fs::path path, bool cached, bool originalColors) {
    close();
    stop = false;
    worker = std::thread([this, path, cached, originalColors] {
        auto publish = [&](Picture f) {
            if (f) {
                std::lock_guard<std::mutex> guard(lock);
                current = std::move(f);
            }
        };
        try {
            std::unique_ptr<MediaSession> session;
            std::unique_ptr<Cache> cache;
            std::unique_ptr<Reader> decoder;
            if (cached) {
                cache = std::make_unique<Cache>(path);
            } else {
                session = std::make_unique<MediaSession>();
                decoder = std::make_unique<Reader>(path, originalColors);
            }
            double last = -1, loopStart = 0;
            Picture pending;
            while (!stop) {
                double now;
                {
                    std::unique_lock<std::mutex> guard(lock);
                    wake.wait(guard, [&] { return stop || requested != last; });
                    if (stop) {
                        return;
                    }
                    now = requested;
                }
                last = now;
                if (cache) {
                    publish(cache->read(now));
                    continue;
                }
                double local = now - loopStart;
                while (!stop) {
                    if (!pending) {
                        pending = decoder->next(stop);
                    }
                    if (!pending) {
                        if (stop) {
                            return;
                        }
                        if (decoder->end <= 0) {
                            throw std::runtime_error("No frames");
                        }
                        if (local < decoder->end) {
                            break;
                        }
                        local = fmod(local, decoder->end);
                        loopStart = now - local;
                        decoder->rewind();
                        decoder->end = 0;
                        continue;
                    }
                    if (pending->time > local) {
                        break;
                    }
                    publish(std::move(pending));
                }
            }
        } catch (...) {
            failed = true;
        }
    });
}
Picture Player::at(double seconds) {
    std::lock_guard<std::mutex> guard(lock);
    requested = seconds;
    wake.notify_one();
    return current;
}

Glyph sample(const Frame &f, int x, int y, int dx, int dy, int style, int contrast) {
    auto rgb = [&](int a, int b) {
        uint16_t c =
            f.pixels[std::clamp(b, 0, f.height - 1) * f.width + std::clamp(a, 0, f.width - 1)];
        return int((c & 0xf800) << 8 | (c & 0x07e0) << 5 | (c & 31) << 3);
    };
    auto lum = [](int c) {
        return ((c >> 16) * 54 + ((c >> 8) & 255) * 183 + (c & 255) * 19) >> 8;
    };
    int c = rgb(x, y);
    int gradX = lum(rgb(x + dx, y)) - lum(rgb(x - dx, y));
    int gradY = lum(rgb(x, y + dy)) - lum(rgb(x, y - dy));
    int edge = abs(gradX) + abs(gradY);
    int peak = std::max({c >> 16, (c >> 8) & 255, c & 255});
    int tone = (lum(c) * 2 + peak) / 3;
    int light = std::clamp(110 + (tone - 110) * contrast / 100, 0, 255);
    if (peak < 16) {
        light = 0;
    } else {
        light = std::min(255, light + (255 - light) * light / 160);
    }
    constexpr char ramp[] = " .:*+xX#MW@8";
    char ch = ramp[light * 12 / 256];
    if (edge > 80 || style == 3) {
        if (style == 3 && edge < 44) {
            return {' ', 0};
        }
        ch = abs(gradX) > 2 * abs(gradY)   ? '|'
             : abs(gradY) > 2 * abs(gradX) ? '-'
             : gradX * gradY > 0           ? '/'
                                           : '\\';
        if (style == 3) {
            light = std::min(255, 80 + edge);
        }
    }
    if (style == 1) {
        c = light * 0x010101;
    } else if (style == 2) {
        c = (light / 5 << 16) | (light << 8) | light / 2;
    } else if (style == 3) {
        c = (light * 3 / 4 << 16) | (light << 8) | light;
    } else if (edge > 80 && light < 40) {
        c = 0x7495ad;
    } else if (peak > 0) {
        auto boost = [&](int v) { return std::min(255, v * (320 - peak / 3) / 192); };
        c = (boost(c >> 16) << 16) | (boost((c >> 8) & 255) << 8) | boost(c & 255);
    }
    return {ch, c};
}
} // namespace video
