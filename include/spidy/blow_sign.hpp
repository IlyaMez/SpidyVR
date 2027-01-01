#pragma once
#include "web_strike.hpp"
#include <algorithm>
#include <array>
#include <cmath>

// The sign of a called blow (web_strike.hpp's Cues), the same drawing in both
// UI styles (web_visual.cpp's appendCue, tech_marks.cpp's): a swung arrow that
// goes through his chest the way the fist must go, a fist that travels along
// it from where the player's comes from to where it meets him, again and
// again, and the blow's name beside it.
//
// The first drawing was an arrow alone, inside a ring that ran down with the
// flow's time. In a fight it did not say what to do: "its not clear where you
// wanted to move at times" (December 31). An arrow over a thug can mean go
// there, look there or dodge there; a fist going through him means one thing.
//
// All in the mark's own plane, x to the viewer's right and y up, in sizes of
// the mark, his chest at the middle.
namespace spidy::blow_sign {
// How large the mark on an enemy is `distance` metres off, in metres: a sign's
// unit (it is about two and a half units long), or the plain mark's reach from
// its middle. The same on screen from arm's length to 4.5 m, smaller beyond:
// a sign is as wide as his chest is there, the plain mark half of that.
inline float sizeOf(float distance, bool called, bool finisher) {
    const float near = std::clamp(distance / .9f, 1.f, 5.f);
    return (!called ? .042f : finisher ? .078f : .066f) * near;
}
struct Point {
    float x{}, y{};
};
inline Point operator+(Point a, Point b) {
    return {a.x + b.x, a.y + b.y};
}
inline Point operator-(Point a, Point b) {
    return {a.x - b.x, a.y - b.y};
}
inline Point operator*(Point a, float s) {
    return {a.x * s, a.y * s};
}
inline Point unit(Point a) {
    const float n = std::sqrt(a.x * a.x + a.y * a.y);
    return n > 1e-6f ? a * (1 / n) : Point{1, 0};
}
// The way the fist goes, as the viewer sees him.
inline Point wayOf(CueWay way) {
    switch (way) {
    case CueWay::Left:
        return {-1, 0};
    case CueWay::Right:
        return {1, 0};
    case CueWay::Up:
        return {0, 1};
    default:
        return {0, -1};
    }
}
inline const char* wordOf(CueWay way) {
    switch (way) {
    case CueWay::Left:
    case CueWay::Right:
        return "HOOK";
    case CueWay::Up:
        return "UPPERCUT";
    case CueWay::Down:
        return "SMASH";
    default:
        return "";
    }
}
// The arrow: a brush's stroke that widens from its tail to its head and bows
// as a swung arm does (a hook over the top, an uppercut and a hammer blow out
// to the right), then the head, its barbs swept back.
struct Arrow {
    static constexpr int count = 11;
    std::array<Point, count> points{};
    std::array<float, count> halves{};
    Point tip{}, notch{}, barbs[2]{};
};
// A place on its stroke, t = 0 at the tail and 1 at the neck, and the way it
// goes there. It passes the middle of his chest at t = `contact`.
inline constexpr float contact = .647f;
struct Place {
    Point at{}, way{};
};
inline Place along(CueWay way, float t) {
    // One bend: from outside him, through his chest, out on the other side.
    constexpr Point from{-1.35f, -.338f}, bend{-.2f, .182f}, to{.62f, -.098f};
    const Point forward = wayOf(way);
    // What bows out: up for a hook, the viewer's right for the others.
    const Point out = std::abs(forward.x) > .5f ? Point{0, 1} : Point{1, 0};
    const auto placed = [&](Point p) { return forward * p.x + out * p.y; };
    const float u = 1 - t;
    const Point at = from * (u * u) + bend * (2 * u * t) + to * (t * t);
    const Point goes = (bend - from) * u + (to - bend) * t;
    return {placed(at), unit(placed(goes))};
}
inline Arrow arrow(CueWay way) {
    Arrow a;
    for (int i = 0; i < Arrow::count; ++i) {
        const float t = static_cast<float>(i) / (Arrow::count - 1);
        a.points[static_cast<size_t>(i)] = along(way, t).at;
        a.halves[static_cast<size_t>(i)] = .045f + .125f * t;
    }
    const Place neck = along(way, 1);
    const Point across{-neck.way.y, neck.way.x};
    a.notch = neck.at - neck.way * .02f;
    a.tip = neck.at + neck.way * .6f;
    a.barbs[0] = neck.at + across * .43f - neck.way * .14f;
    a.barbs[1] = neck.at - across * .43f - neck.way * .14f;
    return a;
}
// Where the fist is `age` seconds after the sign has landed: it waits at the
// tail, is thrown faster and faster, stays where it meets him with the burst
// of a hit, is gone for a moment and starts again.
struct Fist {
    static constexpr float seconds = .75f; // a round
    bool shown{}, hit{};
    float t{}; // along()'s
};
inline Fist fist(float age) {
    if (!(age >= 0))
        return {true, false, 0};
    const float round = std::fmod(age, Fist::seconds) / Fist::seconds;
    constexpr float waits = 2.f / 9, meets = 4.f / 9, gone = 8.f / 9;
    if (round < waits)
        return {true, false, 0};
    if (round < meets) {
        const float thrown = (round - waits) / (meets - waits);
        return {true, false, contact * thrown * std::sqrt(thrown)};
    }
    return {round < gone, round < gone, contact};
}
// The flow's time is nearly up (CueView::left): the sign blinks.
inline constexpr float hurry = .3f;
// Where the blow's name goes: beside the arrow's tail or under it, never over
// his face or the arrow; the left end or the middle of its baseline.
struct Name {
    Point at{};
    bool centred{};
    float height{}, room{};
};
inline Name nameOf(CueWay way) {
    constexpr float height = .4f;
    switch (way) {
    case CueWay::Up:
        return {{.34f, -1.2f}, false, height, 1.75f};
    case CueWay::Down:
        return {{.34f, .88f}, false, height, 1.75f};
    default:
        return {{0, -.62f - height}, true, height, 1.75f};
    }
}
} // namespace spidy::blow_sign
