#pragma once
#include "math.hpp"
#include "web_grab.hpp"
#include <cstdint>

// What the web moves on the game's main thread, inside hknpWorld::preCollide
// (2e54300): there the world is idle, before the step that uses the change.
// The web grab itself runs in a ray callback that may be on a worker thread;
// it queues commands here, each with a lease.
//
// Props. A prop rests on static or keyframed Havok bodies that the game
// places itself. The game frees one (a dropped weapon its throw struck with,
// 6a1620) with PhysicsComponent::SetFreebody (1810530) and Physics::SetMode
// debris (1835780, mode 3) in the physics record table at [609a570] + 1ea98. A prop
// built static has no keyframe record, the only thing through which the
// game's PostStep (182d230) moves an actor's instance after its body, so
// Spidy also asks for a physics rebuild (1830930, or 1834b70 with the
// actor's model override), which builds it again in debris mode with one.
// Its bodies are new then. The throwables inside buildings wait as keyframed
// bodies with their record: the two calls are all they need, and a rebuild
// would undo them (freeProp). Until a rebuilt prop has its keyframe record,
// Spidy sets the instance from the body itself (Instance::SetMatrix 191c0e0).
// The game draws a rebuilt prop from its keyframe record's root body (+0x9c,
// an s16 index into the physics system's bodies) by the offset its first
// sync takes (+0x40).
//
// Its parts. The city's trash cans are breakables of two bodies, the can and
// the ring round its top, and the whole is drawn from the ring. Nothing holds
// the two together once they are free, so Spidy joins them into one motion
// (hknpWorld::attachBodies 2e4f970) as the step after the rebuild begins:
// until January 1 the can's own body flew off unseen, and what was drawn sank
// into the street up to the ring.
//
// The floor. Its collision is a sheet that stops a body from both sides, and
// a prop stands at its very height, a hair over it or under. From under it
// Havok holds the prop down whatever velocity it is given, so a prop just freed
// is first raised off its floor (hknpWorld::setBodyPosition 2e49cb0). Walls and
// pillars are such sheets too, and props stand partly inside them: a yanked one
// goes through everything until its arc is over, as the game's debris of mode 4
// does (TargetCommand::through; hknpWorld::setBodyCollisionFilter 2e489f0).
//
// The speed limit. A motion's properties ([world + a20] + 30, 0x70 each, the
// motion's index into them at +0x38) say how fast a step may leave it (+0x10):
// 200 m/s, but 3 for the weapons enemies drop. One the web moves gets Havok's
// ordinary properties (hknpWorld::setBodyMotionProperties 2e49630).
//
// The web. Its command (web_grab's TargetCommand) is a law, evaluated here
// each step against the prop's actual motion, after the contacts of the step
// before: a towed crate drags on the ground, a held one stops at a wall, a
// yanked one that strikes a railing bounces off it. Every body of the prop
// gets the same change of velocity (hknpWorld::setBodyLinearVelocity
// 2e48b80) and, where the command turns it, of angular velocity
// (setBodyAngularVelocity 2e48830, world axes; a motion keeps it in body
// axes at +0x50, its orientation at +0x10).
//
// Time. The game steps Havok once a frame, by the length at 609a560, which
// only its TimeScaleSystem changes, during its time effects; otherwise it
// stays 1/30 s. At 240 frames a second a freed prop fell 32 m in 0.3 s:
// physics ran 8 times faster than real time, and at a VR frame rate it runs
// fps/30 times. Spidy keeps the props it moves in the world's time: real
// time at the game's time scale (game_time.hpp), so the game's own slow
// motions and Spidy's slow them like everything else. Their velocities are
// the world's divided by that ratio (the physics step over the world's time
// it stands for), and Havok's gravity is replaced by real gravity for the
// world's time of the step. Contacts, friction and bounce are ratios of
// velocities, so the game's own collision response stays right in that time.
// A prop the web lets go of stays in the world's time this way, flying,
// bouncing and sliding by the game's physics, until it comes to rest.
//
// An actor here is what a component record's first field points to:
// transform at +0, handle +0x64, model override +0xb6 (s16), physics system
// +0xe0 (body ids +0x28, count +0x30), primary body +0xe8. Its handle names
// it in the table at 7a436e8, as a body's userData (+0x98) does.
namespace spidy::native_bodies {
constexpr unsigned slots = 4;
uint32_t start(uintptr_t base);
uint32_t stop();
// Frees the actor (once, unless it is free already) and moves its bodies by
// the web's command from the next step on. A Rope or Follow command lasts
// until its lease ends: renew it every step the web acts. A Launch applies
// once; a thrown one ends the web. `component` is the actor's
// PhysicsComponent. False when no slot is free.
bool drive(uint64_t actor, uint64_t component, const TargetCommand& command, uint32_t leaseMs);
// No more web on this actor (a launch not yet applied still is): it flies on
// by physics, in real time, until it rests.
void release(uint64_t actor);
// Where a freed actor's root body will be when the step in flight ends, and
// its velocity then: from the snapshot taken before that step on the main
// thread, carried through that step as the web or gravity moves it, contacts
// aside. `measured`: its velocity as that step began, after the step before
// had struck whatever it struck. All in real time. False until the actor is
// freed and seen in a step.
bool predicted(uint64_t actor, Vec3& centre, Vec3& velocity, Vec3& measured);
// Bots on a web. BotStateFlung is the game's own launched reaction: the bot
// flails through the air at a velocity, then lands (BotStateGroundFlop, then
// BotStateStunned). While it flies, its driver BotStateFlungLocal (the
// machine's layer 1, +0x98) carries it at the velocity at its +0x94, the
// game colliding it with the world; written every frame, that velocity
// steers the flight (measured October 8: a thug pulled 7 m toward the hero,
// another held 2.4 m up for 4 s). At the next step on the main thread, this
// replaces the velocity of the flight the bot is on; when it is on none and
// `request` is set, it asks for one through the bot's SyncStaticStateMachine
// (RequestState, vtable slot 13, 20e51c0; parameters from 556040 with the
// velocity at +0x44, state type 300440). A fighting thug's own AI overrides
// that request (it returns accepted, and the thug keeps aiming): the web
// grab gets a thug onto a flight with a kinetic blow instead (damage(), type
// 7 kKinetic with kFlyBack and an impact impulse, which the game answers
// with BotStateFlung away from the damager). machine: the bot's
// SyncStaticStateMachine; record: its actor record.
bool fling(uint64_t machine, uint64_t record, Vec3 velocity, bool request = true);
// Whether the machine's state is BotStateFlung now.
bool flung(uint64_t machine);
// Damage dealt through the game's own DamageSystem (the static object at
// 62a4ec0), as its melee and its shockwaves deal it: a direct request
// against one actor (1eb6d60: target handle, hit direction, hit point, hit
// normal; the system keeps them for the DamageEvent's HitDirection,
// HitPosition and HitNormal), whose DamageRequest (0x1a8 bytes) is then
// filled by its reflected fields (Damager +138, Type +13c, Amount +144,
// Knockback +150, KnockbackAmount +154, ImpactImpulse +190, DamageHash
// +19c), each with its field's bit in the masks at +8 and +18 (the bit is the
// field's index in the reflection: 8 Damager ... 26 DamageHash). The system's
// pool has no lock: requests are issued on the main thread at the next step.
// The victim reacts as the game has it react to such a blow (its hit
// reaction, knockdown, flight; it loses health and can be knocked out).
// An actor's handle is (generation (+10, 11 bits) << 20) | index (+c, 20
// bits) of its record in the actor table [7a44380] (0xc0 bytes a record).
struct Damage {
    uint64_t victim{}, damager{}; // actor records; no damager: nobody's
    Vec3 point{}, direction{}, normal{};
    float amount{};
    uint32_t type = 1; // DamageType: 1 kMelee, 7 kKinetic
    // Knockback level (0 kNone ... 9 kSuperFlyBack, punch.hpp's Knockback);
    // -1 and negative amounts leave a field as the system defaults it.
    int32_t knockback = -1;
    float knockbackAmount = -1, impulse = -1;
    uint32_t hash{}; // DamageHash; 0 leaves it unset
    // A status the blow carries (the request's StatusData, added by 1ed20e0:
    // type, amount, duration), -1 for none. Webbing is type 19 kWebEncase on
    // a kWebImpact (20) blow: a bot's StatusEffectTrackerWebbed adds it up
    // (+0x50) to its threshold (+0x54, 30 for street thugs) and webs him up
    // (BotStateWebStruggle) there; the sum decays to nothing within seconds.
    int32_t statusType = -1;
    float statusAmount{}, statusDuration{};
};
// Queues one for the next physics step. Returns its ticket, 0 when the
// module is off or the queue is full.
uint64_t damage(const Damage&);
// The newest ticket issued: requests are issued in the order queued.
uint64_t damageIssued();
// A bot's weapon out of his hands, as the game's own yank and blasts take it:
// through his WeaponDropHelper (5bb3d0, the call its ElectricBlastPerk makes,
// docs/REFERENCE.md). The weapon leaves its holder, gets a DroppedWeaponGame
// component and Havok's debris bodies, and flies at the velocity asked for;
// the bot fights on with his fists, or fetches a weapon off the floor. The
// game runs its own code for all of it, so it is done on the main thread, at
// the next step.
struct Weapon {
    uint64_t record{}, actor{};     // the weapon's actor record, and its actor
    uint64_t component{}, vtable{}; // its DroppedWeaponGame component
    uint32_t handle{};              // that component's registry handle
    uint64_t physics{};             // its PhysicsComponent
};
// Asks it of the bot `record` with the WeaponDropHelper `helper`; velocity in
// real metres per second. Returns its ticket, 0 when the module is off, the
// game's code is not what this build knows, or the queue is full.
uint64_t disarm(uint64_t record, uint64_t helper, Vec3 velocity);
// What came of it: 0 nothing yet, 1 the weapon is loose (`out`), 2 it stayed
// in his hands (or the ticket is long gone).
int disarmed(uint64_t ticket, Weapon& out);
struct Counters {
    // Physics steps seen; props freed and rebuilt; body velocities set;
    // instance poses Spidy set; bots flung and flights steered; requests the
    // game refused, and slots whose lease lapsed; props let go that came to
    // rest; and props flying free in real time now. Props whose bodies were
    // joined into one. Damage requests issued,
    // those dropped (an actor gone, the system's pool full), and those of the
    // issued that went out as nobody's: to a bot with no AwarenessDB, whose
    // BotAttackResponseManager crashes the game on a blow with a damager.
    uint64_t steps{}, frees{}, rebuilds{}, writes{}, follows{}, flings{}, steers{}, rejected{}, expired{},
        rested{}, flying{}, joined{}, damages{}, damageDropped{}, damageUnnamed{};
};
Counters counters();
// Physics steps seen so far, and the world's time the latest took (seconds:
// its real time at the game's time scale).
uint64_t physicsSteps(float& dt);
// Physics time per second of the world's, as the latest steps ran: 1 when
// the game steps its physics at the frame rate, more when it steps 1/30 s
// faster.
float timeScale();

// The state log (November 2, research for the web tie on ceilings): every
// state request the game makes for a watched bot (watchStates), through
// RequestState (the state machine's vtable slot 13, 20e51c0), hooked while
// bodies run: the type it asks for (image offset, its class's name), the
// caller, the result, and the parameters' first stateParamBytes bytes. Then
// the request the game makes as it sticks a webbed thug to a wall
// (BotStateWallStuck) can be read off a session report, to make it under a
// ceiling. A mark records what the tie knew when the game stuck one: where
// his web stuck, the surface's normal, where he was.
constexpr unsigned stateLogEntries = 192, stateParamBytes = 0x180, stateMarks = 64;
struct StateRequest {
    uint64_t sequence{}, machine{};
    uint32_t typeOffset{}, typeClassOffset{}, callerOffset{}, result{};
    char typeName[64]{};
    uint32_t paramsRead{}, reserved{};
    uint8_t params[stateParamBytes]{};
};
struct StateMark {
    uint64_t sequence{}, machine{};
    Vec3 anchor{}, normal{}, position{};
    // 1: the game stuck him (BotStateWallStuck); 0: the tie arrived, no stick;
    // 2: Spidy asked the stick; 3: the finishing blow went out (stuck, his
    // hit points then in `normal.x`); 4: a second after it he was still
    // stuck; 5: he was not (Spidy asked the stick again); 6: down and stuck
    // two seconds after the blow (defeated where he hangs).
    uint32_t stuck{};
    uint32_t surface{}; // the body Spidy's ray met there (0: none)
    uint32_t ms{};      // when (GetTickCount64's low 32 bits), to time a stick against its ask
};
struct StateLog {
    uint32_t magic = 0x534c4f47, version = 1, bytes = sizeof(StateLog), status{};
    int64_t sequence{};
    // stickRefused: sticks Spidy could not ask (no such type yet, or a bot no longer the game's).
    uint64_t stickRefused{}, watchedRequests{}, marks{};
    StateRequest entries[stateLogEntries]{};
    StateMark markEntries[stateMarks]{};
};
static_assert(sizeof(StateRequest) == 488 && sizeof(StateMark) == 64 && sizeof(StateLog) == 97840);
// The machines whose requests are logged (at most 8; the rest ignored).
void watchStates(const uint64_t* machines, unsigned count);
// Hooks RequestState for the state log, once a start, from the first tie on:
// a player who ties nobody never has it (StateLog::status 0; 1 hooked, 2
// with requests, 3 the hook failed).
void logStates();
void markState(uint64_t machine, Vec3 anchor, Vec3 normal, Vec3 position, uint32_t stuck,
               uint32_t surface = 0);
// The game's own stick (BotStateWallStuck), asked of a bot at the next
// physics step, as the game asks it when a webbed thug flies into a wall.
// Read off November 2's state log (09:44): its type is the static at
// wallStuckType (its vtable wallStuckTypeClass), its parameters 0x68 bytes -
// a header (0x9349bd43, 0x68), the surface's body at +0x30 (the hknp body
// a ray meets), the point on it at +0x34, its normal at +0x40 (out of it),
// a direction along it at +0x4c (up a wall), then ff ff 01 01, a pose at
// +0x5c (5 a tilted wall, 6 a wall, 7 the underside of a beam), an index at
// +0x60 and 1.5 at +0x64. The game stuck a thug under a beam that way (its
// normal straight down) and never under a ceiling. False when the type is
// not (yet) the one seen there, or there is no room.
bool stick(uint64_t machine, uint64_t record, uint32_t surface, Vec3 point, Vec3 normal, Vec3 along,
           uint32_t pose);
// Sticks asked, made (the game took the request), and refused (no type, or
// the game refused it).
struct StickCounters {
    uint64_t asked{}, made{}, refused{}, noType{};
};
StickCounters stickCounters();
} // namespace spidy::native_bodies
