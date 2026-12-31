// The main menu's Spider-Man dressed: the shapes (title_costume.hpp).
#include "spidy/title_costume.hpp"
#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <iterator>
#include <utility>

namespace spidy::title_costume {
namespace {
constexpr float pi = 3.14159265f, turn = 2 * pi;
float mix(float a, float b, float t) {
    return a + (b - a) * t;
}
Vec3 mix(Vec3 a, Vec3 b, float t) {
    return a + (b - a) * t;
}
float smooth(float from, float to, float x) {
    const float t = std::clamp((x - from) / (to - from), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
// Smooth noise about 0, within -1 and 1, its lumps one unit across.
float noise(Vec3 p) {
    const auto corner = [](int x, int y, int z) {
        uint32_t h = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u +
                     static_cast<uint32_t>(z) * 2147483647u;
        h = (h ^ (h >> 13)) * 1274126177u;
        return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 32767.5f - 1;
    };
    const float fx = std::floor(p.x), fy = std::floor(p.y), fz = std::floor(p.z);
    const int x = static_cast<int>(fx), y = static_cast<int>(fy), z = static_cast<int>(fz);
    const auto ease = [](float t) { return t * t * (3 - 2 * t); };
    const float u = ease(p.x - fx), v = ease(p.y - fy), w = ease(p.z - fz);
    const auto row = [&](int j, int k) { return mix(corner(x, y + j, z + k), corner(x + 1, y + j, z + k), u); };
    return mix(mix(row(0, 0), row(1, 0), v), mix(row(0, 1), row(1, 1), v), w);
}
// The smooth curve through its points, 0 at the first to 1 at the last.
template <size_t n> Vec3 along(const Vec3 (&points)[n], float s) {
    const float at = std::clamp(s, 0.f, 1.f) * (n - 1);
    const int i = std::min(static_cast<int>(at), static_cast<int>(n) - 2);
    const float t = at - static_cast<float>(i);
    const Vec3 a = points[std::max(i - 1, 0)], b = points[i], c = points[i + 1],
               d = points[std::min(i + 2, static_cast<int>(n) - 1)];
    return (b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * (t * t) +
            (b * 3 - a - c * 3 + d) * (t * t * t)) *
           .5f;
}

// ---- the shapes' measures
// The headset: its front plate is a rounded rectangle about (0, middle), bent back at the sides.
constexpr float shellAcross = .098f, shellHigh = .0520f, shellMiddle = .0600f, shellBack = .1210f,
                shellFlat = .168f, shellEdge = .021f, shellBend = 1.6f, shellHug = 3.1f;
// What closes it against his face covers the whole of his mask's eyes, which reach up to his temples.
constexpr float foamMiddle = .0625f, foamHigh = .0580f, foamFace = .0480f;
// The strap's way round his head at the ears, and over his crown.
constexpr float strapRound = .0868f, strapHeight = .0545f, strapHalf = .0125f, strapThick = .0036f;
// The hat's brim: a ring about his head, higher in front.
constexpr Vec3 brimMiddle{0, .1025f, .0125f};
constexpr float brimTilt = .315f, brimAcross = .0862f, brimLong = .0885f, brimThick = .0178f;
Vec3 brimUp() {
    return {0, std::cos(brimTilt), -std::sin(brimTilt)};
}
Vec3 brimAhead() {
    return {0, std::sin(brimTilt), std::cos(brimTilt)};
}
// The fold the hat's tip hangs from, and how far down it does.
constexpr Vec3 fold{.050f, .1880f, -.026f};
constexpr float hang = .110f;

// ---- distances to them, metres, less than 0 inside: roughly, for the light alone
float toShell(Vec3 p) {
    p = {p.x, p.y - shellMiddle, p.z + shellBend * p.x * p.x};
    const float middle = (shellBack + shellFlat + shellEdge) / 2, deep = (shellFlat + shellEdge - shellBack) / 2;
    const float round = .02f;
    const Vec3 q{std::abs(p.x) - (shellAcross - round), std::abs(p.y) - (shellHigh - round),
                 std::abs(p.z - middle) - (deep - round)};
    return length({std::max(q.x, 0.f), std::max(q.y, 0.f), std::max(q.z, 0.f)}) +
           std::min(std::max({q.x, q.y, q.z}), 0.f) - round;
}
float toFoam(Vec3 p) {
    const Vec3 q{std::abs(p.x) - .066f, std::abs(p.y - foamMiddle) - .037f, std::abs(p.z - .082f) - .018f};
    return length({std::max(q.x, 0.f), std::max(q.y, 0.f), std::max(q.z, 0.f)}) - .017f;
}
float toStrap(Vec3 p) {
    const float round = std::hypot(p.x, p.z - skull[0].middle.z);
    return std::hypot(round - strapRound, std::max(std::abs(p.y - strapHeight) - strapHalf, 0.f)) - strapThick;
}
float toBrim(Vec3 p) {
    p = p - brimMiddle;
    const float high = dot(p, brimUp()), ahead = dot(p, brimAhead());
    const float n = std::hypot(p.x / brimAcross, ahead / brimLong);
    if (n < 1e-3f)
        return brimAcross;
    return std::hypot(p.x - p.x / n, ahead - ahead / n, high) - brimThick;
}
// How much of the light round a spot reaches it past the pieces near it.
template <class Distance> float open(Vec3 at, Vec3 normal, Distance distance) {
    float shut = 0, weight = 1;
    for (const float step : {.004f, .009f, .018f, .034f}) {
        shut += weight * std::max(step - distance(at + normal * step), 0.f) / step;
        weight *= .72f;
    }
    return std::clamp(1 - shut * .42f, 0.f, 1.f);
}

// ---- surfaces
// A sheet of (rows + 1) x (columns + 1) places, `place(row 0..1, column 0..1, point)`. The normals come from the
// neighbouring places, or stay as `place` gave them where the sheet is folded onto itself; `around`: the last
// column lies on the first. `flip` turns them to the other side.
template <class Place>
void sheet(Mesh& mesh, int rows, int columns, bool around, bool flip, Part part, Place place) {
    const auto first = static_cast<uint32_t>(mesh.points.size());
    const int wide = columns + 1;
    for (int r = 0; r <= rows; ++r)
        for (int c = 0; c <= columns; ++c) {
            Point p;
            p.part = part;
            place(static_cast<float>(r) / rows, static_cast<float>(c) / columns, p);
            mesh.points.push_back(p);
        }
    const auto at = [&](int r, int c) { return mesh.points[first + r * wide + c].at; };
    for (int r = 0; r <= rows; ++r)
        for (int c = 0; c <= columns; ++c) {
            const int left = c ? c - 1 : around ? columns - 1 : 0, right = c < columns ? c + 1 : around ? 1 : columns;
            Vec3 across = at(r, right) - at(r, left);
            const Vec3 down = at(std::min(r + 1, rows), c) - at(std::max(r - 1, 0), c);
            if (length(across) < 1e-5f) // a pole: its ring's neighbour instead
                across = at(r ? r - 1 : 1, right) - at(r ? r - 1 : 1, left);
            const Vec3 n = cross(down, across);
            if (const float size = length(n); size > .02f * length(down) * length(across) && size > 1e-9f)
                mesh.points[first + r * wide + c].normal = n * ((flip ? -1 : 1) / size);
        }
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < columns; ++c) {
            const uint32_t a = first + r * wide + c, b = a + 1, d = a + wide, e = d + 1;
            for (const uint32_t corner : {a, b, d, b, e, d})
                mesh.corners.push_back(corner);
        }
}
// A rounded rectangle's outline at an angle, `across` and `high` half its sides.
std::pair<float, float> outline(float angle, float across, float high, float corners) {
    const float c = std::cos(angle), s = std::sin(angle);
    const float n = std::pow(std::pow(std::abs(c) / across, corners) + std::pow(std::abs(s) / high, corners),
                             -1 / corners);
    return {n * c, n * s};
}
// A band along a curve, flat side out: `path(0..1)`, `outward(0..1)`, half its height, half its thickness; stiff
// (Part::arm) up to `arm` of its way, cloth from there.
template <class Path, class Outward>
void band(Mesh& mesh, int rows, float half, float thick, float arm, Path path, Outward outward) {
    sheet(mesh, rows, 20, true, false, Part::strap, [&](float s, float t, Point& p) {
        if (s < arm)
            p.part = Part::arm;
        const float step = .004f;
        const Vec3 way = normalized(path(std::min(s + step, 1.f)) - path(std::max(s - step, 0.f)));
        const Vec3 out = normalized(outward(s) - way * dot(outward(s), way)), high = cross(out, way);
        // The ends run out round.
        const float ends = std::sqrt(std::clamp(std::min(s, 1 - s) * rows / 2.f, 0.f, 1.f));
        const auto [h, o] = outline(t * turn, half * mix(.35f, 1, ends), thick * mix(.35f, 1, ends), 4);
        p.at = path(s) + high * h + out * o;
        p.grain = {h, o, s};
    });
}
} // namespace

std::optional<Head> headOf(const float joint[16], const float world[16]) {
    Vec3 rows[4];
    for (int r = 0; r < 4; ++r) {
        float v[3]{};
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < 4; ++k)
                v[c] += (k < 3 ? joint[r * 4 + k] : r == 3 ? 1.f : 0.f) * world[k * 4 + c];
        rows[r] = {v[0], v[1], v[2]};
        if (!finite(rows[r]) || (r < 3 && std::abs(length(rows[r]) - 1) > .05f) || (r == 3 && length(rows[r]) > 1e6f))
            return std::nullopt;
    }
    const Vec3 up = normalized(rows[1]), forward = normalized(rows[2] - up * dot(rows[2], up));
    const Vec3 left = cross(up, forward);
    if (dot(left, rows[0]) < .9f)
        return std::nullopt; // no square, right-handed frame: another kind of joint
    return Head{rows[3], left, up, forward};
}

Mesh headset(bool hat) {
    Mesh mesh;
    const auto reached = [hat](Vec3 at, Vec3 normal) {
        return open(at, normal, [hat](Vec3 p) { return hat ? toBrim(p) : 1.f; });
    };
    // The shell: from its open back over its rounded edge to the middle of the front.
    constexpr float cap = 6, back = 4, edge = 9, rows = back + edge + cap;
    sheet(mesh, static_cast<int>(rows), 96, true, true, Part::shell, [](float s, float t, Point& p) {
        const float row = s * rows;
        float inset = 0, deep = 0, whole = 1;
        if (row <= back) {
            deep = mix(shellBack, shellFlat, row / back);
            inset = row < .5f ? .003f : 0;
        } else if (row <= back + edge) {
            const float a = (row - back) / edge * pi / 2;
            inset = shellEdge * (1 - std::cos(a));
            deep = shellFlat + shellEdge * std::sin(a);
        } else {
            inset = shellEdge;
            deep = shellFlat + shellEdge;
            whole = 1 - (row - back - edge) / cap;
        }
        const auto [x, y] = outline(t * turn, shellAcross - inset, shellHigh - inset * .9f, 4.6f);
        p.at = {x * whole, shellMiddle + y * whole, 0};
        p.at.z = deep - mix(shellHug, shellBend, std::min(row / back, 1.f)) * p.at.x * p.at.x +
                 .0016f * (1 - whole * whole);
        p.grain = {p.at.x, y * whole, deep};
    });
    // What closes it against his face: it runs on into his head, which hides the rest.
    sheet(mesh, 12, 88, true, true, Part::foam, [](float s, float t, Point& p) {
        const float out = smooth(-.35f, 1.f, s);
        const auto [x, y] = outline(t * turn, mix(.0690f, .0925f, out), mix(foamHigh, .0490f, out), 7);
        p.at = {x, mix(foamMiddle, shellMiddle, s) + y, 0};
        p.at.z = mix(foamFace, shellBack + .008f, s) - shellHug * s * x * x;
        p.grain = {t * .4f, p.at.z, 0};
    });
    // The strap: stiff arms from the shell's sides to the ears, and round the back of his head.
    const Vec3 arm[] = {{.0952f, .0600f, .1300f}, {.0962f, .0597f, .1020f}, {.0945f, .0585f, .0720f},
                        {.0905f, .0567f, .0430f}, {.0872f, .0545f, .0159f}, {.0822f, .0525f, -.0131f},
                        {.0668f, .0510f, -.0400f}, {.0370f, .0500f, -.0627f}, {0, .0497f, -.0709f}};
    for (const float side : {1.f, -1.f})
        band(
            mesh, 40, strapHalf, strapThick, .44f,
            [&](float s) {
                Vec3 p = along(arm, s);
                p.x *= side;
                return p;
            },
            [&](float s) {
                Vec3 p = along(arm, s);
                p.x *= side;
                // Straight out at the arms, away from his head's middle behind the ears.
                return normalized(Vec3{p.x, 0, std::min(p.z - skull[0].middle.z, 0.f)});
            });
    // Over his crown, unless the hat is on.
    const Vec3 crown[] = {{0, .1060f, .1450f}, {0, .1230f, .1230f}, {0, .1455f, .0860f}, {0, .1608f, .0420f},
                          {0, .1636f, .0080f}, {0, .1482f, -.0360f}, {0, .1140f, -.0630f}, {0, .0560f, -.0715f}};
    if (!hat)
        band(
            mesh, 36, .0115f, .0026f, 0, [&](float s) { return along(crown, s); },
            [&](float s) { return normalized(along(crown, s) - Vec3{0, .06f, .02f}); });
    for (auto& p : mesh.points)
        p.open = reached(p.at, p.normal);
    return mesh;
}

Mesh mask(bool hat) {
    Mesh mesh;
    for (const auto& ball : skull)
        sheet(mesh, 64, 96, true, false, Part::mask, [&](float s, float t, Point& p) {
            const float down = s * pi, round = t * turn;
            const Vec3 n{std::sin(down) * std::cos(round), std::cos(down), std::sin(down) * std::sin(round)};
            p.at = ball.middle + Vec3{n.x * ball.radii.x, n.y * ball.radii.y, n.z * ball.radii.z};
        });
    for (auto& p : mesh.points)
        p.open = open(p.at, p.normal, [hat](Vec3 at) {
            return std::min({toShell(at), toFoam(at), toStrap(at), hat ? toBrim(at) : 1.f});
        });
    return mesh;
}

Mesh brim() {
    // Lumpy: the hairs are the renderer's.
    Mesh fur;
    const Vec3 up = brimUp(), ahead = brimAhead(), side{1, 0, 0};
    sheet(fur, 108, 26, true, false, Part::fur, [&](float s, float t, Point& p) {
        const float a = s * turn, b = t * turn;
        const Vec3 round = side * (std::cos(a) * brimAcross) + ahead * (std::sin(a) * brimLong);
        const Vec3 away = normalized(side * (std::cos(a) / brimAcross) + ahead * (std::sin(a) / brimLong));
        const Vec3 n = away * std::cos(b) + up * std::sin(b);
        const Vec3 rest = round + n * brimThick;
        p.at = brimMiddle + round +
               n * (brimThick * (1 + .13f * noise(rest * 78.f) + .07f * noise(rest * 150.f + Vec3{7, 1, 3})));
        p.grain = rest;
        p.open = mix(.55f, 1.f, smooth(-.9f, .5f, std::sin(b))) * (std::cos(b) < -.4f ? .5f : 1.f);
    });
    return fur;
}

void hat(Vec3 tip, Hat& out) {
    out.cloth.points.clear();
    out.cloth.corners.clear();
    out.bobble.points.clear();
    out.bobble.corners.clear();
    const Vec3 up = brimUp(), side{1, 0, 0};
    // The cloth's middle line: up out of the brim, over the fold, and down to the tip.
    const Vec3 hung = tip - fold;
    const Vec3 spine[] = {brimMiddle - up * .006f, brimMiddle + up * .034f, brimMiddle + up * .066f + side * .012f,
                          fold,
                          fold + hung * .42f + Vec3{.018f, .022f, 0} * (1 - .5f * std::abs(hung.y) / hang),
                          tip};
    constexpr int rows = 84, columns = 64;
    // How wide it is all over, with its creases: the same however it hangs.
    const auto fallen = [](float s) { return std::exp(-std::pow((s - .60f) / .13f, 2.f)); };
    static const std::vector<float> widths = [&] {
        std::vector<float> w;
        for (int r = 0; r <= rows; ++r)
            for (int k = 0; k <= columns; ++k) {
                const float s = static_cast<float>(r) / rows, a = static_cast<float>(k) / columns * turn;
                const float x = std::cos(a), y = std::sin(a);
                // Wide over his crown, then narrower down to the bobble.
                const float wide = mix(1.f, .2f, std::pow(smooth(.08f, 1.02f, s), .82f)) + .05f * std::sin(s * pi);
                const float lumps = noise({x * 1.7f + 5, y * 1.7f, s * 9}) * .055f +
                                    noise({x * 3.4f, y * 3.4f + 9, s * 17}) * .03f +
                                    fallen(s) * .11f * std::sin(s * 62 + 2.5f * noise({x * 1.3f, y * 1.3f, 4}));
                w.push_back(wide * (1 + lumps * smooth(.02f, .22f, s)));
            }
        return w;
    }();
    Vec3 across = side; // turned along with the line, so the cloth does not twist
    Vec3 middles[rows + 1], lefts[rows + 1], fronts[rows + 1];
    for (int r = 0; r <= rows; ++r) {
        const float s = static_cast<float>(r) / rows;
        middles[r] = along(spine, s);
        const Vec3 way = normalized(along(spine, std::min(s + .01f, 1.f)) - along(spine, std::max(s - .01f, 0.f)));
        across = normalized(across - way * dot(across, way));
        lefts[r] = across;
        fronts[r] = cross(across, way);
    }
    sheet(out.cloth, rows, columns, true, true, Part::cloth, [&](float s, float t, Point& p) {
        const int r = static_cast<int>(std::lround(s * rows)), k = static_cast<int>(std::lround(t * columns));
        const float a = t * turn, c = std::cos(a), size = widths[r * (columns + 1) + k];
        const float folded = fallen(s); // flat there
        p.at = middles[r] + lefts[r] * (c * brimAcross * .97f * size * (1 - .42f * folded)) +
               fronts[r] * (std::sin(a) * brimLong * .97f * size);
        // It lies on his crown, which never shows beside it.
        const Vec3 q = p.at - skull[0].middle, room = skull[0].radii * 1.055f;
        const float inside = length({q.x / room.x, q.y / room.y, q.z / room.z});
        if (inside < 1 && inside > .2f)
            p.at = skull[0].middle + q / inside;
        p.normal = normalized(p.at - middles[r]);
        p.grain = {a * .085f, s * .36f, 0};
        p.open = mix(.35f, 1.f, smooth(.03f, .16f, s)) * (1 - .25f * folded * std::max(-c, 0.f));
    });
    const Vec3 middle = tip + normalized(tip - spine[4]) * (bobble * .55f);
    sheet(out.bobble, 26, 38, true, false, Part::fur, [&](float s, float t, Point& p) {
        const float down = s * pi, round = t * turn;
        const Vec3 n{std::sin(down) * std::cos(round), std::cos(down), std::sin(down) * std::sin(round)};
        const Vec3 rest = n * bobble;
        p.at = middle + n * (bobble * (1 + .11f * noise(rest * 85.f + Vec3{3, 11, 5}) +
                                       .06f * noise(rest * 170.f + Vec3{1, 4, 9})));
        p.grain = rest + Vec3{1, 0, 0};
        p.open = 1;
    });
}

Vec3 Tip::update(const Head& head, double seconds) {
    // The stiff cloth holds it out to his left; the weight and the wind do the rest.
    constexpr float weight = 9.8f, stiff = 46, drag = 2.6f;
    const Vec3 anchor = head.at + head.out(fold);
    const Vec3 rest = anchor + head.out(normalized(Vec3{.80f, -.60f, .02f}) * hang);
    if (!set_ || seconds < last_ || seconds - last_ > .5 || length(anchor - anchor_) > .3f) {
        at_ = rest;
        speed_ = {};
        last_ = seconds - .25; // settles into its weight before it is seen
        anchor_ = anchor;
        set_ = true;
    }
    const auto steps = std::clamp(static_cast<int>(std::ceil((seconds - last_) * 240)), 0, 120);
    const float dt = steps ? static_cast<float>((seconds - last_) / steps) : 0.f;
    const Vec3 from = anchor_;
    for (int i = 1; i <= steps; ++i) {
        const Vec3 hung = mix(from, anchor, static_cast<float>(i) / steps);
        const auto when = static_cast<float>(std::fmod(last_ + i * static_cast<double>(dt), 1000.));
        const Vec3 wind{.55f * std::sin(when * 1.7f) + .35f * std::sin(when * 4.1f + 1), 0,
                        .45f * std::sin(when * 2.3f + 2)};
        speed_ += (Vec3{0, -weight, 0} + (rest - at_) * stiff + wind - speed_ * drag) * dt;
        at_ += speed_ * dt;
        // Never through his head, and never off its thread.
        Vec3 p = head.in(at_ - head.at);
        for (const auto& ball : skull) {
            const float room = bobble + .012f;
            const Vec3 q = p - ball.middle;
            const float n =
                length({q.x / (ball.radii.x + room), q.y / (ball.radii.y + room), q.z / (ball.radii.z + room)});
            if (n < 1 && n > 1e-3f)
                p = ball.middle + q / n;
        }
        const Vec3 kept = hung + limited(head.at + head.out(p) - hung, hang);
        if (length(kept - at_) > 1e-6f) {
            const Vec3 push = normalized(kept - at_);
            speed_ = speed_ - push * std::min(dot(speed_, push), 0.f);
            at_ = kept;
        }
    }
    last_ = seconds;
    anchor_ = anchor;
    return head.in(at_ - head.at);
}
} // namespace spidy::title_costume
