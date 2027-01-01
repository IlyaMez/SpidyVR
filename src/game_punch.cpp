// Punches in the game: fists from the swing's input samples, bots from the
// target watch, blows as the game's own damage; and fighting across the
// room, the web strike and the flow (game_punch.hpp).
#include "spidy/game_punch.hpp"
#include "spidy/game_dodge.hpp"
#include "spidy/game_focus.hpp"
#include "spidy/game_grab.hpp"
#include "spidy/game_guard.hpp"
#include "spidy/game_sense.hpp"
#include "spidy/game_sound.hpp"
#include "spidy/game_targets.hpp"
#include "spidy/game_time.hpp"
#include "spidy/guard_pose.hpp"
#include "spidy/native_bodies.hpp"
#include "spidy/spider_sense.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include <windows.h>
using namespace spidy;
using namespace spidy::game_punch;
extern "C" {
__declspec(dllexport) Data SpidyPunchData;
__declspec(dllexport) Strikes SpidyStrikeData;
}
namespace {
// A street thug from the feet up (other bots by their size, as
// game_targets::Size carries it over), and how far from a fist one of his
// height may stand to be worth testing this sample.
constexpr float botHeight = 1.8f, botRadius = .3f, reach = 3;
// The kinetic blow the game answers with its flight, as the web grab deals
// it (game_grab.cpp's knock): KnockbackAmount and ImpactImpulse.
constexpr float flingAmount = 10, flingImpulse = 30;
// A blow's velocity goes to his flight in this many samples once the game
// has him on it: the blow is issued at the next physics step and the flight
// starts with the game's own velocity, away from the hero, a frame or two
// later. A thug not on one flightWait after the blow is asked onto it once
// (a fighting thug's AI may refuse: native_bodies::fling).
constexpr int flightWrites = 5;
constexpr float flightWait = .4f;
// One whose last blow left him a point for the fall (knocksOut) is out from
// that blow on: no target, and counted. Not on his flight outWait after it, or
// down from it and still up downWait later, or this long in the air, he gets
// the rest from here; and outLast after that he is an enemy like any other
// again, whatever kept him up.
constexpr float outWait = .15f, downWait = .1f, longestFlight = 8, outLast = .5f;
// Enemies this much beyond a strike's reach stay known, so one knocked out
// of it during a flight is still its target.
constexpr float beyondReach = 3;
uintptr_t base{};
std::atomic<bool> enabled{};
SRWLOCK lifecycle = SRWLOCK_INIT, updating = SRWLOCK_INIT, output = SRWLOCK_INIT;
game_targets::Watch watch;
std::vector<game_targets::Candidate> bots;
std::vector<PunchTarget> inReach;
std::vector<PunchEvent> events;
Punches punches{PunchConfig{}};
// The tracking space's orientation at the last sample: the right stick turns
// it, a flip tilts it.
Quat lastTurn{};
bool turnSeen{};
// Fighting across the room. The enemies alive within a strike's reach at the
// latest sample; every bot near the player or a fist then, with the state
// machine his flight is steered through; and the blows' velocities waiting
// for their thugs' flights.
WebStrike strike{WebStrikeConfig{}};
Flow flow{FlowConfig{}};
// Called blows: what the flow calls, and the player's head at the latest
// sample (which way he sees the one he hits).
Cues cues{CueConfig{}};
Vec3 headAt{};
// The enemy his next punch goes to: the one a blow locked him onto, else the
// one he looks at within a strike's reach (web_strike.hpp's Lock).
Lock lock{LockConfig{}};
// The enemies his blows landed on lately, each with where his chest was: one
// of them out of hit points is a knockout, and the player's.
struct Struck {
    uint64_t record{};
    // His own (game_targets::Candidate::handle): the record is another's after him.
    uint32_t handle{};
    Vec3 chest{};
    float age{};
    // The blows the game has not taken off him yet, and how much it takes off
    // him for each point they ask.
    DamageScale::Pending pending{};
    // The latest put him out (knocksOut), and is counted.
    bool counted{};
    DamageScale::Enemy scale{};
};
std::vector<Struck> struckLately;
// What the game makes of a blow's damage (web_strike.hpp), and how soon after
// one it has taken it (a frame or two): what goes off him later is not its doing.
DamageScale damageScale;
constexpr float damageWait = .25f;
// The enemies a blocked blow made flinch lately, and when (GetTickCount64; touchBlocked).
struct Touched {
    uint64_t record{};
    ULONGLONG at{};
};
std::vector<Touched> touched;
// The counters enemies have begun (the repeated blocked punches' answer) that have not reached the hero yet,
// and when each does (GetTickCount64).
struct Retaliation {
    uint64_t record{};
    ULONGLONG due{};
};
std::vector<Retaliation> retaliations;
// SpidyDodgeLive's count of the hero's dodges when the last frame looked (game_dodge::begun).
uint64_t dodgesSeen{};
constexpr float struckSeconds = 3, chestHeight = 1.3f;
std::vector<FightTarget> enemies;
struct Near {
    uint64_t record{}, machine{};
};
std::vector<Near> nearby;
struct Launch {
    uint64_t record{}, machine{};
    uint32_t handle{}; // his own, as Struck's
    Vec3 velocity{};
    float age{};
    int writes{};
    // The blow put him out (knocksOut); since he was down; and since he was
    // given the rest (below 0: not yet).
    bool out{};
    float down{}, ended = -1;
    DamageScale::Enemy scale{};
};
std::vector<Launch> launches;
// Knocked out, and on his way down.
bool leaving(const game_targets::Candidate& c) {
    return std::any_of(launches.begin(), launches.end(), [&](const Launch& l) {
        return l.record == c.record && l.handle == c.handle && l.out;
    });
}
Player fighter;
Strikes tally;
// Spider-Sense (spider_sense.hpp): the attacks the game warned the hero of
// at the latest sample, the counters made at them, and what the session
// report and the headset read of them (game_sense::Data). A counter's
// attacker is the strike's mark for a moment after the fist goes out, so the
// strike it opens flies to him whomever the player was locked onto.
SpiderSense sense{SpiderSenseConfig{}};
std::vector<SenseThreat> threats;
std::vector<uint32_t> threatStates; // each one's state in the manager
game_sense::Attack attacksRead[game_sense::attackSlots];
uint64_t senseManager{};
game_sense::Data senseTally;
uint64_t counterWish{};
float counterWishLeft{};
constexpr float counterWishSeconds = .15f;
// The warnings seen go off, by attacker and when the game warned: each
// counted once.
struct Warned {
    uint64_t attacker{};
    double at{};
};
std::array<Warned, 16> warnedLately{};
size_t nextWarned{};
// A thug's head is this high (above his feet, carried over to other bots
// by their size), his middle this.
constexpr float headHeight = 1.75f, middleHeight = 1, headJoint = .12f;
// A fist this much wider meets an enemy (PunchTarget::assist), the marked one
// more: thrown at him it is his, though his chest leaned away from it.
constexpr float assist = .05f, markedAssist = .14f;
// With nobody marked, a fist takes an enemy it is thrown at from this near.
constexpr float unmarkedReach = 5;
// A counter's blow sends him off along it this fast (real m/s; a heavy
// blow's 9-14, DeliveryConfig) and this fast up, and hits this much harder.
constexpr float counterSpeed = 11, counterLift = 3, counterDamage = 1.25f;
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
template <class F> void publish(F change) {
    AcquireSRWLockExclusive(&output);
    InterlockedIncrement64(&SpidyPunchData.sequence);
    change(SpidyPunchData);
    const auto bodies = native_bodies::counters();
    SpidyPunchData.issued = bodies.damages;
    SpidyPunchData.dropped = bodies.damageDropped;
    SpidyPunchData.unnamed = bodies.damageUnnamed;
    InterlockedIncrement64(&SpidyPunchData.sequence);
    ReleaseSRWLockExclusive(&output);
}
// The tally as it stands, with the strike's and the flow's state.
void publishStrikes(uint32_t status) {
    tally.status = status;
    tally.phase = static_cast<uint32_t>(strike.phase());
    tally.hand = static_cast<uint32_t>(strike.hand());
    tally.flow = static_cast<uint32_t>(flow.count());
    tally.enemies = static_cast<uint32_t>(enemies.size());
    tally.target = strike.phase() == WebStrike::Phase::Flying ? strike.target() : 0;
    tally.destination = strike.destination();
    tally.seconds = strike.elapsed();
    // The mark over the chest of the one the next punch would go to, with
    // what the flow calls.
    tally.cueTarget = 0;
    tally.cueWay = tally.cueFinisher = tally.cueLocked = 0;
    tally.cueLeft = 0;
    tally.locked = lock.locked() ? lock.target() : 0;
    tally.passedOver = strike.passedOver();
    std::copy(strike.refused().begin(), strike.refused().end(), tally.refused);
    tally.lastRefused = static_cast<uint32_t>(strike.lastRefused());
    for (const auto& e : enemies)
        if (lock.target() && e.id == lock.target()) {
            tally.cueTarget = e.id;
            tally.cueLocked = lock.locked();
            tally.cuePoint = e.heart();
            tally.cueWay = static_cast<uint32_t>(cues.cue().way);
            tally.cueFinisher = cues.cue().finisher;
            tally.cueLeft = cues.cue().way == CueWay::None ? 1.f : flow.left();
        }
    AcquireSRWLockExclusive(&output);
    // Odd while it changes, as a reader outside the game expects.
    tally.sequence = InterlockedIncrement64(&SpidyStrikeData.sequence);
    SpidyStrikeData = tally;
    InterlockedIncrement64(&SpidyStrikeData.sequence);
    ReleaseSRWLockExclusive(&output);
}
void resetFight() {
    punches.reset();
    turnSeen = false;
    strike.cancel();
    flow.reset();
    cues.clear();
    lock.clear();
    struckLately.clear();
    touched.clear();
    retaliations.clear();
    enemies.clear();
    nearby.clear();
    launches.clear();
    damageScale.reset();
    fighter = {};
    sense.reset();
    threats.clear();
    threatStates.clear();
    senseManager = 0;
    counterWish = 0;
    counterWishLeft = 0;
}
// The warnings the game's HeroDodgeManager holds for the player now, with
// where each attacker is: a bot's feet and size from the target watch, else
// his actor record's place. A new one goes into the census.
void readSense(const Vec3& chest) {
    threats.clear();
    threatStates.clear();
    ++senseTally.samples;
    uint32_t n{};
    double now{};
    if (!fighter.record || !game_sense::read(base, fighter.record, senseManager, attacksRead, n, now)) {
        senseTally.faults += fighter.record != 0;
        senseTally.manager = 0;
        senseTally.attacks = 0;
        return;
    }
    if (senseManager != senseTally.manager)
        ++senseTally.managers;
    senseTally.manager = senseManager;
    ++senseTally.read;
    senseTally.now = now;
    senseTally.attacks = n;
    senseTally.mostAttacks = std::max(senseTally.mostAttacks, n);
    for (uint32_t i = 0; i < n; ++i) {
        const auto& a = attacksRead[i];
        if (!(a.state & game_sense::warnedState) || !std::isfinite(a.warnAt))
            continue;
        const uint64_t record = game_sense::actorOf(base, a.handle);
        Vec3 feet{};
        game_targets::Size size{};
        game_targets::Joints joints{};
        bool placed{}, posed{};
        for (const auto& b : bots)
            if (record && b.record == record) {
                placed = game_targets::position(b, feet);
                posed = placed && game_targets::joints(b, joints);
                size = b.size;
                break;
            }
        if (!record || (!placed && !game_sense::positionOf(record, feet))) {
            ++senseTally.unknown;
            continue;
        }
        SenseThreat t;
        t.attacker = record;
        // The joint of his head is where it sits on the neck.
        t.head = posed ? joints.head + Vec3{0, headJoint, 0} : feet + Vec3{0, size.height(headHeight), 0};
        t.middle = posed ? (joints.chest + joints.pelvis) * .5f : feet + Vec3{0, size.height(middleHeight), 0};
        t.timed = std::isfinite(a.impactAt) && a.impactAt >= 0;
        t.toImpact = t.timed ? static_cast<float>(a.impactAt - now) : 0.f;
        t.warned = std::max(static_cast<float>(now - a.warnAt), 0.f);
        t.flags = a.flags;
        // Nothing the manager would hold for long: a minute-old warning or
        // one whose blow is a minute off is something else.
        if (t.warned > 60 || (t.timed && std::abs(t.toImpact) > 60)) {
            ++senseTally.unknown;
            continue;
        }
        threats.push_back(t);
        threatStates.push_back(a.state);
        // A warning not seen go off before: counted, by what it asks for,
        // and into the census with how long it gave the player.
        const bool known = std::any_of(warnedLately.begin(), warnedLately.end(), [&](const Warned& w) {
            return w.attacker == record && std::abs(w.at - a.warnAt) < 1e-3;
        });
        if (!known) {
            warnedLately[nextWarned++ % warnedLately.size()] = {record, a.warnAt};
            ++senseTally.warnings;
            const auto asked = answerOf(t.flags, length(t.middle - chest), sense.config());
            ++senseTally.asked[static_cast<size_t>(asked) & 3];
            const float lead = t.timed ? t.warned + std::max(t.toImpact, 0.f) : -1.f;
            size_t slot = 8;
            for (size_t c = 0; c < 8; ++c)
                if (senseTally.censusCounts[c] && senseTally.censusFlags[c] == t.flags) {
                    slot = c;
                    break;
                } else if (!senseTally.censusCounts[c] && slot == 8) {
                    slot = c;
                }
            if (slot < 8) {
                senseTally.censusFlags[slot] = t.flags;
                ++senseTally.censusCounts[slot];
                senseTally.censusLead[slot] = std::max(senseTally.censusLead[slot], lead);
            }
        }
    }
}
// The bot of the target watch with this actor record, null for none (game_guard).
const game_targets::Candidate* botOf(uint64_t record) {
    for (const auto& b : bots)
        if (b.record == record)
            return &b;
    return nullptr;
}
// The one it was, null where the record is another's by now: a load or a wave
// gives an enemy who is gone's to the next one, or to a civilian.
const game_targets::Candidate* botOf(uint64_t record, uint32_t handle) {
    const auto* bot = botOf(record);
    return bot && bot->handle == handle ? bot : nullptr;
}
// He is in the middle of an attack the game warned the hero of. His guard holds then too: a blocked blow
// staggers him only with guard.txt's `touch on` (touchBlocked), and otherwise he finishes his attack, blocked
// all the same.
bool attackingNow(uint64_t record) {
    for (const auto& t : threats)
        if (t.attacker == record && standing(t, sense.config()))
            return true;
    return false;
}
// A blocked blow does nothing to the enemy and counts for nothing in the flow (endCombo). With guard.txt's
// `touch on` (off by default) he reacts to it all the same: the game's smallest hit reaction (Twitch) with
// next to no damage, so the blow is seen to meet him - or, when he is in the middle of an attack, the game's
// Stagger, which stops the attack if the game's reaction lets it. Once in touchGap for each enemy. Left off,
// his arms come up instead (guard_pose.hpp: the mod's own pose, jolted by the blow) and an attacker finishes
// his attack, blocked all the same.
constexpr float interruptStagger = 2.f;
constexpr float touchDamage = .01f, touchKnock = 1.f;
constexpr ULONGLONG touchGap = 450, touchMemory = 5000;
void touchBlocked(const game_targets::Candidate& bot, const PunchEvent& e, bool attacking) {
    if (!game_guard::touchWanted())
        return;
    const ULONGLONG now = GetTickCount64();
    for (auto it = touched.begin(); it != touched.end();) {
        if (now - it->at > touchMemory)
            it = touched.erase(it);
        else
            ++it;
    }
    const auto found = std::find_if(touched.begin(), touched.end(),
                                    [&](const Touched& t) { return t.record == bot.record; });
    if (found != touched.end()) {
        if (now - found->at < touchGap)
            return;
        found->at = now;
    } else if (touched.size() < 64) {
        touched.push_back({bot.record, now});
    }
    Vec3 way = e.direction;
    way.y = 0;
    if (length(way) < .1f) {
        way = e.point - fighter.feet;
        way.y = 0;
    }
    way = length(way) > 1e-3f ? normalized(way) : Vec3{0, 0, -1};
    native_bodies::Damage request;
    request.victim = bot.record;
    request.damager = fighter.record;
    request.point = e.point;
    request.direction = way;
    request.normal = way * -1.f;
    request.amount = touchDamage;
    request.type = 1; // kMelee
    if (attacking) {
        request.knockback = static_cast<int32_t>(Knockback::Stagger);
        request.knockbackAmount = interruptStagger;
    } else {
        request.knockback = static_cast<int32_t>(Knockback::Twitch);
        request.knockbackAmount = touchKnock;
    }
    native_bodies::damage(request);
}
// A blow a guard stops ends the combo: the flow's count starts over and the call standing (left, right, up or
// down, web_strike.hpp's Cues) is gone, so the headset takes the arrow and the count down with the BLOCKED
// mark, and the next blow that lands is the first of a new flow. A flow with nothing in it and no call
// standing has nothing to end, and the log says nothing of it.
void endCombo(const game_targets::Candidate& bot) {
    const int blows = flow.count();
    const CueWay called = cues.cue().way;
    if (blows <= 0 && called == CueWay::None)
        return;
    flow.reset();
    cues.clear();
    char line[160];
    std::snprintf(line, sizeof(line), "COMBO #%u a blocked blow ended the combo (%d blow(s) in it%s)",
                  bot.handle & 0xfffff, blows, called != CueWay::None ? ", a call standing" : "");
    game_guard::log(line);
}
void blockedBlow(const game_targets::Candidate& bot, const PunchEvent& e, bool attacking) {
    ++tally.blocked;
    endCombo(bot);
    touchBlocked(bot, e, attacking);
    // Off the ground and on no web, the player stays up for the next blow.
    if (!fighter.grounded && !fighter.swinging)
        strike.hangOn(false);
}
// The guard's answer to blocked punches in a row, as the base game's guarding enemies have it: he swings at
// the hero, and it does no damage - it only staggers him. The swing is seen (guard_pose.hpp: the headset side
// poses his arm when the guard module says it began); it reaches the hero contactSeconds after it began, if
// the hero is still within his reach and his guard has not been opened by then (a gadget, a dodge over him:
// no counter), and then the game gets a stagger-level hit on the hero from the enemy with next to nothing of
// damage in it - the game's own hit reaction does the rest.
constexpr float retaliateDamage = .01f, retaliateKnock = 1.f, retaliateReach = 2.4f;
constexpr ULONGLONG retaliateStale = 1500;
void scheduleCounter(const game_targets::Candidate& bot) {
    if (retaliations.size() >= 8)
        retaliations.erase(retaliations.begin());
    retaliations.push_back(
        {bot.record, GetTickCount64() + static_cast<ULONGLONG>(guard_pose::contactSeconds * 1000.0)});
}
void answerCounters() {
    if (retaliations.empty())
        return;
    const ULONGLONG now = GetTickCount64();
    for (auto it = retaliations.begin(); it != retaliations.end();) {
        if (now < it->due) {
            ++it;
            continue;
        }
        const Retaliation due = *it;
        it = retaliations.erase(it);
        const auto* bot = botOf(due.record);
        Vec3 feet{};
        if (now - due.due > retaliateStale || !bot || !fighter.record || !fighter.grounded ||
            !game_targets::position(*bot, feet) || !game_guard::holds(*bot))
            continue;
        Vec3 way = fighter.feet - feet;
        way.y = 0;
        const float apart = length(way);
        if (apart > retaliateReach)
            continue;
        way = apart > 1e-3f ? way / apart : Vec3{0, 0, 1};
        native_bodies::Damage request;
        request.victim = fighter.record;
        request.damager = bot->record;
        request.point = fighter.feet + Vec3{0, strike.config().chest, 0};
        request.direction = way;
        request.normal = way * -1.f;
        request.amount = retaliateDamage;
        request.type = 1; // kMelee
        request.knockback = static_cast<int32_t>(Knockback::Stagger);
        request.knockbackAmount = retaliateKnock;
        if (native_bodies::damage(request))
            game_guard::counterLanded(*bot);
    }
}
// A counter's break: the game's flinch for the attacker the moment the fist
// goes out at him, so his blow never comes; the blow that lands on him next
// is the counter's (land()).
void breakAttack(const SpiderSense::Counter& c, Vec3 head) {
    native_bodies::Damage request;
    request.victim = c.attacker;
    request.damager = fighter.record;
    request.point = c.point;
    Vec3 way = c.point - head;
    way.y = 0;
    request.direction = length(way) > 1e-3f ? normalized(way) : Vec3{0, 0, -1};
    request.normal = request.direction * -1.f;
    request.amount = fighter.halfPunchDamage ? .5f : 1.f;
    request.type = 1; // kMelee
    request.knockback = static_cast<int32_t>(Knockback::Knockback);
    request.knockbackAmount = 3;
    if (native_bodies::damage(request)) {
        ++senseTally.breaks;
        // A guard's attack is broken, and the punch that follows is blocked all the same: the state this
        // knockback gives him is the mod's own, and does not open his guard to it (game_guard::own).
        if (const auto* bot = botOf(c.attacker))
            game_guard::own(*bot);
    }
}
void noteCounter(const SpiderSense::Counter& c, bool thrown) {
    (thrown ? senseTally.thrown : senseTally.landed) += 1;
    senseTally.perfect += c.perfect;
    senseTally.lastCounter = c.attacker;
    senseTally.lastPoint = c.point;
    senseTally.lastLeft = c.left;
    senseTally.lastHand = c.hand >= 0 ? static_cast<uint32_t>(c.hand) : 2u;
}
// The warnings standing now, the soonest blow first, for the headset.
void publishSense(uint32_t status, Vec3 chest) {
    senseTally.status = status;
    std::vector<const SenseThreat*> shown;
    for (const auto& t : threats)
        if (standing(t, sense.config()))
            shown.push_back(&t);
    std::sort(shown.begin(), shown.end(), [](const SenseThreat* a, const SenseThreat* b) {
        return (a->timed ? a->toImpact : 1e3f) < (b->timed ? b->toImpact : 1e3f);
    });
    senseTally.count = static_cast<uint32_t>(std::min<size_t>(shown.size(), std::size(senseTally.threats)));
    for (uint32_t i = 0; i < std::size(senseTally.threats); ++i) {
        auto& out = senseTally.threats[i];
        out = {};
        if (i >= senseTally.count)
            continue;
        const auto& t = *shown[i];
        out.attacker = t.attacker;
        out.head = t.head;
        out.middle = t.middle;
        out.toImpact = t.toImpact;
        out.warned = t.warned;
        out.flags = t.flags;
        out.state = threatStates[static_cast<size_t>(&t - threats.data())];
        out.answer = static_cast<uint8_t>(answerOf(t.flags, length(t.middle - chest), sense.config()));
        out.timed = t.timed;
        out.countered = sense.countered(t.attacker);
        out.left = senseLeft(t);
    }
    game_sense::publish(senseTally);
}
// The point his last blow left him (knocksOut), where no fall took it: a blow
// that floors him, from the way he flew.
void finish(Launch& l) {
    l.ended = 0;
    const auto* bot = botOf(l.record, l.handle);
    float health{};
    if (!bot || !game_targets::fighting(base, *bot) || !game_targets::health(*bot, health))
        return;
    Vec3 feet{}, way{l.velocity.x, 0, l.velocity.z};
    game_targets::position(*bot, feet);
    way = length(way) > .1f ? normalized(way) : Vec3{0, -1, 0};
    native_bodies::Damage request;
    request.victim = l.record;
    request.damager = fighter.record;
    request.point = feet + Vec3{0, bot->size.height(1), 0};
    request.direction = way;
    request.normal = way * -1.f;
    request.amount = (health + 1) * 2 / damageScale.of(l.scale, false);
    request.type = 1; // kMelee
    request.knockback = static_cast<int32_t>(Knockback::Knockdown);
    request.knockbackAmount = 2;
    tally.finished += native_bodies::damage(request) != 0;
}
// The thugs' flights that wait for a blow's velocity, and the ones the blow
// has knocked out until they are down.
void steerFlights(float seconds) {
    for (auto it = launches.begin(); it != launches.end();) {
        it->age += seconds;
        bool done{};
        if (it->ended >= 0) {
            const auto* bot = botOf(it->record, it->handle);
            it->ended += seconds;
            done = it->ended >= outLast || !bot || !game_targets::up(base, *bot);
        } else if (native_bodies::flung(it->machine)) {
            if (it->writes < flightWrites) {
                native_bodies::fling(it->machine, it->record, it->velocity, false);
                tally.flown += !it->writes;
                ++it->writes;
            }
            if (!it->out)
                done = it->writes >= flightWrites;
            else if (it->age >= longestFlight)
                finish(*it);
        } else if (it->writes) {
            // Down again already.
            it->down += seconds;
            const auto* bot = it->out ? botOf(it->record, it->handle) : nullptr;
            if (!bot || !game_targets::up(base, *bot))
                done = true;
            else if (it->down >= downWait)
                finish(*it);
        } else if (it->age >= (it->out ? outWait : flightWait)) {
            ++tally.unflown;
            if (it->out) {
                finish(*it);
            } else {
                native_bodies::fling(it->machine, it->record, it->velocity);
                done = true;
            }
        }
        it = done ? launches.erase(it) : it + 1;
    }
}
// The player's knockouts: an enemy one of his blows landed on lately who is
// up no longer (game_targets::up: out of hit points, or in one of the game's
// states for a bot who is down).
void knockouts(float seconds) {
    for (auto it = struckLately.begin(); it != struckLately.end();) {
        it->age += seconds;
        const auto* bot = botOf(it->record, it->handle);
        bool out{};
        if (bot) {
            // What the game took for the latest blow's damage; not from the
            // last he had, of which it was more.
            if (float now{}; it->pending.blows && game_targets::health(*bot, now)) {
                const bool taken = now < it->pending.health - .01f;
                if (taken && now > 0)
                    damageScale.saw(it->scale, it->pending, it->pending.health - now);
                if (taken || it->age > damageWait)
                    it->pending = {};
            }
            out = !game_targets::up(base, *bot);
            Vec3 feet{};
            game_targets::Joints joints{};
            if (!out && game_targets::joints(*bot, joints))
                it->chest = joints.chest;
            else if (!out && game_targets::position(*bot, feet))
                it->chest = feet + Vec3{0, bot->size.height(chestHeight), 0};
        }
        if (out && !it->counted) {
            ++tally.knockouts;
            tally.knockoutPoint = it->chest;
        }
        it = out || !bot || it->age > struckSeconds ? struckLately.erase(it) : it + 1;
    }
}
// One blow, a fist's or a strike's, into the flow and to the game.
void land(PunchEvent e, bool byStrike) {
    // Put out by the other fist in this very sample, he is on his way.
    const auto* victim = botOf(e.target);
    if (victim && leaving(*victim))
        return;
    uint64_t machine{};
    for (const auto& n : nearby)
        if (n.record == e.target)
            machine = n.machine;
    const bool airborne = machine && native_bodies::flung(machine);
    // A thug the web is bringing to the player is his to hit from here.
    game_grab::struck(e.target);
    // He is the one from here on, and his knockout would be this blow's.
    lock.take(e.target);
    // The guard judges the blow first (game_guard). Whether it is a Spider-Sense counter's is known before,
    // and a guard stops that too, as it stops a blow at an enemy in the middle of an attack: he guards then
    // as well. A blocked blow ends here: nothing lands, and the combo is over (blockedBlow: endCombo).
    std::optional<SpiderSense::Counter> made;
    const bool counterBlow =
        sense.blow(e.target, threats, fighter.feet + Vec3{0, strike.config().chest, 0}, made);
    guards::Outcome guarded{};
    if (const auto* bot = botOf(e.target)) {
        game_guard::Strike hit;
        hit.hand = static_cast<uint32_t>(e.hand);
        hit.strength = e.strength;
        hit.grounded = fighter.grounded;
        hit.attacking = attackingNow(e.target);
        hit.point = e.point;
        // A swing kick - a dive's blow, whose hand is WebStrike::diveHand - goes through a baton's guard
        // (game_guard).
        hit.kick = byStrike && e.hand == WebStrike::diveHand;
        guarded = game_guard::blow(*bot, hit);
        if (guarded.verdict == guards::Verdict::Blocked) {
            blockedBlow(*bot, e, hit.attacking);
            if (guarded.retaliates)
                scheduleCounter(*bot);
            return;
        }
    }
    {
        Vec3 chest = e.point;
        for (const auto& enemy : enemies)
            if (enemy.id == e.target)
                chest = enemy.heart();
        const auto known = std::find_if(struckLately.begin(), struckLately.end(),
                                        [&](const Struck& s) { return s.record == e.target; });
        Struck now{e.target, victim ? victim->handle : 0, chest};
        if (known != struckLately.end()) {
            if (known->handle == now.handle) {
                now.pending = known->pending;
                now.scale = known->scale;
            }
            *known = now;
        } else {
            struckLately.push_back(now);
        }
    }
    // What the flow calls, and whether this blow answers it. A web strike's
    // blow goes straight at him: what answers is the fist that opened it,
    // and he then goes the way that fist went.
    const Cue before = cues.cue();
    const Vec3 went = byStrike ? strike.direction() : e.direction;
    const bool called = fighter.combatVisuals && cues.answers(went, e.point - headAt);
    if (!fighter.combatVisuals && byStrike) {
        // Keep the player's upward/downward swing when the strike arrives.
        const auto swung = punches.blow(went, e.speed);
        e.direction = swung.direction;
        e.knockback = swung.knockback;
    }
    if (called && byStrike)
        e.direction = normalized(went);
    tally.called += called;
    tally.strikeCalled += called && byStrike;
    tally.missedCalls += fighter.combatVisuals && !byStrike && !called && before.way != CueWay::None;
    // The flow's finisher must be called: a blow that would be it and
    // answers no such call is a plain one that leaves him standing, to be
    // called on, and the count stays.
    const bool uncalled =
        fighter.combatVisuals && flow.finisher(flow.count() + 1) && !(called && before.finisher);
    if (uncalled)
        flow.keep();
    const int count = uncalled ? flow.count() : flow.hit();
    auto d = deliver(e, airborne, count, flow, DeliveryConfig{.halfDamage = fighter.halfPunchDamage},
                     called ? before.way : CueWay::None, cues.config().damage, !fighter.combatVisuals);
    if (uncalled && (d.fly || d.knockback >= Knockback::Knockdown)) {
        d.kind = BlowKind::Hit;
        d.kinetic = d.fly = false;
        d.knockback = Knockback::Knockback;
        d.velocity = {};
    }
    // A counter's blow (spider_sense.hpp): the one after a fist thrown at him
    // while his warning stood, or one that lands while it stands and so
    // counters him itself. It sends him flying, whatever the flow says.
    if (counterBlow) {
        if (made)
            noteCounter(*made, false);
        ++senseTally.counterBlows;
        if (d.kind == BlowKind::Hit && (fighter.combatVisuals || verticalBlow(e, airborne) != CueWay::Down)) {
            Vec3 along = e.direction;
            along.y = 0;
            along = length(along) > 1e-3f ? normalized(along) : Vec3{0, 0, -1};
            d.kind = BlowKind::Heavy;
            d.kinetic = d.fly = true;
            d.knockback = Knockback::FlyBack;
            d.velocity = along * counterSpeed + Vec3{0, counterLift, 0};
        }
        d.damage *= counterDamage;
    }
    // One that sends him flying is as strong as the hero too (DamageScale).
    if (d.kinetic)
        d.damage *= damageScale.strength();
    // The flow's next call: the one that stands, or after an answer another way.
    if (fighter.combatVisuals)
        tally.calls += cues.call(flow.count(), flow.finisher(flow.count() + 1), called,
                                 static_cast<uint32_t>((tally.blows + 1) * 2654435761u >> 13));
    // The one that puts him out sends him flying, and is his knockout. (Not a
    // boss: the game ends those its own way.)
    const auto known = std::find_if(struckLately.begin(), struckLately.end(),
                                    [&](const Struck& s) { return s.record == e.target; });
    float health{};
    const bool measured = victim && game_targets::health(*victim, health) && health > 0;
    const auto taken = known != struckLately.end() ? known->scale : DamageScale::Enemy{};
    const auto pending = known != struckLately.end() ? known->pending : DamageScale::Pending{};
    // What the other fist left him, where the game has not taken that yet.
    const float left = damageScale.after(taken, pending, health);
    const bool out = measured && machine && !(victim->traits & game_targets::boss) &&
                     knocksOut(d, e, left, damageScale.of(taken, d.kinetic), damageScale.of(taken, true));
    if (out) {
        ++tally.knockouts;
        ++tally.sentOff;
        tally.knockoutPoint = known != struckLately.end() ? known->chest : e.point;
    }
    if (measured && known != struckLately.end()) {
        known->counted = out;
        auto& p = known->pending;
        if (!p.blows || health < p.health - .01f)
            p = {health};
        (d.kinetic ? p.flying : p.plain) += d.damage;
        ++p.blows;
    }
    native_bodies::Damage request;
    request.victim = e.target;
    request.damager = fighter.record;
    request.point = e.point;
    request.direction = e.direction;
    request.normal = e.direction * -1.f;
    request.amount = d.damage;
    if (d.kinetic) {
        request.type = 7; // kKinetic
        request.knockback = static_cast<int32_t>(Knockback::FlyBack);
        request.knockbackAmount = flingAmount;
        request.impulse = flingImpulse;
    } else {
        request.type = 1; // kMelee
        request.knockback = static_cast<int32_t>(d.knockback);
        request.knockbackAmount = 2 + 6 * e.strength;
    }
    // The Focus the game's own blow earns, in the air its air blow's: the
    // request alone earns none (game_focus.hpp). And the game's own melee
    // impact on him (game_sound.hpp): where it landed, as hard as the headset
    // grades it (a jab light, a firm blow medium, heavy, a finisher extreme),
    // the flow's count, in the air or not, a fist or a web strike.
    if (native_bodies::damage(request)) {
        game_focus::earn(fighter.record,
                         fighter.grounded ? game_focus::Kind::meleeDefault : game_focus::Kind::meleeAir);
        game_sound::Blow sound;
        sound.intensity = d.kind == BlowKind::Finisher        ? 4
                          : d.kind != BlowKind::Hit || called ? 3
                          : e.strength >= .35f                ? 2
                                                              : 1;
        for (const auto& enemy : enemies)
            if (enemy.id == e.target)
                sound.location = game_sound::locationOf(e.point.y - enemy.feet.y, enemy.height);
        sound.combo = static_cast<uint8_t>(std::clamp(count - 1, 0, 5));
        sound.air = !fighter.grounded;
        sound.webStrike = byStrike;
        game_sound::blow(fighter.record, e.target, sound);
    }
    if (d.fly && machine) {
        const auto waiting = std::find_if(launches.begin(), launches.end(),
                                          [&](const Launch& l) { return l.record == e.target; });
        Launch sent{e.target, machine, victim ? victim->handle : 0, d.velocity};
        sent.out = out;
        sent.scale = taken;
        if (waiting != launches.end())
            *waiting = sent;
        else
            launches.push_back(sent);
    }
    // Off the ground and on no web, the player stays up for the next blow.
    if (!fighter.grounded && !fighter.swinging)
        strike.hangOn(false);
    ++tally.blows;
    tally.heavies += d.kind == BlowKind::Heavy;
    tally.launches += d.kind == BlowKind::Launch;
    tally.juggles += d.kind == BlowKind::Juggle;
    tally.slams += d.kind == BlowKind::Slam;
    tally.finishers += d.kind == BlowKind::Finisher;
    // Where it is shown: a fist's, where it met him; a strike's, whose point is
    // on the line from the player's chest and an arm's thickness short of him,
    // at his chest itself (game_xr brings it to the front of it).
    tally.lastPoint = e.point;
    for (const auto& enemy : enemies)
        if (byStrike && enemy.id == e.target)
            tally.lastPoint = enemy.heart();
    tally.lastDirection = e.direction;
    tally.lastStrength = e.strength;
    tally.lastDamage = d.damage;
    tally.lastKind = static_cast<uint32_t>(d.kind);
    tally.lastCount = static_cast<uint32_t>(count);
    tally.lastHand = static_cast<uint32_t>(e.hand);
    tally.lastStrike = byStrike;
    tally.lastCalled = called;
}
} // namespace

uint32_t game_punch::start(uintptr_t gameBase) {
    AcquireSRWLockExclusive(&lifecycle);
    uint32_t result{};
    if (!enabled) {
        base = gameBase;
        // The damage requests' main-thread hook; the web grab may have
        // started it already.
        result = native_bodies::start(base);
        if (!result) {
            AcquireSRWLockExclusive(&updating);
            resetFight();
            tally = {};
            senseTally = {};
            warnedLately = {};
            ReleaseSRWLockExclusive(&updating);
            // The guards (game_guard): their rules file is read before the first scan reads the classes.
            game_guard::start(base);
            dodgesSeen = game_dodge::begun();
            watch.start(base, 1u << static_cast<unsigned>(game_targets::Kind::bot));
            enabled = true;
        }
        publish([&](Data& d) {
            const auto sequence = d.sequence;
            d = {};
            d.sequence = sequence;
            d.status = result ? 3 : 1;
            d.error = result;
        });
        publishStrikes(result ? 3 : 1);
        publishSense(result ? 3 : 1, {});
    }
    ReleaseSRWLockExclusive(&lifecycle);
    return result;
}
uint32_t game_punch::stop() {
    AcquireSRWLockExclusive(&lifecycle);
    enabled = false;
    // An update in flight finishes first.
    AcquireSRWLockExclusive(&updating);
    resetFight();
    publishStrikes(0);
    publishSense(0, {});
    ReleaseSRWLockExclusive(&updating);
    watch.stop();
    game_guard::stop();
    publish([](Data& d) { d.status = 0; });
    ReleaseSRWLockExclusive(&lifecycle);
    return 0;
}
bool game_punch::running() {
    return enabled.load(std::memory_order_relaxed);
}
float game_punch::worldScale() {
    double clock{};
    if (!base || !read(base + game_time::clockScaleRva, &clock, sizeof(clock)) || !std::isfinite(clock) || clock <= 0)
        return 1;
    return static_cast<float>(std::clamp(clock, .05, 1.));
}
Opened game_punch::update(float seconds, const Input& in, const Player& player, const WorldQueries& world) {
    Opened opened;
    if (!enabled.load(std::memory_order_relaxed) || seconds <= 0 || !TryAcquireSRWLockShared(&updating))
        return opened;
    struct Release {
        ~Release() {
            ReleaseSRWLockShared(&updating);
        }
    } release;
    if (!enabled)
        return opened;
    watch.current(bots);
    fighter = player;
    // The guards (game_guard) from the bots as they stand: the hit points of the ones with a guard, the dodge
    // over them, and how fast each enemy comes at the hero (a runner guards), in the world's time - the
    // game's time scale is told.
    game_guard::watch(bots, player.feet, worldScale());
    // A guard's counter that has arrived staggers the hero.
    answerCounters();
    // A dodge of the hero's that has begun since the last frame carries him over or past the enemies, and
    // opens their guards.
    if (const uint64_t begun = game_dodge::begun(); begun != dodgesSeen) {
        if (begun > dodgesSeen)
            game_guard::dodgeBegan(player.feet);
        dodgesSeen = begun;
    }
    // The fist: the knuckles, fistAhead along the hand from its web shooter
    // (the swing input's aim, webShooter: the nozzle, 2.5 cm further back
    // since October 18, which this keeps the fist clear of); its motion
    // relative to the player is the grip relative to the head, turned from
    // tracking space.
    constexpr float fistAhead = .155f;
    std::array<PunchHand, 2> hands{};
    const Quat toWorld = trackingTurn(in);
    // A snap or smooth turn, or a flip, since the last sample turned the
    // hands with the player: no punch in it.
    if (std::isfinite(in.trackingYaw)) {
        if (turnSeen)
            punches.turn(toWorld * lastTurn.conjugate());
        lastTurn = toWorld;
        turnSeen = true;
    }
    // The head: each tracked hand's place, less where it is from the head.
    Vec3 head{};
    int tracked{};
    for (int i = 0; i < 2; ++i) {
        const auto& h = in.hands[i];
        hands[i] = {in.focused && h.tracked, h.aim.position + h.aim.orientation.rotate({0, 0, -fistAhead}),
                    toWorld.rotate(h.gripRelativeToHead), ((player.busy >> i) & 1) != 0};
        if (hands[i].tracked) {
            head += hands[i].fist - hands[i].relative;
            ++tracked;
        }
    }
    head = tracked ? head / static_cast<float>(tracked) : player.feet + Vec3{0, 1.6f, 0};
    headAt = head;
    inReach.clear();
    enemies.clear();
    nearby.clear();
    const Vec3 chest = player.feet + Vec3{0, strike.config().chest, 0};
    const float striking = strike.config().maxDistance + beyondReach;
    for (const auto& b : bots) {
        Vec3 feet{};
        // No civilian and no officer: a fist goes through them. Nor a thug of
        // a later wave, waiting unseen where he will appear, nor one knocked
        // out (or flying off from the blow that did it), nor one something else
        // moves (a car's seat, a cinematic: game_targets::held).
        if (!game_targets::fighting(base, b) || leaving(b) || !game_targets::position(b, feet))
            continue;
        const float bottom = b.size.height(0), top = b.size.height(botHeight);
        const Vec3 middle = feet + Vec3{0, b.size.height(1), 0};
        bool close{};
        for (const auto& h : hands)
            close |= h.tracked && length(h.fist - middle) < reach + std::max(0.f, top - bottom - botHeight);
        const bool ranged = length(middle - chest) <= striking;
        if ((!close && !ranged) || !game_targets::live(base, b))
            continue;
        PunchTarget target{b.record, feet + Vec3{0, bottom, 0}, top - bottom, b.size.width(botRadius), assist};
        FightTarget foe{target.id, target.feet, target.height, target.radius,
                        b.machine && native_bodies::flung(b.machine)};
        // His body as his skeleton has it: his mark on his chest, and a fist
        // meets him where he lies or flies.
        game_targets::Joints joints{};
        if (game_targets::joints(b, joints)) {
            foe.posed = true;
            foe.pelvis = joints.pelvis;
            foe.chest = joints.chest;
            foe.head = joints.head;
            target.lying = foe.airborne || foe.down();
            target.low = joints.pelvis - (joints.chest - joints.pelvis);
            target.high = joints.head;
        }
        nearby.push_back({b.record, b.machine});
        if (close)
            inReach.push_back(target);
        if (ranged)
            enemies.push_back(foe);
    }
    // The attacks the game has warned the player of, before any blow of this
    // sample lands: a blow during a warning counters it.
    readSense(chest);
    // The enemy the next punch goes to: the one a blow locked the player
    // onto, else the one he looks at. A web that holds an enemy makes him
    // the one. And of those his blows landed on, the ones knocked out.
    for (const uint64_t held : player.holds)
        lock.take(held);
    lock.update(seconds, head, in.look, enemies);
    for (auto& t : inReach)
        if (lock.target() && t.id == lock.target())
            t.assist = markedAssist;
    knockouts(seconds);
    events.clear();
    punches.update(seconds, hands, inReach, events);
    flow.update(seconds);
    if (!fighter.combatVisuals || !flow.count())
        cues.clear();
    steerFlights(seconds);
    for (const auto& e : events) {
        // The swing that landed a punch opens no strike behind it.
        strike.spent(e.hand);
        land(e, false);
    }
    std::array<FightFist, 2> fists{};
    for (int i = 0; i < 2; ++i)
        fists[i] = {hands[i].tracked, hands[i].fist, punches.velocity(i), !hands[i].busy, player.holds[i],
                    in.hands[i].grip};
    const bool flying = strike.phase() == WebStrike::Phase::Flying;
    // Spider-Sense's counter: a fist thrown at an attacker whose warning asks
    // for one breaks his attack now (the game's flinch, unless the fist
    // already landed on him), and he is the one from here: the strike it
    // opens flies to him, whomever the player was locked onto. Arkham
    // Shadow's: "Batman instantly abandons his current target in favor of
    // countering the incoming punch".
    std::array<SenseFist, 2> senseFists{};
    for (int i = 0; i < 2; ++i)
        senseFists[i] = {hands[i].tracked && !hands[i].busy, hands[i].fist, punches.velocity(i)};
    counterWishLeft = std::max(counterWishLeft - seconds, 0.f);
    if (const auto c = sense.update(seconds, threats, senseFists, head, chest)) {
        noteCounter(*c, true);
        const auto struck = [&](const PunchEvent& e) { return e.target == c->attacker; };
        if (std::none_of(events.begin(), events.end(), struck))
            breakAttack(*c, head);
        lock.take(c->attacker);
        counterWish = c->attacker;
        counterWishLeft = counterWishSeconds;
    }
    // A strike goes to the marked enemy alone; a fist swung the way the flow
    // calls opens one at him too.
    StrikeWish wish;
    wish.target = lock.target();
    if (counterWishLeft > 0 && std::any_of(enemies.begin(), enemies.end(),
                                           [&](const FightTarget& e) { return e.id == counterWish; }))
        wish.target = counterWish;
    wish.freeDirections = !fighter.combatVisuals;
    if (fighter.combatVisuals)
        for (const auto& e : enemies)
            if (e.id == wish.target)
                wish.called = Cues::direction(cues.cue().way, e.heart() - head);
    // Nobody marked (he looks at nobody): a fist thrown at an enemy near the
    // player is meant for him all the same. Until December 31 it went to
    // nobody, 13 times in that day's session. (Without a look to mark by, from
    // an older headset module, the fist picks at any distance.)
    const bool looking = finite(in.look) && length(in.look) > .5f;
    wish.fight = !enemies.empty();
    wish.reach = looking ? unmarkedReach : 0.f;
    if (const auto strikeOpened = strike.open(seconds, fists, head, player.feet, enemies, world, wish)) {
        // The blow lands as the player arrives: not on the way, off a fist
        // the flight carries through him.
        punches.spend(strikeOpened->hand);
        lock.take(strikeOpened->target);
        opened = {true, strikeOpened->held};
        ++tally.opened;
        tally.swung += strikeOpened->called;
        tally.held += strikeOpened->held;
        tally.distance = strikeOpened->distance;
    } else if (const auto dove = strike.dive(player.velocity, player.grounded, head, player.feet, enemies, world,
                                             wish.target, punches.config())) {
        // His own flight into the marked enemy: a swing, a zip, a jump or a
        // fall that takes him at him fast, feet first (WebStrike::dive). The
        // webs let go; the rest of the way is the strike's.
        lock.take(dove->target);
        opened = {true, false};
        ++tally.opened;
        tally.distance = dove->distance;
    } else if (flying && strike.phase() == WebStrike::Phase::Idle) {
        ++tally.missed; // the player took no steps: perched, or held by the game
    }
    publish([&](Data& d) {
        d.status = 2;
        ++d.samples;
        d.punches += events.size();
        d.bots = static_cast<uint32_t>(inReach.size());
        for (int i = 0; i < 2; ++i) {
            d.hands[i].speed = punches.speed(i);
            d.hands[i].busy = (player.busy >> i) & 1;
        }
        for (const auto& e : events) {
            auto& h = d.hands[e.hand];
            ++h.punches;
            h.lastTarget = e.target;
            h.lastStrength = e.strength;
            h.lastKnockback = static_cast<uint32_t>(e.knockback);
            d.lastPoint = e.point;
            d.lastDirection = e.direction;
            d.lastDamage = e.damage;
            d.lastSpeed = e.speed;
        }
    });
    publishStrikes(2);
    publishSense(2, chest);
    return opened;
}
bool game_punch::fist(unsigned hand) {
    if (hand > 1 || !enabled.load(std::memory_order_relaxed) || !TryAcquireSRWLockShared(&updating))
        return false;
    const bool thrown = strike.throwing(static_cast<int>(hand));
    ReleaseSRWLockShared(&updating);
    return thrown;
}
uint64_t game_punch::marked() {
    if (!enabled.load(std::memory_order_relaxed) || !TryAcquireSRWLockShared(&updating))
        return 0;
    const uint64_t enemy = lock.target();
    ReleaseSRWLockShared(&updating);
    return enemy;
}
bool game_punch::lifting(Vec3 feet) {
    if (!enabled.load(std::memory_order_relaxed) || !TryAcquireSRWLockShared(&updating))
        return false;
    const bool up = strike.lifting(feet);
    ReleaseSRWLockShared(&updating);
    return up;
}
Flight game_punch::fly(float seconds, Vec3 feet, bool grounded, bool waiting) {
    Flight out;
    if (!enabled.load(std::memory_order_relaxed) || !TryAcquireSRWLockShared(&updating))
        return out;
    struct Release {
        ~Release() {
            ReleaseSRWLockShared(&updating);
        }
    } release;
    if (!enabled || strike.phase() == WebStrike::Phase::Idle)
        return out;
    if (waiting && strike.phase() == WebStrike::Phase::Flying) {
        strike.wait(seconds);
        if (strike.phase() == WebStrike::Phase::Idle) {
            ++tally.missed; // the game did not jump
            publishStrikes(2);
        }
        return out;
    }
    const FightTarget* target{};
    for (const auto& e : enemies)
        if (e.id == strike.target())
            target = &e;
    const bool flying = strike.phase() == WebStrike::Phase::Flying, diving = strike.diving();
    const int hand = strike.hand();
    const auto step = strike.step(seconds, feet, grounded, flying ? target : nullptr);
    out.drive = step.drive;
    out.velocity = step.velocity;
    if (step.landed && target) {
        // The blow: along the line from the chest to his middle, as fast as
        // the fist that opened the strike, and no weaker than a strike's.
        const Vec3 chest = feet + Vec3{0, strike.config().chest, 0};
        Vec3 way = normalized(target->heart() - chest);
        // A dive's: along the dive, the way the player came at him.
        if (length(way) < .5f || diving)
            way = strike.direction();
        auto e = punches.blow(way, std::max(strike.fistSpeed(),
                                            speedOf(punches.config(), strike.config().minStrength)));
        e.hand = hand;
        e.target = target->id;
        e.point = target->heart() - way * target->radius;
        punches.spend(hand);
        fighter.feet = feet;
        fighter.grounded = grounded;
        land(e, true);
        ++tally.landed;
    }
    tally.missed += step.missed;
    if (step.landed || step.missed)
        publishStrikes(2);
    return out;
}
void game_punch::hangInAir(float seconds) {
    if (!enabled.load(std::memory_order_relaxed) || !TryAcquireSRWLockShared(&updating))
        return;
    if (enabled && !fighter.grounded && !fighter.swinging)
        strike.hangOn(false, seconds);
    ReleaseSRWLockShared(&updating);
}
void game_punch::cancelStrike() {
    if (!TryAcquireSRWLockShared(&updating))
        return;
    if (strike.phase() != WebStrike::Phase::Idle) {
        tally.missed += strike.phase() == WebStrike::Phase::Flying;
        strike.cancel();
        publishStrikes(enabled ? 2u : 0u);
    }
    ReleaseSRWLockShared(&updating);
}
void game_punch::leaveFight() {
    if (!TryAcquireSRWLockShared(&updating))
        return;
    tally.missed += strike.phase() == WebStrike::Phase::Flying;
    // What his blows are worth is the hero's own, and goes with him.
    const auto worth = damageScale;
    resetFight();
    damageScale = worth;
    publishStrikes(enabled ? 2u : 0u);
    ReleaseSRWLockShared(&updating);
}
Data game_punch::data() {
    AcquireSRWLockShared(&output);
    auto out = SpidyPunchData;
    ReleaseSRWLockShared(&output);
    return out;
}
Strikes game_punch::strikes() {
    AcquireSRWLockShared(&output);
    auto out = SpidyStrikeData;
    ReleaseSRWLockShared(&output);
    return out;
}
extern "C" __declspec(dllexport) DWORD WINAPI SpidyPunchStart(void* input) {
    Config c{};
    if (!read(reinterpret_cast<uintptr_t>(input), &c, sizeof(c)) || c.magic != 0x53505543 || c.version != 1 ||
        c.bytes != sizeof(c) || c.pid != GetCurrentProcessId() ||
        c.base != reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)))
        return 9501;
    return game_punch::start(c.base);
}
extern "C" __declspec(dllexport) DWORD WINAPI SpidyPunchStop(void*) {
    return game_punch::stop();
}
extern "C" __declspec(dllexport) DWORD WINAPI SpidyPunchSample(void* out) {
    const auto sample = game_punch::data();
    __try {
        std::memcpy(out, &sample, sizeof(sample));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 9503;
    }
    return 0;
}
// The web strikes and the blows landed (game_punch::Strikes).
extern "C" __declspec(dllexport) DWORD WINAPI SpidyStrikeSample(void* out) {
    const auto sample = game_punch::strikes();
    __try {
        std::memcpy(out, &sample, sizeof(sample));
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 9503;
    }
    return 0;
}
// One blow straight to the game's DamageSystem, issued at the next physics
// step: 0 once the main thread has issued it.
extern "C" __declspec(dllexport) DWORD WINAPI SpidyPunchTest(void* input) {
    Test t{};
    if (!read(reinterpret_cast<uintptr_t>(input), &t, sizeof(t)) || t.magic != 0x53505554 || t.version != 1 ||
        t.bytes != sizeof(t) || !t.victim || !finite(t.point) || !finite(t.direction))
        return 9502;
    if (!game_punch::running())
        return 9504;
    native_bodies::Damage d;
    d.victim = t.victim;
    d.damager = t.damager;
    d.point = t.point;
    d.direction = t.direction;
    d.normal = t.direction * -1.f;
    d.amount = t.amount;
    d.type = t.type;
    d.knockback = t.knockback;
    d.knockbackAmount = t.knockbackAmount;
    d.impulse = t.impulse;
    d.hash = t.hash;
    const auto before = native_bodies::counters();
    const auto ticket = native_bodies::damage(d);
    if (!ticket)
        return 9505;
    const auto limit = GetTickCount64() + 1000;
    while (native_bodies::damageIssued() < ticket && GetTickCount64() < limit)
        Sleep(5);
    publish([](Data&) {});
    if (native_bodies::damageIssued() < ticket)
        return 9506; // the game ran no physics step: paused, or loading
    // Issued, or dropped: the victim was gone, or the system's pool full.
    return native_bodies::counters().damages > before.damages ? 0 : 9507;
}
