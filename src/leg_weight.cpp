#include "spidy/leg_weight.hpp"
#include <algorithm>
#include <cmath>

namespace spidy {
namespace {
float smooth(float from, float to, float v) {
    const float t = std::clamp((v - from) / (to - from), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
float mix(float a, float b, float t) {
    return a + (b - a) * t;
}
} // namespace

const LegHang& LegWeight::update(const Input& in) {
    const auto& c = config_;
    const float dt = std::isfinite(in.seconds) ? std::clamp(in.seconds, 0.f, .05f) : 0.f;
    const bool air = in.air && finite(in.velocity) && std::isfinite(in.gravity);
    hang_.share = std::clamp(hang_.share + (air ? 1.f : -1.f) * c.blend * c.share * dt, 0.f, c.share);
    if (!air) {
        // On his feet, or the game's again: what is left of the pose fades
        // as it was, and the next flight starts from its own speed.
        flying_ = false;
        return hang_;
    }
    if (!flying_) {
        flying_ = true;
        fast_ = slow_ = in.velocity;
        if (hang_.share <= c.blend * c.share * dt) {
            hang_.way = {0, -1, 0};
            hang_.tuck = c.usual;
            rate_ = {};
            foldRate_ = 0;
        }
    }
    fast_ += (in.velocity - fast_) * (1 - std::exp(-dt / c.fast));
    slow_ += (in.velocity - slow_) * (1 - std::exp(-dt / c.slow));
    const float g = std::max(in.gravity, .1f);
    Vec3 speeding = (fast_ - slow_) / (c.slow - c.fast);
    // A web caught at speed, a wall: a jolt, not a pose.
    if (const float a = length(speeding); a > 4 * g)
        speeding = speeding * (4 * g / a);
    const Vec3 weight = Vec3{0, -g, 0} - speeding;
    load_ = length(weight) / g;
    const float reach = in.webbed ? 0.f : smooth(c.reachFrom, c.reachAll, -fast_.y);
    const float flip = smooth(.15f, 1, std::isfinite(in.flipped) ? std::abs(in.flipped) : 0.f);
    const Vec3 level{fast_.x, 0, fast_.z};
    // Trailing his speed on a web; falling to the ground, the feet lead it.
    Vec3 way = weight + Vec3{0, -g * c.rest, 0} - level * (c.drag * mix(1, -.3f, reach));
    way = length(way) > .05f * g ? normalized(way) : Vec3{0, -1, 0};
    way = way * (1 - flip) + Vec3{0, -1, 0} * flip;
    way = length(way) > .05f ? normalized(way) : Vec3{0, -1, 0};
    float tuck = load_ < 1 ? mix(c.light, c.usual, smooth(0, 1, load_))
                           : mix(c.usual, c.heavy, smooth(1, c.heavyLoad, load_));
    tuck = mix(mix(tuck, c.usual, reach), c.flip, flip);
    // Sprung there, in steps short enough for the springs.
    const int steps = std::max(1, static_cast<int>(std::ceil(dt * 240)));
    const float h = dt / steps;
    for (int i = 0; i < steps; ++i) {
        rate_ += ((way - hang_.way) * (c.swing * c.swing) - rate_ * (2 * c.swingDamping * c.swing)) * h;
        hang_.way += rate_ * h;
        foldRate_ += ((tuck - hang_.tuck) * (c.fold * c.fold) - foldRate_ * (2 * c.foldDamping * c.fold)) * h;
        hang_.tuck += foldRate_ * h;
    }
    if (const float n = length(hang_.way); n > .2f && std::isfinite(n)) {
        hang_.way = hang_.way / n;
        rate_ -= hang_.way * dot(rate_, hang_.way);
    } else {
        hang_.way = {0, -1, 0};
        rate_ = {};
    }
    hang_.tuck = std::isfinite(hang_.tuck) ? std::clamp(hang_.tuck, 0.f, 1.f) : c.usual;
    return hang_;
}
} // namespace spidy
