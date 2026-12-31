#pragma once
#include "math.hpp"
#include <cmath>

// How Spidy's phone (phone_model.hpp) lies in a hand of the hero's: its back on the fingers, its edge in the fold of
// the thumb, its face to the eyes as the hand is held up to read it. Fitted together with the fingers' own bend
// round it (body_ik.hpp's hold) to the skin of the suit's glove, December 31: nothing of the phone in the hand or
// of the hand in the phone by more than the glove gives, every finger's tip touching it. In the hand's own axes, so
// it is the same phone in either hand, the left's the right's seen in a mirror.
namespace spidy::phone_grip {
// Unit, and as good as square to each other: along the fingers, out of the palm, toward the thumb. In whatever
// space the phone is wanted in; its lengths are that space's metres.
struct Axes {
    Vec3 fingers{0, 0, -1}, palm{1, 0, 0}, thumb{0, 1, 0};
};
// The phone's own axes there (its right, its up, and out of its screen) and its middle, from the wrist's joint.
struct Lie {
    Vec3 right{1, 0, 0}, up{0, 1, 0}, out{0, 0, 1}, centre{};
};
// Radians: how far the phone's top leans from the thumb's way to the fingers', and how far its face turns from the
// palm's way back to the wrist and up to the thumb.
constexpr float lean = .882364f, back = .486027f, tip = .203386f;
constexpr float alongFingers = .125752f, offPalm = .048026f, towardThumb = .048725f; // the middle, metres
inline Lie lie(const Axes& hand) {
    Lie l;
    l.out = normalized(hand.palm * (std::cos(back) * std::cos(tip)) - hand.fingers * (std::sin(back) * std::cos(tip)) +
                       hand.thumb * std::sin(tip));
    const Vec3 up = hand.thumb * std::cos(lean) + hand.fingers * std::sin(lean);
    l.up = normalized(up - l.out * dot(up, l.out));
    l.right = cross(l.up, l.out);
    l.centre = hand.fingers * alongFingers + hand.palm * offPalm + hand.thumb * towardThumb;
    return l;
}
// The hand of a controller held in the fist, from its OpenXR grip pose, and its wrist: for a hand there is no
// skeleton of (BODY off).
inline Axes ofGrip(Quat grip, bool left) {
    return {grip.rotate({0, -1, 0}), grip.rotate({left ? 1.f : -1.f, 0, 0}), grip.rotate({0, 0, -1})};
}
inline Vec3 wristOfGrip(Pose grip, bool left) {
    return grip.position + grip.orientation.rotate({left ? -.02f : .02f, .09f, 0});
}
} // namespace spidy::phone_grip
