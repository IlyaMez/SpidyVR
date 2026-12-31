// Finds the local player in-process, the way the launcher once did from
// outside before every session (tools/capture_game_state.py).
#include "spidy/game_player.hpp"
#include <chrono>
#include <cmath>
#include <cstring>
#include <iterator>
#include <span>
#include <windows.h>
using namespace spidy;
using namespace spidy::game_player;
extern "C" {
__declspec(dllexport) DWORD WINAPI SpidyPlayerFind(void* output);
}
namespace {
constexpr uintptr_t registryTable = 0x7a44320, registryCount = 0x7a44340;
constexpr uintptr_t heroLocal = 0x38a93c8, heroMover = 0x38b2c98, moverStandard = 0x4f70168, heroHealthTable = 0x38a6df0;
// The states a hero waits for the player in: their component types, and each
// type's name (at +0x60 of it).
struct State {
    uintptr_t type, name;
};
constexpr State waitingStates[]{
    {0x6df7ea0, 0x38d2890}, // HeroStateIdle, with it HeroStateAlertedIdle
    {0x6df4330, 0x38cff50}, // HeroStatePerchIdle
    {0x6dff9d0, 0x38d90d0}, // HeroStateWallCrawlIdle
    {0x6de3750, 0x38c00d0}, // HeroStateBeamIdle
};
constexpr State examiningStates[]{
    {0x6df8f10, 0x38d35f0}, // HeroStateObserve
};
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
// An actor transform: finite, inside the world, with an orthonormal basis.
bool transform(uintptr_t address) {
    float m[16]{};
    if (!read(address, m, sizeof(m)))
        return false;
    for (float v : m)
        if (!std::isfinite(v) || std::abs(v) >= 1e7f)
            return false;
    for (int i = 0; i < 3; ++i) {
        const float* a = m + i * 4;
        if (std::abs(a[0] * a[0] + a[1] * a[1] + a[2] * a[2] - 1) > .15f)
            return false;
        for (int j = i + 1; j < 3; ++j) {
            const float* b = m + j * 4;
            if (std::abs(a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) > .1f)
                return false;
        }
    }
    return true;
}
struct Registry {
    uintptr_t table{};
    uint32_t count{};
};
bool registry(uintptr_t base, Registry& out) {
    int32_t count{};
    out.table = pointer(base + registryTable);
    if (!out.table || !read(base + registryCount, &count, 4) || count <= 0 || count > 0x100000)
        return false;
    out.count = static_cast<uint32_t>(count);
    return true;
}
// The registered object a component handle (generation << 20 | index) names.
uintptr_t component(const Registry& r, uint32_t handle) {
    const uint32_t index = handle & 0xfffff, generation = handle >> 20;
    uintptr_t address{};
    uint32_t current{}, own{};
    if (!generation || index >= r.count || !read(r.table + index * 16, &address, 8) ||
        !read(r.table + index * 16 + 8, &current, 4) || current != generation || !read(address + 0x14, &own, 4) ||
        own != handle)
        return 0;
    return address;
}
// Still registered under its own handle, of the expected type, on the actor.
bool registered(const Registry& r, uintptr_t object, uintptr_t vtable, uintptr_t record) {
    uint32_t handle{};
    return object && read(object + 0x14, &handle, 4) && component(r, handle) == object && pointer(object) == vtable &&
           pointer(object + 8) == record;
}
} // namespace

bool game_player::find(uintptr_t base, Player& out) {
    out = {};
    Registry r;
    if (!registry(base, r))
        return false;
    Player found{};
    uint32_t heroes{};
    uintptr_t managers[4]{};
    uint32_t managerCount{};
    for (uint32_t i = 0; i < r.count; ++i) {
        uintptr_t address{};
        uint32_t generation{};
        if (!read(r.table + i * 16, &address, 8) || !read(r.table + i * 16 + 8, &generation, 4) ||
            address < 0x10000 || address % 8 || !generation || generation > 0xfff)
            continue;
        const auto vtable = pointer(address);
        if (vtable != base + heroLocal && vtable != base + heroMover)
            continue;
        uint32_t handle{};
        if (!read(address + 0x14, &handle, 4) || handle != (generation << 20 | i))
            continue;
        const auto record = pointer(address + 8);
        if (!record || !transform(pointer(record)))
            continue;
        if (vtable == base + heroLocal) {
            if (++heroes > 1)
                return false;
            found.hero = address;
            found.record = record;
        } else if (managerCount < std::size(managers)) {
            managers[managerCount++] = address;
        }
    }
    if (heroes != 1)
        return false;
    uintptr_t manager{};
    for (uint32_t i = 0; i < managerCount; ++i)
        if (pointer(managers[i] + 8) == found.record) {
            if (manager)
                return false;
            manager = managers[i];
        }
    uint32_t moverHandle{};
    if (!manager || !read(manager + 0xdb4, &moverHandle, 4))
        return false;
    found.mover = component(r, moverHandle);
    if (!registered(r, found.mover, base + moverStandard, found.record))
        return false;
    out = found;
    return true;
}

uint64_t game_player::heroHealth(uintptr_t base, uint64_t record) {
    Registry r;
    if (!record || !registry(base, r))
        return 0;
    uintptr_t found{};
    for (uint32_t i = 0; i < r.count; ++i) {
        uintptr_t address{};
        uint32_t generation{};
        if (!read(r.table + i * 16, &address, 8) || !read(r.table + i * 16 + 8, &generation, 4) ||
            address < 0x10000 || address % 8 || !generation || generation > 0xfff ||
            pointer(address) != base + heroHealthTable || pointer(address + 8) != record)
            continue;
        uint32_t handle{};
        if (!read(address + 0x14, &handle, 4) || handle != (generation << 20 | i))
            continue;
        if (found)
            return 0;
        found = address;
    }
    return found;
}

namespace {
// Whether the actor `record` is in one of the states.
bool inState(uintptr_t base, uint64_t record, std::span<const State> states) {
    // An actor's components by their type, 16 bytes each (type, object): a
    // table of +0x88 places, or a list of +0x70 for an actor with few.
    uint16_t count{};
    if (!record || !read(record + 0x88, &count, sizeof(count)))
        return false;
    const bool hashed = count != 0;
    const uintptr_t entries = pointer(record + (hashed ? 0x80 : 0x68));
    if (!hashed && !read(record + 0x70, &count, sizeof(count)))
        return false;
    for (uint32_t i = 0; i < count; ++i) {
        uint64_t entry[2]{};
        if (!read(entries + i * sizeof(entry), entry, sizeof(entry)))
            return false;
        if (!entry[1])
            continue;
        for (const auto& state : states)
            if (entry[0] == base + state.type)
                return pointer(entry[0] + 0x60) == base + state.name;
    }
    return false;
}
} // namespace

bool game_player::waits(uintptr_t base, uint64_t record) {
    return inState(base, record, waitingStates);
}

bool game_player::examines(uintptr_t base, uint64_t record) {
    return inState(base, record, examiningStates);
}

bool game_player::live(uintptr_t base, const Player& p) {
    Registry r;
    return p.hero && registry(base, r) && registered(r, p.hero, base + heroLocal, p.record) &&
           registered(r, p.mover, base + moverStandard, p.record) && transform(pointer(p.record));
}

void Watch::start(uintptr_t base) {
    stop();
    base_ = base;
    stopping_ = false;
    thread_ = std::thread([this] { run(); });
}
void Watch::stop() {
    {
        std::lock_guard lock(lock_);
        stopping_ = true;
    }
    wake_.notify_all();
    if (thread_.joinable())
        thread_.join();
}
Player Watch::current(uint64_t& changes) const {
    std::lock_guard lock(lock_);
    changes = changes_;
    return player_;
}
uint64_t Watch::health() const {
    std::lock_guard lock(lock_);
    return health_;
}
void Watch::run() {
    Player known{};
    uint64_t health{};
    auto lookedForHealth = std::chrono::steady_clock::time_point{};
    for (;;) {
        Player next = known;
        // A live player is checked in microseconds; only a lost one is searched for.
        if (!known.hero || !live(base_, known))
            find(base_, next);
        // His health, searched for once for each player and again should it
        // go; a hero without one (none there yet) at most every two seconds.
        Registry r;
        if (!(next == known) || (health && (!registry(base_, r) ||
                                            !registered(r, health, base_ + heroHealthTable, next.record)))) {
            health = 0;
            lookedForHealth = {};
        }
        if (next.hero && !health && std::chrono::steady_clock::now() - lookedForHealth >= std::chrono::seconds(2)) {
            health = heroHealth(base_, next.record);
            lookedForHealth = std::chrono::steady_clock::now();
        }
        std::unique_lock lock(lock_);
        if (!(next == player_)) {
            player_ = next;
            ++changes_;
        }
        health_ = next.hero ? health : 0;
        known = next;
        // A level change replaces the player within a second or two; look
        // often until it is back, then check it at the headset's pace.
        if (wake_.wait_for(lock, std::chrono::milliseconds(known.hero ? 100 : 250), [this] { return stopping_; }))
            return;
    }
}

// Headless probes compare this with a discovery from outside the process.
// Output: Player, then the microseconds the search took.
extern "C" __declspec(dllexport) DWORD WINAPI SpidyPlayerFind(void* output) {
    struct Result {
        Player player;
        uint64_t microseconds;
    } result{};
    LARGE_INTEGER start{}, end{}, frequency{};
    QueryPerformanceCounter(&start);
    const bool found = find(reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)), result.player);
    QueryPerformanceCounter(&end);
    QueryPerformanceFrequency(&frequency);
    result.microseconds = static_cast<uint64_t>((end.QuadPart - start.QuadPart) * 1000000 / frequency.QuadPart);
    __try {
        if (reinterpret_cast<uintptr_t>(output) < 0x10000)
            return 7001;
        std::memcpy(output, &result, sizeof(result));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 7001;
    }
    return found ? 0 : 7002;
}
