#pragma once
#include "math.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// QUICK WALK (vr_settings::Values::quickWalk): on the ground the body goes
// where the stick asks at once.
//
// The game walks its hero by the motion in his animations: a start to get
// going, a slide to stop, a pivot to turn round. Measured in the game
// (December 31): 0.73 s to 63% of a run, 0.75 s from a run to a stand, half a
// second on in the old way and 0.4 s standing to turn round, and 1.0 m/s with
// the stick at half. Behind a third-person camera that is weight; in a headset
// it is the body not doing as it is told.
//
// The hero, his states, his animations, his footing and all that the game does
// with them stay the game's (his state is the game's Run or Idle, his mover
// steps up kerbs and keeps him on slopes): only how far across the ground a
// step goes is answered here, in the states of plain walking alone (Stance).
// The speeds are the game's own too. Those it comes to with the stick held out
// are the most this walk gives (learn): what makes him slow - a place to walk
// in, someone else to play - still does.
namespace spidy::ground_walk {
// What the hero does as his mover takes a step, by the class of his state.
enum class Stance : uint32_t {
    other, // jumping, climbing, fighting, a scene: the game's own steps
    stand, // HeroStateIdle, HeroStateAlertedIdle
    run,   // HeroStateRun: every walk and run on the ground
    land,  // HeroStateJumpLand, HeroStateJumpLandIdle, HeroStateRollLand
};
struct Tuning {
    // m/s^2: to more speed or another way, to less or none, and out of a
    // landing with the stick at rest. A jog in 0.14 s, a sprint in 0.25 s,
    // from a jog to a stand in 0.1 s.
    float start = 40, stop = 55, landStop = 40;
    // And down to a speed the stick did not ask for, held out as it is: the
    // run button let go of, or a landing faster than a sprint, where as much
    // as `over` of what is too fast goes each second. With the stick at rest
    // he stands within `room` metres, however fast he came down.
    float ease = 14, over = 2.5f, room = 3;
    // The game's speed is one to learn once it has kept within `level` m/s for
    // `settled` seconds, the stick held out one way; a slower one than is known
    // after `slower`, and not one over `within` of it (its start is not done);
    // one under `held` m/s (he stands to turn, or something keeps him) only
    // after `refused` seconds.
    float level = .3f, settled = .4f, slower = 1, within = .85f, held = .5f, refused = 1.5f;
    float learn = 12; // m/s each second a known speed follows the game's
    // The body going under this part of the speed it is given for this long
    // meets something: the next way starts from rest, not against that speed.
    float met = .5f, metSeconds = .08f;
    // How long a stand keeps the game's own slide out.
    float slide = .8f;
};
constexpr Tuning tuning{};
// Spider-Man's own speeds in the suit, m/s, measured in the game (December 31):
// the stick held out, and with the run button.
constexpr float heroJog = 5.6f, heroSprint = 9.9f;
// What the player asks for.
struct Ask {
    Vec3 way{};    // the stick's way across the ground, in the world; unit length, or none
    float pace{};  // how much of the jog, 0 to 1
    float run{};   // from there to the sprint, 0 to 1
    bool runs{};   // the game's run button is held: its speeds now are a sprint's
    float jog{}, sprint{}; // this hero's speeds to begin with, m/s; 0: learned from the game first
};
// The body's speed across the ground over the last step, as the walk goes on
// from it after something else moved him. went: how far he came in it, meant:
// how far the step was to take him, asked: the game's own speed for the next
// one; all m/s. Further than it was to take him, and something put him there:
// a checkpoint, a scene's mark, an animation that pulls him over a hand's
// width. That is no speed of his (30 m in one step were 120 m/s), and the
// game's own stands.
inline Vec3 bodySpeed(Vec3 went, Vec3 meant, Vec3 asked) {
    went.y = meant.y = asked.y = 0;
    return length(went) <= 1.25f * length(meant) + 1 ? went : asked;
}
// The stick's tilt (0 to 1) as a pace: rest up to `rest`, the whole jog from
// `full` on. A little under the tilt between, so a slow walk is easy to hold.
inline float paceOf(float tilt, float full, float rest = .08f) {
    if (!std::isfinite(tilt) || !std::isfinite(full) || full <= rest)
        return 0;
    return std::pow(std::clamp((tilt - rest) / (full - rest), 0.f, 1.f), 1.3f);
}
// And past `full`, with the run button held: how much of the way to the sprint.
inline float runOf(float tilt, float full, float whole = .95f) {
    if (!std::isfinite(tilt) || !std::isfinite(full) || full >= whole)
        return std::isfinite(tilt) && tilt >= whole ? 1.f : 0.f;
    return std::clamp((tilt - full) / (whole - full), 0.f, 1.f);
}
// The left stick as the game has it while the walk is answered here. Its hero
// leaves his stand only past 0.37 of the stick's way, 0.40 across a corner, and
// just past it he first turns round on the spot for 0.15 s; with the whole of
// it he is off in 0.02 s, whichever way he stood (measured in the game, January
// 1). So the first third of the stick did nothing, and a slow walk was not to
// be had. From `starts` on the game has at least `walks`, and until he is off,
// for `push` seconds at most, the whole of it. How fast he goes is the
// player's own tilt all the same (Ask::pace).
class GameStick {
  public:
    // A stick let go of rests under `starts`: one that drifts past it walks.
    static constexpr float starts = .2f, ends = .15f, walks = .44f, push = .25f;
    // tilt: the player's, 0 to 1. ours: he is on his feet and his walk is
    // answered here. stands: the game has him at a stand. Returns the tilt the
    // game is to have, never less than the player's.
    float update(float tilt, bool ours, bool stands, float dt) {
        if (!std::isfinite(tilt) || !ours || tilt <= (on_ ? ends : starts)) {
            on_ = false;
            return tilt;
        }
        pushed_ = on_ ? pushed_ + (std::isfinite(dt) ? std::max(dt, 0.f) : push) : 0.f;
        on_ = true;
        return stands && pushed_ < push ? std::max(tilt, 1.f) : std::max(tilt, walks);
    }

  private:
    float pushed_{};
    bool on_{};
};
class Walk {
  public:
    void reset() {
        *this = {};
    }
    // A step something else moved him in (a web, a run of Spidy's own): the
    // next one here goes on from the speed the body has.
    void carried() {
        walking_ = false;
        carried_ = true;
        plateau_ = 0;
        reference_ = -1;
    }
    // One step of the hero's mover. asked: the game's own speed across the
    // ground for it; went: the body's over the step before (bodySpeed). True
    // with `level` the speed this step is to have, false where the game's own
    // stands.
    bool step(const Ask& ask, Stance stance, Vec3 asked, Vec3 went, float dt, Vec3& level,
              const Tuning& k = tuning) {
        asked.y = went.y = 0;
        Vec3 way{ask.way.x, 0, ask.way.z};
        if (stance == Stance::other || !finite(asked) || !finite(went) || !finite(way) || !std::isfinite(dt) ||
            !(dt > 0) || dt > .25f) {
            carried();
            return false;
        }
        if (ask.jog != given_[0] || ask.sprint != given_[1]) {
            // Another hero, or the first step of all.
            given_[0] = tops_[0] = ask.jog;
            given_[1] = tops_[1] = ask.sprint;
        }
        const float tilt = length(way);
        const bool goes = tilt > .5f && ask.pace > 0 && stance != Stance::stand;
        way = tilt > .5f ? way / tilt : Vec3{};
        const float given = length(velocity_);
        meets_ = walking_ && given > 1 && length(went) < k.met * given ? meets_ + dt : 0.f;
        if (stance == Stance::run && goes)
            learn(ask, way, length(asked), dt, k);
        else
            plateau_ = 0, reference_ = -1;
        const float top = speed(ask);
        if (goes && !(top > 0)) {
            // A hero whose speeds the game has not shown yet walks as it has him.
            walking_ = carried_ = false;
            return false;
        }
        if (!walking_) {
            // With the stick at rest there is only the speed he brought along
            // to end here. What else moves him is the game's own doing: a walk
            // it takes him on, a car under his feet. (Taken for a slide, he
            // was held in place against it but for one step in 0.8 s.)
            if (!goes && !(carried_ && length(went) >= .3f)) {
                carried_ = false;
                return false;
            }
            velocity_ = carried_ ? went : asked;
            still_ = meets_ = 0;
            walking_ = true;
        }
        carried_ = false;
        const Vec3 want = goes ? way * top : Vec3{};
        if (goes && meets_ > k.metSeconds && dot(velocity_, way) < .7f * length(velocity_))
            velocity_ = {};
        const float going = length(velocity_);
        const bool faster = goes && length(want) > going - .1f,
                   eases = goes && ask.pace > .95f && dot(velocity_, way) > .9f * going;
        // The hardest braking this stand has asked for so far: even, and the
        // whole of it within `room`.
        brake_ = goes ? 0.f
                      : std::max({brake_, stance == Stance::land ? k.landStop : k.stop, going * going / (2 * k.room)});
        const float rate = faster  ? k.start
                           : eases ? std::max(k.ease, k.over * (going - length(want)))
                           : goes  ? k.stop
                                   : brake_;
        velocity_ = velocity_ + limited(want - velocity_, rate * dt);
        if (!goes && length(velocity_) < .02f) {
            // Stopped. The game's own slide is still on its way to a stand:
            // kept out until it is there, then he is all the game's again. So
            // he is after `slide` seconds, whatever still moves him: no slide
            // takes that long.
            velocity_ = {};
            still_ += dt;
            if (still_ > k.slide || (stance == Stance::stand && length(asked) < .05f)) {
                walking_ = false;
                return false;
            }
        } else {
            still_ = 0;
        }
        level = velocity_;
        return true;
    }
    // This hero's speeds as known now, m/s (0: not yet).
    float jog() const {
        return tops_[1] > 0 ? std::min(tops_[0], tops_[1]) : tops_[0];
    }
    float sprint() const {
        return tops_[1];
    }
    bool walking() const {
        return walking_;
    }

  private:
    float speed(const Ask& ask) const {
        const float pace = std::clamp(ask.pace, 0.f, 1.f), run = std::clamp(ask.run, 0.f, 1.f);
        if (run > 0)
            return tops_[1] > 0 ? jog() + (tops_[1] - jog()) * run : 0.f;
        return jog() * pace;
    }
    // The game's own speed with the stick held out one way (or its run button
    // held, which runs at any tilt), once it has settled, is this hero's here.
    void learn(const Ask& ask, Vec3 way, float asked, float dt, const Tuning& k) {
        const int gait = ask.runs;
        if (gait != gait_ || dot(way, way_) < .9f || (!gait && ask.pace < .95f) || meets_ > k.metSeconds) {
            gait_ = gait;
            way_ = way;
            plateau_ = 0;
            reference_ = -1;
            follows_ = false;
            return;
        }
        if (reference_ < 0 || std::abs(asked - reference_) > k.level) {
            reference_ = asked;
            plateau_ = 0;
            follows_ = false;
            return;
        }
        plateau_ += dt;
        float& top = tops_[gait];
        if (!follows_ && ((asked < top && asked > top * k.within) ||
                          plateau_ < (asked < k.held ? k.refused : asked < top ? k.slower : k.settled)))
            return;
        follows_ = true;
        top = top > 0 ? top + std::clamp(asked - top, -k.learn * dt, k.learn * dt) : asked;
    }
    Vec3 velocity_{}, way_{};
    float given_[2]{-1, -1}, tops_[2]{};
    float plateau_{}, reference_{-1}, still_{}, meets_{}, brake_{};
    int gait_{};
    bool walking_{}, carried_{true}, follows_{};
};
// The eyes over the feet on uneven ground. The game puts the body up a kerb or
// a step within a frame or two (a ledge of half a metre in 0.12 s, 5 cm in one
// frame, measured), and the head went with it. The view takes such a rise or
// drop over about `settle` seconds instead: the body's height less what the
// ground just did to it, let go again at once. A slope is no step: the rise
// most of the last `window` seconds' frames had (their middle one) is the
// ground's own way, and the view goes along with it. In the air, on a web or a
// wall there is nothing of it: the head is the body's.
class StepSmoother {
  public:
    static constexpr float settle = .1f, most = .3f, leap = 1, window = .25f;
    // height: the body's, m. ground: it stands or walks on the ground now.
    // Returns how far over the body the view is held (below it: negative).
    float update(float height, bool ground, float dt) {
        if (!std::isfinite(height) || !std::isfinite(dt) || dt < 0) {
            known_ = false;
            return offset_ = 0;
        }
        const float moved = known_ ? height - height_ : 0;
        height_ = height;
        known_ = true;
        if (std::abs(moved) > leap || dt > .25f) {
            rises_ = 0;
            ground_ = ground;
            return offset_ = 0; // put somewhere else, not a step
        }
        // The frame that brings it to the ground is still the fall's.
        if (ground && ground_ && dt > 0) {
            for (size_t i = std::min(rises_, rise_.size() - 1); i > 0; --i)
                rise_[i] = rise_[i - 1];
            rise_[0] = {moved / dt, dt};
            rises_ = std::min(rises_ + 1, rise_.size());
            offset_ = std::clamp(offset_ - (moved - slope() * dt), -most, most);
        } else {
            rises_ = 0;
        }
        ground_ = ground;
        offset_ *= std::exp(-dt / settle);
        if (std::abs(offset_) < .0005f)
            offset_ = 0;
        return offset_;
    }
    void reset() {
        *this = {};
    }

  private:
    struct Rise {
        float speed{}, seconds{};
    };
    // How fast the ground itself rises, m/s: the middle one of the newest
    // frames' rises. A kerb is in two or three of them, a slope in all.
    float slope() const {
        std::array<float, 32> speeds{};
        size_t count{};
        float seconds{};
        for (; count < rises_ && seconds < window; ++count) {
            speeds[count] = rise_[count].speed;
            seconds += rise_[count].seconds;
        }
        if (seconds < window / 2)
            return 0;
        const auto middle = speeds.begin() + count / 2;
        std::nth_element(speeds.begin(), middle, speeds.begin() + count);
        return *middle;
    }
    std::array<Rise, 32> rise_{};
    size_t rises_{};
    float height_{}, offset_{};
    bool known_{}, ground_{};
};
} // namespace spidy::ground_walk
