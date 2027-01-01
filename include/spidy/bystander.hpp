#pragma once
#include "math.hpp"
#include <algorithm>
#include <cmath>
#include <optional>

// Whom the hands may not aim at. The user, December 31, with the claws of a
// web on the police in the first mission's hall: "dont allow to aim at
// civilians or cops". Who they are is the game's own friend-or-foe
// (game_targets::stanceOf). Here is the aim's side of it: a hand whose line
// meets such a person's body finds nothing there. No mark shows, and neither
// a web nor a web ball leaves the hand. Until then a web went past a civilian
// to the wall behind him, with its mark on that wall drawn over him.
namespace spidy {
// A person's body as a line: from where he stands through his pelvis and his
// chest to his head, as he stands, kneels or lies.
struct Bystander {
    Vec3 feet{}, pelvis{}, chest{}, head{};
    // One whose skeleton is not read: upright, as tall as this.
    static Bystander standing(Vec3 at, float height = 1.75f) {
        return {at, at + Vec3{0, height * .55f, 0}, at + Vec3{0, height * .78f, 0}, at + Vec3{0, height, 0}};
    }
};
// Half as wide as a person, and how far off a person is still somebody the
// player points at, metres: at this distance he is a degree wide.
constexpr float bystanderRadius = .3f, bystanderReach = 30;
// How far along the line his body is met; none where the line passes him by
// more than `radius`, or he is further off than `distance`.
inline std::optional<float> meets(const Bystander& who, Vec3 origin, Vec3 direction, float distance,
                                  float radius = bystanderRadius) {
    if (!finite(origin) || !finite(direction) || !(length(direction) > .5f) || !(distance > 0))
        return {};
    const Vec3 line = normalized(direction), body[]{who.feet, who.pelvis, who.chest, who.head};
    std::optional<float> nearest;
    for (int i = 0; i < 3; ++i) {
        const Vec3 part = body[i + 1] - body[i], from = body[i] - origin;
        if (!finite(part) || !finite(from))
            continue;
        // Where the two come nearest to each other: `t` of the way up this
        // part of him, `s` metres along the line, each kept on its own.
        const float size = dot(part, part), lean = dot(part, line), ahead = dot(from, line), off = dot(from, part);
        const float flat = size - lean * lean;
        float t = flat > 1e-6f ? std::clamp((ahead * lean - off) / flat, 0.f, 1.f) : 0.f;
        const float s = std::clamp(ahead + lean * t, 0.f, distance);
        if (size > 1e-8f)
            t = std::clamp((s * lean - off) / size, 0.f, 1.f);
        if (length(from + part * t - line * s) <= radius && (!nearest || s < *nearest))
            nearest = s;
    }
    return nearest;
}
} // namespace spidy
