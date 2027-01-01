// The view over the feet on uneven ground, in the game (native_steps.hpp).
#include "spidy/native_steps.hpp"
#include <MinHook.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <iterator>
#include <windows.h>
using namespace spidy;
extern "C" {
__declspec(dllexport) native_steps::Data SpidyStepsData;
}
namespace {
using native_steps::Use;
constexpr size_t uses = static_cast<size_t>(Use::count);
SRWLOCK lock = SRWLOCK_INIT;
std::atomic<const native_movement::WalkData*> steps{};
std::atomic<uintptr_t> hero{};
std::atomic<bool> wanted{}, inView{}, hooked{}, next{true};
uintptr_t base{};
// Before this frame's step, and after it as last asked.
ground_walk::StepSmoother before, after;
float height{}, held{};
float seconds{};
LARGE_INTEGER asked{};
float taken[uses]{};
bool took[uses]{};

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
bool write(uintptr_t p, const void* in, size_t n) {
    __try {
        std::memcpy(reinterpret_cast<void*>(p), in, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// He stands or walks on the ground, as of the hero's latest step.
bool onGround(const native_movement::WalkData* data) {
    const volatile auto* d = data;
    return d->status && d->ground;
}

// The game's own feet: 1d57ff0, a component of every walking body, run once
// its pose is made. It sets the feet on the ground under them, and for that
// shifts the whole body (the actor's place, 191c590) by an offset that follows
// the feet at a set speed: +0x70 along +0x5c, as a vector at +0xa0, with
// +0x9d while it is in the place. The next frame takes it out again before
// the body moves (1d56720). Behind the hero that is weight on a stair. In his
// head it was the jolt: a step of a quarter metre up and down had the view
// 12 cm under the street for ten frames (December 31).
constexpr uintptr_t feetAt = 0x1d57ff0, placeAt = 0x191c590;
constexpr uint8_t feetBytes[] = {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54,
                                 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8d, 0xa8, 0x58, 0xfe, 0xff,
                                 0xff, 0x48, 0x81, 0xec, 0x70, 0x02, 0x00, 0x00};
constexpr uint8_t placeBytes[] = {0x0f, 0x10, 0x51, 0x30, 0x4c, 0x8b, 0xc1, 0x8b, 0x02};
using Feet = void (*)(void*, float);
using Place = void (*)(void*, const Vec3*);
Feet originalFeet{};
std::atomic<float> share{}; // how much of the offset is out of the player's place now

void feet(void* self, float dt) {
    originalFeet(self, dt);
    uintptr_t actor{}, instance{};
    const auto component = reinterpret_cast<uintptr_t>(self), who = hero.load();
    if (!who || !read(component + 8, &actor, sizeof(actor)) || actor != who)
        return;
    const auto* data = steps.load();
    const bool ground = hooked && inView && wanted && data && onGround(data);
    // All of it at once as he comes to the ground, where it starts from none; back in over .3 s once he is off
    // it, however the game goes on there.
    const float part =
        ground ? 1.f : std::max(share.load() - (std::isfinite(dt) ? std::clamp(dt, 0.f, .1f) : .1f) / .3f, 0.f);
    share = part;
    uint8_t in{};
    Vec3 offset{}, at{};
    if (!(part > 0) || !read(component + 0x9d, &in, 1) || !in || !read(component + 0xa0, &offset, sizeof(offset)) ||
        !finite(offset) || length(offset) > 1 || length(offset) < 1e-5f || !read(actor, &instance, sizeof(instance)) ||
        !read(instance + 0x30, &at, sizeof(at)) || !finite(at))
        return;
    const Vec3 out = offset * part, left = offset - out;
    at = at - out;
    // What the next frame takes out is what is left in.
    if (!write(component + 0xa0, &left, sizeof(left)))
        return;
    reinterpret_cast<Place>(base + placeAt)(reinterpret_cast<void*>(instance), &at);
    AcquireSRWLockExclusive(&lock);
    auto& d = SpidyStepsData;
    InterlockedIncrement64(&d.sequence);
    ++d.levelled;
    d.offset = offset.y;
    d.offsetMost = std::max(d.offsetMost, std::abs(offset.y));
    InterlockedIncrement64(&d.sequence);
    ReleaseSRWLockExclusive(&lock);
}
} // namespace

void* native_steps::makeHook(uintptr_t imageBase) {
    static void* made{};
    if (base || !imageBase)
        return made;
    base = imageBase;
    uint8_t now[sizeof(feetBytes)]{}, place[sizeof(placeBytes)]{};
    void* const at = reinterpret_cast<void*>(base + feetAt);
    if (read(base + feetAt, now, sizeof(now)) && !std::memcmp(now, feetBytes, sizeof(now)) &&
        read(base + placeAt, place, sizeof(place)) && !std::memcmp(place, placeBytes, sizeof(place)) &&
        MH_CreateHook(at, reinterpret_cast<void*>(feet), reinterpret_cast<void**>(&originalFeet)) == MH_OK)
        made = at;
    return made;
}
void native_steps::started(bool on) {
    hooked = on;
}
void native_steps::legs(const native_movement::WalkData* data) {
    steps = data;
}
void native_steps::set(bool on) {
    wanted = on;
}
void native_steps::frame(uintptr_t record, bool immersive) {
    hero = record;
    inView = immersive;
    next = true;
}
float native_steps::newest() {
    AcquireSRWLockShared(&lock);
    const float now = held;
    ReleaseSRWLockShared(&lock);
    return now;
}
float native_steps::lift(float at, Use use) {
    const auto* data = steps.load();
    AcquireSRWLockExclusive(&lock);
    auto& d = SpidyStepsData;
    const bool first = next.exchange(false), on = data && wanted;
    if (first) {
        LARGE_INTEGER now{}, frequency{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&frequency);
        seconds = asked.QuadPart
                      ? static_cast<float>(now.QuadPart - asked.QuadPart) / static_cast<float>(frequency.QuadPart)
                      : 1.f;
        asked = now;
        before = after;
        std::fill(std::begin(took), std::end(took), false);
    }
    InterlockedIncrement64(&d.sequence);
    if (first || at != height) {
        // Asked again once the hero has moved: the same frame's step, whole.
        after = before;
        held = after.update(at, on && onGround(data), seconds);
        height = at;
        d.on = (on ? 1u : 0u) | (hooked ? 2u : 0u);
        d.frames += first;
        d.lift = held;
        d.most = std::max(d.most, std::abs(held));
    }
    const float now = held;
    taken[static_cast<size_t>(use)] = now;
    took[static_cast<size_t>(use)] = true;
    if (use == Use::eyes) {
        d.lifted += now != 0;
        for (size_t i = 0; i < uses; ++i)
            if (const float apart = took[i] ? std::abs(taken[i] - now) : 0.f; apart > .001f) {
                ++d.off[i];
                d.apart[i] = std::max(d.apart[i], apart);
            }
    }
    InterlockedIncrement64(&d.sequence);
    ReleaseSRWLockExclusive(&lock);
    return now;
}
