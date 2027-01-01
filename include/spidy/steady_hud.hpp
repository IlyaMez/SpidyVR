#pragma once
#include "math.hpp"
#include <array>
#include <cmath>
#include <cstdint>

// STEADY HUD (the tab's row on VR DISPLAY; on by default since December 31):
// the game's HUD panel shown by the headset as a quad layer of its own over the
// eye views, instead of drawn by the game into each eye pair.
//
// Drawn into the pair, the panel is part of the picture: when the headset
// shows a pair again (the game slower than the display), the runtime turns it
// to the newer head, and the panel with it: it judders (the user, October 30:
// "die Arme, das UI ... haben einen Stutter"). As a layer of its own it is
// placed every headset frame, where Follow holds it in the room. And drawn into
// the pair its text goes through the scene's scale and the eyes' temporal
// anti-aliasing, which left it too blurry to read ("ui was very blurry": the
// user, December 31); the layer shows the texture's own pixels.
//
// The panel's texture (native_hud.cpp) is copied with each new eye pair, on
// the game's queue, in the state the game's barriers left it in
// (native_eye_gpu.cpp); the XR worker copies the newest copy into the layer's
// own image. While the layer shows, the eyes leave the panel out, as with the
// HUD off; when the copies stop the panel goes back into the eyes.
namespace spidy::steady_hud {
// The panel spans what the game's view showed of it: `halfWidth` (a tangent)
// each side at `distance` metres (native_hud::panel), as high as the texture's
// shape says.
struct Quad {
    Pose pose{}; // in the tracking space: the centre, facing the head
    float width{}, height{};
    bool valid{};
};
// In front of the head at `head` (tracking space), the way the panel faces
// (Follow's orientation there; OpenXR axes, -z ahead).
inline Quad quad(Vec3 head, const Quat& facing, float halfWidth, float distance, uint32_t textureWidth,
                 uint32_t textureHeight) {
    Quad q;
    if (!(halfWidth > 0 && distance > 0 && textureWidth && textureHeight) ||
        !std::isfinite(head.x + head.y + head.z + halfWidth + distance) ||
        !std::isfinite(facing.x + facing.y + facing.z + facing.w))
        return q;
    const float n =
        std::sqrt(facing.x * facing.x + facing.y * facing.y + facing.z * facing.z + facing.w * facing.w);
    if (!(n > .5f && n < 2))
        return q;
    const Quat f{facing.x / n, facing.y / n, facing.z / n, facing.w / n};
    q.pose = {head + f.rotate({0, 0, -distance}), f};
    q.width = 2 * halfWidth * distance;
    q.height = q.width * static_cast<float>(textureHeight) / static_cast<float>(textureWidth);
    q.valid = std::isfinite(q.width + q.height) && q.width < 100 && q.height < 100;
    return q;
}
// Where an eye sees the layer, for the game's window: it shows one eye's picture, which the layer is not in
// (window_mirror.hpp). A place p = (u, v, 1) of the picture, u and v from its top left corner, is on the panel's
// texture at (across . p, down . p) / (depth . p), from its top left corner too, where depth . p is above 0: in
// front of the eye.
struct OnEye {
    std::array<float, 3> across{}, down{}, depth{};
    bool valid{};
};
// `eye`: the eye's pose in the tracking space (-z ahead, +y up). `lens`: the tangents of its field of view, left,
// right, up and down. The layer shows from its front only, as the headset shows it.
inline OnEye onEye(const Quad& quad, const Pose& eye, const std::array<float, 4>& lens) {
    OnEye out;
    if (!quad.valid || !(quad.width > 0 && quad.height > 0) || !(lens[1] > lens[0] && lens[2] > lens[3]))
        return out;
    const auto toEye = eye.orientation.conjugate();
    const Vec3 centre = toEye.rotate(quad.pose.position - eye.position);
    const auto axis = [&](Vec3 own) { return toEye.rotate(quad.pose.orientation.rotate(own)); };
    const Vec3 right = axis({1, 0, 0}), up = axis({0, 1, 0}), front = axis({0, 0, 1});
    const float facing = dot(centre, front);
    if (!(facing < -1e-4f))
        return out;
    // A ray of the eye through p is (left + (right - left) u, up + (down - up) v, -1); how much of it runs along a
    // direction of the eye's space, as a function of p.
    const auto along = [&](Vec3 a) {
        return std::array<float, 3>{(lens[1] - lens[0]) * a.x, (lens[3] - lens[2]) * a.y,
                                    lens[0] * a.x + lens[2] * a.y - a.z};
    };
    const auto alongRight = along(right), alongUp = along(up), alongFront = along(front);
    const float acrossCentre = dot(centre, right), upCentre = dot(centre, up);
    bool whole = true;
    for (size_t i = 0; i < 3; ++i) {
        out.across[i] = (acrossCentre * alongFront[i] - facing * alongRight[i]) / quad.width - .5f * alongFront[i];
        out.down[i] = (facing * alongUp[i] - upCentre * alongFront[i]) / quad.height - .5f * alongFront[i];
        out.depth[i] = -alongFront[i];
        whole = whole && std::isfinite(out.across[i] + out.down[i] + out.depth[i]);
    }
    out.valid = whole;
    return out;
}
// A copy of the panel older than this is not shown; nor is the layer, so the
// eyes draw the panel again (the game's frames stopped, a load, a menu).
inline constexpr uint64_t holdMs = 250;
inline bool fresh(uint64_t nowMs, uint64_t copiedMs, bool copied) {
    return copied && nowMs >= copiedMs && nowMs - copiedMs <= holdMs;
}
} // namespace spidy::steady_hud
