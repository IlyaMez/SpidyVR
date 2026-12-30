#pragma once
#include "math.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// PUMP TO SPRINT (experimental, off by default): running arms hold the game's
// sprint (its RT) while the left stick already takes the player forward on the
// ground. The stick alone runs as before, and the game's sprint through NATIVE
// RUN does too: this only ever adds the button.
//
// Running arms: both hands going up-and-ahead and down-and-back in turn, one
// against the other, three strokes to start. What each stroke must be keeps out
// a wave, a punch, a reach for a pocket and both hands going the same way. The
// caller's gate (game_pad::nativeRunAllowed) keeps it to the ground with free
// hands, no web, no climb, no menu and no fight; anything else and it starts
// over.
namespace spidy {
class PumpSprint {
  public:
    static constexpr float minStroke = .14f, maxStroke = .7f; // metres and seconds from end to end
    static constexpr float turnBack = .03f;                   // metres back before a stroke has ended
    static constexpr float together = .3f;                    // seconds between the two hands' ends, at most
    static constexpr float holds = .6f;                       // seconds after the last stroke
    static constexpr float ahead = .35f;                      // the stick, forward
    static constexpr unsigned toStart = 3;
    struct Input {
        float seconds{};
        bool allowed{};
        float right{}, forward{}; // the stick the game gets
        bool tracked[2]{};
        Vec3 hands[2]{}; // tracking axes, from the head
        Vec3 look{0, 0, -1};
    };
    bool update(const Input& in) {
        const bool frame = std::isfinite(in.seconds) && in.seconds > 0 && in.seconds < .25f;
        const Vec3 level{in.look.x, 0, in.look.z};
        if (!in.allowed || !frame || !in.tracked[0] || !in.tracked[1] || !finite(in.hands[0]) ||
            !finite(in.hands[1]) || !(in.forward >= ahead) || !(in.forward >= std::abs(in.right)) ||
            !finite(level)) {
            *this = {};
            return false;
        }
        // Looking straight up or down keeps the way he last faced.
        if (length(level) > .2f)
            facing_ = normalized(level);
        const Vec3 along = normalized(facing_ + Vec3{0, 1, 0});
        since_ += in.seconds;
        for (int i = 0; i < 2; ++i) {
            auto& arm = arms_[i];
            const float at = dot(in.hands[i], along);
            arm.age += in.seconds;
            arm.ended += in.seconds;
            if (!arm.seen) {
                arm = {true, 0, at, at, 0, 10, 0};
                continue;
            }
            if (!arm.way) {
                if (std::abs(at - arm.from) > turnBack) {
                    arm.way = at > arm.from ? 1 : -1;
                    arm.furthest = at;
                }
                continue;
            }
            if ((at - arm.furthest) * arm.way > 0) {
                arm.furthest = at;
            } else if (std::abs(at - arm.furthest) > turnBack) {
                // The stroke ended at its furthest: the next goes the other way.
                const bool stroke = std::abs(arm.furthest - arm.from) >= minStroke && arm.age <= maxStroke;
                const auto& other = arms_[1 - i];
                // The other hand's end that goes with this one: nearer than half this stroke. Further back it
                // is the one before, and the other's own end, about to come, is judged against this.
                const bool pair = other.last && other.ended <= std::min(together, arm.age / 2);
                arm.last = stroke ? arm.way : 0;
                arm.ended = 0;
                if (!stroke)
                    strokes_ = 0;
                else if (pair && other.last == -arm.way) {
                    strokes_ = std::min(strokes_ + 1, toStart);
                    since_ = 0;
                } else if (pair) {
                    strokes_ = 0;
                }
                arm.from = arm.furthest;
                arm.furthest = at;
                arm.way = -arm.way;
                arm.age = 0;
            }
        }
        if (since_ > holds)
            strokes_ = 0;
        held_ = strokes_ >= toStart || (held_ && strokes_ > 0);
        return held_;
    }
    bool held() const {
        return held_;
    }

  private:
    struct Arm {
        bool seen{};
        int way{};                // 1 up and ahead, -1 down and back
        float from{}, furthest{}; // where this stroke began and how far it came
        float age{}, ended{10};   // seconds since it began, since the last one ended
        int last{};               // which way the last whole stroke went, 0 none
    };
    std::array<Arm, 2> arms_{};
    Vec3 facing_{0, 0, -1};
    float since_{};
    unsigned strokes_{};
    bool held_{};
};
} // namespace spidy
