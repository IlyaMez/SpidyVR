#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace spidy {
// The game's fade to black and back: a cover its HUD movie draws over the
// whole window, by FadeOut(seconds, ..) and FadeIn(seconds, ..) (seen by
// game_prompts' reading of the movie's calls). In VR play that movie is on the
// HUD's panel, where the cover was a black box in the middle of the world
// (December 30, the first pictures after CONTINUE). The panel stays out of the
// eyes for that long instead, and the view itself is as dark as the window.
class ScreenFade {
  public:
    // From how dark it is now to dark (or clear) in `seconds`.
    void to(bool dark, double seconds, uint64_t nowMs) {
        from_ = cover(nowMs);
        to_ = dark ? 1.f : 0.f;
        startMs_ = nowMs;
        ms_ = std::isfinite(seconds) ? static_cast<float>(std::clamp(seconds, 0., 10.) * 1000) : 0.f;
    }
    // 0 clear, 1 black.
    float cover(uint64_t nowMs) const {
        const float age = nowMs > startMs_ ? static_cast<float>(nowMs - startMs_) : 0.f;
        return ms_ > age ? from_ + (to_ - from_) * age / ms_ : to_;
    }

  private:
    float from_{}, to_{}, ms_{};
    uint64_t startMs_{};
};
// The same in VR play, where nobody may be left in the dark: a cover the game
// takes off some other way than by a FadeIn opens by itself.
class PlayFade {
  public:
    static constexpr float longest = 2, opening = .5f; // seconds
    // Once per headset frame. `play`: the headset is to show VR play. Returns
    // how dark it is to be.
    float update(bool play, float cover, float seconds) {
        if (!play || !(cover > .02f)) {
            dark_ = 0;
            return 0;
        }
        dark_ += std::isfinite(seconds) ? std::clamp(seconds, 0.f, .1f) : 0.f;
        return std::clamp(cover - std::max(0.f, dark_ - longest) / opening, 0.f, 1.f);
    }

  private:
    float dark_{};
};
} // namespace spidy
