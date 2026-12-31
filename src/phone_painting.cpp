#include "spidy/phone_painting.hpp"
#include "spidy/phone_model.hpp"
#include "spidy/phone_screen.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <windows.h>

namespace spidy {
namespace {
// One of the module's own files (phone_fonts.rc).
PhonePainter::Bytes resource(int id) {
    HMODULE module{};
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&resource), &module);
    const auto found = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10)); // RT_RCDATA
    const auto loaded = found ? LoadResource(module, found) : nullptr;
    const auto* bytes = loaded ? static_cast<const unsigned char*>(LockResource(loaded)) : nullptr;
    return bytes ? PhonePainter::Bytes{bytes, SizeofResource(module, found)} : PhonePainter::Bytes{};
}
// One of Windows' fonts, read from its file as it is needed.
PhonePainter::Bytes windowsFont(const wchar_t* name) {
    wchar_t folder[MAX_PATH]{};
    if (!GetWindowsDirectoryW(folder, MAX_PATH))
        return {};
    const auto file = CreateFileW((std::wstring(folder) + L"\\Fonts\\" + name).c_str(), GENERIC_READ, FILE_SHARE_READ,
                                  nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return {};
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    const auto mapping = size.QuadPart ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;
    CloseHandle(file);
    const auto* bytes =
        mapping ? static_cast<const unsigned char*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0)) : nullptr;
    if (mapping)
        CloseHandle(mapping); // the view keeps it, for as long as the game runs
    return bytes ? PhonePainter::Bytes{bytes, static_cast<size_t>(size.QuadPart)} : PhonePainter::Bytes{};
}
PhonePainter::Fonts fonts() {
    PhonePainter::Fonts all{resource(201), resource(202), resource(203), resource(204), {}};
    for (const auto* name :
         {L"segoeui.ttf", L"malgun.ttf", L"YuGothM.ttc", L"msgothic.ttc", L"msyh.ttc", L"seguisym.ttf"})
        if (const auto bytes = windowsFont(name); !bytes.empty())
            all.others.push_back(bytes);
    return all;
}
// Black beyond the round corners the glass has: over the eyes the picture is laid down as it is.
void roundOff(std::vector<uint32_t>& pixels) {
    constexpr int w = PhonePainter::width, h = PhonePainter::height;
    constexpr float r = phone_model::screenCorner / (2 * phone_model::screenHalfWidth) * w;
    for (int y = 0; y < static_cast<int>(r); ++y) {
        const float up = r - static_cast<float>(y) - .5f;
        for (int x = 0; x < static_cast<int>(r); ++x) {
            const float beyond = std::hypot(r - static_cast<float>(x) - .5f, up) - r + .5f;
            if (beyond <= 0)
                break;
            const auto left = static_cast<uint32_t>(256 * (1 - std::min(beyond, 1.f)));
            for (const int row : {y, h - 1 - y})
                for (const int column : {x, w - 1 - x}) {
                    auto& p = pixels[static_cast<size_t>(row) * w + column];
                    p = 0xff000000u | (((p & 0xff00ff) * left >> 8) & 0xff00ff) | (((p & 0xff00) * left >> 8) & 0xff00);
                }
        }
    }
}
} // namespace

struct PhonePainting::Painter {
    mutable std::mutex lock;
    std::condition_variable news;
    PhoneView wanted;
    bool asked{}, quit{};
    std::shared_ptr<const PhonePicture> picture;
    std::thread thread;

    void run() {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        PhonePainter painter(fonts());
        if (!painter.ready())
            return;
        painter.paint({}); // the first takes the longest
        PhoneView shown;
        uint64_t serial{};
        // The ones nobody holds any more are painted over.
        std::array<std::shared_ptr<PhonePicture>, 4> sheets;
        for (;;) {
            {
                std::unique_lock guard(lock);
                news.wait(guard, [&] { return quit || asked; });
                if (quit)
                    return;
                asked = false;
                if (serial && PhonePainter::same(wanted, shown))
                    continue;
                shown = wanted;
            }
            auto sheet = std::find_if(sheets.begin(), sheets.end(), [](const auto& s) { return s.use_count() <= 1; });
            if (sheet == sheets.end())
                sheet = sheets.begin(); // it stays with whoever has it
            if (!*sheet || sheet->use_count() > 1)
                *sheet = std::make_shared<PhonePicture>();
            const auto from = std::chrono::steady_clock::now();
            (*sheet)->pixels = painter.paint(shown);
            roundOff((*sheet)->pixels);
            (*sheet)->serial = ++serial;
            (*sheet)->micros = static_cast<uint32_t>(
                std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - from).count());
            std::lock_guard guard(lock);
            picture = *sheet;
        }
    }
};

PhonePainting::PhonePainting() : painter_(std::make_unique<Painter>()) {
    try {
        painter_->thread = std::thread([p = painter_.get()] { p->run(); });
    } catch (...) { // no picture then, and a dark screen
    }
}
PhonePainting::~PhonePainting() {
    {
        std::lock_guard guard(painter_->lock);
        painter_->quit = true;
    }
    painter_->news.notify_one();
    if (painter_->thread.joinable())
        painter_->thread.join();
}
void PhonePainting::show(const PhoneView& view) {
    {
        std::lock_guard guard(painter_->lock);
        painter_->wanted = view;
        painter_->asked = true;
    }
    painter_->news.notify_one();
}
std::shared_ptr<const PhonePicture> PhonePainting::newest() const {
    std::lock_guard guard(painter_->lock);
    return painter_->picture;
}
} // namespace spidy
