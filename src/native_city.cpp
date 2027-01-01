// The city ahead of you, in the game (native_city.hpp).
#include "spidy/native_city.hpp"
#include "spidy/native_eye_gpu.hpp"
#include <MinHook.h>
#include <atomic>
#include <cstring>
#include <iterator>
#include <windows.h>
using namespace spidy;
extern "C" {
__declspec(dllexport) native_city::Data SpidyCityData;
}
namespace {
using native_city::Distances;
uintptr_t base{};
SRWLOCK dataLock = SRWLOCK_INIT, tileLock = SRWLOCK_INIT;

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
bool writeFloat(uintptr_t p, float v) {
    __try {
        *reinterpret_cast<volatile float*>(p) = v;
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
template <size_t n> bool entry(uintptr_t rva, const unsigned char (&expected)[n]) {
    unsigned char b[n]{};
    return read(base + rva, b, n) && !std::memcmp(b, expected, n);
}
double seconds() {
    LARGE_INTEGER clock{}, frequency{};
    QueryPerformanceCounter(&clock);
    QueryPerformanceFrequency(&frequency);
    return static_cast<double>(clock.QuadPart) / static_cast<double>(frequency.QuadPart);
}
template <class F> void publish(F&& change) {
    AcquireSRWLockExclusive(&dataLock);
    InterlockedIncrement64(&SpidyCityData.sequence);
    change(SpidyCityData);
    InterlockedIncrement64(&SpidyCityData.sequence);
    ReleaseSRWLockExclusive(&dataLock);
}

// ---- The fades: what the code put into the job (native_city::Code) reads. ----
std::atomic<uint64_t> whose{};     // stepCode: 0 every view's run takes a step, 1 none does, else that view's +30
std::atomic<uint32_t> loadedToo{}; // withinCode
std::atomic<float> nearShare{.25f}; // nearCode
std::atomic<float> reached{};      // how far the eyes' loaded buildings are drawn whole now, metres
native_city::FadeClock fades;

constexpr uintptr_t stepAt = 0x16f8e41, stepBack = 0x16f8e47, withinAt = 0x16f8fff, withinBack = 0x16f9005,
                    nearAt = 0x16f8c9b, nearBack = 0x16f8ca0;
// The job's step (+ad towards +ac), from its read to what follows it.
constexpr unsigned char stepBytes[] = {0x0f, 0xb6, 0x8b, 0xad, 0x00, 0x00, 0x00, 0x3a, 0x8b, 0xac, 0x00,
                                       0x00, 0x00, 0x7d, 0x04, 0xfe, 0xc1, 0xeb, 0x04, 0x7e, 0x08, 0xfe,
                                       0xc9, 0x88, 0x8b, 0xad, 0x00, 0x00, 0x00, 0x49, 0x8b, 0xd7};
// Its view's +30 in r15, and the frame's number read for +b8 and +bc.
constexpr unsigned char viewBytes[] = {0x4c, 0x8d, 0x7b, 0x30, 0x48, 0x8b, 0xcb};
// The store of the last frame within reach, and the test of whether the building is loaded behind it.
constexpr unsigned char withinBytes[] = {0x89, 0x83, 0xbc, 0x00, 0x00, 0x00, 0x40, 0x84, 0xed};
// "The frame before was beyond reach", which begins a fade (16f5230).
constexpr unsigned char beginBytes[] = {0x0f, 0x2f, 0xf7, 0x77, 0x32, 0x41, 0x8d, 0x40, 0x01, 0x39,
                                        0x83, 0xbc, 0x00, 0x00, 0x00, 0x75, 0x0e, 0x48, 0x8b, 0xcb,
                                        0xe8, 0x0d, 0xc2, 0xff, 0xff, 0x41, 0xba, 0x01};
constexpr unsigned char nearBytes[] = {0xf3, 0x44, 0x0f, 0x59, 0xd2, 0x38, 0x15};

// ---- The tiles. ----
// The scene manager's streaming part (7c37560: the manager, +e2050) runs this once a frame: it collects the tiles
// whose middle is within their load distance of the player (1f82990) and starts them (1f83100), and lets those go
// that are beyond their unload distance (1f83910). Their distances change right before it, on its own thread.
using TilesUpdate = void (*)(uintptr_t);
TilesUpdate originalTiles{};
constexpr uintptr_t tilesUpdate = 0x1f839a0;
constexpr unsigned char tilesUpdateBytes[] = {0x40, 0x53, 0x48, 0x81, 0xec, 0x20, 0x01, 0x00,
                                              0x00, 0x48, 0x8b, 0xd9, 0x48, 0x8d, 0x91, 0xc0,
                                              0x0f, 0x00, 0x00, 0x48, 0x8b, 0x49, 0x48};
// The collector's two tests, and the balls it first looks tiles up by: in fours, x, y, z and the radius (+30), the
// tile of each beside them.
constexpr unsigned char loadBytes[] = {0xf3, 0x0f, 0x10, 0x4d, 0x1c, 0xf3, 0x0f, 0x59, 0xc9, 0x0f, 0x2f, 0xc1};
constexpr unsigned char unloadBytes[] = {0xf3, 0x0f, 0x10, 0x4b, 0x20, 0xf3, 0x0f, 0x59, 0xc9, 0x0f, 0x2f, 0xc1};
constexpr unsigned char lookUpBytes[] = {0x48, 0x8d, 0x8b, 0x70, 0x0f, 0x00, 0x00};
constexpr unsigned char ballBytes[] = {0x48, 0xc1, 0xe2, 0x06, 0x48, 0x03, 0x17, 0x83, 0xe1, 0x03, 0x89,
                                       0x04, 0x8a, 0x8b, 0x43, 0x04, 0x89, 0x44, 0x8a, 0x10, 0x8b, 0x43,
                                       0x08, 0x89, 0x44, 0x8a, 0x20, 0xf3, 0x0f, 0x11, 0x74, 0x8a, 0x30};
constexpr unsigned char ballTileBytes[] = {0x48, 0x8b, 0x47, 0x08, 0x4a, 0x89, 0x2c, 0xd0};
constexpr uintptr_t tileList = 0x60, tileCount = 0x68, balls = 0xf70, ballTiles = 0xf78, ballMost = 0xfa8,
                    player = 0xfc0, askedList = 0xfd0, askedCount = 0xfd8;
constexpr size_t tileBytes = 0x60, tileMiddle = 0x10, tileDistances = 0x1c, tileState = 0x5b;
constexpr int tilesMost = 0x800; // the game's own limit (1f8202b)
constexpr uint8_t stateLoaded = 5;

struct Tile {
    Distances game{}, set{};
    double since{};      // when the game first wanted it loaded
    uint64_t seen{};     // the look it was last on the game's list in
    bool there{};
};
Tile tiles[tilesMost]; // tileLock, as all below
uintptr_t tilesAt{};
int tilesNow{}, blocks{};
native_city::Blocks lastBlocks;
float applied{}; // the distance the blocks load at now, 0 the game's own
uint64_t lookNumber = 1, appliedMs{}; // a tile never on the list has 0, which is not the look before the first
std::atomic<float> target{}; // what applied is to be

// Every tile's distances: the game's, or `wanted` where that is farther. What is not as last set here, the game has
// set (a level's start, 1f82200), and is its own.
void apply(uintptr_t manager, float wanted) {
    blocks = 0;
    Distances gameBlock{}, block{};
    for (int i = 0; i < tilesNow; ++i) {
        auto& tile = tiles[i];
        const auto at = tilesAt + i * tileBytes + tileDistances;
        Distances now{};
        if (!read(at, &now, sizeof(now)))
            continue;
        tile.game = native_city::gameOwn(now, tile.set, tile.game, lastBlocks);
        const auto want = wanted > 0 ? native_city::distances(tile.game, wanted) : tile.game;
        if (tile.game.load > 0 && tile.game.load <= native_city::blocksUpTo) {
            ++blocks;
            gameBlock = tile.game;
            block = want;
        }
        if (want == now) {
            tile.set = now;
            continue;
        }
        // The far one first on the way out and last on the way in: a tile is never nearer to its load than its unload.
        const bool out = want.load > now.load;
        if (out ? writeFloat(at + 4, want.unload) && writeFloat(at, want.load)
                : writeFloat(at, want.load) && writeFloat(at + 4, want.unload))
            tile.set = want;
    }
    const auto ball = pointer(manager + balls), whoseBall = pointer(manager + ballTiles);
    int32_t most{};
    if (ball && whoseBall && read(manager + ballMost, &most, sizeof(most)) && most < tilesMost)
        for (int32_t i = 0; i <= most; ++i) {
            const auto tile = pointer(whoseBall + i * sizeof(uintptr_t));
            const auto index = (tile - tilesAt) / tileBytes;
            if (tile < tilesAt || (tile - tilesAt) % tileBytes || index >= static_cast<size_t>(tilesNow))
                continue;
            const auto radius = ball + (i / 4) * 0x40 + 0x30 + (i % 4) * 4;
            if (float now{}; read(radius, &now, sizeof(now)) && now > 0 && now != tiles[index].set.load)
                writeFloat(radius, tiles[index].set.load);
        }
    applied = wanted;
    if (blocks)
        lastBlocks = {block, gameBlock};
    publish([&](native_city::Data& d) {
        d.tiles = static_cast<uint32_t>(tilesNow);
        d.blocks = static_cast<uint32_t>(blocks);
        d.gameLoad = gameBlock.load;
        d.gameUnload = gameBlock.unload;
        d.load = block.load;
        d.unload = block.unload;
        d.restored = wanted > 0 ? 0u : 1u;
    });
}
// The tiles the game wants loaded, and how long each took to be there.
void follow(uintptr_t manager) {
    const auto list = pointer(manager + askedList);
    int32_t count{};
    float at[3]{};
    if (!list || !read(manager + askedCount, &count, sizeof(count)) || count <= 0 || count > tilesMost ||
        !read(manager + player, at, sizeof(at)))
        return;
    ++lookNumber;
    const double now = seconds();
    uint32_t there{};
    for (int32_t i = 0; i < count; ++i) {
        const auto tile = pointer(list + i * sizeof(uintptr_t));
        const auto index = (tile - tilesAt) / tileBytes;
        uint8_t state{};
        if (tile < tilesAt || (tile - tilesAt) % tileBytes || index >= static_cast<size_t>(tilesNow) ||
            !read(tile + tileState, &state, 1))
            continue;
        auto& known = tiles[index];
        if (known.seen + 1 != lookNumber) {
            known.since = now;
            known.there = state == stateLoaded; // there before this began to look
        }
        known.seen = lookNumber;
        there += state == stateLoaded;
        if (state != stateLoaded || known.there)
            continue;
        known.there = true;
        float middle[3]{};
        read(tile + tileMiddle, middle, sizeof(middle));
        const float took = static_cast<float>(now - known.since),
                    off = std::hypot(middle[0] - at[0], middle[2] - at[2]);
        publish([&](native_city::Data& d) {
            d.took += took;
            d.tookMost = std::max(d.tookMost, took);
            d.farOff += off;
            d.farOffLeast = d.loads ? std::min(d.farOffLeast, off) : off;
            ++d.loads;
        });
    }
    if (static_cast<uint32_t>(count) != SpidyCityData.asked || there != SpidyCityData.there)
        publish([&](native_city::Data& d) {
            d.asked = static_cast<uint32_t>(count);
            d.there = there;
            d.mostAsked = std::max(d.mostAsked, d.asked);
        });
}
void look(uintptr_t manager) {
    AcquireSRWLockExclusive(&tileLock);
    const auto at = pointer(manager + tileList);
    int32_t count{};
    if (!at || !read(manager + tileCount, &count, sizeof(count)) || count <= 0 || count > tilesMost) {
        tilesAt = 0;
        tilesNow = 0;
    } else {
        const bool another = at != tilesAt || count != tilesNow;
        if (another) {
            tilesAt = at;
            tilesNow = count;
            for (auto& tile : tiles)
                tile = {};
        }
        const float wanted = target.load(std::memory_order_relaxed);
        if (const auto now = GetTickCount64(); another || wanted != applied || now - appliedMs >= 1000) {
            appliedMs = now;
            apply(manager, wanted);
        }
        follow(manager);
    }
    ReleaseSRWLockExclusive(&tileLock);
}
void tilesHook(uintptr_t manager) {
    look(manager);
    originalTiles(manager);
}
uintptr_t streaming() {
    const auto scenes = pointer(base + 0x7c37560);
    return scenes ? pointer(scenes + 0xe2050) : 0;
}

// ---- How far out (Ahead), on the main thread. ----
// The scene's pools, in the scene manager (7a42f80) and beside it, and the materials (6058200). The names for a report
// are in run_game_vr.py (CITY_POOLS).
constexpr native_city::Pool pools[] = {
    {0x7a42fd0, 0x7a42fd4, .7f, .85f},  // models
    {0x7a43278, 0x7a4327c, .7f, .85f},  // lights
    {0x7a43120, 0x7a43124, .7f, .85f},  // the models and effects on the graphics card
    {0x7a43148, 0x7a4314c, .7f, .85f},  // the slots of the far buildings and the near props
    {0x7a432c0, 0x7a432c4, .7f, .85f},  // volumes
    {0x7a43408, 0x7a4340c, .7f, .85f},  // decals
    {0x7a43704, 0x7a43700, .7f, .85f},  // objects of all kinds
    {0x7a434f8, 0x7a434fc, .8f, .9f},   // effects
    {0x7a44370, 0x7a44374, .8f, .9f},   // components
    {0x7a4439c, 0x7a44398, .8f, .9f},   // actors
    {0x6058268, 0x605826c, .85f, .93f}, // materials
};
// What the fullest of them leaves: that one, and how full it is.
native_city::Room poolRoom(uint32_t& fullest, float& share) {
    auto least = native_city::Room::plenty;
    float most = 0;
    for (uint32_t i = 0; i < std::size(pools); ++i) {
        int32_t capacity{}, used{};
        if (!read(base + pools[i].capacity, &capacity, sizeof(capacity)) ||
            !read(base + pools[i].used, &used, sizeof(used)) || capacity <= 0 || used < 0)
            continue;
        const float now = static_cast<float>(used) / static_cast<float>(capacity);
        least = std::min(least, native_city::room(now, pools[i]));
        if (now / pools[i].most > most) {
            most = now / pools[i].most;
            share = now;
            fullest = i;
        }
    }
    return least;
}
native_city::Ahead ahead;
std::atomic<uint32_t> wantedNow{native_city::defaultWanted};
std::atomic<bool> known[2]{}; // the features: the fades, the tiles
double frameAt{}, lookedAt{}, fullAt{};
native_city::Frame lookedFrame{};
void decide(const native_city::Frame& now, const native_city::Wanted& wanted, double at) {
    float game{};
    if (SpidyCityData.blocks)
        game = SpidyCityData.gameLoad;
    if (!(wanted.farthest > 0) || !(game > 0)) {
        target = 0;
        return;
    }
    if (wanted.fixed) {
        target = wanted.farthest;
        return;
    }
    const float passed = static_cast<float>(at - lookedAt);
    native_city::Signs signs{};
    uint32_t fullest{};
    float share{};
    signs.pools = poolRoom(fullest, share);
    // A pool that fills up is looked to at once, then given a second for the tiles let go to leave it.
    const bool full = signs.pools == native_city::Room::none && at - fullAt >= 1;
    if (passed < 1 && !full)
        return;
    if (full)
        fullAt = at;
    // The first look, or the first after a menu or a load, tells nothing yet; counters that start over are another
    // session's.
    if (passed < 5 && now.frames >= lookedFrame.frames && now.waits >= lookedFrame.waits &&
        now.waitedUs >= lookedFrame.waitedUs) {
        signs.frames = static_cast<uint32_t>(now.frames - lookedFrame.frames);
        signs.waits = static_cast<uint32_t>(now.waits - lookedFrame.waits);
        signs.spare = std::clamp(static_cast<float>(now.waitedUs - lookedFrame.waitedUs) / 1e6f / passed, 0.f, 1.f);
    }
    lookedAt = at;
    lookedFrame = now;
    constexpr uint64_t mb = 1ull << 20;
    uint64_t budget{}, usage{};
    MEMORYSTATUSEX memory{sizeof(memory)};
    const uint64_t video = native_gpu::videoMemory(budget, usage) && budget > usage ? budget - usage : 0;
    const uint64_t free =
        GlobalMemoryStatusEx(&memory) ? std::min(memory.ullAvailPhys, memory.ullAvailPageFile) : 0;
    signs.memory = video >= 1536 * mb && free >= 3072 * mb;
    const float metres = ahead.look(signs, passed, game, wanted.farthest);
    target = metres > game ? metres : 0.f;
    publish([&](native_city::Data& d) {
        d.raised = ahead.raised();
        d.lowered = ahead.lowered();
        d.why = static_cast<uint32_t>(ahead.why());
        d.waited = signs.frames ? static_cast<float>(signs.waits) / static_cast<float>(signs.frames) : 0;
        d.spare = signs.spare;
        d.pool = share;
        d.fullest = fullest;
        d.freeVideo = static_cast<uint32_t>(video / mb);
        d.freeMemory = static_cast<uint32_t>(free / mb);
    });
}
void fadeAsGame() {
    whose = 0;
    loadedToo = 0;
    nearShare = .25f;
}
} // namespace
std::array<void*, 4> native_city::makeHooks(uintptr_t imageBase) {
    static std::array<void*, 4> made{};
    if (base || !imageBase)
        return made;
    base = imageBase;
    if (entry(0x16f8e2a, stepBytes) && entry(0x16f8be6, viewBytes) && entry(withinAt, withinBytes) &&
        entry(0x16f900a, beginBytes) && entry(nearAt, nearBytes)) {
        // The three together or none: a fade begun and not slowed is over before it is seen, one begun near a wall
        // shows holes. The page is written once and stays for as long as the game runs.
        constexpr size_t part = sizeof(Code::bytes);
        const auto page = static_cast<uint8_t*>(
            VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        DWORD was{};
        const auto of = [](const auto& value) { return reinterpret_cast<uint64_t>(&value); };
        if (page) {
            const Code codes[] = {stepCode(of(whose), base + stepBack), withinCode(of(loadedToo), base + withinBack),
                                  nearCode(of(nearShare), base + nearBack)};
            for (size_t i = 0; i < 3; ++i)
                std::memcpy(page + i * part, codes[i].bytes.data(), codes[i].size);
            constexpr uintptr_t places[] = {stepAt, withinAt, nearAt};
            if (VirtualProtect(page, 4096, PAGE_EXECUTE_READ, &was) &&
                FlushInstructionCache(GetCurrentProcess(), page, 4096))
                for (size_t i = 0; i < 3; ++i) {
                    void* const at = reinterpret_cast<void*>(base + places[i]);
                    if (MH_CreateHook(at, page + i * part, nullptr) == MH_OK)
                        made[i] = at;
                }
            if (!made[0] || !made[1] || !made[2])
                for (size_t i = 0; i < 3; ++i) {
                    if (made[i])
                        MH_RemoveHook(made[i]);
                    made[i] = nullptr;
                }
        }
    }
    if (entry(tilesUpdate, tilesUpdateBytes) && entry(0x1f82b4a, loadBytes) && entry(0x1f82c32, unloadBytes) &&
        entry(0x1f82abb, lookUpBytes) && entry(0x1c88f7e, ballBytes) && entry(0x1c88fa7, ballTileBytes)) {
        void* const at = reinterpret_cast<void*>(base + tilesUpdate);
        if (MH_CreateHook(at, reinterpret_cast<void*>(tilesHook), reinterpret_cast<void**>(&originalTiles)) == MH_OK)
            made[3] = at;
    }
    return made;
}
void native_city::started(bool fading, bool tiling) {
    known[0] = fading;
    known[1] = tiling;
    publish([&](Data& d) { d.features = (fading ? 1u : 0u) | (tiling ? 2u : 0u); });
}
void native_city::frame(const Frame& now) {
    Wanted wanted{};
    unpack(wantedNow.load(std::memory_order_relaxed), wanted);
    const double at = seconds();
    const float passed = frameAt > 0 ? static_cast<float>(at - frameAt) : 0.f;
    frameAt = at;
    if (known[0] && now.eyes && now.leftEye && wanted.fades) {
        const auto step = fades.next(passed);
        whose = step == FadeClock::Step::bothEyes ? 0 : step == FadeClock::Step::oneEye ? now.leftEye + 0x30 : 1;
        const float whole = reached.load(std::memory_order_relaxed);
        nearShare = whole > nearest ? nearest / whole : .25f;
        loadedToo = 1;
    } else {
        fadeAsGame();
    }
    // Without the eyes too: a scene on the screen or a load moves the player as well, and the pools fill by what is
    // loaded, not by what is seen. (It only goes farther out by the eyes' own frames.)
    if (known[1])
        decide(now, wanted, at);
}
float native_city::reach(float without) {
    const float metres = std::max(without, target.load(std::memory_order_relaxed));
    reached.store(metres, std::memory_order_relaxed);
    return metres;
}
void native_city::stop() {
    fadeAsGame();
    if (!known[1])
        return;
    known[1] = false;
    target = 0;
    // The game's next few updates give the tiles their own distances back; a game that runs none now has them here.
    const auto back = [] {
        AcquireSRWLockShared(&tileLock);
        const bool done = !tilesAt || applied == 0;
        ReleaseSRWLockShared(&tileLock);
        return done;
    };
    for (int i = 0; i < 100 && !back(); ++i)
        Sleep(5);
    if (const auto manager = back() ? 0 : streaming())
        look(manager);
}
// How far ahead of the player the city loads while the eyes render, and whether its fades last (native_city::unpack):
// metres, 0 the game's own 150, else 150 to 500 as far as the frames leave time for it; + 0x10000 that far at once,
// whatever the frames do; + 0x20000 the game's own fades. From the next frame.
extern "C" __declspec(dllexport) DWORD WINAPI SpidyCityAhead(void* packed) {
    const auto value = reinterpret_cast<uintptr_t>(packed);
    native_city::Wanted wanted{};
    if (value > UINT32_MAX || !native_city::unpack(static_cast<uint32_t>(value), wanted))
        return 5001;
    wantedNow = static_cast<uint32_t>(value);
    publish([&](native_city::Data& d) { d.wanted = static_cast<uint32_t>(value); });
    return 0;
}
