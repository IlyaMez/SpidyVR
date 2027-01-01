// Frees props the web holds and moves them, and flings bots, inside
// hknpWorld::preCollide on the main thread (see native_bodies.hpp).
#include "spidy/native_bodies.hpp"
#include "spidy/game_time.hpp"
#include <MinHook.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <intrin.h>
#include <windows.h>
using namespace spidy;
using namespace spidy::native_bodies;
extern "C" {
__declspec(dllexport) StateLog SpidyStateLog;
}
namespace {
using PreCollide = void (*)(void*, const void*);
using SetFreebody = void (*)(void*);
using SetMode = void (*)(void*, uint32_t, uint16_t, int);
using Rebuild = void (*)(void*, void*);
using RebuildAsset = void (*)(void*, void*, uintptr_t);
using ModelOverride = uintptr_t (*)(void*);
using SetVelocity = void (*)(void*, uint32_t, const float*, int);
using SetProperties = void (*)(void*, uint32_t, uint16_t);
using SetFilter = void (*)(void*, uint32_t, uint32_t, int);
using SetMatrix = void (*)(void*, const float*, void*);
using AttachBodies = void (*)(void*, uint32_t, const uint32_t*, int, int);
using RequestState = bool (*)(void*, void*, void*);
using MakeParams = void* (*)(void*);
using StateType = void* (*)();
constexpr uintptr_t preCollideRva = 0x2e54300, setFreebodyRva = 0x1810530, setModeRva = 0x1835780,
                    rebuildRva = 0x1830930, rebuildAssetRva = 0x1834b70, modelOverrideRva = 0x1776050,
                    setVelocityRva = 0x2e48b80, setSpinRva = 0x2e48830, setPositionRva = 0x2e49cb0,
                    setPropertiesRva = 0x2e49630, setFilterRva = 0x2e489f0, setMatrixRva = 0x191c0e0,
                    requestStateRva = 0x20e51c0, flungParamsRva = 0x556040, flungTypeRva = 0x300440,
                    attachRva = 0x2e4f970;
constexpr uintptr_t worldGlobal = 0x78939e8, physicsGlobal = 0x609a570, recordTable = 0x1ea98,
                    physicsComponent = 0x3d0a460, actorTable = 0x7a436e8, actorCount = 0x7a43704,
                    registryTable = 0x7a44320, registryCount = 0x7a44340, stateMachine = 0x4f843d0,
                    flungState = 0x3832fd8, flungDriver = 0x386c448;
// The game's stick (native_bodies::stick): its state type, a static the game
// makes, and that type's vtable, as November 2's state log saw them.
constexpr uintptr_t wallStuckType = 0x6c6dc90, wallStuckTypeClass = 0x3833948;
// The DamageSystem, its direct request (target, hit direction, point,
// normal), the request it hands out when its pool is full, and the actor
// table actor handles index.
constexpr uintptr_t damageSystem = 0x62a4ec0, directDamageRva = 0x1eb6d60, spareRequest = 0x123868,
                    actorRecords = 0x7a44380, actorRecordCount = 0x7a4439c;
using DirectDamage = uint8_t* (*)(void*, const uint32_t*, const Vec3*, const Vec3*, const Vec3*);
// A status entry in a request's StatusData (request, amount, type, duration,
// action count; -1 leaves the count unset), as the game's shot damage adds one.
constexpr uintptr_t addStatusRva = 0x1ed20e0;
using AddStatus = void (*)(void*, float, int32_t, float, float);
// A record's component of a type, as the game looks one up: in the record's
// table at +0x80 when it has one (its size at +0x88), else in its list at
// +0x58. BotAttackResponseManager's type, and the name its type holds at
// +0x60.
constexpr uintptr_t findInTableRva = 0x16799a0, findInListRva = 0x167ab40, attackResponses = 0x6c74b40,
                    attackResponsesName = 0x3836df0;
using FindComponent = uintptr_t (*)(void*, const void*);
// A bot's weapon (native_bodies::disarm): the game's drop, the class of the
// helper it is a method of, the types of the components it needs - the
// weapon's own, the two managers that hold weapons (it asks the one for the
// weapon's kind without looking whether the bot has it) - and of the two the
// weapon has once it is loose.
constexpr uintptr_t dropWeaponRva = 0x5bb3d0, weaponDropHelper = 0x3870f18, botWeapon = 0x6cb8df0,
                    gunManager = 0x6cfffa0, meleeManager = 0x6cb8ff0, droppedWeapon = 0x6d00090,
                    physicsType = 0x7813150;
using DropWeapon = void (*)(void*, const Vec3*, bool);
// The mode the game's own throws use, and that of a loose body it puts back in
// its place (a checkpoint, a challenge tried again).
constexpr uint16_t debris = 3, putBack = 0;
// The mode of the game's debris that meets nothing. A body's mode is also the
// type in its collision filter (+0x6c, bits 12 to 15), and the table at the
// filter's +0x30 says which types meet: debris meets what is fixed.
constexpr uint32_t meetsNothing = 4;
constexpr int activate = 0;    // hknpActivationMode::ACTIVATE
constexpr int rebuildMass = 0; // hknpWorld::attachBodies: the joined motion's mass is made anew
constexpr unsigned maxSystemBodies = 16;
// How far a prop only just freed is lifted off its floor (liftOff), and the
// most of what it has sunk since that is given back with it.
constexpr float offFloor = .08f, mostSunk = .3f;
// A freed prop stays watched this long after the web last moved it.
constexpr uint64_t followMs = 30000;
// A prop let go of is kept in real time until it has lain still this long
// (slower than restSpeed, turning slower than restSpin), or the game puts
// it to sleep, or it has flown for maxFlight.
constexpr float restSeconds = .3f, restSpeed = .3f, restSpin = 1, maxFlight = 20;
// No body Spidy moves goes faster than this.
constexpr float maxSpeed = 45;
// Havok's own motion properties for a body that moves (hknpMotionPropertiesId's
// preset): the world's gravity, no damping, 200 m/s at most.
constexpr uint16_t ordinaryMotion = 1;
PreCollide original{};
void* hook{};
bool hooked{};
uintptr_t base{};
std::atomic<bool> enabled{};
std::atomic<unsigned> active{};
SRWLOCK lifecycle = SRWLOCK_INIT, lock = SRWLOCK_INIT;
// The web on an actor: a Rope or Follow command while its lease lasts, and a
// Launch to apply once.
struct Slot {
    uint64_t actor{}, component{};
    TargetCommand control{}, launch{};
    uint64_t deadline{};
    bool controlling{}, launching{};
};
Slot table[slots];
// A bot whose flight to steer at the next step, or to fling when `request`.
struct Fling {
    uint64_t machine{}, record{};
    Vec3 velocity{};
    bool pending{}, request{};
};
Fling flings[slots];
// Sticks asked for the next step (native_bodies::stick).
struct Stick {
    uint64_t machine{}, record{};
    uint32_t surface{}, pose{};
    Vec3 point{}, normal{}, along{};
    bool pending{};
};
Stick sticks[slots];
StickCounters stickTotals;
// The state log's lock (native_bodies::StateLog).
SRWLOCK stateLock = SRWLOCK_INIT;
// Damage to issue at the next step, in order, with its ticket.
struct PendingDamage {
    Damage damage{};
    uint64_t ticket{};
};
constexpr unsigned damageSlots = 16;
PendingDamage pendingDamage[damageSlots];
unsigned pendingDamages{};
uint64_t nextTicket{}, issuedTicket{};
// Weapons asked out of their holders' hands: `result` as disarmed() gives it.
struct Disarm {
    uint64_t ticket{}, record{}, helper{};
    Vec3 velocity{};
    int result{};
    Weapon weapon{};
};
Disarm disarms[4];
uint64_t nextDisarm{};
// The game's drop, and Havok's joining of bodies, are the code this build
// knows (start()).
bool dropKnown{}, attachKnown{};
// A prop the web freed: its root body as the latest step found it.
struct Followed {
    uint64_t actor{}, component{}, until{};
    bool freed{};
    uint64_t step{};       // the snapshot's physics step, 0 before any
    Vec3 centre{};         // before that step
    Vec3 measured{};       // velocity in the world's time before that step
    Vec3 next{};           // velocity in the world's time through that step, contacts aside
    Vec3 gravity{};        // its motion's gravity, metres per second squared
    float dt{}, real{};    // the step's physics length and the world's time in it
    bool dynamic{}, driven{};
    // Spidy keeps it in the world's time: the web moves it, or it flies free
    // after the web, until it rests. Seconds flying free, and lying still.
    bool owned{};
    float flying{}, resting{};
    // Freed by Spidy and not yet lifted off the floor it stood on (liftOff),
    // and how high its primary body stood on it.
    bool standing{};
    float height{};
    // A bit for each of its bodies that goes through everything (pass), and the
    // type each had before.
    uint32_t passed{};
    uint8_t types[maxSystemBodies]{};
    // Steps the rebuilt prop has rested since the game started moving its
    // instance after its body. The game takes the offset between the two
    // once, at its first sync: moved before then, the prop was drawn 5 m
    // from where its body was held.
    uint32_t settled{};
    // The body its others are joined to (join).
    uint32_t joined{};
};
Followed followed[16];
// The prop's place among them, a new one where it has none (lock held).
Followed& followedOf(uint64_t actor, uint64_t component, uint64_t now) {
    Followed* f{};
    for (auto& candidate : followed)
        if (candidate.actor == actor)
            f = &candidate;
    for (auto& candidate : followed)
        if (!f && !candidate.actor)
            f = &candidate;
    if (!f) { // the longest unmoved gives way
        f = &followed[0];
        for (auto& candidate : followed)
            if (candidate.until < f->until)
                f = &candidate;
        *f = {};
    }
    if (!f->actor)
        *f = {actor, component};
    f->until = now + followMs;
    return *f;
}
Counters totals{};
// Real time per physics step, smoothed over a few steps; the world's time in
// it (real time at the game's time scale: its own slow motions, and Spidy's);
// and physics time per second of the world's (the physics step over it), for
// this step and the one before: a body Spidy moved in that one has its
// velocity in that step's time.
float realStep{}, worldStep{}, scale = 1, previousScale = 1;
LARGE_INTEGER lastStep{}, frequency{};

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
bool write(uintptr_t p, const void* data, size_t n) {
    __try {
        if (p < 0x10000)
            return false;
        std::memcpy(reinterpret_cast<void*>(p), data, n);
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
// The game's time per real second: the double its clock multiplies each
// frame's real time by (game_time.hpp). 1 at normal speed, less while the
// game or Spidy slows it; 1 if it cannot be read.
float worldTime() {
    double clock{};
    if (!read(base + game_time::clockScaleRva, &clock, sizeof(clock)) || !std::isfinite(clock) || clock <= 0)
        return 1;
    return static_cast<float>(std::clamp(clock, .01, 4.));
}
template <class T> T value(uintptr_t p) {
    T v{};
    read(p, &v, sizeof(v));
    return v;
}
// The actor still holds its handle, and the handle still names it.
bool liveActor(uintptr_t actor, uint32_t& handle) {
    handle = value<uint32_t>(actor + 0x64);
    const uint32_t index = handle & 0xffffff;
    const auto entries = pointer(base + actorTable);
    const auto count = value<int32_t>(base + actorCount);
    return actor && (handle >> 24) && entries && count > 0 && index < static_cast<uint32_t>(count) &&
           pointer(entries + index * 16ull) == actor &&
           value<uint8_t>(entries + index * 16ull + 8) == handle >> 24 && !value<uint8_t>(actor + 0x5f);
}
// An actor record's handle, if the record is still the live one its index
// names in the actor table; 0 otherwise.
uint32_t actorHandle(uintptr_t record) {
    const auto index = value<uint32_t>(record + 0xc) & 0xfffff;
    const auto generation = value<uint16_t>(record + 0x10) & 0x7ff;
    const auto records = pointer(base + actorRecords);
    const auto count = value<uint32_t>(base + actorRecordCount);
    if (!record || !generation || !records || index >= count || records + index * 0xc0ull != record)
        return 0;
    return static_cast<uint32_t>(generation) << 20 | index;
}
// The component a handle names in the registry, as the game resolves one
// (16798f0); 0 when it names none now.
uintptr_t resolved(uint32_t handle) {
    const auto entries = pointer(base + registryTable);
    const auto count = value<int32_t>(base + registryCount);
    const uint32_t index = handle & 0xfffff;
    return (handle >> 20) && entries && count > 0 && index < static_cast<uint32_t>(count) &&
                   value<uint32_t>(entries + index * 16ull + 8) == handle >> 20
               ? pointer(entries + index * 16ull)
               : 0;
}
// The actor record a handle names, as the game resolves one (15a0560); 0 when
// it names none now.
uintptr_t recordOf(uint32_t handle) {
    const auto records = pointer(base + actorRecords);
    const auto record = records + (handle & 0xfffff) * 0xc0ull;
    const uint32_t generation = handle >> 20 & 0x7ff;
    return generation && records && (handle & 0xfffff) < value<uint32_t>(base + actorRecordCount) &&
                   value<uint16_t>(record + 0x10) == generation
               ? record
               : 0;
}
uintptr_t componentOf(uintptr_t record, uintptr_t type) {
    const bool hashed = value<uint16_t>(record + 0x88) != 0;
    __try {
        return reinterpret_cast<FindComponent>(base + (hashed ? findInTableRva : findInListRva))(
            reinterpret_cast<void*>(record + (hashed ? 0x80 : 0x58)), reinterpret_cast<void*>(base + type));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
// Whether a blow to this victim may say whom it comes from. A bot's
// BotAttackResponseManager, one of the damage modifiers the DamageSystem
// runs a request through (313420), asks the bot's AwarenessDB how aware he
// is of the damager, through the handle it took at +0xa4 when the bot was
// set up (313150), and uses what that resolves to unchecked (314c70, the
// read at 314d3e). A bot can be without one: on October 11 a web yanked a
// thug in the first second of the first mission's first fight, and the game
// crashed there. With no damager that function leaves before the lookup.
bool namesDamager(uintptr_t victim) {
    const auto responses = componentOf(victim, attackResponses);
    return !responses || resolved(value<uint32_t>(responses + 0xa4));
}
// One direct damage request, filled with the fields asked for. unnamed: it
// went out without the damager asked for (namesDamager).
bool damageNow(const Damage& d, bool& unnamed) {
    const uint32_t victim = actorHandle(d.victim);
    const Vec3 direction = normalized(d.direction), normal = normalized(d.normal);
    if (!victim || !finite(d.point) || length(direction) < .5f || !std::isfinite(d.amount))
        return false;
    const uint32_t damager = d.damager ? actorHandle(d.damager) : 0;
    unnamed = damager && !namesDamager(d.victim);
    const auto system = reinterpret_cast<void*>(base + damageSystem);
    uint8_t* request{};
    __try {
        request = reinterpret_cast<DirectDamage>(base + directDamageRva)(
            system, &victim, &direction, &d.point, length(normal) > .5f ? &normal : &direction);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    if (!request || reinterpret_cast<uintptr_t>(request) == base + damageSystem + spareRequest)
        return false; // the pool was full: the system handed out its spare
    uint64_t fields{};
    const auto set = [&](uint32_t offset, const void* v, int bit) {
        std::memcpy(request + offset, v, 4);
        fields |= 1ull << bit;
    };
    if (damager && !unnamed)
        set(0x138, &damager, 8);
    set(0x13c, &d.type, 9);
    set(0x144, &d.amount, 11);
    if (d.knockback >= 0)
        set(0x150, &d.knockback, 14);
    if (d.knockbackAmount >= 0)
        set(0x154, &d.knockbackAmount, 15);
    if (d.impulse >= 0)
        set(0x190, &d.impulse, 23);
    if (d.hash)
        set(0x19c, &d.hash, 26);
    *reinterpret_cast<uint64_t*>(request + 8) |= fields;
    *reinterpret_cast<uint64_t*>(request + 0x18) |= fields;
    if (d.statusType >= 0 && d.statusAmount > 0 && std::isfinite(d.statusAmount) && std::isfinite(d.statusDuration)) {
        __try {
            reinterpret_cast<AddStatus>(base + addStatusRva)(request, d.statusAmount, d.statusType,
                                                             d.statusDuration, -1.f);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            // The request goes out without its status.
        }
    }
    return true;
}
// A registered component of this vtable whose record is `record`.
bool registered(uintptr_t component, uintptr_t vtable, uintptr_t record) {
    return component && resolved(value<uint32_t>(component + 0x14)) == component &&
           pointer(component) == base + vtable && pointer(component + 8) == record;
}
// Takes his weapon out of a bot's hands (native_bodies::disarm).
bool disarmNow(const Disarm& d, Weapon& out) {
    // Dropped already, or one he never drops.
    if (!actorHandle(d.record) || !registered(d.helper, weaponDropHelper, d.record) ||
        value<uint8_t>(d.helper + 0x4d) || value<uint8_t>(d.helper + 0x4f))
        return false;
    const auto weapon = recordOf(value<uint32_t>(d.helper + 0x48));
    const auto held = weapon ? componentOf(weapon, botWeapon) : 0;
    // The weapon's config: its kind (1 to 7 and 12 are guns, 4b5900).
    const auto config = held ? pointer(pointer(held + 0x40) + 0x10) : 0;
    if (!config)
        return false;
    const auto kind = value<uint32_t>(config + 0x2e8);
    const bool gun = (kind >= 1 && kind <= 7) || kind == 12;
    if (!componentOf(d.record, gun ? gunManager : meleeManager))
        return false;
    // Real velocity to physics time, as everything here.
    const Vec3 velocity = limited(d.velocity, maxSpeed) / scale;
    // The bot's arms are told of it at once, not a quarter of a second later,
    // as when the game's own blasts disarm him.
    const uint8_t now = 1;
    write(d.helper + 0x61, &now, 1);
    __try {
        reinterpret_cast<DropWeapon>(base + dropWeaponRva)(reinterpret_cast<void*>(d.helper), &velocity,
                                                           false);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    out.record = weapon;
    out.actor = pointer(weapon);
    out.component = componentOf(weapon, droppedWeapon);
    out.vtable = pointer(out.component);
    out.handle = value<uint32_t>(out.component + 0x14);
    out.physics = componentOf(weapon, physicsType);
    return out.actor && out.component && out.physics && resolved(out.handle) == out.component;
}
// The actor's PhysicsComponent, still registered on it.
bool liveComponent(uintptr_t component, uintptr_t actor) {
    const auto record = pointer(component + 8);
    return record && pointer(record) == actor && registered(component, physicsComponent, record);
}
struct Body {
    uint32_t id{}, motion{}, flags{};
    uint64_t user{};
    bool valid{};
};
Body body(uintptr_t world, uint32_t id) {
    Body b{id};
    const auto bodies = pointer(world + 0x28);
    const auto capacity = value<uint32_t>(world + 0x30);
    const auto at = bodies + static_cast<uintptr_t>(id & 0xffffff) * 0xc0;
    uint8_t raw[0x60]{};
    if (!bodies || (id & 0xffffff) >= capacity || capacity > 0x1000000 || !read(at + 0x40, raw, sizeof(raw)))
        return b;
    std::memcpy(&b.motion, raw, 4);
    std::memcpy(&b.flags, raw + 4, 4);
    std::memcpy(&b.user, raw + 0x58, 8);
    uint32_t own{}, broadPhase{};
    std::memcpy(&own, raw + 0x30, 4);
    std::memcpy(&broadPhase, raw + 0x38, 4);
    b.valid = own == id && (b.flags & 3) && broadPhase != 0xffffffff;
    return b;
}
// Simulated: a motion of its own, neither static nor keyframed.
bool dynamic(const Body& b) {
    return b.valid && (b.flags & 7) == 2 && b.motion;
}
// The gravity a step gives this motion: the world's, times its motion
// properties' gravity factor (hknpMotionProperties +8).
Vec3 gravityOf(uintptr_t world, uintptr_t motion) {
    Vec3 g{};
    read(world + 0xa00, &g, sizeof(g));
    const auto properties = value<uint16_t>(motion + 0x38);
    const auto entries = pointer(pointer(world + 0xa20) + 0x30);
    float factor = 1;
    if (entries && properties != 0xffff)
        read(entries + properties * 0x70ull + 8, &factor, sizeof(factor));
    return std::isfinite(factor) && finite(g) ? g * factor : Vec3{};
}
// The fastest a step leaves a motion with these properties, in physics time
// (hknpMotionProperties +0x10).
float topSpeed(uintptr_t world, uint16_t properties) {
    const auto entries = pointer(pointer(world + 0xa20) + 0x30);
    float top = maxSpeed * 20;
    if (entries && properties != 0xffff)
        read(entries + properties * 0x70ull + 0x10, &top, sizeof(top));
    return top;
}
// A motion's angular velocity about world axes: it keeps it about its body's
// axes (+0x50), turned by its orientation (+0x10, x y z w), as
// setBodyAngularVelocity (2e48830) reads and writes it.
Vec3 spinOf(uintptr_t motion) {
    Quat orientation{};
    Vec3 local{};
    if (!read(motion + 0x10, &orientation, sizeof(orientation)) || !read(motion + 0x50, &local, sizeof(local)))
        return {};
    const Vec3 spin = orientation.rotate(local);
    return finite(spin) ? spin : Vec3{};
}
uintptr_t records() {
    return pointer(base + physicsGlobal) + recordTable;
}
// The game's PostStep moves the instance only of an actor with a keyframe
// record: the s16 at +0x5e of its physics record (indexed by bytes 4-5 of a
// body's userData), -1 for none.
bool keyframed(const Body& b) {
    const auto index = static_cast<int16_t>(b.user >> 32);
    const auto entries = pointer(records() + 0x28);
    return index >= 0 && entries && value<int16_t>(entries + index * 0x130ull + 0x5e) >= 0;
}
// The body the game draws the actor from: its keyframe record's root (+0x9c,
// an index into the physics system's bodies; records at [M + 0x23468], 0xa0
// each). A prop's bodies are not joined: they knock into each other and drift
// apart, and the primary one was drawn 1.4 m from where the web held it.
// The actor's keyframe record (pool entry), or 0 for none.
uintptr_t keyframeRecord(const Body& primary) {
    const auto index = static_cast<int16_t>(primary.user >> 32);
    const auto entries = pointer(records() + 0x28);
    const auto kf = index >= 0 && entries ? value<int16_t>(entries + index * 0x130ull + 0x5e) : int16_t{-1};
    const auto pool = pointer(pointer(base + physicsGlobal) + 0x23468);
    return kf >= 0 && pool ? pool + kf * 0xa0ull : 0;
}
Body rootBody(uintptr_t world, uintptr_t actor, const Body& primary) {
    const auto record = keyframeRecord(primary);
    const auto system = pointer(actor + 0xe0);
    const auto count = value<uint32_t>(system + 0x30);
    if (!record || !system)
        return primary;
    // The game reads the root as an s16 (182bd60).
    const auto root = value<int16_t>(record + 0x9c);
    if (root < 0 || static_cast<uint32_t>(root) >= count || count > maxSystemBodies)
        return primary;
    const auto b = body(world, value<uint32_t>(pointer(system + 0x28) + root * 4ull));
    return b.valid ? b : primary;
}
// As the game's own throw: free, then debris: record changes the next flush
// applies, before the next step. A static prop is then built again in that
// mode, which gives it the keyframe record its instance follows by. One that
// has its record (`follows`: the throwables inside buildings, which wait as
// bodies their actors move) must not be: the flush drops that record before it
// builds, and with it takes the mode back to that of a body its actor moves.
// Until December 31 every throwable in the first mission's building stayed
// where it was, whatever pulled at it.
void freeProp(Followed& f, uint32_t handle, bool follows) {
    const auto physics = reinterpret_cast<void*>(records());
    reinterpret_cast<SetFreebody>(base + setFreebodyRva)(reinterpret_cast<void*>(f.component));
    reinterpret_cast<SetMode>(base + setModeRva)(physics, handle, debris, -1);
    f.freed = true;
    ++totals.frees;
    if (follows)
        return;
    const auto actor = reinterpret_cast<void*>(f.actor);
    if (value<int16_t>(f.actor + 0xb6) < 0)
        reinterpret_cast<Rebuild>(base + rebuildRva)(physics, actor);
    else
        reinterpret_cast<RebuildAsset>(base + rebuildAssetRva)(
            physics, actor, reinterpret_cast<ModelOverride>(base + modelOverrideRva)(actor));
    ++totals.rebuilds;
}
// Makes the bodies of a prop one. The city's trash cans are two: the can and
// the ring round its top, each free to go its own way, and the game draws the
// whole of it from the ring. Let go of, a can went into the street up to its
// ring, the only part of it the street held, while its other body flew off
// unseen and lay about for things to bump into (January 1). Joined
// (hknpWorld::attachBodies), they share one motion, with the mass and the
// centre of both; and the game takes them out of the world as it does any.
void join(uintptr_t world, uintptr_t actor, const Body& drawn) {
    const auto system = pointer(actor + 0xe0);
    const auto count = value<uint32_t>(system + 0x30);
    uint32_t ids[maxSystemBodies]{}, others[maxSystemBodies]{};
    int found{};
    if (!attachKnown || !system || count < 2 || count > maxSystemBodies ||
        !read(pointer(system + 0x28), ids, count * 4ull))
        return;
    for (uint32_t i = 0; i < count; ++i)
        if (const auto b = body(world, ids[i]); dynamic(b) && b.id != drawn.id && b.motion != drawn.motion)
            others[found++] = b.id;
    if (!found)
        return;
    reinterpret_cast<AttachBodies>(base + attachRva)(reinterpret_cast<void*>(world), drawn.id, others, found,
                                                     rebuildMass);
    ++totals.joined;
}
Vec3 placeOf(uintptr_t world, const Body& b) {
    Vec3 place{};
    read(pointer(world + 0x28) + (b.id & 0xffffff) * 0xc0ull + 0x30, &place, sizeof(place));
    return place;
}
// A prop just freed, off what it stands on. The game stands its props at the
// very height of the floor, whose collision is a sheet
// without thickness: a prop's base is as often a hair under that sheet as over
// it, and then Havok holds it there from the wrong side, pushing it back down at
// every step whatever velocity it is given. Of the trash cans in the first
// mission's building some flew to the hand while others of the same model never
// moved; one that had stayed through a dozen yanks came as soon as it was raised
// by 6 cm (December 31). Every body by the same height, each motion once.
//
// A prop only just freed is not moved before the game has taken it over
// (settled, below): it is kept hanging where it stands that long, `up` 0. Left to
// itself it fell through that sheet in those steps, and the lift came too late.
void liftOff(uintptr_t world, uintptr_t actor, uint32_t motionCount, float up, float dt) {
    const auto system = pointer(actor + 0xe0);
    const auto count = std::min(value<uint32_t>(system + 0x30), maxSystemBodies);
    uint32_t ids[maxSystemBodies]{}, moved[maxSystemBodies]{};
    unsigned done{};
    if (!system || !count || !read(pointer(system + 0x28), ids, count * 4ull))
        return;
    for (uint32_t i = 0; i < count; ++i) {
        const auto b = body(world, ids[i]);
        if (!dynamic(b) || b.motion >= motionCount ||
            std::find(moved, moved + done, b.motion) != moved + done)
            continue;
        moved[done++] = b.motion;
        const Vec3 at = placeOf(world, b);
        // Against the gravity this step will add.
        const Vec3 hang =
            up > 0 ? Vec3{} : gravityOf(world, pointer(world + 0x148) + b.motion * 0x80ull) * -dt;
        if (!finite(at) || !finite(hang))
            continue;
        alignas(16) const float place[4] = {at.x, at.y + up, at.z, 0};
        alignas(16) const float still[4] = {hang.x, hang.y, hang.z, 0}, none[4]{};
        const auto w = reinterpret_cast<void*>(world);
        if (up > 0)
            reinterpret_cast<SetVelocity>(base + setPositionRva)(w, b.id, place, activate);
        reinterpret_cast<SetVelocity>(base + setVelocityRva)(w, b.id, still, activate);
        reinterpret_cast<SetVelocity>(base + setSpinRva)(w, b.id, none, activate);
    }
}
// Lets a prop through everything while a yank brings it (TargetCommand::through),
// or ends that. Props stand against walls and pillars as loosely as on floors,
// and those are sheets too: a trash can in the first mission's lobby stands a
// hand's breadth inside a pillar, and yank after yank left it there (December
// 31). Let through for the first .8 m only, one yanked past a bus stop turned
// solid inside its frame, and hung there (January 1).
void pass(uintptr_t world, Followed& f, bool through) {
    const auto system = pointer(f.actor + 0xe0);
    const auto count = std::min(value<uint32_t>(system + 0x30), maxSystemBodies);
    uint32_t ids[maxSystemBodies]{}, waiting{};
    if (!system || !count || !read(pointer(system + 0x28), ids, count * 4ull))
        return;
    for (uint32_t i = 0; i < count; ++i) {
        const auto b = body(world, ids[i]);
        const auto filter = value<uint32_t>(pointer(world + 0x28) + (b.id & 0xffffff) * 0xc0ull + 0x6c);
        const uint32_t type = filter >> 12 & 15, bit = 1u << i;
        const bool passing = type == meetsNothing && f.passed & bit;
        // One that is not loose just now has its type back once it is.
        if (!dynamic(b))
            waiting |= passing ? bit : 0u;
        if (!dynamic(b) || !(through ? type == debris || type == putBack : passing))
            continue;
        if (through)
            f.types[i] = static_cast<uint8_t>(type);
        f.passed |= bit;
        reinterpret_cast<SetFilter>(base + setFilterRva)(
            reinterpret_cast<void*>(world), b.id,
            (filter & 0xffff0fff) | (through ? meetsNothing : f.types[i]) << 12, 0);
    }
    if (!through)
        f.passed = waiting;
}
// Props some yank still brings through everything (pass).
bool passing() {
    AcquireSRWLockShared(&lock);
    const bool any = std::any_of(std::begin(followed), std::end(followed),
                                 [](const Followed& f) { return f.actor && f.passed; });
    ReleaseSRWLockShared(&lock);
    return any;
}
// The last step before the hook goes (stop): those are solid again, or one would fall through the street for good.
std::atomic<bool> closing{};
void endPasses(uintptr_t world) {
    if (value<uint32_t>(world + 0x9f8) != 1)
        return;
    AcquireSRWLockExclusive(&lock);
    for (auto& f : followed)
        if (uint32_t handle{}; f.actor && f.passed && liveActor(f.actor, handle))
            pass(world, f, false);
        else
            f.passed = 0;
    ReleaseSRWLockExclusive(&lock);
}
// The machine's driver (layer 1) when it is the local driver of BotStateFlung.
uintptr_t flight(uintptr_t machine) {
    const auto driver = pointer(machine + 0x98);
    return value<uint8_t>(machine + 0xa8) && driver && pointer(driver) == base + flungDriver ? driver : 0;
}
// Fling a bot, or steer the flight it is already on.
void flingNow(const Fling& f) {
    if (!registered(f.machine, stateMachine, f.record) ||
        pointer(pointer(f.machine) + 13 * 8) != base + requestStateRva) {
        ++totals.rejected;
        return;
    }
    if (const auto driver = flight(f.machine)) {
        write(driver + 0x94, &f.velocity, sizeof(Vec3));
        ++totals.steers;
        return;
    }
    if (!f.request)
        return;
    alignas(16) uint8_t params[0x120]{};
    reinterpret_cast<MakeParams>(base + flungParamsRva)(params);
    std::memcpy(params + 0x44, &f.velocity, sizeof(Vec3));
    void* type = reinterpret_cast<StateType>(base + flungTypeRva)();
    const auto request = reinterpret_cast<RequestState>(base + requestStateRva);
    if (type && request(reinterpret_cast<void*>(f.machine), type, params))
        ++totals.flings;
    else
        ++totals.rejected;
}
void stickNow(const Stick& k) {
    if (!registered(k.machine, stateMachine, k.record) ||
        pointer(pointer(k.machine) + 13 * 8) != base + requestStateRva) {
        ++stickTotals.refused;
        AcquireSRWLockExclusive(&stateLock);
        ++SpidyStateLog.stickRefused;
        ReleaseSRWLockExclusive(&stateLock);
        return;
    }
    const auto type = base + wallStuckType;
    if (pointer(type) != base + wallStuckTypeClass) {
        ++stickTotals.noType;
        AcquireSRWLockExclusive(&stateLock);
        ++SpidyStateLog.stickRefused;
        ReleaseSRWLockExclusive(&stateLock);
        return;
    }
    alignas(16) uint8_t params[0x80]{};
    const uint32_t header[2]{0x9349bd43, 0x68};
    std::memcpy(params, header, sizeof(header));
    std::memcpy(params + 0x30, &k.surface, 4);
    std::memcpy(params + 0x34, &k.point, sizeof(Vec3));
    std::memcpy(params + 0x40, &k.normal, sizeof(Vec3));
    std::memcpy(params + 0x4c, &k.along, sizeof(Vec3));
    const uint8_t flags[4]{0xff, 0xff, 0x01, 0x01};
    std::memcpy(params + 0x58, flags, 4);
    const uint32_t index = 0x3d; // as the stick under a beam that day
    const float last = 1.5f;
    std::memcpy(params + 0x5c, &k.pose, 4);
    std::memcpy(params + 0x60, &index, 4);
    std::memcpy(params + 0x64, &last, 4);
    const auto request = reinterpret_cast<RequestState>(base + requestStateRva);
    if (request(reinterpret_cast<void*>(k.machine), reinterpret_cast<void*>(type), params))
        ++stickTotals.made;
    else
        ++stickTotals.refused;
}
void apply(uintptr_t world, const void* input) {
    // Damage first: the DamageSystem is gameplay's, not the physics world's,
    // and the game runs its own code in it, so it is issued outside the lock.
    PendingDamage blows[damageSlots]{};
    AcquireSRWLockExclusive(&lock);
    const unsigned blowCount = pendingDamages;
    std::copy(pendingDamage, pendingDamage + blowCount, blows);
    pendingDamages = 0;
    ReleaseSRWLockExclusive(&lock);
    if (blowCount) {
        uint64_t issued{}, dropped{}, unnamed{}, last{};
        for (unsigned i = 0; i < blowCount; ++i) {
            bool nobodys{};
            const bool out = damageNow(blows[i].damage, nobodys);
            (out ? issued : dropped)++;
            unnamed += out && nobodys;
            last = blows[i].ticket;
        }
        AcquireSRWLockExclusive(&lock);
        totals.damages += issued;
        totals.damageDropped += dropped;
        totals.damageUnnamed += unnamed;
        issuedTicket = std::max(issuedTicket, last);
        ReleaseSRWLockExclusive(&lock);
    }
    // The weapons too: gameplay's, and the game's own code.
    for (auto& slot : disarms) {
        AcquireSRWLockShared(&lock);
        const Disarm asked = slot;
        ReleaseSRWLockShared(&lock);
        if (!asked.ticket || asked.result)
            continue;
        Weapon weapon{};
        const bool loose = disarmNow(asked, weapon);
        AcquireSRWLockExclusive(&lock);
        if (slot.ticket == asked.ticket) {
            slot.weapon = weapon;
            slot.result = loose ? 1 : 2;
        }
        // The game has freed it already, and its body is its own a step later:
        // nothing here is left to free. Freed and built again as a static prop
        // is (freeProp), it lost its keyframe record, and hung in the air where
        // the hand had held it (December 31).
        if (loose)
            followedOf(weapon.actor, weapon.physics, GetTickCount64()).freed = true;
        ReleaseSRWLockExclusive(&lock);
    }
    float dt{};
    if (!read(reinterpret_cast<uintptr_t>(input), &dt, sizeof(dt)) || !std::isfinite(dt) || dt <= 0 ||
        dt > .2f)
        return;
    // The world API may only change the world while it is idle (stage 1).
    if (value<uint32_t>(world + 0x9f8) != 1)
        return;
    Fling due[slots]{};
    AcquireSRWLockExclusive(&lock);
    for (unsigned i = 0; i < slots; ++i) {
        due[i] = flings[i];
        flings[i].pending = false;
    }
    ReleaseSRWLockExclusive(&lock);
    Stick stickDue[slots]{};
    AcquireSRWLockExclusive(&lock);
    for (unsigned i = 0; i < slots; ++i) {
        stickDue[i] = sticks[i];
        sticks[i].pending = false;
    }
    ReleaseSRWLockExclusive(&lock);
    // State requests outside the lock: the game runs its own code in them.
    for (const auto& f : due)
        if (f.pending)
            flingNow(f);
    for (const auto& k : stickDue)
        if (k.pending)
            stickNow(k);
    const auto motions = pointer(world + 0x148);
    const auto motionCount = value<uint32_t>(world + 0x150);
    const auto setVelocity = reinterpret_cast<SetVelocity>(base + setVelocityRva);
    const auto setSpin = reinterpret_cast<SetVelocity>(base + setSpinRva);
    const auto setMatrix = reinterpret_cast<SetMatrix>(base + setMatrixRva);
    const auto bodies = pointer(world + 0x28);
    const auto now = GetTickCount64();
    LARGE_INTEGER qpc{};
    QueryPerformanceCounter(&qpc);
    AcquireSRWLockExclusive(&lock);
    ++totals.steps;
    // The real time this step stands for: since the previous one, smoothed;
    // a pause or a first step counts as one physics step of real time.
    const double since = lastStep.QuadPart ? static_cast<double>(qpc.QuadPart - lastStep.QuadPart) /
                                                 static_cast<double>(frequency.QuadPart)
                                           : 0;
    lastStep = qpc;
    if (since > 1e-4 && since < .1)
        realStep = realStep > 0 ? realStep + (static_cast<float>(since) - realStep) * .2f
                                : static_cast<float>(since);
    else if (!(realStep > 0))
        realStep = dt;
    worldStep = realStep * worldTime();
    previousScale = scale;
    scale = std::clamp(dt / worldStep, .05f, 20.f);
    for (auto& slot : table) {
        if (slot.actor && slot.controlling && now >= slot.deadline) {
            slot.controlling = false;
            ++totals.expired;
        }
        if (slot.actor && !slot.controlling && !slot.launching)
            slot = {};
    }
    uint64_t flying{};
    for (auto& f : followed) {
        uint32_t handle{};
        if (!f.actor)
            continue;
        if (!liveActor(f.actor, handle)) {
            f = {};
            continue;
        }
        Slot* slot{};
        for (auto& s : table)
            if (s.actor == f.actor)
                slot = &s;
        auto primary = body(world, value<uint32_t>(f.actor + 0xe8));
        if (!f.freed && !dynamic(primary)) {
            if (slot && liveComponent(f.component, f.actor)) {
                f.standing = true;
                f.height = placeOf(world, primary).y;
                freeProp(f, handle, keyframed(primary));
            }
            f.step = 0;
            continue;
        }
        f.freed = true;
        const bool followedByGame = dynamic(primary) && keyframed(primary);
        f.settled = followedByGame ? f.settled + 1 : 0;
        // Rebuilt but not yet followed by the game: set the instance from
        // the body, where the last step left it.
        alignas(16) float pose[16]{}, shown[16]{};
        if (dynamic(primary) && !keyframed(primary) &&
            read(bodies + static_cast<uintptr_t>(primary.id & 0xffffff) * 0xc0, pose, sizeof(pose)) &&
            read(f.actor, shown, sizeof(shown)) && finite({pose[12], pose[13], pose[14]})) {
            float change{};
            for (int row = 0; row < 4; ++row)
                for (int column = 0; column < 3; ++column)
                    change = std::max(change, std::abs(pose[row * 4 + column] - shown[row * 4 + column]));
            if (change > 1e-3f) {
                setMatrix(reinterpret_cast<void*>(f.actor), pose, reinterpret_cast<void*>(f.actor + 0x70));
                ++totals.follows;
            }
        }
        // The snapshot: the body the game draws it from, before this step.
        const auto drawn = rootBody(world, f.actor, primary);
        if (dynamic(drawn) && f.joined != drawn.id) {
            join(world, f.actor, drawn);
            f.joined = drawn.id;
            primary = body(world, primary.id);
        }
        f.dynamic = dynamic(drawn) && drawn.motion < motionCount;
        f.driven = false;
        // Still until the game's first syncs are done, unless the game never
        // will and Spidy draws it itself.
        const bool ready = !keyframed(primary) || f.settled > 3;
        if (f.dynamic) {
            const auto motion = motions + drawn.motion * 0x80ull;
            const bool web = slot && ready && (slot->controlling || slot->launching);
            Vec3 velocity{};
            read(motion + 0x40, &velocity, sizeof(Vec3));
            if (f.standing) {
                const float sunk = f.height - placeOf(world, primary).y;
                const float back = std::isfinite(sunk) ? std::clamp(sunk, 0.f, mostSunk) : 0;
                liftOff(world, f.actor, motionCount, ready ? offFloor + back : 0, dt);
                f.standing = !ready;
                velocity = {};
            }
            read(motion, &f.centre, sizeof(Vec3));
            // Its real velocity: in the time of the step that gave it.
            f.measured = velocity * previousScale;
            f.gravity = gravityOf(world, motion);
            f.owned |= web;
            const TargetCommand* law = !web ? nullptr : slot->launching ? &slot->launch : &slot->control;
            if (const bool through = law && law->through; through || f.passed)
                pass(world, f, through);
            const Vec3 next = limited(law ? advance(*law, f.centre, f.measured, worldStep, f.gravity)
                                          : f.measured + f.gravity * worldStep,
                                      maxSpeed);
            if (f.owned && ready && finite(next) && finite(f.measured)) {
                // What the web, or gravity alone, does to it in this step's
                // real time, from where the step before left it. Every body
                // of the prop changes alike; bodies sharing a motion change
                // once, and a body at rest that no web holds stays asleep.
                const Vec3 change = next - f.measured;
                if (web && slot->launching)
                    slot->launching = false;
                const auto system = pointer(f.actor + 0xe0);
                const auto count = std::min(value<uint32_t>(system + 0x30), maxSystemBodies);
                uint32_t ids[maxSystemBodies]{}, moved[maxSystemBodies]{};
                unsigned done{};
                if (system && count && read(pointer(system + 0x28), ids, count * 4ull))
                    for (uint32_t i = 0; i < count; ++i) {
                        const auto b = body(world, ids[i]);
                        if (!dynamic(b) || b.motion >= motionCount || (!web && !(b.flags & 8)) ||
                            std::find(moved, moved + done, b.motion) != moved + done)
                            continue;
                        moved[done++] = b.motion;
                        const auto m = motions + b.motion * 0x80ull;
                        // The game gives a weapon that is dropped motion
                        // properties of its own, which let it go no faster
                        // than 3 m/s in physics time: 9 at 90 frames a second,
                        // whatever a yank or a throw asked for.
                        if (topSpeed(world, value<uint16_t>(m + 0x38)) * scale < maxSpeed &&
                            topSpeed(world, ordinaryMotion) * scale >= maxSpeed)
                            reinterpret_cast<SetProperties>(base + setPropertiesRva)(
                                reinterpret_cast<void*>(world), b.id, ordinaryMotion);
                        Vec3 v{};
                        read(m + 0x40, &v, sizeof(v));
                        // Real velocity to physics time; the step then adds
                        // gravity in physics time, which this takes out.
                        const Vec3 linear =
                            limited(v * previousScale + change, maxSpeed) / scale - gravityOf(world, m) * dt;
                        const Vec3 spin = spinOf(m);
                        const Vec3 turned =
                            (law ? advanceSpin(*law, spin * previousScale, worldStep) : spin * previousScale) /
                            scale;
                        if (!finite(linear) || !finite(turned))
                            continue;
                        alignas(16) const float to[4] = {linear.x, linear.y, linear.z, 0};
                        setVelocity(reinterpret_cast<void*>(world), b.id, to, activate);
                        if (length(turned - spin) > 1e-3f) {
                            alignas(16) const float around[4] = {turned.x, turned.y, turned.z, 0};
                            setSpin(reinterpret_cast<void*>(world), b.id, around, activate);
                        }
                        ++totals.writes;
                    }
                f.next = next;
                f.driven = true;
                f.until = now + followMs;
                if (web) {
                    f.flying = f.resting = 0;
                } else {
                    ++flying;
                    f.flying += worldStep;
                    const bool still = length(f.measured) < restSpeed &&
                                       length(spinOf(motion) * previousScale) < restSpin;
                    f.resting = still ? f.resting + worldStep : 0;
                    if (f.resting >= restSeconds || f.flying >= maxFlight || !(drawn.flags & 8)) {
                        f.owned = false;
                        f.flying = f.resting = 0;
                        ++totals.rested;
                    }
                }
            } else {
                // The game's own physics, in its own time.
                f.next = f.standing ? Vec3{} : (velocity + f.gravity * dt) * scale;
            }
        }
        f.dt = dt;
        f.real = worldStep;
        f.step = totals.steps;
        // Long still and asleep: no longer watched.
        if (!f.owned && !f.passed && now >= f.until && !(primary.flags & 8))
            f = {};
    }
    totals.flying = flying;
    ReleaseSRWLockExclusive(&lock);
}
void preCollide(void* world, const void* input) {
    struct Guard {
        Guard() {
            ++active;
        }
        ~Guard() {
            --active;
        }
    } guard;
    const auto address = reinterpret_cast<uintptr_t>(world);
    if (address && address == pointer(base + worldGlobal)) {
        if (enabled)
            apply(address, input);
        else if (closing)
            endPasses(address);
    }
    original(world, input);
}
// The state log (native_bodies.hpp). Optional: without its hook the rest runs.
RequestState originalRequest{};
void* requestHook{};
// The hook is made, enabled now, and tried since the last start (logStates).
bool requestHooked{}, requestEnabled{}, requestTried{};
std::atomic<uint64_t> watchedMachines[8]{};
bool watched(uint64_t machine) {
    for (const auto& w : watchedMachines)
        if (machine && w.load(std::memory_order_relaxed) == machine)
            return true;
    return false;
}
// An object's class name from MSVC RTTI (its vtable's complete object locator),
// and the vtable's image offset; none for an object without one.
uint32_t className(uintptr_t object, char (&name)[64]) {
    name[0] = 0;
    const auto vtable = pointer(object);
    if (!vtable || vtable < base)
        return 0;
    struct Locator {
        uint32_t signature, offset, constructorOffset, type, hierarchy, self;
    } locator{};
    const auto at = pointer(vtable - 8);
    if (at && read(at, &locator, sizeof(locator)) && locator.signature == 1 && base + locator.self == at)
        for (size_t n = sizeof(name) - 1; n >= 16; n /= 2)
            if (read(base + locator.type + 0x10, name, n)) {
                name[n] = 0;
                break;
            }
    return static_cast<uint32_t>(vtable - base);
}
bool __fastcall loggedRequest(void* machine, void* type, void* params) {
    const auto m = reinterpret_cast<uint64_t>(machine);
    if (!watched(m))
        return originalRequest(machine, type, params);
    StateRequest e;
    e.machine = m;
    const auto t = reinterpret_cast<uintptr_t>(type);
    e.typeOffset = t > base ? static_cast<uint32_t>(t - base) : 0;
    e.typeClassOffset = t ? className(t, e.typeName) : 0;
    const auto caller = reinterpret_cast<uintptr_t>(_ReturnAddress());
    e.callerOffset = caller > base ? static_cast<uint32_t>(caller - base) : 0;
    // As much of the parameters as can be read (they may end before a page does).
    for (size_t n = stateParamBytes; n >= 0x20 && !e.paramsRead; n /= 2)
        if (params && read(reinterpret_cast<uintptr_t>(params), e.params, n))
            e.paramsRead = static_cast<uint32_t>(n);
    const bool out = originalRequest(machine, type, params);
    e.result = out ? 1 : 0;
    AcquireSRWLockExclusive(&stateLock);
    auto& log = SpidyStateLog;
    InterlockedIncrement64(&log.sequence);
    e.sequence = ++log.watchedRequests;
    log.entries[(e.sequence - 1) % stateLogEntries] = e;
    log.status = 2;
    InterlockedIncrement64(&log.sequence);
    ReleaseSRWLockExclusive(&stateLock);
    return out;
}
bool entry(uintptr_t rva, std::initializer_list<uint8_t> expected) {
    uint8_t bytes[16]{};
    return expected.size() <= sizeof(bytes) && read(base + rva, bytes, expected.size()) &&
           !std::memcmp(bytes, expected.begin(), expected.size());
}
} // namespace

uint32_t native_bodies::start(uintptr_t gameBase) {
    AcquireSRWLockExclusive(&lifecycle);
    uint32_t result{};
    do {
        if (enabled)
            break;
        base = gameBase;
        if (!entry(preCollideRva, {0x41, 0x56, 0x48, 0x83, 0xec, 0x50, 0x48, 0x89, 0x5c, 0x24, 0x60, 0x48,
                                   0x89, 0x6c, 0x24, 0x68}) ||
            !entry(setFreebodyRva, {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x81, 0xa1, 0x5c, 0x03, 0x00, 0x00,
                                    0x19, 0xfc, 0xff, 0xff}) ||
            !entry(setModeRva, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74,
                                0x24, 0x18, 0x57}) ||
            !entry(rebuildRva, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x8b, 0x42, 0x64,
                                0x48, 0x8b, 0xfa}) ||
            !entry(rebuildAssetRva, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x8b, 0x42,
                                     0x64, 0x49, 0x8b, 0xf8}) ||
            !entry(modelOverrideRva, {0x66, 0x83, 0xb9, 0xb6, 0x00, 0x00, 0x00, 0x00, 0x7d, 0x03, 0x33, 0xc0,
                                      0xc3, 0x48, 0x8b, 0xd1}) ||
            !entry(setVelocityRva, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x6c, 0x24, 0x18, 0x57, 0x48,
                                    0x83, 0xec, 0x20, 0x8b}) ||
            !entry(setSpinRva, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83,
                                0xec, 0x40, 0x8b}) ||
            !entry(setPositionRva, {0x4c, 0x8b, 0xdc, 0x49, 0x89, 0x5b, 0x18, 0x55, 0x56, 0x57, 0x48, 0x83,
                                    0xec, 0x70, 0x41, 0x0f}) ||
            !entry(setPropertiesRva, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48,
                                      0x83, 0xec, 0x20, 0x48}) ||
            !entry(setFilterRva, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48,
                                  0x83, 0xec, 0x30, 0x8b}) ||
            !entry(setMatrixRva, {0x40, 0x53, 0x48, 0x83, 0xec, 0x40, 0x0f, 0x10, 0x02, 0x33, 0xc0, 0x4c,
                                  0x8b, 0xca, 0x0f, 0x10}) ||
            !entry(requestStateRva, {0x40, 0x55, 0x56, 0x57, 0x48, 0x81, 0xec, 0x70, 0x02, 0x00, 0x00, 0x49,
                                     0x8b, 0xf0, 0x48, 0x8b}) ||
            !entry(flungParamsRva, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48,
                                    0x83, 0xec, 0x20, 0x48}) ||
            !entry(flungTypeRva, {0x48, 0x83, 0xec, 0x28, 0x8b, 0x0d, 0x56, 0xad, 0xb1, 0x07, 0x65, 0x48,
                                  0x8b, 0x04, 0x25, 0x58}) ||
            !entry(directDamageRva, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89,
                                     0x74, 0x24, 0x18, 0x48}) ||
            !entry(addStatusRva, {0x48, 0x89, 0x5c, 0x24, 0x10, 0x57, 0x48, 0x83, 0xec, 0x40, 0x0f, 0x29, 0x74,
                                  0x24, 0x30, 0x41}) ||
            !entry(findInTableRva, {0x44, 0x0f, 0xb7, 0x49, 0x08, 0x4c, 0x8b, 0xc2, 0x4c, 0x8b, 0x11, 0x41,
                                    0xff, 0xc9, 0x49, 0xc1}) ||
            !entry(findInListRva, {0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b,
                                   0xda, 0x48, 0x8b, 0xf9}) ||
            pointer(base + attackResponses + 0x60) != base + attackResponsesName ||
            pointer(base + damageSystem) != base + 0x4f5db58) {
            result = 8001;
            break;
        }
        // Without it the webs work as they did before they took weapons.
        dropKnown = entry(dropWeaponRva, {0x40, 0x53, 0x56, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x81,
                                          0xec, 0x80, 0x00, 0x00, 0x00});
        attachKnown = entry(attachRva, {0x44, 0x89, 0x4c, 0x24, 0x20, 0x4c, 0x89, 0x44, 0x24, 0x18, 0x55,
                                        0x53, 0x56, 0x57, 0x41, 0x54});
        if (!hooked) {
            const auto s = MH_Initialize();
            if (s != MH_OK && s != MH_ERROR_ALREADY_INITIALIZED) {
                result = 8100 + s;
                break;
            }
            hook = reinterpret_cast<void*>(base + preCollideRva);
            if (const auto c = MH_CreateHook(hook, reinterpret_cast<void*>(preCollide),
                                             reinterpret_cast<void**>(&original));
                c != MH_OK) {
                result = 8200 + c;
                break;
            }
            hooked = true;
        }
        AcquireSRWLockExclusive(&lock);
        for (auto& s : table)
            s = {};
        for (auto& f : flings)
            f = {};
        for (auto& k : sticks)
            k = {};
        stickTotals = {};
        for (auto& f : followed) {
            // One the last stop could not make solid again (the game was paused): the first step does.
            Followed kept;
            if (f.actor && f.passed) {
                kept = {f.actor, f.component, 0, true};
                kept.passed = f.passed;
                std::copy(std::begin(f.types), std::end(f.types), std::begin(kept.types));
            }
            f = kept;
        }
        pendingDamages = 0;
        issuedTicket = nextTicket;
        for (auto& d : disarms)
            d = {};
        totals = {};
        realStep = worldStep = 0;
        scale = previousScale = 1;
        lastStep = {};
        QueryPerformanceFrequency(&frequency);
        ReleaseSRWLockExclusive(&lock);
        enabled = true;
        if (const auto s = MH_EnableHook(hook); s != MH_OK) {
            enabled = false;
            result = 8300 + s;
        }
        // The state log's hook waits for the first tie (logStates).
        requestTried = false;
        SpidyStateLog.status = 0;
    } while (false);
    ReleaseSRWLockExclusive(&lifecycle);
    return result;
}
uint32_t native_bodies::stop() {
    AcquireSRWLockExclusive(&lifecycle);
    enabled = false;
    uint32_t result{};
    if (hooked && passing()) {
        closing = true;
        for (const auto last = GetTickCount64() + 200; passing() && GetTickCount64() < last;)
            Sleep(2);
        closing = false;
    }
    if (hooked)
        if (const auto s = MH_DisableHook(hook); s != MH_OK && s != MH_ERROR_DISABLED)
            result = 8400 + s;
    if (requestEnabled) {
        MH_DisableHook(requestHook);
        requestEnabled = false;
    }
    for (auto& w : watchedMachines)
        w.store(0, std::memory_order_relaxed);
    const auto until = GetTickCount64() + 2000;
    while (active && GetTickCount64() < until)
        Sleep(1);
    if (active)
        result = 8501;
    ReleaseSRWLockExclusive(&lifecycle);
    return result;
}
bool native_bodies::drive(uint64_t actor, uint64_t component, const TargetCommand& command, uint32_t leaseMs) {
    if (!enabled || !actor)
        return false;
    AcquireSRWLockExclusive(&lock);
    const auto now = GetTickCount64();
    Slot* slot{};
    for (auto& s : table)
        if (s.actor == actor)
            slot = &s;
    for (auto& s : table)
        if (!slot && !s.actor)
            slot = &s;
    if (slot) {
        if (slot->actor != actor)
            *slot = {actor, component};
        slot->component = component;
        if (command.mode == TargetCommand::Mode::Launch) {
            slot->launch = command;
            slot->launching = true;
            if (command.thrown)
                slot->controlling = false; // thrown: no web after it
        } else {
            slot->control = command;
            slot->controlling = true;
            slot->deadline = now + leaseMs;
        }
    }
    // Watched from now on: freed at the next step, and its body followed.
    followedOf(actor, component, now);
    ReleaseSRWLockExclusive(&lock);
    return slot != nullptr;
}
void native_bodies::release(uint64_t actor) {
    AcquireSRWLockExclusive(&lock);
    for (auto& s : table)
        if (s.actor == actor) {
            s.controlling = false;
            if (!s.launching)
                s = {};
        }
    ReleaseSRWLockExclusive(&lock);
}
bool native_bodies::predicted(uint64_t actor, Vec3& centre, Vec3& velocity, Vec3& measured) {
    AcquireSRWLockShared(&lock);
    bool found{};
    for (const auto& f : followed)
        if (f.actor == actor && f.step && f.dynamic) {
            measured = f.measured;
            // Through the step in flight, in real time, as the web or
            // gravity moves it (contacts are not foreseen).
            velocity = f.next;
            centre = f.centre + velocity * f.real;
            found = finite(centre) && finite(velocity) && finite(measured);
        }
    ReleaseSRWLockShared(&lock);
    return found;
}
bool native_bodies::fling(uint64_t machine, uint64_t record, Vec3 velocity, bool request) {
    if (!enabled || !machine || !record || !finite(velocity))
        return false;
    AcquireSRWLockExclusive(&lock);
    Fling* slot{};
    for (auto& f : flings)
        if (f.machine == machine)
            slot = &f;
    for (auto& f : flings)
        if (!slot && !f.pending)
            slot = &f;
    if (slot)
        *slot = {machine, record, limited(velocity, 45), true, request};
    ReleaseSRWLockExclusive(&lock);
    return slot != nullptr;
}
bool native_bodies::stick(uint64_t machine, uint64_t record, uint32_t surface, Vec3 point, Vec3 normal,
                          Vec3 along, uint32_t pose) {
    if (!enabled || !machine || !record || !finite(point) || !finite(normal) || !finite(along) ||
        length(normal) < .5f || length(along) < .5f)
        return false;
    AcquireSRWLockExclusive(&lock);
    Stick* slot{};
    for (auto& k : sticks)
        if (!slot && (k.machine == machine || !k.pending))
            slot = &k;
    if (slot) {
        *slot = {machine, record, surface, pose, point, normalized(normal), normalized(along), true};
        ++stickTotals.asked;
    }
    ReleaseSRWLockExclusive(&lock);
    return slot != nullptr;
}
StickCounters native_bodies::stickCounters() {
    AcquireSRWLockShared(&lock);
    const auto out = stickTotals;
    ReleaseSRWLockShared(&lock);
    return out;
}
uint64_t native_bodies::damage(const Damage& d) {
    if (!enabled || !d.victim || !finite(d.point) || !finite(d.direction) || !std::isfinite(d.amount) ||
        d.amount < 0 || d.knockback > 9)
        return 0;
    AcquireSRWLockExclusive(&lock);
    uint64_t ticket{};
    if (pendingDamages < damageSlots) {
        ticket = ++nextTicket;
        pendingDamage[pendingDamages++] = {d, ticket};
    }
    ReleaseSRWLockExclusive(&lock);
    return ticket;
}
uint64_t native_bodies::damageIssued() {
    AcquireSRWLockShared(&lock);
    const auto out = issuedTicket;
    ReleaseSRWLockShared(&lock);
    return out;
}
uint64_t native_bodies::disarm(uint64_t record, uint64_t helper, Vec3 velocity) {
    if (!enabled || !dropKnown || !record || !helper || !finite(velocity))
        return 0;
    AcquireSRWLockExclusive(&lock);
    Disarm* slot{};
    for (auto& d : disarms)
        if ((!d.ticket || d.result) && (!slot || d.ticket < slot->ticket))
            slot = &d;
    uint64_t ticket{};
    if (slot) {
        ticket = ++nextDisarm;
        *slot = {ticket, record, helper, velocity};
    }
    ReleaseSRWLockExclusive(&lock);
    return ticket;
}
int native_bodies::disarmed(uint64_t ticket, Weapon& out) {
    AcquireSRWLockShared(&lock);
    int result = 2;
    for (const auto& d : disarms)
        if (ticket && d.ticket == ticket) {
            result = d.result;
            out = d.weapon;
        }
    ReleaseSRWLockShared(&lock);
    return result;
}
bool native_bodies::flung(uint64_t machine) {
    const auto state = pointer(machine + 0x70);
    return value<uint8_t>(machine + 0x80) && state && pointer(state) == base + flungState;
}
Counters native_bodies::counters() {
    AcquireSRWLockShared(&lock);
    const auto out = totals;
    ReleaseSRWLockShared(&lock);
    return out;
}
uint64_t native_bodies::physicsSteps(float& dt) {
    AcquireSRWLockShared(&lock);
    const auto steps = totals.steps;
    dt = worldStep;
    ReleaseSRWLockShared(&lock);
    return steps;
}
float native_bodies::timeScale() {
    AcquireSRWLockShared(&lock);
    const auto out = scale;
    ReleaseSRWLockShared(&lock);
    return out;
}
void native_bodies::logStates() {
    AcquireSRWLockExclusive(&lifecycle);
    // Optional: its failure costs nothing else, and is not tried again until
    // the next start.
    if (enabled && !requestTried) {
        requestTried = true;
        if (!requestHooked) {
            requestHook = reinterpret_cast<void*>(base + requestStateRva);
            requestHooked = MH_CreateHook(requestHook, reinterpret_cast<void*>(loggedRequest),
                                          reinterpret_cast<void**>(&originalRequest)) == MH_OK;
        }
        requestEnabled = requestHooked && MH_EnableHook(requestHook) == MH_OK;
        SpidyStateLog.status = requestEnabled ? 1u : 3u;
    }
    ReleaseSRWLockExclusive(&lifecycle);
}
void native_bodies::watchStates(const uint64_t* machines, unsigned count) {
    for (unsigned i = 0; i < 8; ++i)
        watchedMachines[i].store(machines && i < count ? machines[i] : 0, std::memory_order_relaxed);
}
void native_bodies::markState(uint64_t machine, Vec3 anchor, Vec3 normal, Vec3 position, uint32_t stuck,
                              uint32_t surface) {
    AcquireSRWLockExclusive(&stateLock);
    auto& log = SpidyStateLog;
    InterlockedIncrement64(&log.sequence);
    auto& m = log.markEntries[log.marks % stateMarks];
    m = {log.watchedRequests, machine, anchor, normal, position, stuck, surface,
         static_cast<uint32_t>(GetTickCount64())};
    ++log.marks;
    InterlockedIncrement64(&log.sequence);
    ReleaseSRWLockExclusive(&stateLock);
}
