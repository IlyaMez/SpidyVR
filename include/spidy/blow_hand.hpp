#pragma once
#include "math.hpp"
#include <algorithm>
#include <cmath>

// Where the player's hand is drawn while its blow lands. The hand itself goes
// where the controller goes and meets nothing: a punch went through the man it
// hit, and a web strike's blow landed half a second after the fist had been
// thrown, with the glove back at the bottom of the view (December 31:
// "punching doesnt feel juicy"). So the glove, and the arm behind it, stops on
// him for the moment the game's time stands still, and through a strike's
// flight it stays stretched out at him, to land where the burst is. Then it
// goes back to the hand. Only the drawing: what counts as a punch is measured
// at the hand.
namespace spidy {
// How far before the chest joint, where a blow is aimed, the front of a
// thug's chest lies.
inline constexpr float chestDepth = .14f;
struct BlowHandConfig {
    // From the grip to the front of the fist, and how deep it goes in: a
    // blow gives a little.
    float fist = .07f, dent = .03f;
    // Seconds to stretch out at him as a strike opens, and back to the hand
    // once it has been held.
    float out = .07f, back = .16f;
    // Held on him for this long at least, and no longer than `most`.
    float hold = .1f, most = .35f;
    // How much of the arm it uses at most, and how far off the hand itself
    // may be for its glove to be held: past that it goes back at once.
    float arm = .97f, stray = 1.1f;
    // How far its knuckles turn toward him.
    float turn = .8f;
};
class BlowHand {
  public:
    explicit BlowHand(BlowHandConfig config = {}) : config_(config) {}
    // The strike this hand opened flies the player at an enemy whose chest is
    // at `heart` (world). Once per frame, for as long as it flies.
    void fly(Vec3 heart) {
        if (!finite(heart))
            return;
        goal_ = heart;
        flying_ = true;
        held_ = 0;
    }
    // A blow of this hand landed at `point` (world); it stays there for
    // `seconds`.
    void land(Vec3 point, float seconds) {
        if (!finite(point))
            return;
        goal_ = point;
        flying_ = false;
        held_ = std::clamp(std::isfinite(seconds) ? seconds : 0.f, config_.hold, config_.most);
        weight_ = 1;
    }
    // One frame, `seconds` long: the grip as it is drawn, from the player's
    // own (world), his shoulder on that side and the length of his arm.
    Pose update(float seconds, Pose hand, Vec3 shoulder, float arm) {
        const float dt = std::isfinite(seconds) ? std::clamp(seconds, 0.f, .1f) : 0.f;
        if (flying_)
            weight_ = std::min(1.f, weight_ + dt / config_.out);
        else if (held_ > 0)
            held_ -= dt;
        else
            weight_ = std::max(0.f, weight_ - dt / config_.back);
        flying_ = false; // until the next fly()
        if (weight_ <= 0 || !finite(hand.position) || !finite(shoulder) || !std::isfinite(arm) || arm <= .1f)
            return hand;
        const Vec3 way = goal_ - shoulder;
        const float far = length(way);
        if (!(far > .05f))
            return hand;
        const Vec3 line = way / far;
        const Vec3 at = shoulder + line * std::clamp(far - config_.fist + config_.dent, .05f, arm * config_.arm);
        if (length(at - hand.position) > config_.stray) {
            reset();
            return hand;
        }
        const float w = weight_ * weight_ * (3 - 2 * weight_);
        Pose drawn = hand;
        drawn.position = hand.position + (at - hand.position) * w;
        // Knuckles (an OpenXR grip's -y) at him, by the shortest turn from
        // the hand's own.
        const Vec3 knuckles = hand.orientation.rotate({0, -1, 0});
        const Quat round = arc(knuckles, line);
        const float angle = 2 * std::acos(std::clamp(std::abs(round.w), 0.f, 1.f));
        const Vec3 axis = round.w < 0 ? Vec3{-round.x, -round.y, -round.z} : Vec3{round.x, round.y, round.z};
        drawn.orientation = Quat::around(axis, angle * w * config_.turn) * hand.orientation;
        return drawn;
    }
    // 0..1: how far the glove is his fist's, not the hand's.
    float weight() const {
        return weight_;
    }
    void reset() {
        weight_ = held_ = 0;
        flying_ = false;
    }
    const BlowHandConfig& config() const {
        return config_;
    }

  private:
    BlowHandConfig config_;
    Vec3 goal_{};
    float weight_{}, held_{};
    bool flying_{};
};
} // namespace spidy
