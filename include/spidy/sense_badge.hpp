#pragma once
#include "web_visual.hpp"
#include <algorithm>
#include <cmath>

// The badge of a Spider-Sense warning (spider_sense.hpp), the same drawing in
// both UI styles (web_visual.cpp's appendSense, tech_marks.cpp's): the lines
// inside a ring that closes on the blow, and across the ring's foot a slab in
// the answer's colour with the answer on it in one word.
//
// Until December 31 the colour alone said what to do, in the thin white ring
// a target had too, and it stood over the attacker's head: over the brow of a
// player who looks at the chest of one at arm's length. "Clearer threats" was
// part of the idea that won the players' poll of November 25.
//
// All in the badge's own plane, x to the viewer's right and y up, in units of
// its size.
namespace spidy::sense_badge {
// Its size, metres, on an attacker `away` metres off: a hand wide at arm's
// length, most of that on screen farther off.
inline float sizeOf(float away) {
    return .055f * std::clamp(away / .9f, 1.4f, 9.f);
}
// Its size in the sightline, a metre off.
constexpr float sightSize = .04f;
// The ring's radius, `left` 1..0 of the warning's time; and its last notch.
inline float ringOf(float left) {
    return 1.02f + .55f * std::clamp(left, 0.f, 1.f);
}
inline bool landing(float left) {
    return left <= 1.f / 8 + 1e-4f;
}
// What to do, in a word.
inline const char* wordOf(SenseAnswer answer) {
    switch (answer) {
    case SenseAnswer::Dodge:
        return "DODGE!";
    case SenseAnswer::Jump:
        return "JUMP!";
    default:
        return "PUNCH!";
    }
}
// The slab: its middle's height, half its own, the word's, and how far it
// goes past the word at either end.
constexpr float slab = -.84f, slabHalf = .4f, wordHeight = .52f, margin = .2f;
// Where it goes for an attacker whose head's top is at `head`: over his head,
// this side of him, and no higher than `rise` (radians) over the middle of
// the player's view (`gaze`: the way his head points; zero: not told). For
// one close by that is lower, down to his face.
constexpr float rise = .3f;
inline Vec3 placeOf(Vec3 head, float size, Vec3 viewer, Vec3 gaze) {
    Vec3 at = head + Vec3{0, .14f + .5f * size, 0};
    const float level = std::hypot(at.x - viewer.x, at.z - viewer.z);
    if (finite(gaze) && length(gaze) > .5f && level > .1f) {
        const float most = std::asin(std::clamp(gaze.y / length(gaze), -1.f, 1.f)) + rise;
        const float highest = viewer.y + level * std::tan(std::clamp(most, -1.4f, 1.4f));
        at.y = std::clamp(highest, head.y - .12f, at.y);
    }
    return inFront(at, viewer, .16f);
}
} // namespace spidy::sense_badge
