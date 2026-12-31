#include "christmas.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace launcher::christmas {
namespace {

constexpr float kTurn = 6.2831853f;
constexpr ImU32 kInk = IM_COL32(11, 10, 20, 255), kSnow = IM_COL32(247, 245, 238, 255),
                kSnowShade = IM_COL32(190, 199, 226, 255), kCloth = IM_COL32(227, 38, 47, 255),
                kClothShade = IM_COL32(158, 22, 34, 255), kStrand = IM_COL32(185, 180, 208, 255);

ImU32 faded(ImU32 color, float alpha) {
    const auto a = static_cast<ImU32>(std::clamp(alpha, 0.f, 1.f) * 255.f + .5f);
    return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

// The same number, 0 to 1, for the same seed: every flake, light and heap of snow keeps its own.
float roll(uint32_t seed) {
    seed = (seed ^ (seed >> 16)) * 0x7feb352du;
    seed = (seed ^ (seed >> 15)) * 0x846ca68bu;
    seed ^= seed >> 16;
    return static_cast<float>(seed & 0xffffff) / 16777216.f;
}

// Moves as the print does, in held poses: twelve a second.
double held(double seconds) {
    return std::floor(seconds * 12) / 12;
}

// Fills between two contours with the same x's. Triangles without a soft edge of their own, which would show as
// seams between them, then a hairline along both contours to soften those.
void fillBetween(ImDrawList* draw, const std::vector<ImVec2>& upper, const std::vector<ImVec2>& lower, ImU32 color) {
    const auto flags = draw->Flags;
    draw->Flags &= ~ImDrawListFlags_AntiAliasedFill;
    for (size_t i = 0; i + 1 < upper.size(); ++i)
        draw->AddQuadFilled(upper[i], upper[i + 1], lower[i + 1], lower[i], color);
    draw->Flags = flags;
    draw->AddPolyline(upper.data(), static_cast<int>(upper.size()), color, 0, 1.2f);
    draw->AddPolyline(lower.data(), static_cast<int>(lower.size()), color, 0, 1.2f);
}

} // namespace

void snow(ImDrawList* draw, ImVec2 min, ImVec2 max, ImVec2 clipMin, ImVec2 clipMax, float scale, double seconds,
          float strength, bool behindWords) {
    const float width = max.x - min.x, height = max.y - min.y;
    if (!(width > 1) || !(height > 1) || !(scale > 0))
        return;
    // As thick in a large window as in a small one.
    const int flakes = std::clamp(static_cast<int>(width * height / (scale * scale * 6500)), 0, 500);
    const double now = held(seconds);
    const float drop = height + 24 * scale;
    draw->PushClipRect(clipMin, clipMax, true);
    for (uint32_t i = 0; i < static_cast<uint32_t>(flakes); ++i) {
        const auto one = [&](uint32_t which) { return roll(i * 7 + which + 1); };
        // Far, small and slow, or near, large and faster.
        const float near = one(0) * one(0), radius = scale * (.9f + 2.6f * near);
        const double fall = one(1) * drop + now * scale * (13 + 24 * near);
        const float y = min.y - 12 * scale + static_cast<float>(std::fmod(fall, static_cast<double>(drop)));
        const float sway = scale * (5 + 11 * one(2)) *
                           static_cast<float>(std::sin(now * (.5 + .7 * one(3)) + kTurn * one(4)));
        const float x = min.x + one(5) * width + sway;
        if (x + radius < clipMin.x || x - radius > clipMax.x || y + radius < clipMin.y || y - radius > clipMax.y)
            continue;
        const ImU32 color = faded(kSnow, strength * (.38f + .5f * near));
        if (behindWords || radius < 2.1f * scale) {
            draw->AddCircleFilled(ImVec2(x, y), std::min(radius, 2.4f * scale), color, 12);
            continue;
        }
        // A near one shows its six arms, each with its two barbs, turning as it falls.
        const float turn = static_cast<float>(std::fmod(now * (.25 + .4 * one(6)), 1.)) * kTurn;
        const float reach = radius * 1.55f;
        for (int arm = 0; arm < 6; ++arm) {
            const auto from = [&](float along, float angle) {
                const float a = turn + kTurn * static_cast<float>(arm) / 6;
                return ImVec2(x + reach * (std::cos(a) * along + std::cos(a + angle) * .34f * (angle != 0)),
                              y + reach * (std::sin(a) * along + std::sin(a + angle) * .34f * (angle != 0)));
            };
            draw->AddLine(ImVec2(x, y), from(1, 0), color, scale * .8f);
            for (float side : {-1.05f, 1.05f})
                draw->AddLine(from(.52f, 0), from(.52f, side), color, scale * .7f);
        }
    }
    draw->PopClipRect();
}

void lights(ImDrawList* draw, float left, float right, float y, float scale, double seconds) {
    const float width = right - left;
    if (!(width > 1) || !(scale > 0))
        return;
    constexpr std::array<ImU32, 4> colors = {IM_COL32(255, 72, 80, 255), IM_COL32(255, 225, 77, 255),
                                             IM_COL32(38, 214, 128, 255), IM_COL32(18, 214, 255, 255)};
    constexpr int perSpan = 4;
    const int spans = std::max(1, static_cast<int>(std::lround(width / (104 * scale))));
    const float span = width / static_cast<float>(spans), sag = 7.5f * scale;
    const auto beat = static_cast<uint32_t>(std::max(0., std::floor(seconds)));
    for (int k = 0; k < spans; ++k) {
        const float x = left + span * static_cast<float>(k);
        const auto on = [&](float t) { return ImVec2(x + span * t, y + 4 * sag * t * (1 - t)); };
        draw->AddBezierQuadratic(on(0), ImVec2(x + span / 2, y + 2 * sag), on(1), faded(kStrand, .55f), scale);
        for (int n = 0; n < perSpan; ++n) {
            const ImVec2 hook = on((static_cast<float>(n) + .5f) / perSpan);
            const auto bulb = static_cast<uint32_t>(k * perSpan + n);
            const ImU32 color = colors[bulb % colors.size()];
            // A few rest in every second, each time others.
            const bool lit = roll(bulb * 131 + beat * 7919 + 17) > .16f;
            const ImVec2 c(hook.x, hook.y + 5.6f * scale);
            if (lit) {
                draw->AddCircleFilled(c, 7.5f * scale, faded(color, .1f), 20);
                draw->AddCircleFilled(c, 5 * scale, faded(color, .16f), 16);
            }
            draw->AddRectFilled(ImVec2(hook.x - 1.4f * scale, hook.y - .4f * scale),
                                ImVec2(hook.x + 1.4f * scale, hook.y + 3 * scale), faded(kStrand, .8f), .6f * scale);
            draw->AddEllipseFilled(c, ImVec2(2.5f * scale, 3.3f * scale), faded(color, lit ? 1.f : .34f), 0, 16);
            if (lit)
                draw->AddCircleFilled(ImVec2(c.x - .8f * scale, c.y - 1.1f * scale), .8f * scale, faded(kSnow, .85f),
                                      8);
        }
    }
}

void snowOn(ImDrawList* draw, ImVec2 at, float width, float scale, unsigned seed) {
    if (!(width > 24 * scale) || !(scale > 0))
        return;
    const auto one = [&](uint32_t which) { return roll(seed * 977 + which * 31 + 5); };
    // Where it hangs over the edge: a rounded lobe every 26 to 60, some longer than others.
    struct Lobe {
        float x, half, down;
    };
    std::vector<Lobe> lobes;
    uint32_t n = 0;
    for (float x = 9 * scale; x < width - 9 * scale; ++n) {
        const float half = scale * (9 + 13 * one(n * 3));
        const float down = scale * (1.5f + 7 * one(n * 3 + 1) * one(n * 3 + 1));
        lobes.push_back({x + half * .8f, half, down});
        x += half * (1.35f + .5f * one(n * 3 + 2));
    }
    const float phase = kTurn * one(4001), step = std::max(2.f, 2.5f * scale);
    std::vector<ImVec2> upper, lower;
    const float from = 1.5f * scale, to = width - 1.5f * scale;
    for (float x = from;; x += step) {
        x = std::min(x, to);
        // It tapers off to both ends, and heaps up a little here and there.
        const float end = std::clamp(std::min(x - from, to - x) / (11 * scale), 0.f, 1.f);
        const float round = std::sqrt(1 - (1 - end) * (1 - end));
        const float heap = 4.2f + 1.3f * std::sin(x / (31 * scale) + phase) +
                           .8f * std::sin(x / (12.5f * scale) + 2 * phase);
        float down = 1.2f * scale;
        for (const Lobe& lobe : lobes) {
            const float off = (x - lobe.x) / lobe.half;
            if (std::abs(off) < 1)
                down = std::max(down, 1.2f * scale + lobe.down * std::sqrt(1 - off * off));
        }
        upper.push_back(ImVec2(at.x + x, at.y + 1.2f * scale - scale * heap * round));
        lower.push_back(ImVec2(at.x + x, at.y + 1.2f * scale + (down - .4f * scale) * round));
        if (x >= to)
            break;
    }
    // A shade under it, then the snow.
    std::vector<ImVec2> shade = lower;
    for (ImVec2& p : shade)
        p.y += 1.6f * scale;
    fillBetween(draw, upper, shade, kSnowShade);
    fillBetween(draw, upper, lower, kSnow);
}

void hat(ImDrawList* draw, ImVec2 center, float radius) {
    // In the hat's own axes: x along its brim, y up out of the disc, the disc's radius as the unit. It sits up and
    // to the left on the disc.
    constexpr float lean = .46f; // radians from upright
    const float c = std::cos(lean), s = std::sin(lean);
    const ImVec2 right(c, -s), up(-s, -c);
    const auto at = [&](float x, float y) {
        const float out = y + .70f;
        return ImVec2(center.x + radius * (right.x * x + up.x * out), center.y + radius * (right.y * x + up.y * out));
    };
    const float ink = std::max(1.f, radius * .055f);
    // The crown, up from the brim and over.
    const auto crown = [&] {
        draw->PathLineTo(at(.66f, .04f));
        draw->PathBezierCubicCurveTo(at(.64f, .56f), at(.40f, .98f), at(.02f, 1.00f), 18);
        draw->PathBezierCubicCurveTo(at(-.40f, 1.00f), at(-.72f, .62f), at(-.70f, .04f), 18);
    };
    crown();
    draw->PathFillConvex(kCloth);
    // The shade the tip throws on it.
    draw->PathLineTo(at(.10f, .90f));
    draw->PathBezierCubicCurveTo(at(-.02f, .60f), at(-.26f, .34f), at(-.42f, .06f), 14);
    draw->PathLineTo(at(-.70f, .04f));
    draw->PathBezierCubicCurveTo(at(-.72f, .62f), at(-.40f, 1.00f), at(.02f, 1.00f), 18);
    draw->PathFillConcave(kClothShade);
    crown();
    draw->PathStroke(kInk, ImDrawFlags_Closed, ink);
    // Fur: a row of tufts, inked behind, then white. The brim bends with the disc.
    struct Tuft {
        ImVec2 at;
        float radius;
    };
    const auto fur = [&](const Tuft* tufts, int count) {
        for (int i = 0; i < count; ++i)
            draw->AddCircleFilled(tufts[i].at, tufts[i].radius + ink, kInk, 20);
        for (int i = 0; i < count; ++i)
            draw->AddCircleFilled(tufts[i].at, tufts[i].radius, kSnowShade, 20);
        for (int i = 0; i < count; ++i)
            draw->AddCircleFilled(ImVec2(tufts[i].at.x + radius * .012f, tufts[i].at.y - radius * .035f),
                                  tufts[i].radius * .88f, kSnow, 20);
    };
    std::array<Tuft, 9> brim{};
    for (uint32_t i = 0; i < brim.size(); ++i) {
        const float x = -.76f + 1.52f * static_cast<float>(i) / static_cast<float>(brim.size() - 1);
        brim[i] = {at(x, .07f - .16f * x * x), radius * (.155f + .035f * roll(i + 71))};
    }
    fur(brim.data(), static_cast<int>(brim.size()));
    // The tip, flopped over the brim's left end, and its bobble.
    const auto tip = [&] {
        draw->PathLineTo(at(.10f, .985f));
        draw->PathBezierCubicCurveTo(at(-.42f, 1.10f), at(-1.16f, .82f), at(-1.20f, .02f), 20);
        draw->PathLineTo(at(-1.00f, .00f));
        draw->PathBezierCubicCurveTo(at(-.98f, .40f), at(-.62f, .66f), at(-.16f, .66f), 18);
        draw->PathBezierCubicCurveTo(at(-.02f, .72f), at(.08f, .84f), at(.10f, .985f), 8);
    };
    tip();
    draw->PathFillConcave(kCloth);
    tip();
    draw->PathStroke(kInk, ImDrawFlags_Closed, ink);
    const Tuft bobble{at(-1.12f, -.12f), radius * .225f};
    fur(&bobble, 1);
}

void candyCane(ImDrawList* draw, ImVec2 min, ImVec2 max, float scale) {
    // Leaning as the print's swipes do (tan 12 degrees), the stripes twice as far.
    const float height = max.y - min.y, lean = height * .2126f, stripe = 5 * scale, slant = height * 1.1f;
    const auto quad = [&](float x0, float x1, float shift, ImU32 color) {
        draw->AddQuadFilled(ImVec2(x0 + shift, min.y), ImVec2(x1 + shift, min.y), ImVec2(x1, max.y), ImVec2(x0, max.y),
                            color);
    };
    quad(min.x, max.x, lean, kSnow);
    draw->PushClipRect(ImVec2(min.x, min.y), ImVec2(max.x + lean, max.y), true);
    for (float x = min.x; x < max.x; x += stripe * 2)
        quad(x, std::min(x + stripe, max.x), x + stripe >= max.x ? lean : slant, kCloth);
    draw->PopClipRect();
}

} // namespace launcher::christmas
