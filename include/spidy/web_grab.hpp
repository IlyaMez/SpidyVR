#pragma once
#include "swing.hpp"
#include <functional>
#include <vector>

namespace spidy {
// Webs that catch things instead of the world: props and characters a hand's
// web can grab, yank, carry, swing and throw. Engine independent. An adapter
// reports targets and simulates them under the webs' commands: the lab moves
// its own props, the game its physics bodies.
enum class TargetKind : std::uint8_t { Object = 1, Character = 2 };
struct GrabTarget {
    std::uint64_t id{};
    TargetKind kind = TargetKind::Object;
    Vec3 position{}, velocity{}; // centre, world metres and metres per second
    float mass = 20, radius = .4f;
    // How far above his centre a standing character's chest and head are: a
    // web reaches him by them too, over the parapet or the counter that hides
    // the rest. 0 for one it reaches by the centre alone.
    float head{};
    // The enemy the player's next punch goes to: a throw anywhere near him is
    // meant for him.
    bool marked{};
};
class TargetQueries {
  public:
    virtual ~TargetQueries() = default;
    // Whether a web can take this one at all (WebGrab::preview).
    using Takes = std::function<bool(const GrabTarget&)>;
    // The target a web shot along the ray would take: of those whose sphere
    // lies within `cone` radians of the ray and starts nearer than `distance`,
    // and that `takes` allows, the one nearest the ray.
    virtual std::optional<GrabTarget> pick(Vec3 origin, Vec3 direction, float distance, float cone,
                                           const Takes& takes) const = 0;
    // A target as it is now; nothing once it is gone.
    virtual std::optional<GrabTarget> find(std::uint64_t id) const = 0;
    // Characters a throw may be aimed at.
    virtual void characters(std::vector<GrabTarget>&) const {}
    // The target a surface of the world belongs to, if any. A prop's own
    // bodies are where a web strikes it, never a wall in front of it.
    virtual std::optional<std::uint64_t> owner(std::uint64_t /*surface*/) const {
        return {};
    }
};
struct GrabConfig {
    // The aim takes a target up to aimCone radians beside the line, but far
    // off no more than aimBeside metres beside it: 37 m away the cone alone
    // reached 2.6 m, and webs meant for a gallery's edge went to the enemies
    // behind it (December 31).
    float maxRange = 60, aimCone = .07f, aimBeside = 1, maxMass = 400;
    // Every web is a rope: it only pulls, and the target keeps its weight. A
    // held target hangs from the wrist on a web this much longer than its
    // radius, below the hand, and swings as the hand moves. Until October 6
    // it was held at a point ahead of the hand, like on a stick: a trash can
    // stayed up in the air wherever the hand pointed.
    float holdDistance = .25f;
    // A new web leaves this much slack: taking hold of a target does not yet
    // pull it, so a webbed thug stays on its feet until the hand pulls.
    float slack = .3f;
    // An enemy (a character) comes to the player only when the hand yanks
    // him (the pull gesture): his web neither winds in on the trigger nor
    // pulls as the hand or the player moves away - it pays out, staying slack
    // (November 2: "a webbed enemy far away, caught on a second web, came
    // over to me by himself; pulling should only happen with the pull
    // gesture"). Props keep both. False (the default): as before. On with
    // WEB TIE (game_grab::allowTies).
    bool yankOnlyCharacters = false;
    // Trigger winds a web in; a sharp pull of the hand away from the target
    // (the zip gesture) yanks it over to the hand at its pull speed times this.
    float reelSpeed = 12;
    float yankSpeed = 1.3f, yankDistance = .14f, yankWindow = .25f;
    float yankMultiplier = 5, minYankFlight = 7, maxYankFlight = 15;
    // A yank jerks the target onto an arc to the hand, taking as long as a
    // straight flight at the yank's speed would, or longer (a higher arc, up
    // to maxYankTime) where the lower arc meets a wall, and launched no faster
    // than yankLaunch times the yank's speed: an arc that needs more falls
    // short. In flight the web reels in at yankReel times the yank's speed and
    // pulls only a target that falls behind that, so what it strikes on the
    // way stops it as it would stop anything thrown. It flies tumbling end
    // over end at yankTumble radians per second, its near side first. One
    // that comes no closer for yankTimeout has stopped short and stays on its
    // web. In the 10:16 session of October 6 yanks launched props at 26-45
    // m/s, mostly upward, aimed where the pulling hand would have been after
    // the whole flight; let go of in flight, they kept soaring.
    //
    // On an arc that gets there it goes through what stands at its sides
    // (TargetCommand::through), for throughSpare longer than the arc takes: the
    // hand saw its middle, the arc is clear under it, and what is left is a post
    // it would hang on by its rim. A trash can yanked past a bus stop on January
    // 1 stayed wedged in its frame. And the hand catches it only once nothing
    // fixed has stood in it for clearTime (standsIn(), looked for from
    // clearWithin before the hand's reach); until then the web brings it on at
    // clearSpeed. Caught 1.3 m from the hand with the post still in it, the can
    // turned solid there and swung about the post for most of a second.
    float maxYankTime = 2.5f, yankLaunch = 1.5f, yankReel = .8f, yankTumble = 2.5f, throughSpare = .2f;
    float clearTime = .08f, clearWithin = 1.5f, clearSpeed = 3;
    // What a yank takes out of its target's hands (retarget()) is snatched: it
    // flies takenFlight times as fast as the pull would bring a target, within
    // these two. A gun 7.5 m away took three quarters of a second.
    float takenFlight = 1.8f, minTakenFlight = 16, maxTakenFlight = 26;
    // While a web brings its target in (a reel, a yank's flight) and pulls,
    // the target's swing across it slows at reelSteer per second, so it comes
    // in along the web: reeled from a perch without it, a can swung under the
    // hand and up past it like a pendulum whose rope shortens. A held
    // target's swing slows at swingDamping.
    float reelSteer = 4, swingDamping = .8f;
    // A target the web brings in (a yank or a reel) is braked at no more than
    // arrivalDeceleration, as a hand catches it, so it comes within
    // catchDistance of its hold length at half catchSpeed instead of flying
    // past the hand, and is caught there once no faster than catchSpeed.
    float arrivalDeceleration = 90, catchDistance = .5f, catchSpeed = 1.5f, yankTimeout = .5f;
    // The hardest one web pulls, in newtons: it changes its target's velocity
    // by at most this over the target's mass per second. A heavy target lags
    // the hand and swings wide, and one heavier than webForce over gravity
    // cannot be lifted by one web, only dragged. Two webs pull twice as hard.
    float webForce = 2400;
    // A taut web takes up its stretch at tetherResponse per second, giving a
    // little like elastic. A reel winds it in no more than reelLead ahead of
    // a target too heavy to follow. A taut web steadies a target's spin by
    // webSpin radians per second squared.
    float tetherResponse = 30, reelLead = .5f, webSpin = 20;
    // Targets heavier than liftMass fly slower when yanked and are thrown
    // with less of the multipliers.
    float liftMass = 60;
    // Letting go of a held target throws it, by the arm. What hangs from the
    // hand on a web lags the arm that throws it: by its own motion a throw of
    // 4.5 m/s left at 4 to 10 m/s, 25 degrees up when let go of early and into
    // the floor when late. The user's own on December 31 left at 3.1, 4.9, 9
    // and .3 m/s, and none got as far as an enemy. So it leaves as fast as the
    // arm's fastest throwSpan of the last throwWindow (few let go at the very
    // moment), times armMultiplier for an arm at armFast, down to
    // throwMultiplier at armSlow, and along the line the hand threw it on:
    // hanging below the hand, it comes up onto that line throwAhead on.
    // An arm slower than armSlow only lets it go. That, and a target its web
    // already swung around faster than the arm threw it (a sling), leaves with
    // its own velocity relative to the player, times throwMultiplier. Already:
    // as the arm went fastest, for what it threw whips past the hand and off
    // to a side a moment later, and a throw let go of .1 s late left at 25 m/s,
    // 35 degrees aside. Up to maxThrowSpeed; one the web cannot lift the arm
    // does not throw. (In the 10:16 session of October 6 every throw reached
    // the former 40 m/s cap: a flick, times 2.2.)
    float throwMultiplier = 1.6f, maxThrowSpeed = 25;
    float armSlow = 1.5f, armFast = 3, armMultiplier = 3.5f;
    float throwSpan = .04f, throwWindow = .15f, throwAhead = 4;
    // A throw of minAssistSpeed that goes within aimAssistCone of a character
    // the hand has a clear way to, or within markedCone of the marked one, is
    // aimed into him, ahead of him where he runs; and it goes up to
    // assistBoost times as fast, to be there within assistTime.
    float aimAssistCone = .35f, markedCone = .6f, aimAssistRange = 45, minAssistSpeed = 6;
    float assistTime = .8f, assistBoost = 1.6f;
    // A wall between hand and target this long, or a web stretched this far
    // past its length, lets go.
    float obstructionTime = .3f, breakStretch = 6;
    float gravity = 9.81f, fixedStep = 1.0f / 120.0f;
};
enum class GrabPhase : std::uint8_t { None, Tethered, Yanked, Held };
struct Grab {
    GrabPhase phase{};
    std::uint64_t target{};
    TargetKind kind{};
    float length{}; // web length while tethered
    Vec3 wrist{};   // where the web leaves the hand, at the latest step
    Vec3 end{};     // the target's centre, at the latest step
    float radius{};
    bool taut{}; // the web pulled on the target in the latest step
    // How hard the web pulled in the latest step, as a share of its strength
    // (webForce): a hanging trash can about 0.12, one swung hard or a target
    // too heavy to lift 1. A yank's jerk is 1.
    float tension{};
};
enum class GrabEventKind { Grab, Yank, Catch, Throw, Release, Lost };
struct GrabEvent {
    GrabEventKind kind;
    int hand;
    std::uint64_t target;
    float strength;
    Vec3 velocity{}; // a throw's launch velocity
};
// One hand's web on a target, tension only, from where it leaves the hand.
struct WebRope {
    Vec3 anchor{}, anchorVelocity{};
    float length{};
};
// What the webs do to one target over one physics step. It is a law, not a
// velocity: whoever simulates the target evaluates it with advance() against
// the target's actual state, so what the step before did to it (the ground,
// a wall, another prop) stays in its motion. The game evaluates it on its
// physics thread, the lab in its own step. Targets without a command move
// freely. Gravity always acts: no law holds a target up but a web pulling
// from above it.
struct TargetCommand {
    enum class Mode : std::uint8_t {
        Rope,   // one or two tension-only webs from the hands
        Follow, // the web brakes it toward a velocity, as a hand catches it
        Launch  // it leaves with `velocity` (and `spin`), once
    };
    std::uint64_t id{};
    TargetKind kind{};
    Mode mode{};
    bool thrown{}; // the web let go: the last command for this target
    // Rope: a taut web takes up its stretch at `response` per second, and
    // the target's swing across it, relative to the hand, slows at `damping`
    // per second.
    std::array<WebRope, 2> ropes{};
    std::uint8_t ropeCount{};
    float response{}, damping{};
    // Rope: the most each web changes its velocity, per second (the web's
    // strength over its mass). Follow: the most the brake does.
    float maxAcceleration{};
    // Follow: the velocity to approach. Launch: the velocity it leaves with.
    Vec3 velocity{};
    // When `spins`: the angular velocity (world axes, radians per second) to
    // take up at spinAcceleration (Rope, Follow) or to leave with (Launch).
    bool spins{};
    Vec3 spin{};
    float spinAcceleration{};
    // A yanked target on the arc planned for it: nothing at its sides (a post,
    // the wall it stood against, the edge of what it lay on) holds it up.
    bool through{};
};
// The target's velocity after a step of `dt` under the command, from its
// actual position and velocity: gravity included, contacts not.
Vec3 advance(const TargetCommand&, Vec3 position, Vec3 velocity, float dt, Vec3 gravity);
// Its angular velocity after that step.
Vec3 advanceSpin(const TargetCommand&, Vec3 spin, float dt);
class WebGrab {
  public:
    explicit WebGrab(GrabConfig config = {});
    // One input sample (seconds since the previous one; zero repeats the last
    // one without treating it as a new hand sample). A new grip press shoots
    // at a target when one is nearer than the world. Returns the input for the
    // swing, without the grips a grab owns, so the same press never also
    // shoots a swing web. `kept`: a bit per hand whose press is the caller's
    // (the hand is on the other hand's web, Swing::onStrand): it catches
    // nothing.
    Input claim(float seconds, const Input&, const WorldQueries&, const TargetQueries&, const Body& player,
                unsigned kept = 0);
    // One physics step. Appends one command per target the webs act on.
    void step(float dt, const WorldQueries&, const TargetQueries&, std::vector<TargetCommand>& out);
    // The swing's view of `input`: without the grips (and triggers) a grab
    // owns. claim() returns this too; use it for samples claim() did not see.
    Input forSwing(const Input& input) const;
    // What a grip press with this aim would take now, if anything: for a
    // highlight before the shot.
    std::optional<GrabTarget> preview(Pose aim, const WorldQueries&, const TargetQueries&) const;
    // Drops every web; a grip still held must be released before the next shot.
    void releaseAll();
    // A yank that takes something out of the target's hands instead of the
    // target (an enemy's weapon, game_grab). wait(): this hand's yank, just
    // made, pulls at nothing until the caller says what it brings, by
    // retarget(), or by resume() that it is the target after all. Both say
    // whether the hand still waited: a grip let go meanwhile ended its grab.
    bool wait(int hand);
    bool waiting(int hand) const {
        return hand >= 0 && hand < 2 && hands_[hand].waiting;
    }
    bool retarget(int hand, const GrabTarget& target);
    bool resume(int hand);
    // The velocity a yank of this hand, as fast as its latest one, gives what
    // it takes out of its target's hands (`taken`, retarget()): onto the arc
    // to the hand.
    Vec3 yankVelocity(int hand, const GrabTarget& taken, const WorldQueries&, const TargetQueries&) const;
    // Hands one hand's web over to another (the web tie, web_tie.hpp): the
    // grab ends with no event, no throw and nothing for the web to trail, and
    // a grip still held shoots nothing until it is let go.
    void handOver(int hand);
    const std::array<Grab, 2>& grabs() const {
        return grabs_;
    }
    // Since the last claim().
    const std::vector<GrabEvent>& events() const {
        return events_;
    }
    const GrabConfig& config() const {
        return config_;
    }
    // GrabConfig::yankOnlyCharacters, switched during play.
    void yankOnlyCharacters(bool on) {
        config_.yankOnlyCharacters = on;
    }

  private:
    struct HandState {
        // held: grip squeezed, with release hysteresis. owned: the grip
        // belongs to a grab until it is let go, even after the grab ended.
        bool held{}, owned{}, sample{}, triggerReleased{}, reeling{}, yankUsed{};
        Vec3 previous{}; // grip relative to head, tracking metres
        Vec3 wrist{}, wristVelocity{}, forward{};
        float pullDistance{}, pullTime{}, obstructed{}, flight{};
        // A yanked target's nearest approach to its hold length, and time since.
        float closest{}, stalled{};
        bool launched{}; // the yank's jerk is sent
        float through{}; // how much longer nothing at its sides holds it up
        float clear{};   // how long nothing fixed has stood in it
        unsigned looks{}; // the rays that looked for that
        bool waiting{};  // the yank waits to hear what it brings (wait())
        float pulled{};  // the yank's flight speed for a target light enough to take all of it
        // The arm's own motion in the latest samples (a ring): how far the
        // hand went relative to the head, in the world's axes, in how long, and
        // how fast what it held went then, relative to the player.
        struct Motion {
            Vec3 moved{};
            float seconds{}, swung{};
        };
        std::array<Motion, 32> motion{};
        unsigned motions{}, nextMotion{};
    };
    void end(int hand, GrabEventKind reason, Vec3 velocity = {});
    void letGo(int hand, const WorldQueries&, const TargetQueries&, const Body& player, bool otherReleasing);
    // How fast this hand's arm threw, in its fastest throwSpan of late, and how
    // fast the target went as that began.
    struct Arm {
        Vec3 velocity{};
        float swung{};
    };
    Arm arm(int hand) const;
    // The velocity, relative to the player, a held target leaves with. `both`:
    // the other hand lets go of it in the same sample.
    Vec3 throwOf(int hand, const GrabTarget&, Vec3 player, bool both) const;
    // A throw at `launch` as it goes: into the character it was meant for, if any.
    Vec3 assisted(int hand, const GrabTarget&, Vec3 launch, const WorldQueries&, const TargetQueries&) const;
    float holdLength(int hand) const;
    // How fast a yank of `pulled` flies a target of this mass: a heavier one
    // is slower for the same pull. takenOf: what it takes out of a target's
    // hands instead.
    float flightOf(float pulled, float mass) const;
    float takenOf(float pulled, float mass) const;
    // Whether a web from here gets to the target: nothing of the fixed world
    // before his centre, or before his chest and head. What a web cannot get
    // to it does not take, and one it no longer gets to it loses.
    bool reaches(Vec3 from, const GrabTarget&, const WorldQueries&, const TargetQueries&) const;
    // Whether anything fixed stands in the target: a few rays from its centre to
    // its radius, each step's ways between the last ones'. Not below it, where
    // the ground is. A post is found within a few steps.
    bool standsIn(const GrabTarget&, unsigned& looks, const WorldQueries&, const TargetQueries&) const;
    // The jerk that starts a yanked target's flight from `from` to `hold`, and
    // how long the arc there takes: 0 where that needs more than the yank gives.
    struct Jerk {
        Vec3 velocity{};
        float seconds{};
    };
    Jerk jerk(Vec3 from, Vec3 hold, float flight, float radius, std::uint64_t target, const WorldQueries&,
              const TargetQueries&) const;
    // How long a yanked target's arc to `hold` takes: as long as a straight
    // flight at `speed`, or longer and higher where the world is in the way.
    float planYank(Vec3 from, Vec3 hold, Vec3 holdVelocity, float speed, float radius, std::uint64_t target,
                   const WorldQueries&, const TargetQueries&) const;
    GrabConfig config_;
    std::array<Grab, 2> grabs_{};
    std::array<HandState, 2> hands_{};
    std::vector<GrabEvent> events_;
    std::vector<TargetCommand> pending_; // throws, sent with the next step
    // The player's velocity at the latest sample: a yank's arc is aimed where
    // the hand is carried, not where the pulling gesture itself would take it.
    Vec3 playerVelocity_{};
};
// How far a sphere lies off a ray, in radians: 0 when the ray passes through
// it; infinity behind the origin or starting beyond `distance`.
float rayMiss(Vec3 origin, Vec3 direction, float distance, Vec3 centre, float radius);
// The launch velocity, at the speed of `velocity`, whose arc from `from`
// passes through `target` under `gravity`: the flatter of the two arcs, or a
// straight line where the speed cannot reach. Nothing when `target` lies more
// than `cone` radians from the direction of `velocity`.
std::optional<Vec3> aimThrow(Vec3 from, Vec3 velocity, Vec3 target, float cone, float gravity);
// The launch velocity whose arc from `from` reaches `to` after `time`.
Vec3 arcVelocity(Vec3 from, Vec3 to, float time, Vec3 gravity);

// Strikes. A target the webs fling or throw hurts what it strikes and is hurt
// by it; in the game through its damage system (game_grab). These say when
// and how hard. Damage is in the game's hit points before its own difficulty
// scaling, which about doubled it on the normal setting (October 8: 3 took 6
// of a street thug's 60).
struct StrikeConfig {
    // A flying target struck something when it kept less than `kept` of the
    // speed it was given (by the web, or by its flight under gravity), from
    // impactSpeed up. A flight let go of that the game ends (it lands the
    // target) at landSpeed or faster struck the ground.
    float impactSpeed = 7, kept = .45f, landSpeed = 8;
    // A target flying at strikeSpeed or faster strikes a standing character
    // its sphere touches: from his feet up to characterHeight, within
    // characterRadius of his axis.
    float strikeSpeed = 6, characterHeight = 1.8f, characterRadius = .35f;
    // A blow does minDamage at its threshold speed and damagePerSpeed more
    // for each metre per second beyond it, up to maxDamage. An impact from
    // knockdownSpeed up knocks the one flying down (slower, he staggers); a
    // character struck by a flying body is knocked down, or flung from
    // flingSpeed (the game's kFlyBack with an impulse).
    float minDamage = 2, damagePerSpeed = .7f, maxDamage = 15;
    float knockdownSpeed = 14, flingSpeed = 9;
    // After a blow, a target is not hurt again for this long.
    float cooldown = .8f;
};
struct StrikeBlow {
    float damage{};
    int knockback{}; // the game's levels: 2 kStagger, 4 kKnockdown, 5 kFlyBack
    float knockbackAmount{};
    bool fling{}; // with an impact impulse: the game flings the one it hits
};
// The speed a flying target lost to what it struck: it flew at `before`
// metres per second and moves at `now`. 0 when it struck nothing (it flew
// slower than impactSpeed, or kept `kept` of its speed).
float impactLoss(float before, float now, const StrikeConfig& = {});
// The blow to a target that struck something at `speed` (the speed it lost,
// or the speed it landed at).
StrikeBlow impactBlow(float speed, const StrikeConfig& = {});
// The blow a target flying at `speed` deals a character it strikes.
StrikeBlow strikeBlow(float speed, const StrikeConfig& = {});
// Whether a sphere of `radius` at `centre` touches a character standing with
// his feet at `feet`.
bool touches(Vec3 centre, float radius, Vec3 feet, const StrikeConfig& = {});

// Pulls. A character the webs pull in is knocked off his feet into a flight
// (in the game, its own flung reaction) that starts with a launch to the
// hand; one a web only keeps from walking off stays on his feet (game_grab).
struct PullConfig {
    // A web pulls him in when it is `stretch` shorter than his distance from
    // the hand (a reel winds it in; a hand pulls away faster than he follows)
    // or the hand moves away from him at `speed`; a yank's jerk always does.
    // In the session of October 8, 15:36, every taut web knocked thugs, as
    // the hand began its yank, and they dropped where they stood.
    float stretch = .25f, speed = 3;
    // A pull that is no yank launches him onto an arc to the hand at
    // launchSpeed (the reel's), taking minLaunchTime to maxLaunchTime (a
    // yank's longest flight).
    float launchSpeed = 12, minLaunchTime = .25f, maxLaunchTime = 2.5f;
};
// Whether the command pulls a character at `position` in.
bool pullsIn(const TargetCommand&, Vec3 position, const PullConfig& = {});
// The velocity that pull launches him with: a yank's jerk keeps its own arc,
// a web an arc to its hand (between both hands, for two). Nothing for a
// command that pulls from no hand.
Vec3 pullLaunch(const TargetCommand&, Vec3 position, Vec3 gravity, const PullConfig& = {});
} // namespace spidy
