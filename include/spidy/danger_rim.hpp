#pragma once
// Red at the edge of the view while Spider-Man has little health left, brighter for a moment as a blow lands then.
// The game says so with an effect over its screen, and the eyes go without those (screen_effects.hpp): made for one
// flat picture, it filled each eye with red but for a hole about the middle of that eye's own picture, and the two
// never met. This one goes by direction, so both eyes have it in the same places (D3D12Renderer::Grade::danger).
// The game's (hero_damage_state_health_critical, a pulse about twice a second) is there from just under a quarter
// of his health down: at 24 of 100, not at 24.5. Outside a fight he is back at a quarter within a second or two.
#include <algorithm>
#include <cmath>

namespace spidy::danger_rim {
// His health, 0 to 1 of the most he can have: some red below lowHealth, the most at rest from deadly on.
inline constexpr float lowHealth = .25f, deadly = .1f;
// How red it is at rest (1: as a blow lands), how fast it comes and goes (seconds, to two thirds of the way), and
// how long a blow's own red, on top of that, takes to go.
inline constexpr float atRest = .65f, easeSeconds = .35f, blowSeconds = .6f;

class Rim {
  public:
    // Once per headset frame. playing: VR shows play. health: his now (1 while unknown); lost: the share of it a
    // blow has just taken. Returns Grade::danger, 0 to 1.
    float update(float seconds, bool playing, float health, float lost) {
        if (!playing || !std::isfinite(seconds) || seconds <= 0) {
            rest_ = blow_ = 0;
            return 0;
        }
        const float dt = std::min(seconds, .1f);
        const float t = std::isfinite(health) ? std::clamp((lowHealth - health) / (lowHealth - deadly), 0.f, 1.f) : 0.f;
        // Never faint: what is there at all is meant to be seen.
        const float wanted = t > 0 ? atRest * (.5f + .5f * t) : 0.f;
        rest_ += (wanted - rest_) * (1 - std::exp(-dt / easeSeconds));
        if (wanted == 0 && rest_ < .004f)
            rest_ = 0;
        blow_ = lost > 0 && t > 0 ? 1.f : std::max(0.f, blow_ - dt / blowSeconds);
        return rest_ + (1 - rest_) * blow_ * blow_;
    }

  private:
    float rest_{}, blow_{};
};
} // namespace spidy::danger_rim
