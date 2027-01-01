// Leased velocity requests enter MoverStandard before its native body queries.
// Actor transforms, collision results, and native movement flags are never written directly.
// Owned steps also discard the native mover's duplicate gravity accumulator.
#include "spidy/native_movement.hpp"
#include <MinHook.h>
#include <algorithm>
#include <atomic>
#include <cstring>
#include <intrin.h>
#include <windows.h>
using namespace spidy;
using namespace spidy::native_movement;
extern "C" {
__declspec(dllexport) Data SpidyMotionData;
__declspec(dllexport) DrivenData SpidyMotionDriven;
__declspec(dllexport) WalkData SpidyMotionWalkData;
// The support on a web line (Command::support): [0] 1 once its hook is in,
// [1] the steps it answered supported.
__declspec(dllexport) uint64_t SpidyMotionSupport[2];
}
namespace {
using Method = uintptr_t (*)(void*);
using Request = uintptr_t (*)(void*, const Vec3*, const Vec3*, uint8_t);
using SetTarget = uintptr_t (*)(void*, const Vec3*);
using Timestep = float (*)(void*);
using AirEvent = uintptr_t (*)(void*, void*);
using EventRead = bool (*)(void*, int, void*, unsigned);
Method prequery{}, gravity{};
AirEvent airEvent{};
EventRead eventRead{};
Request request{};
SetTarget setTarget{};
Timestep timestep{};
Config config{};
Command command{};
void* hooks[4]{};
unsigned hookCount{};
// The mover's contact classification (its vtable's +0x90, 1fbd460: the mover
// alone, in rcx; 0 supported, 1 sliding, 2 airborne), which the step stores at
// +6ee (1fbeea3) and from which it keeps its time on the ground or off it
// (+6b4) and plays the landing's and the leaving's sounds (16d5e80, as it
// changes). Read off this build's code (November 4). Hooked for the
// player's mover alone: asked for support (a web line under him), it answers
// supported, and the game takes him as standing - its own stance and walk.
// Writing the contact around the step did nothing: the step stores this
// answer after it (the 12:47 session: airborne at every step on the line).
// Answering supported skips the probe inside 1fbd460. The step then keeps the
// last real surface at +1a0 and reels the body down onto it at 7 m/s (13:33:
// contact 0 the whole drop, the line asking +6 up, the body at -7 until the
// floor). The answer now plants that surface where he is first.
// Made and enabled only at the first command that asks for support (a web
// line, WEB LINES on; requestSupport), once a start: without it the game's
// code is not touched (the review of pull request #79). supportFound: this
// start's mover classifies with this build's 1fbd460.
using Classify = int (*)(void*);
Classify classify{};
void* supportHook{};
bool supportCreated{}, supportFound{}, supportEnabled{};
std::atomic<bool> supportTried{};
uint32_t handle{};
std::atomic<bool> enabled{};
// Set when the module follows the player to another mover: the next step's
// achieved velocity would otherwise span the jump between the two bodies.
std::atomic<bool> restarted{};
std::atomic<unsigned> active{};
std::atomic<uint64_t> corrections{};
// Steps of the player's mover so far, and how many had run when the command
// arrived (commandApplies).
std::atomic<uint64_t> playerSteps{};
uint64_t deadline{}, commandDeadline{}, commandStep{};
SRWLOCK lifecycle = SRWLOCK_INIT, control = SRWLOCK_INIT, telemetry = SRWLOCK_INIT;
// Other actors' movers on a web (driveLock); their telemetry is under `telemetry`.
Drive drives[driveSlots]{};
uint64_t driveDeadlines[driveSlots]{};
SRWLOCK driveLock = SRWLOCK_INIT;
// QUICK WALK: the newest command (under `control`), and the walk itself, the
// game thread's (query) alone. walkReset: another hero, or a new start.
WalkCommand walkCommand{};
uint64_t walkDeadline{};
ground_walk::Walk walk;
std::atomic<bool> walkReset{};
bool statesKnown{};
// A collision step is synchronous up to dispatch of its body-query job. Gravity
// correction is scoped to this exact native invocation, never another actor/thread.
struct Override {
    void* self;
    Vec3 target;
};
thread_local Override* current{};
struct AirOverride {
    Vec3 delta;
    uint64_t applied{};
};
thread_local AirOverride* currentAir{};
struct Guard {
    Guard() {
        ++active;
    }
    ~Guard() {
        --active;
    }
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
    read(p, &v, 8);
    return v;
}
bool live() {
    const auto table = pointer(config.base + 0x7a44320);
    const auto index = handle & 0xfffff;
    uint32_t count{}, generation{}, own{};
    return table && read(config.base + 0x7a44340, &count, 4) && index < count && count <= 0x100000 &&
           read(table + index * 16 + 8, &generation, 4) && generation == (handle >> 20) && generation &&
           pointer(table + index * 16) == config.mover && pointer(config.mover) == config.base + 0x4f70168 &&
           pointer(config.mover + 8) == config.record && read(config.mover + 0x14, &own, 4) && own == handle;
}
// A registered MoverStandard on `record`, under its own handle.
bool moverLive(uintptr_t mover, uintptr_t record) {
    const auto table = pointer(config.base + 0x7a44320);
    uint32_t count{}, generation{}, own{};
    if (!table || !read(mover + 0x14, &own, 4) || !read(config.base + 0x7a44340, &count, 4) ||
        count > 0x100000)
        return false;
    const auto index = own & 0xfffff;
    return index < count && read(table + index * 16 + 8, &generation, 4) && generation == (own >> 20) &&
           generation && pointer(table + index * 16) == mover && pointer(mover) == config.base + 0x4f70168 &&
           pointer(mover + 8) == record && record;
}
Command leased() {
    Command c{};
    AcquireSRWLockShared(&control);
    const auto now = GetTickCount64();
    if (enabled && now < deadline && commandApplies(now, commandDeadline, playerSteps, commandStep))
        c = command;
    ReleaseSRWLockShared(&control);
    return c;
}
WalkCommand leasedWalk() {
    WalkCommand c{};
    AcquireSRWLockShared(&control);
    if (enabled && GetTickCount64() < walkDeadline)
        c = walkCommand;
    ReleaseSRWLockShared(&control);
    return c;
}
// The component of the type at `rva` on the actor `record`, as the game finds
// it (16799a0: a table of +0x88 places at +0x80, by the type's address / 16
// and on from there to the first empty place); 0 for none.
uintptr_t component(uintptr_t record, uintptr_t rva) {
    uint16_t places{};
    const auto table = pointer(record + 0x80);
    if (!table || !read(record + 0x88, &places, 2) || !places || (places & (places - 1)))
        return 0;
    const auto type = config.base + rva;
    for (uint32_t i = static_cast<uint32_t>(type >> 4) & (places - 1u), looked = 0; looked < places;
         i = (i + 1) & (places - 1u), ++looked) {
        uintptr_t entry[2]{};
        if (!read(table + i * sizeof(entry), entry, sizeof(entry)) || !entry[0])
            return 0;
        if (entry[0] == type)
            return entry[1];
    }
    return 0;
}
// The state the hero of the actor `record` is in: a component of the actor,
// there only while he is in it, found under its base's type. Its class's
// vtable, from the image's base; 0 for none.
uintptr_t heroState(uintptr_t record) {
    const auto state = component(record, 0x6ddcf70); // HeroStateBase
    const auto vtable = state ? pointer(state) : 0;
    return vtable > config.base ? vtable - config.base : 0;
}
// The game keeps him crawling where he is, whatever is over him: one of the
// level's volumes he is in (HeroSetupVolume) has MaintainCrawl or
// MaintainCrawlAllowZip set, and his HeroTransitionManager says so each frame
// ("In Force Crawl Volume", as the game's photo mode calls it). The first
// mission's building has twelve of them: its vents and ducts, and nothing else.
bool keptCrawling(uintptr_t record) {
    const auto manager = component(record, 0x6dd80e0);
    uint8_t kept{};
    return manager && pointer(manager) == config.base + 0x38b4350 && read(manager + 0x18c, &kept, 1) && kept == 1;
}
ground_walk::Stance stanceOf(uintptr_t state) {
    switch (state) {
    case 0x38be578: // HeroStateIdle
    case 0x38d21d8: // HeroStateAlertedIdle
        return ground_walk::Stance::stand;
    case 0x38ca9c8: // HeroStateRun
        return ground_walk::Stance::run;
    case 0x38ca8c8: // HeroStateJumpLand
    case 0x38d2a88: // HeroStateJumpLandIdle
    case 0x38cc238: // HeroStateRollLand
        return ground_walk::Stance::land;
    default:
        return ground_walk::Stance::other;
    }
}
// QUICK WALK: this step of the hero's mover, asked for by the game and not
// driven by a command. In the states of plain walking the way across the
// ground is the walk's (ground_walk.hpp); the height it asks for, his footing
// and everything else about the step stay the game's.
void walkStep(void* self, Vec3 position, float dt, bool driven, bool supported, bool sweeps, bool grounded) {
    if (!statesKnown)
        return;
    if (walkReset.exchange(false))
        walk.reset();
    const auto state = heroState(config.record);
    const auto stance = stanceOf(state);
    const auto c = leasedWalk();
    Vec3 start{}, target{}, asked{}, given{};
    const bool known = read(config.mover + 0x110, &start, 12) && read(config.mover + 0x11c, &target, 12) &&
                       finite(start) && finite(target) && drivable(dt);
    if (known)
        asked = given = Vec3{target.x - start.x, 0, target.z - start.z} / dt;
    bool ours{};
    if (driven || supported || !known || !sweeps || !c.enabled) {
        walk.carried();
    } else {
        const auto& before = SpidyMotionData; // this thread's own
        Vec3 went{};
        if (before.steps && before.dt > 0)
            went = ground_walk::bodySpeed((position - before.position) / before.dt,
                                          (before.requested - before.position) / before.dt, asked);
        ours = walk.step({c.way, c.pace, c.run, c.runs != 0, c.jog, c.sprint}, stance, asked, went, dt, given);
        if (ours) {
            const Vec3 across = stepDelta(given, dt), to{position.x + across.x, target.y, position.z + across.z};
            setTarget(self, &to);
        }
    }
    AcquireSRWLockExclusive(&telemetry);
    auto& d = SpidyMotionWalkData;
    InterlockedIncrement64(&d.sequence);
    d.status = c.enabled ? 3 : 1;
    d.steps += stance != ground_walk::Stance::other;
    d.walked += ours;
    d.state = state;
    d.stance = static_cast<uint32_t>(stance);
    d.ours = ours;
    d.asked = asked;
    d.given = given;
    d.jog = walk.jog();
    d.sprint = walk.sprint();
    d.ground = grounded && !supported && stance != ground_walk::Stance::other;
    d.runs = c.runs;
    d.pace = c.pace;
    d.run = c.run;
    d.keptCrawling = keptCrawling(config.record);
    InterlockedIncrement64(&d.sequence);
    ReleaseSRWLockExclusive(&telemetry);
}
bool readEvent(void* event, int field, void* out, unsigned bytes) {
    const auto caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    Guard guard;
    const bool result = eventRead(event, field, out, bytes);
    if (result && currentAir && caller == config.base + 0xa7b489 && bytes == sizeof(Vec3)) {
        // Only the local airborne event's displacement field. Its native handler
        // derives both velocity and gravity history from this returned value.
        std::memcpy(out, &currentAir->delta, sizeof(Vec3));
        ++currentAir->applied;
    }
    return result;
}
uintptr_t handleAir(void* self, void* event) {
    Guard guard;
    const auto address = reinterpret_cast<uintptr_t>(self);
    const auto table = pointer(address);
    if (!enabled || GetTickCount64() >= deadline || !live() || pointer(address + 8) != config.record ||
        (table != config.base + 0x38c1340 && table != config.base + 0x38c9090))
        return airEvent(self, event);
    const auto c = leased();
    const float dt = timestep(self);
    uint32_t flags{}, collision{};
    const bool drive = config.syncAirVelocity && c.enabled && !currentAir &&
                       read(config.mover + 0x750, &flags, 4) && !(flags & 0x80000000u) &&
                       read(config.mover + 0x144, &collision, 4) && collisionEnabled(collision) &&
                       drivable(dt);
    AirOverride override{stepDelta(c.velocity, dt, commandDistance(c))};
    auto* previous = currentAir;
    if (drive)
        currentAir = &override;
    const auto result = airEvent(self, event);
    currentAir = previous;
    Vec3 velocity{};
    float vertical{}, acceleration{};
    if (read(address + 0x3f8, &velocity, 12) && read(address + 0x3cc, &vertical, 4) &&
        read(address + 0x3a8, &acceleration, 4)) {
        AcquireSRWLockExclusive(&telemetry);
        auto& d = SpidyMotionData;
        InterlockedIncrement64(&d.sequence);
        ++d.airEvents;
        d.airOverrides += override.applied;
        d.airState = table;
        d.airVelocity = velocity;
        d.airVertical = vertical;
        d.airGravity = acceleration;
        d.airDt = dt;
        InterlockedIncrement64(&d.sequence);
        ReleaseSRWLockExclusive(&telemetry);
    }
    return result;
}
uintptr_t applyGravity(void* self) {
    Guard guard;
    const auto result = gravity(self);
    if (current && current->self == self) {
        // 1fbda50 integrates fall speed at +6f0 even while our target replaces
        // its displacement. The solver already includes gravity. Keeping both
        // integrators caused a sudden dive when the movement lease ended.
        const float zero{};
        std::memcpy(static_cast<uint8_t*>(self) + 0x6f0, &zero, sizeof(zero));
        setTarget(self, &current->target);
        ++corrections;
    }
    return result;
}
// A step of another actor's mover: driven when a web holds it.
uintptr_t queryDriven(void* self) {
    const auto mover = reinterpret_cast<uintptr_t>(self);
    unsigned slot = driveSlots;
    Drive c{};
    bool leasedNow{};
    AcquireSRWLockShared(&driveLock);
    for (unsigned i = 0; i < driveSlots; ++i)
        if (drives[i].mover == mover) {
            slot = i;
            c = drives[i];
            leasedNow = c.enabled && GetTickCount64() < driveDeadlines[i];
            break;
        }
    ReleaseSRWLockShared(&driveLock);
    if (slot == driveSlots || !moverLive(mover, c.record))
        return prequery(self);
    Vec3 position{};
    uint32_t flags{}, collision{};
    uint8_t contact{};
    if (!read(pointer(c.record) + 0x30, &position, 12) || !finite(position) ||
        !read(mover + 0x750, &flags, 4) || !read(mover + 0x144, &collision, 4) ||
        !read(mover + 0x6ee, &contact, 1))
        return prequery(self);
    const float dt = timestep(self);
    const bool drive = leasedNow && (collisionEnabled(collision) || (c.options & 1)) &&
                       !(flags & 0x80000000u) && drivable(dt) && !current;
    Override step{self, position};
    Override* previous = current;
    if (drive) {
        const Vec3 delta = stepDelta(c.velocity, dt), keepDirection{};
        request(self, &delta, &keepDirection, 0);
        step.target = position + delta;
        current = &step;
    }
    const auto result = prequery(self);
    current = previous;
    AcquireSRWLockExclusive(&telemetry);
    auto& d = SpidyMotionDriven;
    InterlockedIncrement64(&d.sequence);
    auto& m = d.movers[slot];
    if (m.mover != mover || m.record != c.record)
        m = {mover, c.record};
    m.achievedVelocity = m.steps && m.dt > 0 ? (position - m.position) / m.dt : Vec3{};
    m.position = position;
    m.dt = dt;
    ++m.steps;
    m.controlled += drive;
    m.serial = drive ? c.serial : 0;
    m.grounded = groundedContact(contact);
    m.contact = contact;
    m.moverFlags = flags;
    m.collisionFlags = collision;
    InterlockedIncrement64(&d.sequence);
    ReleaseSRWLockExclusive(&telemetry);
    return result;
}
int classifyContact(void* self) {
    Guard guard;
    if (enabled && GetTickCount64() < deadline && reinterpret_cast<uintptr_t>(self) == config.mover) {
        // Support with or without the drive: on a line the game walks him itself
        // (game_swing's GameWalk), its own legs, the ground still under him.
        const auto c = leased();
        if (c.support) {
            // Returning supported skips this function's probe, and the step
            // then reels the body down to the last real surface stored at
            // +1a0 at 7 m/s (13:33: contact 0 the whole drop, Y from the line
            // ~80 onto the floor ~67, velocity.y == -7 until it met that
            // surface). Plant that surface where he is (+294 copied to +1a0)
            // so the separation the step stores at +6b8 (1fbeef8) is 0, and
            // give it an upward normal at +1b8. Do not write +1ac (unread in
            // the dump; it may be a world point). The step still stores 0 at
            // +6ee itself (1fbeea3).
            const auto mover = reinterpret_cast<uintptr_t>(self);
            float here[3]{};
            if (read(mover + 0x294, here, sizeof(here))) {
                // At the line's height if the swing gave it (version 3): the
                // step then reels the body to it, his feet on the line.
                float height{};
                Vec3 actor{};
                if (supportHeight(c, height) && read(pointer(config.record) + 0x30, &actor, 12) &&
                    finite(actor))
                    here[1] += height - actor.y;
                std::memcpy(reinterpret_cast<void*>(mover + 0x1a0), here, sizeof(here));
                const float up[3] = {0.f, 1.f, 0.f};
                std::memcpy(reinterpret_cast<void*>(mover + 0x1b8), up, sizeof(up));
                auto* valid = reinterpret_cast<uint8_t*>(mover + 0x238);
                if (*valid == 0)
                    *valid = 1;
            }
            InterlockedIncrement64(reinterpret_cast<volatile LONG64*>(&SpidyMotionSupport[1]));
            return 0;
        }
    }
    return classify(self);
}
uintptr_t query(void* self) {
    Guard guard;
    if (!enabled || GetTickCount64() >= deadline)
        return prequery(self);
    if (reinterpret_cast<uintptr_t>(self) != config.mover)
        return queryDriven(self);
    if (!live())
        return prequery(self);
    Vec3 position{};
    uint32_t flags{}, collision{};
    uint8_t contact{};
    if (!read(pointer(config.record) + 0x30, &position, 12) || !finite(position) ||
        !read(config.mover + 0x750, &flags, 4) || !read(config.mover + 0x144, &collision, 4) ||
        !read(config.mover + 0x6ee, &contact, 1))
        return prequery(self);
    const float dt = timestep(self);
    const auto c = leased();
    const bool drive = c.enabled && collisionEnabled(collision) && !(flags & 0x80000000u) && drivable(dt) &&
                       !current;
    Override step{self, position};
    Override* previous = current;
    if (drive) {
        const Vec3 delta = stepDelta(c.velocity, dt, commandDistance(c)), keepDirection{};
        // This verified native function sets start/target and prepares its own bookkeeping.
        request(self, &delta, &keepDirection, 0);
        step.target = position + delta;
        current = &step;
    }
    walkStep(self, position, dt, drive, c.support != 0, collisionEnabled(collision) && !(flags & 0x80000000u),
             groundedContact(contact));
    const auto result = prequery(self);
    current = previous;
    ++playerSteps;
    Vec3 requested{};
    read(config.mover + 0x11c, &requested, 12);
    LARGE_INTEGER qpc{};
    QueryPerformanceCounter(&qpc);
    AcquireSRWLockExclusive(&telemetry);
    auto& d = SpidyMotionData;
    InterlockedIncrement64(&d.sequence);
    // The previous step's collision result is available at the next prequery.
    d.achievedVelocity = !restarted.exchange(false) && d.steps && d.dt > 0 ? (position - d.position) / d.dt : Vec3{};
    d.position = position;
    d.requested = requested;
    d.dt = dt;
    d.moverFlags = flags;
    d.collisionFlags = collision;
    d.grounded = groundedContact(contact);
    d.contact = contact;
    d.qpc = qpc.QuadPart;
    ++d.steps;
    d.controlled += drive;
    d.serial = drive ? c.serial : 0;
    d.gravityCorrections = corrections;
    d.thread = GetCurrentThreadId();
    d.status = drive ? 2 : 1;
    InterlockedIncrement64(&d.sequence);
    ReleaseSRWLockExclusive(&telemetry);
    return result;
}
bool signature(uintptr_t rva, const uint8_t* expected, size_t n) {
    uint8_t bytes[16]{};
    return n <= sizeof(bytes) && read(config.base + rva, bytes, n) && !std::memcmp(bytes, expected, n);
}
DWORD disable() {
    enabled = false;
    DWORD result{};
    // Under one freeze, as they went in; a hook queued but never applied is
    // taken off the queue too.
    for (unsigned i = 0; i < hookCount; ++i)
        MH_QueueDisableHook(hooks[i]);
    if (supportEnabled)
        MH_QueueDisableHook(supportHook);
    supportEnabled = false;
    if (const auto s = MH_ApplyQueued(); s != MH_OK)
        result = 1400 + s;
    const auto until = GetTickCount64() + 2000;
    while (active && GetTickCount64() < until)
        Sleep(1);
    return active ? 1501 : result;
}
} // namespace
extern "C" __declspec(dllexport) DWORD WINAPI SpidyMotionStart(void* input) {
    AcquireSRWLockExclusive(&lifecycle);
    DWORD result{};
    do {
        // Running already: a second start is refused. Stopped, the hooks are
        // still there, disabled, and a start takes them up again.
        if (hookCount && enabled) {
            result = 1000;
            break;
        }
        if (!read(reinterpret_cast<uintptr_t>(input), &config, sizeof(config)) ||
            config.magic != 0x534d5643 || config.version != 2 || config.bytes != sizeof(config) ||
            config.pid != GetCurrentProcessId() ||
            config.base != reinterpret_cast<uint64_t>(GetModuleHandleW(nullptr)) ||
            !GetModuleHandleW(L"Spider-Man.exe") || (config.durationMs && config.durationMs < 1000) ||
            config.durationMs > 30000 || !std::isfinite(config.maxSpeed) || config.maxSpeed <= 0 ||
            config.maxSpeed > maxPlayerSpeed || config.syncAirVelocity > 1 || config.reserved) {
            result = 1001;
            break;
        }
        if (!read(config.mover + 0x14, &handle, 4) || !live()) {
            result = 1002;
            break;
        }
        constexpr uint8_t a[] = {0x40, 0x55, 0x53, 0x48, 0x8d, 0x6c, 0x24, 0xb1,
                                 0x48, 0x81, 0xec, 0x98, 0,    0,    0};
        constexpr uint8_t b[] = {0x40, 0x53, 0x48, 0x81, 0xec, 0x80, 0, 0, 0};
        constexpr uint8_t c[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x30};
        constexpr uint8_t d[] = {0xf3, 0x0f, 0x10, 0x4a, 0x08, 0x0f, 0x16, 0x0a};
        constexpr uint8_t e[] = {0xf2, 0x0f, 0x10, 0x05, 0xe0, 0x91, 0x40, 0x06, 0x66, 0x0f, 0x5a, 0xc0};
        constexpr uint8_t f[] = {0x40, 0x55, 0x53, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x60};
        constexpr uint8_t g[] = {0x48, 0x83, 0xec, 0x28, 0x48, 0x63, 0xc2, 0x4d, 0x8b, 0xd0};
        if (!signature(0x1fbe360, a, sizeof(a)) || !signature(0x1fbda50, b, sizeof(b)) ||
            !signature(0x1fc2e10, c, sizeof(c)) || !signature(0x1fb88d0, d, sizeof(d)) ||
            !signature(0x16769f0, e, sizeof(e)) || !signature(0xa7b3a0, f, sizeof(f)) ||
            !signature(0x1f9db60, g, sizeof(g))) {
            result = 1003;
            break;
        }
        const unsigned wanted = config.syncAirVelocity ? 4u : 2u;
        if (hookCount && hookCount != wanted) {
            result = 1000;
            break;
        }
        auto s = MH_OK;
        if (!hookCount) {
            s = MH_Initialize();
            if (s != MH_OK) {
                result = 1100 + s;
                break;
            }
            const uintptr_t rvas[] = {0x1fbe360, 0x1fbda50, 0xa7b3a0, 0x1f9db60};
            void* detours[] = {reinterpret_cast<void*>(query), reinterpret_cast<void*>(applyGravity),
                               reinterpret_cast<void*>(handleAir), reinterpret_cast<void*>(readEvent)};
            void** originals[] = {reinterpret_cast<void**>(&prequery), reinterpret_cast<void**>(&gravity),
                                  reinterpret_cast<void**>(&airEvent), reinterpret_cast<void**>(&eventRead)};
            for (unsigned i = 0; i < wanted; ++i) {
                hooks[i] = reinterpret_cast<void*>(config.base + rvas[i]);
                s = MH_CreateHook(hooks[i], detours[i], originals[i]);
                if (s != MH_OK) {
                    result = 1200 + s;
                    break;
                }
                ++hookCount;
            }
            if (result)
                break;
        }
        // The support's hook: only on this build's classification (its entry,
        // and the player's mover's vtable pointing at it); without it the rest
        // runs as before. Made and enabled at the first command asking for
        // support (requestSupport), not here.
        {
            constexpr uint8_t k[] = {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x08, 0x57,
                                     0x48, 0x81, 0xec, 0xd0, 0,    0,    0};
            uintptr_t table{}, slot{};
            supportFound = signature(0x1fbd460, k, sizeof(k)) && read(config.mover, &table, 8) &&
                           read(table + 0x90, &slot, 8) && slot == config.base + 0x1fbd460;
            supportTried = false;
        }
        // QUICK WALK reads the hero's state by its type, whose name says it is
        // this build's: "HeroStateBase" at +0x60 of the type.
        {
            char name[14]{};
            statesKnown = read(pointer(config.base + 0x6ddcf70 + 0x60), name, sizeof(name)) &&
                          !std::memcmp(name, "HeroStateBase", sizeof(name));
            AcquireSRWLockExclusive(&control);
            walkCommand = {};
            walkDeadline = 0;
            ReleaseSRWLockExclusive(&control);
            walkReset = true;
            SpidyMotionWalkData.status = statesKnown;
        }
        request = reinterpret_cast<Request>(config.base + 0x1fc2e10);
        setTarget = reinterpret_cast<SetTarget>(config.base + 0x1fb88d0);
        timestep = reinterpret_cast<Timestep>(config.base + 0x16769f0);
        deadline = config.durationMs ? GetTickCount64() + config.durationMs : UINT64_MAX;
        enabled = true;
        // Under one freeze of the game's threads (stereo_probe.cpp says why).
        for (unsigned i = 0; i < hookCount && s == MH_OK; ++i)
            s = MH_QueueEnableHook(hooks[i]);
        if (s == MH_OK)
            s = MH_ApplyQueued();
        SpidyMotionSupport[0] = 0;
        if (s != MH_OK)
            result = 1300 + s;
    } while (false);
    if (result && hookCount)
        disable();
    ReleaseSRWLockExclusive(&lifecycle);
    return result;
}
// Follows the local player to another actor's mover (a loaded save, a
// respawn, a character switch); zeros detach until there is one again. Only
// record and mover of the Config are used.
extern "C" __declspec(dllexport) DWORD WINAPI SpidyMotionRetarget(void* input) {
    Config next{};
    if (!read(reinterpret_cast<uintptr_t>(input), &next, sizeof(next)) || next.magic != 0x534d5643 ||
        next.version != 2 || next.bytes != sizeof(next) || next.pid != GetCurrentProcessId() ||
        next.base != config.base || !next.mover != !next.record)
        return 1001;
    AcquireSRWLockExclusive(&lifecycle);
    DWORD result{};
    uint32_t nextHandle{};
    if (!hookCount) {
        result = 1004;
    } else if (next.mover && !read(next.mover + 0x14, &nextHandle, 4)) {
        result = 1002;
    } else {
        // Hooks match their mover first: with none, every step runs stock while
        // record and handle change, and a step never sees half of each player.
        InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&config.mover), 0);
        AcquireSRWLockExclusive(&control);
        command.enabled = 0;
        walkDeadline = 0;
        ReleaseSRWLockExclusive(&control);
        walkReset = true;
        config.record = next.record;
        handle = nextHandle;
        restarted = true;
        InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&config.mover), static_cast<LONG64>(next.mover));
        if (next.mover && !live()) {
            InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&config.mover), 0);
            result = 1002;
        }
    }
    ReleaseSRWLockExclusive(&lifecycle);
    return result;
}
// The support's hook, at the first command asking for it (a web line under the
// player): made once, enabled until the stop, tried once a start - its failure
// leaves the support unanswered and nothing else. Never waits: with a start or
// a stop under way the next command asks again.
static void requestSupport() {
    if (!TryAcquireSRWLockExclusive(&lifecycle))
        return;
    if (enabled && supportFound && !supportTried) {
        supportTried = true;
        if (!supportCreated) {
            supportHook = reinterpret_cast<void*>(config.base + 0x1fbd460);
            supportCreated = MH_CreateHook(supportHook, reinterpret_cast<void*>(classifyContact),
                                           reinterpret_cast<void**>(&classify)) == MH_OK;
        }
        supportEnabled = supportCreated && MH_EnableHook(supportHook) == MH_OK;
        SpidyMotionSupport[0] = supportEnabled ? 1u : 0u;
    }
    ReleaseSRWLockExclusive(&lifecycle);
}
extern "C" __declspec(dllexport) DWORD WINAPI SpidyMotionSubmit(void* input) {
    Command c{};
    if (!read(reinterpret_cast<uintptr_t>(input), &c, sizeof(c)) || c.magic != 0x534d564d ||
        !validCommandVersion(c) || c.bytes != sizeof(c) || !c.serial || c.enabled > 1 || c.leaseMs > 250 ||
        (c.enabled && !c.leaseMs) || !finite(c.velocity) || length(c.velocity) > config.maxSpeed ||
        c.support > 1)
        return 2001;
    if (c.support && !supportTried)
        requestSupport();
    AcquireSRWLockExclusive(&control);
    DWORD result{};
    if (!enabled || GetTickCount64() >= deadline)
        result = 2002;
    else if (c.serial <= command.serial)
        result = 2003;
    else {
        command = c;
        commandDeadline = GetTickCount64() + c.leaseMs;
        commandStep = playerSteps;
    }
    ReleaseSRWLockExclusive(&control);
    return result;
}
// QUICK WALK: how the player walks from here on, until the lease runs out or
// another command comes (enabled 0: the game walks him).
extern "C" __declspec(dllexport) DWORD WINAPI SpidyMotionWalk(void* input) {
    WalkCommand c{};
    if (!read(reinterpret_cast<uintptr_t>(input), &c, sizeof(c)) || c.magic != 0x534d5657 || c.version != 1 ||
        c.bytes != sizeof(c) || !c.serial || c.enabled > 1 || c.leaseMs > 250 || (c.enabled && !c.leaseMs) ||
        !finite(c.way) || length(c.way) > 1.01f || !(c.pace >= 0 && c.pace <= 1) ||
        !(c.run >= 0 && c.run <= 1) || c.runs > 1 || !(c.jog >= 0 && c.jog <= 20) ||
        !(c.sprint >= 0 && c.sprint <= 20) || c.reserved)
        return 2001;
    if (!statesKnown)
        return 2006;
    AcquireSRWLockExclusive(&control);
    DWORD result{};
    if (!enabled || GetTickCount64() >= deadline)
        result = 2002;
    else if (c.serial <= walkCommand.serial)
        result = 2003;
    else {
        walkCommand = c;
        walkDeadline = GetTickCount64() + c.leaseMs;
    }
    ReleaseSRWLockExclusive(&control);
    return result;
}
extern "C" __declspec(dllexport) DWORD WINAPI SpidyMotionWalkSample(void* out) {
    AcquireSRWLockShared(&telemetry);
    WalkData sample = SpidyMotionWalkData;
    ReleaseSRWLockShared(&telemetry);
    __try {
        if (reinterpret_cast<uintptr_t>(out) < 0x10000)
            return 2201;
        std::memcpy(out, &sample, sizeof(sample));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 2201;
    }
    return 0;
}
// Drives another actor's mover (a bot on a web), or lets it go (enabled 0).
// A mover takes a free slot on its first command, and keeps it with its step
// telemetry, driven or not, until another mover needs a slot.
extern "C" __declspec(dllexport) DWORD WINAPI SpidyMotionDrive(void* input) {
    Drive c{};
    if (!read(reinterpret_cast<uintptr_t>(input), &c, sizeof(c)) || c.magic != 0x534d5652 || c.version != 1 ||
        c.bytes != sizeof(c) || !c.serial || c.enabled > 1 || !c.mover || !c.record || c.leaseMs > 250 ||
        (c.enabled && !c.leaseMs) || !finite(c.velocity) || length(c.velocity) > 65 || c.options > 1 ||
        c.reserved2)
        return 2001;
    if (!enabled || GetTickCount64() >= deadline)
        return 2002;
    if (c.mover == config.mover)
        return 2005; // the player's own mover takes SpidyMotionSubmit
    AcquireSRWLockExclusive(&driveLock);
    DWORD result{};
    unsigned slot = driveSlots, free = driveSlots;
    const auto now = GetTickCount64();
    for (unsigned i = 0; i < driveSlots; ++i) {
        if (drives[i].mover == c.mover)
            slot = i;
        else if (free == driveSlots && (!drives[i].enabled || now >= driveDeadlines[i]))
            free = i;
    }
    if (slot == driveSlots)
        slot = free;
    if (slot == driveSlots)
        result = 2004;
    else if (c.serial <= drives[slot].serial && drives[slot].mover == c.mover)
        result = 2003;
    else {
        // Let go (enabled 0), a mover keeps its slot and its telemetry until
        // another mover needs the slot.
        drives[slot] = c;
        driveDeadlines[slot] = now + c.leaseMs;
    }
    ReleaseSRWLockExclusive(&driveLock);
    return result;
}
extern "C" __declspec(dllexport) DWORD WINAPI SpidyMotionDrivenSample(void* out) {
    AcquireSRWLockShared(&telemetry);
    DrivenData sample = SpidyMotionDriven;
    ReleaseSRWLockShared(&telemetry);
    __try {
        if (reinterpret_cast<uintptr_t>(out) < 0x10000)
            return 2201;
        std::memcpy(out, &sample, sizeof(sample));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 2201;
    }
    return 0;
}
extern "C" __declspec(dllexport) DWORD WINAPI SpidyMotionStop(void*) {
    AcquireSRWLockExclusive(&lifecycle);
    const auto result = disable();
    AcquireSRWLockExclusive(&telemetry);
    auto& d = SpidyMotionData;
    InterlockedIncrement64(&d.sequence);
    d.status = 3;
    d.error = result;
    InterlockedIncrement64(&d.sequence);
    ReleaseSRWLockExclusive(&telemetry);
    ReleaseSRWLockExclusive(&lifecycle);
    return result;
}
namespace {
bool copySample(void* out, const Data& sample) {
    __try {
        if (reinterpret_cast<uintptr_t>(out) < 0x10000)
            return false;
        std::memcpy(out, &sample, sizeof(sample));
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
} // namespace
extern "C" __declspec(dllexport) DWORD WINAPI SpidyMotionSample(void* out) {
    AcquireSRWLockShared(&telemetry);
    Data sample = SpidyMotionData;
    ReleaseSRWLockShared(&telemetry);
    if (!enabled || GetTickCount64() >= deadline)
        sample.status = 0;
    return copySample(out, sample) ? 0 : 2201;
}
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH)
        DisableThreadLibraryCalls(instance);
    return TRUE;
}
