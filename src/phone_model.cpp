#include "spidy/phone_model.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>

namespace spidy::phone_model {
namespace {
constexpr float pi = 3.14159265358979f;
constexpr Material glass{{.004f, .004f, .005f}, {.045f, .045f, .045f}, .96f};
constexpr Material frame{{.018f, .018f, .02f}, {.36f, .36f, .38f}, .66f};
constexpr Material gap{{.004f, .004f, .004f}, {.02f, .02f, .02f}, .2f};
constexpr Material shell{{.26f, .010f, .014f}, {.04f, .04f, .04f}, .46f};
constexpr Material web{{.085f, .004f, .006f}, {.035f, .035f, .035f}, .4f};
constexpr Material ink{{.007f, .007f, .008f}, {.05f, .05f, .05f}, .78f};
constexpr Material ring{{.03f, .03f, .032f}, {.52f, .52f, .54f}, .74f};
constexpr Material lens{{.002f, .003f, .006f}, {.07f, .08f, .13f}, .98f};
constexpr Material iris{{.001f, .001f, .002f}, {.03f, .02f, .06f}, .9f};
constexpr Material lamp{{.55f, .52f, .42f}, {.05f, .05f, .05f}, .7f};

// A rounded rectangle's outline: its corners bend in as a phone's do, slowly at first (a superellipse's quarter),
// not all at once as a circle's. Each point with the way straight out of the outline there.
struct Rim {
    float x, y, nx, ny;
};
constexpr int cornerSteps = 12;
std::vector<Rim> outline(float hw, float hh, float r, float bend) {
    std::vector<Rim> rim;
    const float signs[4][2] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
    for (int k = 0; k < 4; ++k)
        for (int s = 0; s <= cornerSteps; ++s) {
            // Anticlockwise: every other corner runs from its upright side to its level one.
            const float t = static_cast<float>(s) / cornerSteps * pi / 2, a = k % 2 ? pi / 2 - t : t;
            const float c = std::max(std::cos(a), 0.f), n = std::max(std::sin(a), 0.f);
            const float x = std::pow(c, 2 / bend), y = std::pow(n, 2 / bend);
            const float ux = std::pow(c, 2 - 2 / bend), uy = std::pow(n, 2 - 2 / bend), size = std::hypot(ux, uy);
            rim.push_back({signs[k][0] * (hw - r + r * x), signs[k][1] * (hh - r + r * y), signs[k][0] * ux / size,
                           signs[k][1] * uy / size});
        }
    return rim;
}
// A step of a profile: in from the outline, along the axis, and the normal's shares across and along.
struct Step {
    float in, along, across, up;
};
struct Axes {
    Vec3 at, u, v, n; // u x v = n
};
// The surface a profile sweeps round an outline, of one material.
void sweep(Mesh& m, const Axes& f, const std::vector<Rim>& rim, std::initializer_list<Step> steps,
           const Material& material) {
    const auto first = static_cast<uint32_t>(m.points.size()), n = static_cast<uint32_t>(rim.size());
    for (const Step& s : steps)
        for (const Rim& p : rim)
            m.points.push_back({f.at + f.u * (p.x - p.nx * s.in) + f.v * (p.y - p.ny * s.in) + f.n * s.along,
                                normalized(f.u * (p.nx * s.across) + f.v * (p.ny * s.across) + f.n * s.up), material});
    for (uint32_t r = 0; r + 1 < steps.size(); ++r)
        for (uint32_t i = 0; i < n; ++i) {
            const uint32_t j = (i + 1) % n, a = first + r * n;
            m.corners.insert(m.corners.end(), {a + i, a + j, a + n + j, a + i, a + n + j, a + n + i});
        }
}
// The flat end of one, facing along the axis (or against it).
void cap(Mesh& m, const Axes& f, const std::vector<Rim>& rim, float in, float along, const Material& material,
         bool against = false) {
    const auto first = static_cast<uint32_t>(m.points.size()), n = static_cast<uint32_t>(rim.size());
    const Vec3 facing = against ? f.n * -1.f : f.n;
    m.points.push_back({f.at + f.n * along, facing, material});
    for (const Rim& p : rim)
        m.points.push_back({f.at + f.u * (p.x - p.nx * in) + f.v * (p.y - p.ny * in) + f.n * along, facing, material});
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t a = first + 1 + i, b = first + 1 + (i + 1) % n;
        if (against)
            m.corners.insert(m.corners.end(), {first, b, a});
        else
            m.corners.insert(m.corners.end(), {first, a, b});
    }
}
// A plate standing on a face, its edge rounded: the camera and its lenses, the buttons, the port.
void plate(Mesh& m, const Axes& f, float hu, float hv, float r, float high, float round, const Material& side,
           const Material& top) {
    const auto rim = outline(hu, hv, r, 2);
    const float e = std::min(round, high);
    sweep(m, f, rim,
          {{0, 0, 1, 0}, {0, high - e, 1, 0}, {e * .29f, high - e * .29f, .707f, .707f}, {e, high, 0, 1}}, side);
    cap(m, f, rim, e, high, top);
}
// Flat pieces a hair off a face.
void piece(Mesh& m, const Axes& f, const std::vector<Vec3>& corners, float high, const Material& material) {
    const auto first = static_cast<uint32_t>(m.points.size());
    for (const Vec3& c : corners)
        m.points.push_back({f.at + f.u * c.x + f.v * c.y + f.n * high, f.n, material});
    for (uint32_t i = 1; i + 1 < corners.size(); ++i)
        m.corners.insert(m.corners.end(), {first, first + i, first + i + 1});
}
// A straight line of the web, `half` its width to either side.
void line(Mesh& m, const Axes& f, Vec3 a, Vec3 b, float half, float high, const Material& material) {
    const Vec3 along = normalized(b - a), side = Vec3{-along.y, along.x, 0} * half;
    piece(m, f, {a - side, b - side, b + side, a + side}, high, material);
}
// How far a ray from `from` along `way` stays on the case's flat, whose corners are round.
float reach(Vec3 from, Vec3 way) {
    const float hw = halfWidth - .0034f, hh = halfHeight - .0034f, r = .0115f;
    float lo = 0, hi = .2f;
    for (int i = 0; i < 24; ++i) {
        const float t = (lo + hi) / 2;
        const Vec3 p = from + way * t;
        const float x = std::max(std::abs(p.x) - (hw - r), 0.f), y = std::max(std::abs(p.y) - (hh - r), 0.f);
        (std::hypot(x, y) <= r ? lo : hi) = t;
    }
    return lo;
}
Mesh build() {
    Mesh m;
    constexpr float hd = halfDepth;
    const Axes face{{}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    // Its back as its own face: x mirrored, so u x v is still the way out.
    const Axes back{{0, 0, -hd}, {-1, 0, 0}, {0, 1, 0}, {0, 0, -1}};
    const auto rim = outline(halfWidth, halfHeight, .0145f, 2.35f);
    // The case: flat, then round into the frame.
    cap(m, face, rim, .0030f, -hd, shell, true);
    sweep(m, face, rim,
          {{.0030f, -hd, 0, -1},
           {.0021f, -hd + .00012f, .26f, -.966f},
           {.0013f, -hd + .00045f, .5f, -.866f},
           {.0007f, -hd + .00095f, .77f, -.64f},
           {.00035f, -hd + .0016f, .96f, -.28f},
           {.00030f, -hd + .0021f, 1, 0}},
          shell);
    sweep(m, face, rim, {{.00030f, -hd + .0021f, 1, 0}, {.00045f, -hd + .0022f, 1, 0}}, gap);
    // The frame: its edges eased, its side flat.
    sweep(m, face, rim,
          {{.00045f, -hd + .0022f, .3f, -.954f},
           {.00015f, -hd + .0023f, .5f, -.866f},
           {0, -hd + .0026f, 1, 0},
           {0, hd - .0011f, 1, 0},
           {.00012f, hd - .00072f, .87f, .5f},
           {.00042f, hd - .0004f, .6f, .8f},
           {.00085f, hd - .00028f, .2f, .98f}},
          frame);
    sweep(m, face, rim, {{.00085f, hd - .00028f, 0, 1}, {.00095f, hd - .00042f, 0, 1}}, gap);
    // The glass, round toward its edge.
    sweep(m, face, rim,
          {{.00095f, hd - .00042f, 1, 0},
           {.00100f, hd - .00026f, .85f, .53f},
           {.00125f, hd - .0001f, .5f, .866f},
           {.0017f, hd - .00002f, .16f, .987f},
           {.0023f, hd, 0, 1}},
          glass);
    cap(m, face, rim, .0023f, hd, glass);
    // The earpiece, a slit over the picture.
    plate(m, {{0, halfHeight - .00165f, hd}, face.u, face.v, face.n}, .0065f, .00035f, .00035f, .00002f, .00001f, gap,
          gap);
    // The web in the case, from the spider's middle out: its lines meet there and end at the case's edge.
    const Vec3 middle{0, .013f, 0};
    constexpr int spokes = 14;
    std::array<Vec3, spokes> ways;
    std::array<float, spokes> ends;
    for (int i = 0; i < spokes; ++i) {
        const float a = 2 * pi * (static_cast<float>(i) + .5f) / spokes;
        ways[i] = {std::sin(a), std::cos(a), 0};
        ends[i] = reach(middle, ways[i]);
        line(m, back, middle + ways[i] * .004f, middle + ways[i] * ends[i], .00022f, .00004f, web);
    }
    for (const float r : {.0115f, .019f, .0275f, .037f, .0475f, .059f, .0715f, .085f})
        for (int i = 0; i < spokes; ++i) {
            const int j = (i + 1) % spokes;
            if (r > ends[i] || r > ends[j])
                continue;
            // Each thread sags toward the middle between its two lines.
            const Vec3 a = middle + ways[i] * r, b = middle + ways[j] * r;
            Vec3 last = a;
            constexpr int parts = 5;
            for (int k = 1; k <= parts; ++k) {
                const float t = static_cast<float>(k) / parts;
                const Vec3 straight = a + (b - a) * t;
                const Vec3 next = straight + (middle - straight) * (.16f * 4 * t * (1 - t));
                line(m, back, last, next, .00018f, .00004f, web);
                last = next;
            }
        }
    // The spider over it.
    for (auto part : spider()) {
        for (Vec3& p : part)
            p = p * .036f + middle;
        piece(m, back, part, .00022f, ink);
    }
    // The camera, top left as its back is seen: two lenses and the lamp on a plate of dark glass.
    const Vec3 corner{-halfWidth + .0170f, halfHeight - .0176f, 0};
    const Axes island{back.at + back.u * corner.x + back.v * corner.y, back.u, back.v, back.n};
    plate(m, island, .0128f, .0134f, .0072f, .0011f, .0005f, frame, ink);
    const auto on = [&](float x, float y) {
        return Axes{island.at + island.u * x + island.v * y + island.n * .0011f, island.u, island.v, island.n};
    };
    for (const float y : {.0062f, -.0062f}) {
        const Axes f = on(-.0045f, y);
        plate(m, f, .0053f, .0053f, .0053f, .0008f, .0003f, ring, ring);
        plate(m, {f.at + f.n * .0008f, f.u, f.v, f.n}, .0044f, .0044f, .0044f, .00006f, .00004f, lens, lens);
        plate(m, {f.at + f.n * .00086f, f.u, f.v, f.n}, .0019f, .0019f, .0019f, .00004f, .00002f, iris, iris);
    }
    plate(m, on(.0068f, .0062f), .0021f, .0021f, .0021f, .0002f, .0001f, ring, lamp);
    plate(m, on(.0068f, -.0062f), .0008f, .0008f, .0008f, .00003f, .00002f, gap, gap);
    // The buttons: two for the volume on the left, the power's on the right.
    const Axes left{{-halfWidth, 0, -.0002f}, {0, 0, 1}, {0, 1, 0}, {-1, 0, 0}};
    const Axes right{{halfWidth, 0, -.0002f}, {0, 0, -1}, {0, 1, 0}, {1, 0, 0}};
    for (const float y : {.040f, .0245f})
        plate(m, {left.at + left.v * y, left.u, left.v, left.n}, .0012f, .0058f, .0012f, .0005f, .0003f, frame, frame);
    plate(m, {right.at + right.v * .031f, right.u, right.v, right.n}, .0012f, .0085f, .0012f, .0005f, .0003f, frame,
          frame);
    // The port and the speaker's holes at the bottom.
    const Axes below{{0, -halfHeight, -.0002f}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
    plate(m, below, .0044f, .0012f, .0012f, .00004f, .00002f, gap, gap);
    for (const float side : {-1.f, 1.f})
        for (int i = 0; i < 5; ++i)
            plate(m,
                  {below.at + below.u * (side * (.0095f + .0026f * static_cast<float>(i))), below.u, below.v, below.n},
                  .0007f, .0007f, .0007f, .00004f, .00002f, gap, gap);
    return m;
}
} // namespace

const Mesh& mesh() {
    static const Mesh made = build();
    return made;
}

const std::vector<std::vector<Vec3>>& spider() {
    static const std::vector<std::vector<Vec3>> pieces = [] {
        std::vector<std::vector<Vec3>> out;
        // The head and the front of its body, then the long back of it.
        out.push_back({{0, .115f, 0}, {.05f, .155f, 0}, {.058f, .205f, 0}, {.034f, .262f, 0}, {0, .285f, 0},
                       {-.034f, .262f, 0}, {-.058f, .205f, 0}, {-.05f, .155f, 0}});
        out.push_back({{0, -.32f, 0}, {.040f, -.215f, 0}, {.074f, -.11f, 0}, {.082f, -.01f, 0}, {.060f, .075f, 0},
                       {.026f, .125f, 0}, {-.026f, .125f, 0}, {-.060f, .075f, 0}, {-.082f, -.01f, 0},
                       {-.074f, -.11f, 0}, {-.040f, -.215f, 0}});
        // Four legs a side: from the body out to the knee, and on to a point.
        struct Leg {
            Vec3 hip, knee, foot;
        };
        const Leg legs[] = {{{.034f, .185f, 0}, {.170f, .325f, 0}, {.115f, .500f, 0}},
                            {{.040f, .150f, 0}, {.290f, .235f, 0}, {.330f, .440f, 0}},
                            {{.040f, .100f, 0}, {.300f, .020f, 0}, {.375f, -.250f, 0}},
                            {{.046f, .060f, 0}, {.215f, -.130f, 0}, {.185f, -.500f, 0}}};
        for (const float side : {1.f, -1.f})
            for (const Leg& leg : legs) {
                const Vec3 hip{leg.hip.x * side, leg.hip.y, 0}, knee{leg.knee.x * side, leg.knee.y, 0},
                    foot{leg.foot.x * side, leg.foot.y, 0};
                const auto aside = [](Vec3 way, float half) {
                    way = normalized(way);
                    return Vec3{-way.y, way.x, 0} * half;
                };
                const Vec3 a = aside(knee - hip, .017f), b = aside(foot - knee, .019f), k = aside(foot - hip, .024f);
                out.push_back({hip - a, knee - k, knee + k, hip + a});
                out.push_back({knee - b, foot, knee + b});
                // The knee's own corner, where the two meet.
                const Vec3 outer = cross(knee - hip, foot - knee).z > 0 ? k * -1.f : k;
                const Vec3 first = cross(knee - hip, foot - knee).z > 0 ? a * -1.f : a;
                const Vec3 second = cross(knee - hip, foot - knee).z > 0 ? b * -1.f : b;
                std::vector<Vec3> joint{knee, knee + first, knee + outer * 1.15f, knee + second};
                if (cross(joint[1] - joint[0], joint[2] - joint[0]).z < 0)
                    std::swap(joint[1], joint[3]);
                out.push_back(joint);
            }
        return out;
    }();
    return pieces;
}
} // namespace spidy::phone_model
