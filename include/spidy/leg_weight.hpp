#pragma once
#include "math.hpp"

// SWING LEGS: how the player's legs hang while the swing has him in the air.
// The game holds one falling pose through all of it, so the legs look the
// same at the bottom of an arc, where he weighs twice as much, and at its
// top, where he weighs nothing. Here they follow the weight he would feel:
// long and pressed down the web at the bottom, trailing his speed, drawn up
// at the apex, reaching for the ground as he falls to it.
//
// It only reads the swing's velocity. Nothing here goes back to the swing,
// the view or the hands, and the body's solver (body::Targets::legs) turns
// nothing above the hips for it: the same swing with it on and off has the
// same eyes, hands, webs and path.
namespace spidy {
struct LegHang {
    // Where the legs hang from the hips, a unit vector in the player's level
    // frame (world axes, before a flip's tilt).
    Vec3 way{0, -1, 0};
    float tuck{};  // 0 long, 1 the knees drawn all the way up
    float share{}; // how much of the game's own pose this takes over, 0 to 1
};
class LegWeight {
  public:
    struct Config {
        // The two smoothings of the velocity whose difference is the
        // acceleration, seconds: the swing's samples come at the game's
        // steps, not the headset's.
        float fast = .04f, slow = .14f;
        // The air's drag on the legs, per second of level speed.
        float drag = .18f;
        // Weightless, they still hang down by this share of the gravity.
        float rest = .35f;
        // The springs that carry them there: a little late, a little past.
        float swing = 9, swingDamping = .7f, fold = 8, foldDamping = .9f;
        float share = .8f, blend = 5; // shares per second
        // The knees at no weight, at the usual one and at heavy or more, and
        // in a flip.
        float light = .62f, usual = .16f, heavy = .03f, heavyLoad = 1.8f, flip = .7f;
        // Falling with no web, m/s down: from here the legs reach for the
        // ground, all the way at `reachAll`.
        float reachFrom = 4, reachAll = 12;
    };
    struct Input {
        float seconds{};
        bool air{};       // the swing owns him, in the air, on no wall
        bool webbed{};    // a web holds him
        Vec3 velocity{};  // world, m/s
        float gravity{};  // the swing's, m/s^2
        float flipped{};  // how far a flip has turned him from level, radians
    };
    LegWeight() = default;
    explicit LegWeight(const Config& c) : config_(c) {}
    const LegHang& update(const Input& in);
    const LegHang& hang() const {
        return hang_;
    }
    // The weight he feels, in the swing's own gravity: 1 hanging still.
    float load() const {
        return load_;
    }
    void reset() {
        *this = LegWeight(config_);
    }

  private:
    Config config_{};
    LegHang hang_{};
    Vec3 fast_{}, slow_{}, rate_{};
    float foldRate_{}, load_ = 1;
    bool flying_{};
};
} // namespace spidy
