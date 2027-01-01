// The main menu's Spider-Man dressed, in the game (native_costume.hpp).
#include "spidy/native_costume.hpp"
#include "spidy/costume_renderer.hpp"
#include "spidy/diag_log.hpp"
#include "spidy/game_menu.hpp"
#include "spidy/native_eye_gpu.hpp"
#include "spidy/native_hud.hpp"
#include "spidy/native_order.hpp"
#include "spidy/native_view.hpp"
#include "spidy/season.hpp"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
#include <fstream>
#include <shlobj.h>
#include <string>
#include <vector>
#include <windows.h>
using Microsoft::WRL::ComPtr;
using namespace spidy;
extern "C" {
__declspec(dllexport) native_costume::Data SpidyCostumeData;
}
namespace {
using native_costume::Skip;
uintptr_t base{};
std::atomic<bool> wanted{};
std::atomic<int> drawing{};
HANDLE thread{}, quit{}, work{};
SRWLOCK dataLock = SRWLOCK_INIT, manLock = SRWLOCK_INIT;

// The game's actors: a pool of 92160 entries (0xc0 bytes), each the actor, and its number (0: free). An actor: its
// place in the world (four rows of four: the axes, the place), its flags, its model's record with the skeleton,
// and the joints' places in the model's space as the game last posed them.
constexpr uintptr_t actorPool = 0x7a44380, actorCount = 0x7a4439c, primaryView = 0x7a34dd0;
constexpr uintptr_t actorFlags = 0x5c, actorModel = 0x88, actorPose = 0xd8, modelSkeleton = 0x200;
constexpr uint32_t hidden = 0x20 | 0x200; // not shown, or parked
constexpr size_t entryBytes = 0xc0;
// The picture the menu command (native_hud.cpp) draws a frame's menus into: the context's current target, at the
// title the whole display's (December 30), or that of the render job's view. A target has its size and its first
// texture, which leads to the D3D12 image as the HUD panel's does (native_hud.cpp).
constexpr uintptr_t contextTarget = 0x7a419a0, renderJob = 0x7a2e6b0, jobView = 0x1640, viewTarget = 0x4fb8;
constexpr uintptr_t targetTexture = 0x88, targetSize = 0x1cc, textureClass = 0x4e56c80;

struct Man {
    uintptr_t object{}, entry{};
    uint16_t number{}, head{};
};
Man man; // manLock
// The shapes and shaders: made on Spidy's own thread, ahead of the title for the format its picture has, or anew for
// the one it turned out to have; then the render thread's alone.
enum class Shapes : int { none, asked, ready, failed };
std::atomic<Shapes> shapes{Shapes::none};
SRWLOCK shapesLock = SRWLOCK_INIT; // held while they are drawn with, made or let go
static_assert(CostumeRenderer::slots == native_gpu::overSlots);
CostumeRenderer renderer;
ComPtr<ID3D12Device> device;
DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
bool light{};
std::atomic<bool> hat{};
// One picture's costume, from the game's render thread to the one that hands its work to the GPU.
struct Order {
    ID3D12Resource* image{};
    uint32_t size[2]{}, format{};
    uintptr_t object{};
    title_costume::Head worn;
    CostumeRenderer::View eye;
    double seconds{};
    float spent{}; // milliseconds of the render thread
    std::atomic<bool> waiting{};
};
std::array<Order, native_gpu::overSlots> orders; // more than the frames the game lets wait
// The title screen's updates: how many were seen last, and when that changed.
std::atomic<uint64_t> titleMs{};

bool read(uintptr_t p, void* out, size_t n) {
    __try {
        if (p < 0x10000)
            return false;
        std::memcpy(out, reinterpret_cast<void*>(p), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
uintptr_t pointer(uintptr_t p) {
    uintptr_t v{};
    read(p, &v, sizeof(v));
    return v;
}
template <class F> void publish(F&& change) {
    AcquireSRWLockExclusive(&dataLock);
    InterlockedIncrement64(&SpidyCostumeData.sequence);
    change(SpidyCostumeData);
    InterlockedIncrement64(&SpidyCostumeData.sequence);
    ReleaseSRWLockExclusive(&dataLock);
}
// The game's name hash, as native_body.cpp has it.
uint32_t nameHash(const char* name) {
    uint32_t c = 0xedb88320u;
    for (; *name; ++name) {
        c ^= static_cast<uint8_t>(*name);
        for (int k = 0; k < 8; ++k)
            c = c & 1 ? (c >> 1) ^ 0xedb88320u : c >> 1;
    }
    return c;
}
// The title screen: the game updates it every frame while it is up (game_menu.hpp). It shows a moment longer than
// the last update, for the frames on which it goes.
struct Title {
    bool up{}, shows{};
};
Title titleNow() {
    static std::atomic<uint64_t> seen{};
    const auto now = GetTickCount64(), updates = game_menu::telemetry().titleUpdates;
    if (seen.exchange(updates) != updates)
        titleMs = now;
    const auto last = titleMs.load(), since = now > last ? now - last : 0;
    return {last && since < 250, last && since < 1500};
}
// Whether he has the hat on today: over Christmas, unless the player took the launcher's own dress off
// (launcher.ini's christmas=0).
bool hatToday() {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    if (!season::christmas({now.wYear, now.wMonth, now.wDay}))
        return false;
    PWSTR folder{};
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &folder)) && folder)
        path = std::wstring(folder) + L"\\Spidy\\launcher.ini";
    CoTaskMemFree(folder);
    std::ifstream file(path);
    for (std::string line; std::getline(file, line);)
        if (line.rfind("christmas=", 0) == 0)
            return line.compare(10, 1, "0") != 0;
    return true;
}
bool camera(native_view::Descriptor& view) {
    return read(pointer(base + primaryView), &view, sizeof(view)) && native_view::valid(view);
}
// The joint of a skeleton by its name's hash; -1.
int joint(const std::vector<uint8_t>& table, uint32_t hash) {
    for (size_t at = 0; at + 16 <= table.size(); at += 16)
        if (!std::memcmp(&table[at + 8], &hash, 4))
            return static_cast<int>(at / 16);
    return -1;
}
// He, among all the actors: shown, within a few metres in front of the camera, and with a head, its top and a
// mask's two eyes in his skeleton. The nearest, were there two.
Man find() {
    native_view::Descriptor view;
    if (!camera(view))
        return {};
    const auto pose = view.pose();
    const Vec3 eye{pose[12], pose[13], pose[14]}, ahead{pose[8], pose[9], pose[10]};
    static const uint32_t names[] = {nameHash("head"), nameHash("head_end"), nameHash("LF_middle_eye_deform"),
                                     nameHash("RT_middle_eye_deform")};
    uint32_t count{};
    const auto pool = pointer(base + actorPool);
    if (!pool || !read(base + actorCount, &count, 4) || count > 1u << 20)
        return {};
    Man best;
    float nearest = 6;
    std::vector<uint8_t> table;
    for (uint32_t i = 0; i < count; ++i) {
        struct {
            uintptr_t object, unused;
            uint16_t number;
        } slot{};
        const auto at = pool + i * entryBytes;
        uint32_t flags{};
        Vec3 place{};
        if (!read(at, &slot, sizeof(slot)) || !slot.number || !read(slot.object + 0x30, &place, sizeof(place)) ||
            !finite(place) || length(place - eye) >= nearest || dot(place - eye, ahead) <= 0 ||
            !read(slot.object + actorFlags, &flags, 4) || (flags & hidden))
            continue;
        const auto skeleton = pointer(pointer(slot.object + actorModel) + modelSkeleton);
        uint16_t joints{};
        if (!read(skeleton + 2, &joints, 2) || joints < 4 || joints > 1024)
            continue;
        table.resize(joints * 16ull);
        if (!read(pointer(skeleton + 8), table.data(), table.size()))
            continue;
        const int head = joint(table, names[0]);
        if (head < 0 || joint(table, names[1]) < 0 || joint(table, names[2]) < 0 || joint(table, names[3]) < 0)
            continue;
        nearest = length(place - eye);
        best = {slot.object, at, slot.number, static_cast<uint16_t>(head)};
    }
    return best;
}
bool there(const Man& m) {
    struct {
        uintptr_t object, unused;
        uint16_t number;
    } slot{};
    uint32_t flags{};
    return m.object && read(m.entry, &slot, sizeof(slot)) && slot.object == m.object && slot.number == m.number &&
           read(m.object + actorFlags, &flags, 4) && !(flags & hidden);
}
void note(Skip skip, uint32_t detail) {
    static std::atomic<uint32_t> last{~0u};
    const uint32_t word = skip | detail << 8;
    publish([&](native_costume::Data& d) {
        d.skip = skip;
        d.detail = detail;
    });
    if (last.exchange(word) != word)
        diag_log::writef("menu costume: %s (%u, %u) %s", skip == native_costume::dressed ? "on" : "not on this picture",
                         static_cast<uint32_t>(skip), detail,
                         skip == native_costume::noDraw || skip == native_costume::noShapes ? renderer.why() : "");
}
// The shapes and shaders for the picture asked for last (device, format, light), if there was one; Spidy's thread.
void prepare() {
    AcquireSRWLockExclusive(&shapesLock);
    const bool known = device != nullptr, made = known && renderer.prepare(device.Get(), format, light);
    shapes = made ? Shapes::ready : known ? Shapes::failed : Shapes::none;
    ReleaseSRWLockExclusive(&shapesLock);
}
// Spidy's own thread: finds him as the title screen shows, and makes the shapes and shaders.
DWORD WINAPI look(void*) {
    const HANDLE events[] = {quit, work};
    bool shown{};
    uint64_t goneMs{};
    for (;;) {
        const auto woken = WaitForMultipleObjects(2, events, FALSE, 200);
        if (woken == WAIT_OBJECT_0)
            return 0;
        const auto screen = titleNow();
        const bool title = screen.shows;
        if (title && !shown)
            hat = hatToday();
        // Asked for by a picture; or back at the title, where it is the same one as the last time, most likely.
        if (shapes == Shapes::asked || (title && !shown && shapes == Shapes::none))
            prepare();
        if (!title && shown)
            goneMs = GetTickCount64();
        shown = title;
        // A game under way needs the memory more; the GPU is long done with it by then.
        if (!title && goneMs && GetTickCount64() - goneMs > 5000) {
            AcquireSRWLockExclusive(&shapesLock);
            if (shapes == Shapes::ready) {
                renderer = {};
                shapes = Shapes::none;
            }
            ReleaseSRWLockExclusive(&shapesLock);
            goneMs = 0;
        }
        AcquireSRWLockShared(&manLock);
        const Man known = man;
        ReleaseSRWLockShared(&manLock);
        if (title ? there(known) : !known.object)
            continue;
        const auto from = GetTickCount64();
        // Only while the title itself is up: the loading screen that comes a second after it has a Spider-Man of
        // its own, and he is not to be dressed (he wore both for half a second, December 31).
        const Man now = screen.up ? find() : Man{};
        AcquireSRWLockExclusive(&manLock);
        man = now;
        ReleaseSRWLockExclusive(&manLock);
        if (!title)
            native_gpu::endOver();
        publish([&](native_costume::Data& d) {
            d.object = now.object;
            d.found += now.object != 0;
            d.hat = hat;
            if (title)
                d.look = static_cast<uint32_t>(GetTickCount64() - from);
        });
    }
}
double seconds() {
    LARGE_INTEGER clock{}, frequency{};
    QueryPerformanceCounter(&clock);
    QueryPerformanceFrequency(&frequency);
    return static_cast<double>(clock.QuadPart) / static_cast<double>(frequency.QuadPart);
}
// The image the menu is about to be drawn into, and its size; without one, how far the way to it led.
ID3D12Resource* picture(bool current, uint32_t size[2], uint32_t& missing) {
    const auto view = current ? 0 : pointer(pointer(base + renderJob) + jobView);
    const auto target = current ? pointer(base + contextTarget) : view ? view + viewTarget : 0;
    missing = 1;
    if (!target)
        return nullptr;
    missing = 2;
    if (!read(target + targetSize, size, 8) || size[0] < 64 || size[1] < 64 || size[0] > 16384 || size[1] > 16384)
        return nullptr;
    missing = 3;
    const auto texture = pointer(target + targetTexture);
    if (!texture || pointer(texture) != base + textureClass)
        return nullptr;
    auto* const image = reinterpret_cast<ID3D12Resource*>(pointer(pointer(texture + 0x38)));
    missing = image ? 0 : 4;
    return image;
}
bool describe(ID3D12Resource* image, D3D12_RESOURCE_DESC& desc) {
    __try {
        desc = image->GetDesc();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
struct Drawn {
    Skip skip{};
    uint32_t detail{};
};
// One picture's costume drawn onto it: between the scene and the menus on the GPU's queue.
Drawn lay(const Order& o) {
    using namespace native_costume;
    static uint64_t firstMs{};
    static uintptr_t dressedMan{};
    // Being made or let go right now: this picture goes without.
    if (!TryAcquireSRWLockExclusive(&shapesLock))
        return {preparing};
    struct Held {
        ~Held() {
            ReleaseSRWLockExclusive(&shapesLock);
        }
    } held;
    if (shapes != Shapes::ready)
        return {preparing};
    // He puts it on quickly rather than at once, when he is first found.
    const auto now = GetTickCount64();
    if (dressedMan != o.object) {
        dressedMan = o.object;
        firstMs = now;
    }
    const CostumeRenderer::Look worth{hat, std::min(static_cast<float>(now - firstMs + 16) / 250, 1.f), o.seconds};
    const auto over = native_gpu::drawOver(o.image, [&](ID3D12GraphicsCommandList* list, unsigned slot) {
        return renderer.record(list, slot, o.image, o.size[0], o.size[1], o.worn, o.eye, worth);
    });
    if (over == native_gpu::Over::drawn)
        return {dressed};
    if (over == native_gpu::Over::unknownState)
        dressedMan = 0;
    return {noDraw, static_cast<uint32_t>(over)};
}
// The game's submission thread, once everything before it is on the GPU's queue.
void __fastcall laid(void* order) {
    auto& o = *static_cast<Order*>(order);
    if (wanted) {
        const auto from = seconds();
        const auto done = lay(o);
        const auto took = static_cast<float>((seconds() - from) * 1000) + o.spent;
        if (done.skip == native_costume::dressed) {
            const auto& w = o.eye.world;
            const Vec3 p = o.worn.at;
            const float ahead = -(w[8] * p.x + w[9] * p.y + w[10] * p.z + w[11]);
            publish([&](native_costume::Data& d) {
                ++d.drawn;
                d.micros = static_cast<uint32_t>(took * 1000);
                d.width = o.size[0];
                d.height = o.size[1];
                d.format = o.format;
                d.hat = hat;
                d.x = ((w[0] * p.x + w[1] * p.y + w[2] * p.z + w[3]) / ahead - o.eye.left) /
                      (o.eye.right - o.eye.left) * static_cast<float>(o.size[0]);
                d.y = (o.eye.up - (w[4] * p.x + w[5] * p.y + w[6] * p.z + w[7]) / ahead) / (o.eye.up - o.eye.down) *
                      static_cast<float>(o.size[1]);
                d.metres = ahead;
            });
        }
        note(done.skip, done.detail);
    }
    o.waiting = false;
    --drawing;
}
// What this picture's costume needs, and the order to draw it; `dressed` is an order given.
Drawn draw(bool current) {
    using namespace native_costume;
    const auto from = seconds();
    AcquireSRWLockShared(&manLock);
    const Man m = man;
    ReleaseSRWLockShared(&manLock);
    if (!m.object)
        return {noMan};
    if (!there(m))
        return {lostMan};
    float place[16]{}, head[16]{};
    if (!read(m.object, place, sizeof(place)) ||
        !read(pointer(m.object + actorPose) + m.head * 64ull, head, sizeof(head)))
        return {noHead};
    const auto worn = title_costume::headOf(head, place);
    if (!worn)
        return {noHead};
    native_view::Descriptor view;
    if (!camera(view))
        return {noCamera};
    uint32_t size[2]{}, missing{};
    auto* const image = picture(current, size, missing);
    D3D12_RESOURCE_DESC desc{};
    if (image && (!describe(image, desc) || desc.Width != size[0] || desc.Height != size[1]))
        missing = 5;
    if (missing)
        return {noPicture, missing};
    bool linear{};
    const auto seen = native_gpu::screenView(desc.Format, linear);
    if (seen == DXGI_FORMAT_UNKNOWN || desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
        desc.SampleDesc.Count != 1 || desc.DepthOrArraySize != 1 ||
        !(desc.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
        return {otherFormat, static_cast<uint32_t>(desc.Format)};
    {
        // Neither being made nor let go right now, or this picture goes without.
        if (!TryAcquireSRWLockExclusive(&shapesLock))
            return {preparing};
        struct Held {
            ~Held() {
                ReleaseSRWLockExclusive(&shapesLock);
            }
        } held;
        const auto state = shapes.load();
        if (state == Shapes::asked)
            return {preparing};
        if (state == Shapes::none || seen != format || linear != light) {
            ComPtr<ID3D12Device> owner;
            if (FAILED(image->GetDevice(IID_PPV_ARGS(&owner))))
                return {noShapes};
            device = owner;
            format = seen;
            light = linear;
            shapes = Shapes::asked;
            SetEvent(work);
            return {preparing};
        }
        if (state == Shapes::failed)
            return {noShapes};
    }
    const auto queue = native_order::tasks(base);
    if (!queue)
        return {noDraw, 0xfe};
    const auto free = std::find_if(orders.begin(), orders.end(), [](const Order& o) { return !o.waiting; });
    if (free == orders.end())
        return {noDraw, static_cast<uint32_t>(native_gpu::Over::busy)};
    const auto& t = view.values;
    free->image = image;
    std::copy(std::begin(size), std::end(size), free->size);
    free->format = desc.Format;
    free->object = m.object;
    free->worn = *worn;
    free->eye = {native_view::view(view.pose()), t[0x400 / 4], t[0x404 / 4], t[0x408 / 4], t[0x40c / 4]};
    free->seconds = seconds();
    free->spent = static_cast<float>((free->seconds - from) * 1000);
    free->waiting = true;
    ++drawing;
    if (!native_order::after(base, queue, laid, &*free)) {
        free->waiting = false;
        --drawing;
        return {noDraw, 0xff};
    }
    return {dressed};
}
// The game's render thread, right before it draws a frame's menus (native_hud::startMenus).
void underMenus(bool current) {
    ++drawing;
    if (wanted && titleNow().shows) {
        publish([](native_costume::Data& d) { ++d.frames; });
        if (const auto done = draw(current); done.skip != native_costume::dressed)
            note(done.skip, done.detail);
    }
    --drawing;
}
} // namespace

uint32_t native_costume::start(uintptr_t imageBase) {
    if (wanted || thread)
        return 0;
    base = imageBase;
    uint32_t result = native_order::known(base) ? 0u : 9503u;
    quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    work = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!result && quit && work)
        result = native_hud::startMenus(base, underMenus);
    if (!result) {
        // Dressed from the title's first picture on: made while the game still loads.
        device = native_gpu::gameDevice();
        format = DXGI_FORMAT_R8G8B8A8_UNORM;
        shapes = device ? Shapes::asked : Shapes::none;
        SetEvent(work);
        wanted = true;
        thread = CreateThread(nullptr, 0, look, nullptr, 0, nullptr);
    }
    publish([&](Data& d) { d.status = result ? noHook : on; });
    return result;
}
void native_costume::stop() {
    if (!wanted)
        return;
    wanted = false;
    native_hud::stopMenus();
    for (int i = 0; i < 200 && drawing; ++i)
        Sleep(5);
    if (thread) {
        SetEvent(quit);
        WaitForSingleObject(thread, 2000);
        CloseHandle(thread);
        thread = nullptr;
    }
    native_gpu::endOver();
    publish([](Data& d) { d.status = stopped; });
}
