#include "spidy/web_visual.hpp"
#include "spidy/blow_sign.hpp"
#include "spidy/gadget_wheel.hpp"
#include "spidy/overlay_text.hpp"
#include "spidy/sense_badge.hpp"
#include "spidy/soft_shapes.hpp"
#include "spidy/tech_marks.hpp"
#include <string>

namespace spidy {
namespace {
using soft::perpendicular, soft::quad, soft::softArc, soft::softBar, soft::softPolygon, soft::softTriangle;
constexpr float pi = 3.14159265f;
constexpr float braid = .075f; // metres per visible twist of the strand
Vec3 mix(Vec3 a, Vec3 b, float t) {
    return a + (b - a) * t;
}
Vec3 brightest(Vec3 c) {
    return {std::min(c.x, 1.f), std::min(c.y, 1.f), std::min(c.z, 1.f)};
}
float halfWidth(const WebLook& look, Vec3 viewer, Vec3 p, float pixelAngle, float radius) {
    return std::max(radius, .5f * look.minPixels * pixelAngle * length(viewer - p));
}
// Deterministic 0..1 value per strand, so a splat keeps its shape.
float hash(float seed, int i) {
    const float s = std::sin(seed * 12.9898f + i * 78.233f) * 43758.547f;
    return s - std::floor(s);
}
void glob(std::vector<Vertex>& out, Vec3 center, Vec3 viewer, float radius, Vec3 color) {
    const Vec3 v = normalized(viewer - center);
    const Vec3 a = perpendicular(v), b = cross(v, a);
    constexpr int sides = 8;
    for (int i = 0; i < sides; ++i) {
        const float t0 = 2 * pi * i / sides, t1 = 2 * pi * (i + 1) / sides;
        const Vec3 p0 = center + (a * std::cos(t0) + b * std::sin(t0)) * radius;
        const Vec3 p1 = center + (a * std::cos(t1) + b * std::sin(t1)) * radius;
        out.insert(out.end(), {{center, color}, {p0, color * .8f}, {p1, color * .8f}});
    }
}
// Each hand's aim markers in their own colour (linear RGB): sky blue for the
// left hand, orange for the right. A miss is red for either.
constexpr Vec3 handColors[2] = {{.13f, .55f, 1.f}, {1.f, .4f, .05f}};
constexpr Vec3 missColor{.9f, .07f, .05f}, shadowColor{.01f, .012f, .018f};
// Tapered camera-facing strand for the impact splat.
void strand(std::vector<Vertex>& out, Vec3 from, Vec3 to, Vec3 viewer, float pixelAngle, const WebLook& look,
            float rootRadius) {
    constexpr int pieces = 4;
    for (int i = 0; i < pieces; ++i) {
        const float u0 = float(i) / pieces, u1 = float(i + 1) / pieces;
        const Vec3 p0 = mix(from, to, u0), p1 = mix(from, to, u1);
        const Vec3 side0 = normalized(cross(to - from, viewer - p0)), side1 = normalized(cross(to - from, viewer - p1));
        const float w0 = halfWidth(look, viewer, p0, pixelAngle, rootRadius * (1 - .7f * u0));
        const float w1 = halfWidth(look, viewer, p1, pixelAngle, rootRadius * (1 - .7f * u1));
        const Vec3 c0 = mix(look.core, look.edge, .25f + .3f * u0), c1 = mix(look.core, look.edge, .25f + .3f * u1);
        quad(out, {p0 - side0 * w0, c0 * .75f}, {p1 - side1 * w1, c1 * .75f}, {p1 + side1 * w1, c1},
             {p0 + side0 * w0, c0});
    }
}
// The combat marks are printed, as the graphics of Spidy's videos are (their
// style system's plates, keylines and timing): flat colour, every shape keyed
// in ink, a hard drop to one side where a shadow would be, and nothing soft
// but an edge's last pixel. They move on twos: a mark is a pose held a
// twelfth of a second, then the next; nothing eases, slides or fades.
namespace plate {
// The style's colour tokens in linear RGB.
constexpr Vec3 ink{.0033f, .0030f, .0070f};   // #0b0a14: every keyline
constexpr Vec3 paper{.9301f, .9131f, .8550f}; // #f7f5ee
constexpr Vec3 red{.7682f, .0194f, .0284f};   // #e3262f, the brand's
constexpr Vec3 yellow{1.f, .7529f, .0742f};   // #ffe14d: a burst, a finisher
constexpr Vec3 cyan{.0060f, .6724f, 1.f};     // #12d6ff: the misprint's left ghost
constexpr Vec3 magenta{1.f, .0273f, .2918f};  // #ff2e93: its right ghost
constexpr Vec3 steel{.2307f, .3185f, .4508f}; // #8499b3: a guard's, the block's shield
constexpr float pose = 1.f / 12, degree = pi / 180;
// How far the misprint's ghosts lie to either side on the poses a mark
// lands, as a share of its size.
constexpr float misprint = .11f;
} // namespace plate
// How a mark lands, the style's "pop": three held poses (small and turned,
// past its size, just short of it), then at rest. `hit`: the poses on which
// its misprint is wide.
struct Landing {
    float scale = 1, turn{};
    bool hit{};
};
Landing landing(float age) {
    switch (static_cast<int>(age / plate::pose)) {
    case 0:
        return {.3f, 10 * plate::degree, true};
    case 1:
        return {1.16f, -5 * plate::degree, true};
    case 2:
        return {.95f, 2 * plate::degree, false};
    default:
        return {};
    }
}
struct Flat {
    float x{}, y{};
    Flat operator+(Flat b) const {
        return {x + b.x, y + b.y};
    }
    Flat operator-(Flat b) const {
        return {x - b.x, y - b.y};
    }
    Flat operator*(float s) const {
        return {x * s, y * s};
    }
};
// Where a blow's count goes, from the burst's middle: up and to the right.
Flat impactCount(float reach, float width, float height) {
    return {reach * .55f + width * .5f, reach * .62f + height * .5f};
}
// One printed mark, flat across the line of sight. Its shapes are placed in
// its own plane (x to the viewer's right, y up, metres from its centre),
// sized and turned as a whole by `place`, and laid down a plate at a time by
// `layers`.
class Print {
  public:
    Print(std::vector<Vertex>& out, Vec3 centre, Vec3 right, Vec3 up, Vec3 view, float px)
        : out_(out), centre_(centre), right_(right), up_(up), view_(view), px_(px) {
        place(1, 0);
    }
    // From here on the shapes are `scale` their size and turned by `turn`
    // (radians, anticlockwise) about a centre `moved` from the mark's.
    void place(float scale, float turn, Flat moved = {}) {
        scale_ = scale;
        across_ = right_ * std::cos(turn) + up_ * std::sin(turn);
        along_ = up_ * std::cos(turn) - right_ * std::sin(turn);
        moved_ = moved;
    }
    // Draws what `draw` draws as print lays it down. Under everything the
    // misprint's two ghosts, cyan `misprint` to the left and magenta as far
    // to the right (0: none); then the hard drop in `dropColor`, `drop` to
    // the right and down (0: none); the keyline, ink `key` wide around every
    // shape; and the shapes in their own colours.
    template <class Draw> void layers(float key, float drop, Vec3 dropColor, float misprint, Draw&& draw) {
        const float grow = std::max(key * scale_, 1.1f * px_);
        const auto layer = [&](Flat shift, const Vec3* tinted, float grown) {
            shift_ = shift * scale_;
            plate_ = tinted;
            grow_ = grown;
            draw();
        };
        // What lies under the keyline is a pixel smaller than it, so that an
        // edge both share shows none of it.
        const float under = std::max(grow - px_, 0.f);
        if (misprint > 0) {
            layer({-misprint, 0}, &plate::cyan, under);
            layer({misprint, 0}, &plate::magenta, under);
        }
        if (drop > 0)
            layer({drop, -drop}, &dropColor, under);
        layer({}, &plate::ink, grow);
        layer({}, nullptr, 0);
    }
    void disc(Flat at, float radius, Vec3 color) {
        dot(world(at), radius * scale_ + grow_, tint(color));
    }
    // A ring `half` to either side of `radius`, or its arc from angle `from`
    // to `to` (anticlockwise from the mark's right).
    void ring(Flat at, float radius, float half, Vec3 color, float from = 0, float to = 2 * pi) {
        const float r = radius * scale_, h = half * scale_ + grow_;
        const float beyond = to - from > 2 * pi - 1e-3f ? 0.f : grow_ / std::max(r, 1e-6f);
        softArc(out_, world(at), across_, along_, std::max(r - h, 0.f), r + h, from - beyond, to + beyond,
                tint(color), 1, soft(), segments(r + h));
    }
    // A stroke with round ends, as a marker draws it. `both` false: one
    // that goes on from the end of the stroke before, whose round end is its
    // start.
    void line(Flat p, Flat q, float half, Vec3 color, bool both = true) {
        const Vec3 a = world(p), b = world(q), c = tint(color);
        const float h = half * scale_ + grow_;
        if (length(b - a) > 1e-6f) {
            const Vec3 side = normalized(cross(b - a, view_));
            const float across[4] = {-h - soft(), -h, h, h + soft()}, alpha[4] = {0, 1, 1, 0};
            for (int i = 0; i < 3; ++i)
                quad(out_, {a + side * across[i], c, alpha[i]}, {b + side * across[i], c, alpha[i]},
                     {b + side * across[i + 1], c, alpha[i + 1]}, {a + side * across[i + 1], c, alpha[i + 1]});
        }
        if (both)
            dot(a, h, c);
        dot(b, h, c);
    }
    void triangle(Flat a, Flat b, Flat c, Vec3 color) {
        softTriangle(out_, {world(a), world(b), world(c)}, view_, tint(color), 1, grow_, soft());
    }
    // A slab with its corners at a, b, c and d, in order round it.
    void slab(Flat a, Flat b, Flat c, Flat d, Vec3 color) {
        softPolygon<4>(out_, {world(a), world(b), world(c), world(d)}, view_, tint(color), 1, grow_, soft());
    }
    // A brush's stroke through `points`, `halves` to either side at each: a
    // round start, and an end cut square for what goes on from it.
    void ribbon(std::span<const Flat> points, std::span<const float> halves, Vec3 color) {
        if (points.size() < 2 || halves.size() < points.size())
            return;
        const Vec3 c = tint(color);
        std::array<Vertex, 4> last{}, next{};
        for (size_t i = 0; i < points.size(); ++i) {
            const Vec3 way = world(points[std::min(i + 1, points.size() - 1)]) - world(points[i ? i - 1 : 0]);
            const Vec3 at = world(points[i]), side = normalized(cross(way, view_));
            const float h = halves[i] * scale_ + grow_;
            const float across[4] = {-h - soft(), -h, h, h + soft()};
            for (size_t k = 0; k < 4; ++k)
                next[k] = {at + side * across[k], c, k % 3 ? 1.f : 0.f};
            for (size_t k = 0; i && k < 3; ++k)
                quad(out_, last[k], next[k], next[k + 1], last[k + 1]);
            last = next;
        }
        dot(world(points.front()), halves.front() * scale_ + grow_, c);
    }
    // A burst: a star of `points` spikes from radius `inner` out to `outer`,
    // each its own length and lean by `seed`; `open`: the spikes alone, for
    // what is in the middle to be seen.
    void star(Flat at, float inner, float outer, int points, float seed, Vec3 color, bool open = false) {
        if (!open)
            disc(at, inner, color);
        const float step = 2 * pi / static_cast<float>(points);
        const auto on = [&](float angle, float radius) {
            return Flat{at.x + std::cos(angle) * radius, at.y + std::sin(angle) * radius};
        };
        for (int i = 0; i < points; ++i) {
            const float middle = seed + step * (static_cast<float>(i) + .3f * (hash(seed, i) - .5f));
            const float tip = inner + (outer - inner) * (.55f + .45f * hash(seed, i + 23));
            triangle(on(middle - step * .56f, inner * .96f),
                     on(middle + step * .3f * (hash(seed, i + 47) - .5f), tip),
                     on(middle + step * .56f, inner * .96f), color);
        }
    }
    // A gloved fist (below), knuckles toward `way`, a unit vector.
    void fist(Flat at, Flat way, float size);
    // Lettering in the overlay's stroke font, leaning as italics do, from
    // the left end of its baseline.
    static constexpr float lean = .18f;
    void text(std::string_view words, Flat origin, float height, float weight, Vec3 color) {
        TextStyle style;
        style.height = height * scale_;
        style.weight = weight + 2 * grow_ / std::max(style.height, 1e-6f);
        style.color = tint(color);
        style.round = true;
        style.soft = soft();
        appendText(out_, words, world(origin), across_, along_ + across_ * lean, style);
    }

  private:
    Vec3 world(Flat at) const {
        return centre_ + across_ * (at.x * scale_) + along_ * (at.y * scale_) + right_ * (moved_.x + shift_.x) +
               up_ * (moved_.y + shift_.y);
    }
    Vec3 tint(Vec3 color) const {
        return plate_ ? *plate_ : color;
    }
    // An edge's last pixel.
    float soft() const {
        return .9f * px_;
    }
    // Enough sides for a circle to stay round to a third of a pixel.
    int segments(float radius) const {
        return std::clamp(static_cast<int>(3.4f * std::sqrt(radius / px_)), 8, 48);
    }
    // A disc with a soft rim.
    void dot(Vec3 centre, float radius, Vec3 color) {
        const int sides = segments(radius);
        const float rim = radius + soft();
        Vec3 from = across_;
        for (int i = 1; i <= sides; ++i) {
            const float angle = 2 * pi * static_cast<float>(i) / static_cast<float>(sides);
            const Vec3 to = across_ * std::cos(angle) + along_ * std::sin(angle);
            const Vertex p{centre + from * radius, color}, q{centre + to * radius, color};
            out_.insert(out_.end(), {{centre, color}, p, q});
            quad(out_, p, q, {centre + to * rim, color, 0}, {centre + from * rim, color, 0});
            from = to;
        }
    }
    std::vector<Vertex>& out_;
    Vec3 centre_, right_, up_, view_, across_{}, along_{};
    float px_, scale_ = 1, grow_{};
    Flat moved_{}, shift_{};
    const Vec3* plate_{};
};
} // namespace

void appendWeb(std::vector<Vertex>& out, const WebLine& web, Vec3 viewer, float pixelAngle, const WebLook& look) {
    const Vec3 chord = web.end - web.start;
    const float distance = length(chord);
    if (!finite(web.start) || !finite(web.end) || !finite(viewer) || distance < .05f || distance > 1000 ||
        !std::isfinite(pixelAngle) || pixelAngle <= 0 || !std::isfinite(web.extended) || web.extended <= 0)
        return;
    const float extended = std::min(web.extended, 1.f);
    // Parabolic approximation: arc length ~= chord + 8 h^2 / (3 chord).
    const float slack = std::isfinite(web.slack) ? std::max(web.slack, 0.f) : 0.f;
    const float sag = std::min(std::sqrt(3 * distance * slack / 8), distance * .5f);
    const Vec3 down{0, -1, 0};
    // A web still flying (WEB SPEED) flutters on its way.
    auto point = [&](float u) {
        const Vec3 on = web.flightProgress < 1 ? flyingWebPoint(web.start, web.end, u, web.flightAge,
                                                                web.flightProgress, web.flightDirection)
                                                : web.start + chord * u;
        return on + down * (sag * 4 * u * (1 - u));
    };
    auto tangent = [&](float u) { return normalized(chord + down * (sag * 4 * (1 - 2 * u))); };
    // Short segments near the viewer resolve the braid; distant ones only need
    // to follow the curve.
    float u = 0, travelled = 0;
    bool first = true;
    Vertex previous[5]{};
    constexpr float columns[5] = {-1, -.5f, 0, .5f, 1};
    while (true) {
        const Vec3 p = point(u);
        const float range = length(viewer - p);
        const Vec3 t = tangent(u);
        Vec3 side = cross(t, normalized(viewer - p));
        side = length(side) > 1e-4f ? normalized(side) : perpendicular(t);
        const float w = halfWidth(look, viewer, p, pixelAngle, look.radius);
        // Fade the braid out before it would alias at a distance.
        const float detail = std::clamp(1 - range / 14, 0.f, 1.f);
        const float phase = 2 * pi * travelled / braid;
        const float sheen = std::sin(phase) * .55f;
        Vertex current[5];
        for (int c = 0; c < 5; ++c) {
            const float x = columns[c];
            const float body = 1 - x * x;
            const float highlight = .3f * detail * std::exp(-(x - sheen) * (x - sheen) / .09f);
            const float band = 1 - detail * .1f * (.5f + .5f * std::cos(phase * 2));
            current[c] = {p + side * (w * x), brightest(mix(look.edge, look.core, body) * band +
                                                        Vec3{highlight, highlight, highlight})};
        }
        if (!first)
            for (int c = 0; c < 4; ++c)
                quad(out, previous[c], current[c], current[c + 1], previous[c + 1]);
        std::copy(std::begin(current), std::end(current), std::begin(previous));
        first = false;
        if (u >= extended)
            break;
        const float step = std::clamp(.03f + .025f * range, .03f, 6.f);
        const float du = step / std::max(distance, step);
        u = std::min(u + du, extended);
        travelled += step;
    }
    if (extended < 1) {
        glob(out, point(extended), viewer, halfWidth(look, viewer, point(extended), pixelAngle, .018f), look.core);
        return;
    }
    if (!web.splat)
        return;
    // Impact web: a central glob with strands spread across the surface. The
    // surface normal is unknown here; face the strands back along the web.
    const Vec3 normal = normalized(web.start - web.end);
    const Vec3 a = perpendicular(normal), b = cross(normal, a);
    const Vec3 center = web.end + normal * .004f;
    constexpr int strands = 7;
    for (int i = 0; i < strands; ++i) {
        const float angle = 2 * pi * (i + .35f * hash(web.seed, i)) / strands + web.seed;
        const Vec3 direction = a * std::cos(angle) + b * std::sin(angle);
        const float reach = .09f + .13f * hash(web.seed, i + 17);
        const Vec3 curl = (a * -std::sin(angle) + b * std::cos(angle)) * (reach * .18f * (hash(web.seed, i + 31) - .5f));
        strand(out, center, center + direction * reach + curl, viewer, pixelAngle, look, .0055f);
    }
    glob(out, center + normal * .002f, viewer, halfWidth(look, viewer, center, pixelAngle, .026f), look.core);
}
void appendAimMarker(std::vector<Vertex>& out, const AimMarker& marker, Vec3 viewer, float pixelAngle,
                     UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendAimMarker(out, marker, viewer, pixelAngle);
    const float distance = length(viewer - marker.point);
    const float opacity = std::isfinite(marker.opacity) ? std::clamp(marker.opacity, 0.f, 1.f) : 0.f;
    if (!finite(marker.point) || !finite(viewer) || !std::isfinite(pixelAngle) || pixelAngle <= 0 ||
        !(distance >= .3f && distance <= 1000) || opacity <= 0)
        return;
    // Level and upright across the line of sight, so the marker never rolls.
    const Vec3 view = (viewer - marker.point) / distance;
    Vec3 right = cross(Vec3{0, 1, 0}, view);
    right = length(right) > .1f ? normalized(right) : perpendicular(view);
    const Vec3 up = cross(view, right);
    // Metres per pixel at the marker, and how far the grip has closed toward a shot.
    const float px = pixelAngle * distance;
    const float squeeze = std::isfinite(marker.squeeze) ? std::clamp(marker.squeeze / .65f, 0.f, 1.f) : 0.f;
    const Vec3 c = marker.point;
    const Vec3 color = handColors[marker.hand ? 1 : 0], light = mix(color, {1, 1, 1}, .6f);
    // Every shape is drawn twice, first all of a marker's shadows, then its
    // colours: a soft dark shadow reaching `shade` past the shape keeps it
    // readable on the sky and on a lit wall.
    const float shade = 1.3f * px, shadowSoft = 1.8f * px, soft = .8f * px, shadowAlpha = .6f;
    const auto segments = [&](float radius) { return std::clamp(static_cast<int>(radius / px) + 12, 16, 72); };
    // An arc's shadow lies mostly outside it, a thin edge within, and
    // reaches past its ends by `lengthen` metres.
    const auto arc = [&](bool shadow, Vec3 tint, float alpha, float r, float halfWidth, float from = 0,
                         float to = 2 * pi, float lengthen = 0) {
        const float grow = shadow ? shade : 0, beyond = shadow ? lengthen / r : 0;
        softArc(out, c, right, up, std::max(r - halfWidth - grow * .4f, 0.f), r + halfWidth + grow, from - beyond,
                to + beyond, shadow ? shadowColor : tint, alpha * opacity * (shadow ? shadowAlpha : 1),
                shadow ? shadowSoft : soft, segments(r), shadow ? shadowSoft * .6f : soft);
    };
    // A dot's shadow is a thin dark edge: a wider one would read as a second ring.
    const auto dot = [&](bool shadow, Vec3 tint, float alpha, float r) {
        softArc(out, c, right, up, 0, r + (shadow ? shade * .5f : 0), 0, 2 * pi, shadow ? shadowColor : tint,
                alpha * opacity * (shadow ? shadowAlpha : 1), shadow ? shadowSoft * .7f : soft, segments(r));
    };
    switch (marker.kind) {
    case AimMark::anchor: {
        const float r = 10.5f * px * (1 - .4f * squeeze);
        for (const bool shadow : {true, false}) {
            arc(shadow, color, 1, r, 1.15f * px);
            dot(shadow, light, 1, 2 * px);
        }
        break;
    }
    case AimMark::air: {
        // Faint: short translucent dashes, their shadows lighter and no
        // longer than they are, so the gaps stay open on a bright sky.
        const float r = 8.5f * px * (1 - .4f * squeeze);
        constexpr int dashes = 8;
        for (const bool shadow : {true, false})
            for (int i = 0; i < dashes; ++i) {
                const float from = 2 * pi * i / dashes;
                arc(shadow, color, shadow ? .7f : .75f, r, .9f * px, from, from + 2 * pi / dashes * .45f);
            }
        break;
    }
    case AimMark::blocked: {
        const Vec3 rising = (right + up) * (5.5f * px * .7071f), falling = (right - up) * (5.5f * px * .7071f);
        for (const bool shadow : {true, false})
            for (const Vec3 arm : {rising, falling})
                softBar(out, c - arm, c + arm, view, .95f * px + (shadow ? shade : 0), shadow ? shadowColor : missColor,
                        opacity * (shadow ? shadowAlpha : .95f), shadow ? shadowSoft : soft);
        break;
    }
    case AimMark::target: {
        // Three bold claws closed on the target, turning; while they lock on
        // they close in from wider. The right hand's are a little wider and
        // turned between the left's, so both hands' on one target stay apart.
        const float lock = std::isfinite(marker.lock) ? std::clamp(marker.lock, 0.f, 1.f) : 1.f;
        const float closing = lock * lock * (3 - 2 * lock);
        const float r = AimMarker::targetPixels * px * (marker.hand ? 1.45f : 1.f) * (1 - .25f * squeeze) *
                        (1 + 1.2f * (1 - closing));
        const float spin = (std::isfinite(marker.spin) ? marker.spin : 0.f) + (marker.hand ? pi / 3 : 0.f);
        const float halfWidth = 2.1f * px, claw = r * .42f;
        constexpr float span = 72 * pi / 180;
        for (const bool shadow : {true, false}) {
            for (int i = 0; i < 3; ++i) {
                const float middle = pi / 2 + spin + 2 * pi * i / 3;
                arc(shadow, color, 1, r, halfWidth, middle - span / 2, middle + span / 2, shade);
                const Vec3 outward = right * std::cos(middle) + up * std::sin(middle);
                const Vec3 across = right * -std::sin(middle) + up * std::cos(middle);
                const Vec3 base = c + outward * (r - halfWidth);
                softTriangle(out, {base + across * (claw * .62f), base - outward * claw, base - across * (claw * .62f)},
                             view, shadow ? shadowColor : color, opacity * (shadow ? shadowAlpha : 1),
                             shadow ? shade : 0, shadow ? shadowSoft : soft);
            }
            dot(shadow, light, 1, 2.4f * px);
        }
        break;
    }
    }
}
Vec3 onAimLine(Vec3 point, Vec3 normal, Vec3 origin, Vec3 direction) {
    const Vec3 n = normalized(normal);
    const float facing = dot(direction, n);
    if (!finite(point) || !finite(origin) || !finite(direction) || !finite(n) || length(n) < .5f ||
        !(std::abs(facing) >= .2f))
        return point;
    const float along = dot(point - origin, n) / facing;
    const Vec3 crossing = origin + direction * along;
    return along > 0 && finite(crossing) && length(crossing - point) <= .25f * length(point - origin) + .25f
               ? crossing
               : point;
}
void appendSlowMotionMeter(std::vector<Vertex>& out, const SlowMotionView& view, Pose hand, Vec3 viewer,
                           float pixelAngle, float seconds, UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendSlowMotionMeter(out, view, hand, viewer, pixelAngle, seconds);
    const float opacity = std::isfinite(view.meter) ? std::clamp(view.meter, 0.f, 1.f) : 0.f;
    if (opacity <= 0 || !finite(hand.position) || !finite(viewer) || !std::isfinite(pixelAngle) || pixelAngle <= 0)
        return;
    // Over the back of the wrist, toward the forearm, like a watch's face.
    const Vec3 c = hand.position + hand.orientation.rotate({0, .045f, .065f});
    const float distance = length(viewer - c);
    if (!finite(c) || !(distance > .08f && distance < 3))
        return;
    // Level and upright across the line of sight, as the aim markers are.
    const Vec3 view3 = (viewer - c) / distance;
    Vec3 right = cross(Vec3{0, 1, 0}, view3);
    right = length(right) > .1f ? normalized(right) : perpendicular(view3);
    const Vec3 up = cross(view3, right);
    const float px = pixelAngle * distance, soft = std::max(.8f * px, .0003f);
    constexpr float radius = .02f, half = .0026f;
    constexpr Vec3 cyan{.3f, .85f, 1.f}, bright{.78f, .97f, 1.f}, red{1.f, .16f, .1f}, glass{.88f, .94f, 1.f};
    const auto unit = [](float v) { return std::isfinite(v) ? std::clamp(v, 0.f, 1.f) : 0.f; };
    const float focus = unit(view.focus), blend = unit(view.blend), warning = unit(view.warning);
    const float t = std::isfinite(seconds) ? seconds : 0.f;
    // In slow motion it glows and breathes; a warning flashes it red.
    const float pulse = view.active ? .5f + .5f * std::sin(t * 6.f) : 0.f;
    Vec3 fill = mix(cyan, bright, blend * (.3f + .3f * pulse));
    fill = mix(fill, red, warning * (.55f + .45f * std::cos(t * 28.f)));
    const Vec3 track = mix(mix(cyan, {0, 0, 0}, .62f), red, warning * .5f);
    // A soft dark shadow keeps it readable on the sky and on a lit wall; the
    // empty track under the fill.
    softArc(out, c, right, up, radius - half - 1.2f * px, radius + half + 1.6f * px, 0, 2 * pi, shadowColor,
            .55f * opacity, 1.8f * px, 72, 1.1f * px);
    softArc(out, c, right, up, radius - half, radius + half, 0, 2 * pi, track, .45f * opacity, soft, 72);
    if (focus > .002f) {
        constexpr float top = pi / 2;
        softArc(out, c, right, up, radius - half, radius + half, top - 2 * pi * focus, top, fill, opacity, soft,
                72);
    }
    // The hourglass: two triangles tip to tip, its shadow first.
    constexpr float width = .0062f, height = .0088f, neck = .0007f;
    const std::array<Vec3, 3> upper{c + (up * height) - right * width, c + (up * height) + right * width,
                                    c + up * neck};
    const std::array<Vec3, 3> lower{c - (up * height) + right * width, c - (up * height) - right * width,
                                    c - up * neck};
    for (const bool shadow : {true, false})
        for (const auto& shape : {upper, lower})
            softTriangle(out, shape, view3, shadow ? shadowColor : mix(glass, fill, .35f),
                         opacity * (shadow ? .55f : .9f), shadow ? 1.2f * px : 0.f, shadow ? 1.6f * px : soft);
}
void appendPadLayerSign(std::vector<Vertex>& out, Pose hand, Vec3 viewer, float pixelAngle, UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendPadLayerSign(out, hand, viewer, pixelAngle);
    if (!finite(hand.position) || !finite(viewer) || !std::isfinite(pixelAngle) || pixelAngle <= 0)
        return;
    // Over the back of the wrist as the meter is over the left one, a little
    // higher: two lines of lettering stand taller than a watch's face.
    const Vec3 c = hand.position + hand.orientation.rotate({0, .07f, .065f});
    const float distance = length(viewer - c);
    if (!finite(c) || !(distance > .08f && distance < 3))
        return;
    // Level and upright across the line of sight, as the aim markers are.
    const Vec3 view = (viewer - c) / distance;
    Vec3 right = cross(Vec3{0, 1, 0}, view);
    right = length(right) > .1f ? normalized(right) : perpendicular(view);
    const Vec3 up = cross(view, right);
    // A caption: a yellow pill with a red drop, the title in red over the
    // hint in ink, each line centred (the lettering leans right).
    constexpr float title = .016f, hint = .0075f, gap = .005f;
    const float block = title + gap + hint;
    const float wide = std::max(textWidth(padLayerTitle, title), textWidth(padLayerHint, hint));
    const auto from = [](std::string_view words, float height) {
        return -.5f * (textWidth(words, height) + Print::lean * height);
    };
    Print print(out, c, right, up, view, pixelAngle * distance);
    print.layers(title * .08f, title * .15f, plate::red, 0,
                 [&] { print.line({wide * -.5f, 0}, {wide * .5f, 0}, block * .5f + .005f, plate::yellow); });
    print.layers(title * .05f, 0, {}, 0, [&] {
        print.text(padLayerTitle, {from(padLayerTitle, title), block * .5f - title}, title, .2f, plate::red);
        print.text(padLayerHint, {from(padLayerHint, hint), block * -.5f}, hint, .16f, plate::ink);
    });
}
void combat_lesson::appendLesson(std::vector<Vertex>& out, const View& view, Vec3 viewer, float pixelAngle,
                                 UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendLesson(out, view, viewer, pixelAngle);
    if (!view.shown || !finite(view.panel.position) || !finite(viewer) || !std::isfinite(pixelAngle) ||
        pixelAngle <= 0)
        return;
    const auto& q = view.panel.orientation;
    const Vec3 c = view.panel.position, right = q.rotate({1, 0, 0}), up = q.rotate({0, 1, 0});
    const Vec3 front = q.rotate({0, 0, 1});
    const float px = pixelAngle * std::max(length(viewer - c), .3f);
    const Words say = words(view);
    // A caption box: paper keyed in ink with a red drop, the title in red.
    constexpr float corner = .024f, high = .13f, wide = halfWidth;
    Print print(out, c, right, up, front, px);
    print.layers(.005f, .009f, plate::red, 0, [&] {
        // Its rim, round at the corners, and broader strokes that fill it.
        const float x = wide - corner, y = high - corner;
        print.line({-x, y}, {x, y}, corner, plate::paper);
        print.line({x, y}, {x, -y}, corner, plate::paper);
        print.line({x, -y}, {-x, -y}, corner, plate::paper);
        print.line({-x, -y}, {-x, y}, corner, plate::paper);
        for (int i = -1; i <= 1; ++i)
            print.line({-x + .02f, .068f * i}, {x - .02f, .068f * i}, .04f, plate::paper);
    });
    const auto line = [&](const char* words, float y, float height, float weight, Vec3 color, float room) {
        TextStyle text;
        text.height = fittedHeight(words, height, room);
        text.weight = weight;
        text.color = color;
        text.soft = .85f * px;
        appendText(out, words, c + right * (-wide + .035f) + up * y, right, up, text);
    };
    constexpr float room = 2 * wide - .07f;
    const bool done = view.step == Step::done;
    const float height = fittedHeight(say.title, .034f, done ? room : room - .16f);
    print.layers(height * .05f, 0, {}, 0, [&] {
        print.text(say.title, {-wide + .035f, .074f}, height, .17f, plate::red);
    });
    // The four steps, top right: done ones filled, this one ringed.
    if (!done)
        print.layers(.0035f, 0, {}, 0, [&] {
            for (int i = 0; i < steps; ++i) {
                const Flat at{wide - .135f + .033f * static_cast<float>(i), .092f};
                const int now = static_cast<int>(view.step);
                print.disc(at, .0105f, i < now || (i == now && view.passed) ? plate::red
                                       : i == now                           ? plate::yellow
                                                                            : plate::paper);
            }
        });
    line(say.first, .022f, .026f, .15f, plate::ink, room);
    line(say.second, -.024f, .026f, .15f, plate::ink, room);
    line(view.passed ? "GOT IT" : say.hint, -.071f, .026f, .18f, view.passed ? plate::ink : plate::red, room);
    line(say.foot, -.111f, .015f, .13f, plate::ink, room);
    // The skip, filling along the bottom edge as the stick is held in.
    if (view.skip > 0)
        print.layers(.002f, 0, {}, 0, [&] {
            print.line({-wide + corner, -high}, {-wide + corner + 2 * (wide - corner) * view.skip, -high}, .005f,
                       plate::yellow);
        });
}
Vec3 inFront(Vec3 point, Vec3 head, float depth) {
    const Vec3 way = head - point;
    const float far = length(way);
    return finite(way) && far > 1e-3f && std::isfinite(depth) && depth > 0
               ? point + way * (std::min(depth, far * .5f) / far)
               : point;
}
float impactReach(BlowKind kind, float strength) {
    return kind == BlowKind::Finisher ? .3f : kind != BlowKind::Hit ? .21f : .11f + .08f * strength;
}
void appendImpact(std::vector<Vertex>& out, const ImpactView& impact, Vec3 viewer, float pixelAngle,
                  UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendImpact(out, impact, viewer, pixelAngle);
    const float distance = length(viewer - impact.point);
    if (!finite(impact.point) || !finite(viewer) || !std::isfinite(pixelAngle) || pixelAngle <= 0 ||
        !std::isfinite(impact.age) || impact.age < 0 || impact.age > ImpactView::seconds ||
        !(distance >= .12f && distance <= 60))
        return;
    // Level and upright across the line of sight, as the aim markers are.
    const Vec3 view = (viewer - impact.point) / distance;
    Vec3 right = cross(Vec3{0, 1, 0}, view);
    right = length(right) > .1f ? normalized(right) : perpendicular(view);
    const Vec3 up = cross(view, right);
    const float strength = std::isfinite(impact.strength) ? std::clamp(impact.strength, 0.f, 1.f) : 0.f;
    const bool finisher = impact.kind == BlowKind::Finisher, heavy = impact.kind != BlowKind::Hit;
    const float reach = impactReach(impact.kind, strength);
    const int pose = static_cast<int>(impact.age / plate::pose);
    // Each blow's burst is its own drawing, by where it landed.
    const float seed = impact.point.x * 3.1f + impact.point.y * 5.3f + impact.point.z * 7.7f;
    Print print(out, impact.point, right, up, view, pixelAngle * distance);
    // The star: whole at once, with the blow, then a pose wider; a finisher's
    // a third pose, wider yet. (It came up small and was whole a twelfth of a
    // second after the fist had landed.) Each pose is drawn anew. A called
    // blow's is out of register. A finisher's star is the smaller share of
    // its reach: an arm's length away it must not fill the view; its lines
    // carry the rest.
    if (pose < (finisher ? 3 : 2)) {
        const float outer = reach * (finisher ? .6f : .75f) * (pose == 0 ? .95f : pose == 1 ? 1.12f : 1.2f);
        const int points = finisher ? 13 : heavy ? 11 : 9;
        const float turned = seed + static_cast<float>(pose);
        const Vec3 body = heavy ? plate::red : plate::yellow, heart = heavy ? plate::yellow : plate::paper;
        // On its last pose it is open: the fist is in the middle of it.
        const bool open = pose == (finisher ? 2 : 1);
        print.layers(outer * .045f, 0, {}, impact.called ? outer * plate::misprint : 0, [&] {
            print.star({}, outer * .5f, outer, points, turned, body, open);
            print.star({}, outer * (open ? .5f : .26f), outer * (open ? .74f : .56f), points, turned, heart, open);
        });
    }
    // Then its lines, thrown clear of where the star was: a pose for a jab,
    // two for a harder blow and three for a finisher, each farther out and
    // thinner.
    const int lines = pose - 2;
    if (lines >= 0 && lines < (finisher ? 3 : heavy ? 2 : 1)) {
        const int count = finisher ? 14 : heavy ? 10 : 7;
        const float from = reach * ((finisher ? .8f : .7f) + .4f * static_cast<float>(lines));
        const float width = reach * (.05f - .014f * static_cast<float>(lines));
        print.layers(reach * .018f, 0, {}, 0, [&] {
            for (int i = 0; i < count; ++i) {
                const float angle = seed + 2 * pi * (static_cast<float>(i) + .5f * hash(seed, i + 60)) /
                                               static_cast<float>(count);
                const Flat way{std::cos(angle), std::sin(angle)}, side{-way.y * width, way.x * width};
                const float to = from + reach * (.3f + .35f * hash(seed, i + 80));
                print.triangle(way * from + side, way * to, way * from - side, plate::paper);
            }
        });
    }
    // The count: lettered in over the blow as a sound word is. It lands in
    // three poses, off level; holds; and is gone in two, a pose large and
    // out of register, a pose small.
    if (impact.count >= 2) {
        const int last = static_cast<int>(ImpactView::seconds / plate::pose + .5f);
        Landing land = landing(impact.age);
        if (pose == last - 2)
            land = {1.12f, 0, true};
        else if (pose >= last - 1)
            land.scale = .6f;
        const std::string text = "X" + std::to_string(std::min(impact.count, 999));
        const float height = (finisher ? .06f : .042f) * std::clamp(distance / .7f, .8f, 2.5f);
        const float width = textWidth(text, height) + Print::lean * height;
        print.place(land.scale, land.turn + 8 * plate::degree, impactCount(reach, width, height));
        print.layers(height * .06f, height * .1f, finisher ? plate::red : plate::ink,
                     land.hit ? height * plate::misprint : 0,
                     [&] { print.text(text, {width * -.5f, height * -.5f}, height, .2f, plate::yellow); });
    }
}
// The fist of a called blow's sign, seen from its back, knuckles toward `way`,
// `size` from its middle to them: a red glove keyed in ink.
void Print::fist(Flat at, Flat way, float size) {
    const Flat side{-way.y, way.x};
    const auto on = [&](float x, float y) { return at + way * (x * size) + side * (y * size); };
    // A cuff, the back of the hand and four curled fingers.
    layers(size * .13f, 0, {}, 0, [&] {
        line(on(-1.05f, -.2f), on(-1.05f, .2f), size * .26f, plate::red);
        for (const float y : {-.34f, 0.f, .34f})
            line(on(-.45f, y), on(.3f, y), size * .4f, plate::red);
        for (int i = 0; i < 4; ++i)
            line(on(.3f, -.54f + .36f * static_cast<float>(i)), on(.72f, -.54f + .36f * static_cast<float>(i)),
                 size * .21f, plate::red);
    });
    // The lines between the fingers and at the cuff, and a light on each
    // knuckle.
    layers(0, 0, {}, 0, [&] {
        for (int i = 0; i < 3; ++i)
            line(on(.42f, -.36f + .36f * static_cast<float>(i)), on(.9f, -.36f + .36f * static_cast<float>(i)),
                 size * .045f, plate::ink);
        line(on(-.8f, -.5f), on(-.8f, .5f), size * .045f, plate::ink);
    });
    layers(0, 0, {}, 0, [&] {
        for (int i = 0; i < 4; ++i)
            line(on(.2f, -.54f + .36f * static_cast<float>(i)), on(.3f, -.54f + .36f * static_cast<float>(i)),
                 size * .05f, plate::paper);
    });
}
void appendCue(std::vector<Vertex>& out, const CueView& cue, Vec3 viewer, float pixelAngle, UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendCue(out, cue, viewer, pixelAngle);
    const float distance = length(viewer - cue.point);
    if (!finite(cue.point) || !finite(viewer) || !std::isfinite(pixelAngle) || pixelAngle <= 0 ||
        !std::isfinite(cue.left) || cue.left <= 0 || !std::isfinite(cue.age) || cue.age < 0 ||
        !(distance >= .15f && distance <= 60))
        return;
    // Level and upright across the line of sight, as the bursts are.
    const Vec3 view = (viewer - cue.point) / distance;
    Vec3 right = cross(Vec3{0, 1, 0}, view);
    right = length(right) > .1f ? normalized(right) : perpendicular(view);
    const Vec3 up = cross(view, right);
    const bool called = cue.way != CueWay::None, finisher = called && cue.finisher;
    const int pose = static_cast<int>(cue.age / plate::pose);
    Print print(out, cue.point, right, up, view, pixelAngle * distance);
    const float size = blow_sign::sizeOf(distance, called, finisher);
    if (!called) {
        // Nothing called: this one, and no more. Four darts in at his heart,
        // paper for a look and red for a lock, which has closed on it. They
        // snap on, a pose wide and a pose short.
        print.place(pose == 0 ? 1.6f : pose == 1 ? .86f : 1.f, 0);
        const float near = cue.locked ? .34f : .5f;
        const Vec3 fill = cue.locked ? plate::red : plate::paper;
        print.layers(size * .1f, size * .1f, cue.locked ? plate::paper : plate::cyan, 0, [&] {
            for (int i = 0; i < 4; ++i) {
                const float angle = pi / 4 + pi / 2 * static_cast<float>(i);
                const Flat way{std::cos(angle), std::sin(angle)}, side{-way.y * size, way.x * size};
                const Flat tip = way * (size * near), notch = way * (size * (near + .46f));
                const Flat back = way * (size * (near + .58f));
                print.triangle(tip, back + side * .34f, notch, fill);
                print.triangle(tip, notch, back - side * .34f, fill);
            }
        });
        return;
    }
    // A call: the swung arrow, its name, and the fist that goes along it. It
    // lands out of register, then boils as a held drawing does: drawn in
    // three slightly different places, two poses each.
    const Landing land = landing(cue.age);
    Vec3 fill = finisher ? plate::yellow : plate::paper;
    const Vec3 second = finisher ? plate::red : plate::cyan;
    struct Boil {
        float turn;
        Flat shift;
    };
    static constexpr Boil boils[3] = {{0, {}}, {-.8f, {.015f, .022f}}, {.7f, {-.022f, -.015f}}};
    const Boil& boil = boils[pose < 3 ? 0 : (pose / 2) % 3];
    // The flow is about to end: it blinks, two poses and two.
    if (cue.left < blow_sign::hurry && pose >= 3 && (pose / 2) % 2)
        fill = second;
    const auto flat = [&](blow_sign::Point p) { return Flat{p.x * size, p.y * size}; };
    const blow_sign::Arrow arrow = blow_sign::arrow(cue.way);
    std::array<Flat, blow_sign::Arrow::count> points{};
    std::array<float, blow_sign::Arrow::count> halves{};
    for (size_t i = 0; i < points.size(); ++i) {
        points[i] = flat(arrow.points[i]);
        halves[i] = arrow.halves[i] * size;
    }
    print.place(land.scale, land.turn + boil.turn * plate::degree, boil.shift * size);
    print.layers(size * .055f, size * .085f, second, land.hit ? size * plate::misprint : 0, [&] {
        print.ribbon(points, halves, fill);
        print.triangle(flat(arrow.tip), flat(arrow.barbs[0]), flat(arrow.notch), fill);
        print.triangle(flat(arrow.tip), flat(arrow.notch), flat(arrow.barbs[1]), fill);
    });
    const blow_sign::Name name = blow_sign::nameOf(cue.way);
    const char* word = blow_sign::wordOf(cue.way);
    const float height = fittedHeight(word, name.height * size, name.room * size);
    const float width = textWidth(word, height) + Print::lean * height;
    const Flat from = flat(name.at) - Flat{name.centred ? width * .5f : 0.f, 0};
    print.layers(height * .1f, height * .12f, finisher ? plate::red : plate::ink, 0,
                 [&] { print.text(word, from, height, .22f, plate::yellow); });
    // The fist, once the arrow has landed: held at each place a pose long.
    if (pose < 3)
        return;
    const auto fist = blow_sign::fist((static_cast<float>(pose - 3) + .5f) * plate::pose);
    if (!fist.shown)
        return;
    const auto place = blow_sign::along(cue.way, fist.t);
    const float seed = static_cast<float>(pose);
    if (fist.hit)
        print.layers(size * .04f, 0, {}, 0, [&] {
            print.star(flat(place.at), size * .4f, size * .86f, 9, seed, finisher ? plate::red : plate::yellow);
        });
    print.fist(flat(place.at), {place.way.x, place.way.y}, size * (fist.hit ? .44f : .4f));
}
void appendKnockout(std::vector<Vertex>& out, const KnockoutView& knockout, Vec3 viewer, float pixelAngle,
                    UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendKnockout(out, knockout, viewer, pixelAngle);
    const float distance = length(viewer - knockout.point);
    if (!finite(knockout.point) || !finite(viewer) || !std::isfinite(pixelAngle) || pixelAngle <= 0 ||
        !std::isfinite(knockout.age) || knockout.age < 0 || knockout.age >= KnockoutView::seconds ||
        !(distance >= .15f && distance <= 60))
        return;
    // Level and upright across the line of sight, as the bursts are.
    const Vec3 view = (viewer - knockout.point) / distance;
    Vec3 right = cross(Vec3{0, 1, 0}, view);
    right = length(right) > .1f ? normalized(right) : perpendicular(view);
    const Vec3 up = cross(view, right);
    // It lands as a sound word does, holds three poses, and leaves in two.
    const int pose = static_cast<int>(knockout.age / plate::pose);
    Landing land = landing(knockout.age);
    if (pose == 6)
        land = {1.12f, 0, true};
    else if (pose >= 7)
        land.scale = .6f;
    constexpr std::string_view text = "KO!";
    const float height = .055f * std::clamp(distance / .7f, .8f, 2.5f);
    const float width = textWidth(text, height) + Print::lean * height;
    const float seed = knockout.point.x * 2.3f + knockout.point.y * 4.1f + knockout.point.z * 6.7f;
    Print print(out, knockout.point, right, up, view, pixelAngle * distance);
    print.place(land.scale, land.turn + 6 * plate::degree);
    print.layers(height * .07f, 0, {}, 0, [&] {
        print.star({}, width * .42f, width * .8f, 12, seed, plate::red);
        print.star({}, width * .34f, width * .64f, 12, seed, plate::paper);
    });
    print.layers(height * .06f, height * .1f, plate::red, land.hit ? height * plate::misprint : 0,
                 [&] { print.text(text, {width * -.5f, height * -.5f}, height, .2f, plate::yellow); });
}
void appendBlock(std::vector<Vertex>& out, const BlockView& block, Vec3 viewer, float pixelAngle,
                 UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendBlock(out, block, viewer, pixelAngle);
    const float distance = length(viewer - block.point);
    if (!finite(block.point) || !finite(viewer) || !std::isfinite(pixelAngle) || pixelAngle <= 0 ||
        !std::isfinite(block.age) || block.age < 0 || block.age >= BlockView::seconds ||
        !(distance >= .12f && distance <= 60))
        return;
    // Level and upright across the line of sight, as the bursts are.
    const Vec3 view = (viewer - block.point) / distance;
    Vec3 right = cross(Vec3{0, 1, 0}, view);
    right = length(right) > .1f ? normalized(right) : perpendicular(view);
    const Vec3 up = cross(view, right);
    const float strength = std::isfinite(block.strength) ? std::clamp(block.strength, 0.f, 1.f) : 0.f;
    // Printed on twos, as a sound word is: two poses of flash, two of sparks, then the shield and its
    // lettering held till the last two, which are the pop out and the shrinking away.
    const int pose = static_cast<int>(block.age / plate::pose);
    const int last = static_cast<int>(BlockView::seconds / plate::pose + .5f);
    Landing land = landing(block.age);
    if (pose == last - 2)
        land = {1.12f, 0, true};
    else if (pose >= last - 1)
        land.scale = .6f;
    // The lettering keeps a readable size at a distance, as the count's does; a weak blow's shield is the
    // smaller.
    const float reading = std::clamp(distance / .7f, .8f, 2.5f);
    const float height = .036f * reading;                        // the lettering's
    const float half = .05f * reading * (.85f + .3f * strength); // the shield's half height
    const float seed = block.point.x * 2.9f + block.point.y * 4.7f + block.point.z * 6.1f;
    // He swings back at this blow: the lettering turns yellow and every pip red.
    const bool counter = block.counterAt >= 2 && block.streak >= block.counterAt;
    Print print(out, block.point, right, up, view, pixelAngle * distance);
    // The flash where the fist met him: a paper star round a cyan one, small and then whole, then its paper
    // lines thrown clear (each pose drawn anew).
    if (pose < 2) {
        const float outer = half * 1.9f * (pose == 0 ? .6f : 1.f);
        const float turned = seed + static_cast<float>(pose);
        print.layers(outer * .05f, 0, {}, 0, [&] {
            print.star({}, outer * .5f, outer, 9, turned, plate::paper);
            print.star({}, outer * .24f, outer * .5f, 9, turned, plate::cyan);
        });
    } else if (pose < 4) {
        const int lines = pose - 2;
        const float from = half * (1.55f + .5f * static_cast<float>(lines));
        const float width = half * (.1f - .03f * static_cast<float>(lines));
        print.layers(half * .035f, 0, {}, 0, [&] {
            for (int i = 0; i < 8; ++i) {
                const float angle = seed + 2 * pi * (static_cast<float>(i) + .5f * hash(seed, i + 60)) / 8.f;
                const Flat way{std::cos(angle), std::sin(angle)}, side{-way.y * width, way.x * width};
                const float to = from + half * (.5f + .5f * hash(seed, i + 80));
                print.triangle(way * from + side, way * to, way * from - side, plate::paper);
            }
        });
    }
    // The mark: the shield at the middle, the word over it, the pips under it, all popped in as one and set a
    // little off level.
    print.place(land.scale, land.turn + 4 * plate::degree);
    const float w = half * .82f, gap = height * .45f;
    // A heater shield in seven points, round its middle.
    const auto shield = [&](float scale, Vec3 colour) {
        const Flat points[7] = {{-w, half},
                                {w, half},
                                {w, 0},
                                {w * .7f, -half * .6f},
                                {0, -half * 1.12f},
                                {-w * .7f, -half * .6f},
                                {-w, 0}};
        const Flat middle{0, half * .05f};
        for (int i = 0; i < 7; ++i)
            print.triangle(middle, middle + (points[i] - middle) * scale,
                           middle + (points[(i + 1) % 7] - middle) * scale, colour);
    };
    print.layers(half * .07f, half * .1f, plate::ink, land.hit ? half * plate::misprint : 0, [&] {
        shield(1.f, plate::steel);
        shield(.74f, plate::paper);
        // Its chevron, red.
        print.line({-w * .5f, half * .5f}, {0, half * -.1f}, half * .13f, plate::red);
        print.line({0, half * -.1f}, {w * .5f, half * .5f}, half * .13f, plate::red, false);
    });
    // The word.
    constexpr std::string_view word = "BLOCKED!";
    const float across = textWidth(word, height) + Print::lean * height;
    const float baseline = half * 1.12f + gap;
    print.layers(height * .06f, height * .1f, plate::red, land.hit ? height * plate::misprint : 0, [&] {
        print.text(word, {across * -.5f, baseline}, height, .2f, counter ? plate::yellow : plate::paper);
    });
    // A pip for each blocked blow he takes before he swings back: red for those he has taken, paper for those
    // to come.
    const int pips = block.counterAt;
    if (pips >= 2 && pips <= BlockView::maxPips && block.streak >= 1) {
        const float radius = height * .3f, spacing = radius * 2.8f, y = -half * 1.12f - gap - radius;
        print.layers(radius * .32f, 0, {}, 0, [&] {
            for (int i = 0; i < pips; ++i) {
                const float x = (static_cast<float>(i) - .5f * static_cast<float>(pips - 1)) * spacing;
                print.disc({x, y}, radius, i < block.streak || counter ? plate::red : plate::paper);
            }
        });
    }
}
namespace {
// What a Spider-Sense warning asks for, as its plate.
Vec3 senseColor(SenseAnswer answer) {
    switch (answer) {
    case SenseAnswer::Dodge:
        return plate::red;
    case SenseAnswer::Jump:
        return plate::yellow;
    default:
        return plate::cyan;
    }
}
// The comic's Spider-Sense lines about the mark's centre, `s` its size: five
// jagged strokes fanned up and out from a point under them, the middle one
// the longest, each kinked twice. `width` scales the strokes; `reach` how far
// out they go.
void senseLines(Print& print, float s, Vec3 color, float width = 1, float reach = 1) {
    static constexpr float angles[5] = {-56, -28, 0, 28, 56};
    const Flat from{0, -.62f * s};
    for (int i = 0; i < 5; ++i) {
        const float a = angles[i] * plate::degree;
        const Flat way{std::sin(a), std::cos(a)}, across{way.y, -way.x};
        const float r0 = .42f * s * reach, r1 = (i == 2 ? 1.18f : .98f) * s * reach, kink = .1f * s;
        Flat p[4];
        for (int k = 0; k < 4; ++k)
            p[k] = from + way * (r0 + (r1 - r0) * static_cast<float>(k) / 3) +
                   across * (k == 1 ? kink : k == 2 ? -kink : 0.f);
        const float half = .062f * s * width;
        print.line(p[0], p[1], half, color);
        print.line(p[1], p[2], half, color, false);
        print.line(p[2], p[3], half, color, false);
    }
}
// The ring that closes on the blow, `left` 1..0 of the warning's time, in the
// answer's colour; in its last notch a burst's edge, yellow: now.
void senseRing(Print& print, float s, float left, Vec3 color) {
    if (sense_badge::landing(left)) {
        constexpr int strokes = 22;
        const auto corner = [&](int i) {
            const float angle = pi / 2 - 2 * pi * static_cast<float>(i) / strokes;
            return Flat{std::cos(angle), std::sin(angle)} * (s * (i % 2 ? 1.16f : .98f));
        };
        for (int i = 0; i < strokes; ++i)
            print.line(corner(i), corner(i + 1), .07f * s, plate::yellow, i == 0);
        return;
    }
    print.ring({}, s * sense_badge::ringOf(left), .065f * s, color);
}
// The slab across the ring's foot with what to do on it.
void senseSlab(Print& print, SenseAnswer answer, float s, Vec3 color, float misprint) {
    const char* word = sense_badge::wordOf(answer);
    const float height = sense_badge::wordHeight * s, width = textWidth(word, height) + Print::lean * height;
    const float middle = sense_badge::slab * s, high = sense_badge::slabHalf * s;
    const float wide = width * .5f + sense_badge::margin * s, lean = Print::lean * high;
    print.layers(.05f * s, .075f * s, plate::ink, misprint, [&] {
        print.slab({-wide - lean, middle - high}, {wide - lean, middle - high}, {wide + lean, middle + high},
                   {-wide + lean, middle + high}, color);
    });
    const Vec3 letters = color.y < .3f ? plate::paper : plate::ink;
    print.layers(0, 0, {}, 0,
                 [&] { print.text(word, {width * -.5f, middle - height * .5f}, height, .21f, letters); });
}
// The held drawing's boil: three places, two poses each, once it has landed.
struct SenseBoil {
    float turn;
    Flat shift;
};
SenseBoil senseBoil(int pose) {
    static constexpr SenseBoil boils[3] = {{0, {}}, {-1.2f, {.02f, .03f}}, {1, {-.03f, -.02f}}};
    return boils[pose < 3 ? 0 : (pose / 2) % 3];
}
// One Spider-Sense mark: its ring, its lines (a jump's under a chevron) and
// its slab, or as a counter breaks it.
void senseMark(Print& print, SenseAnswer answer, float s, float left, bool timed, float age, float broken) {
    const Vec3 color = senseColor(answer);
    if (broken >= 0) {
        switch (static_cast<int>(broken / plate::pose)) {
        case 0:
            print.place(1.2f, 0);
            print.layers(.035f * s, 0, {}, plate::misprint * s, [&] { senseLines(print, s, plate::paper); });
            break;
        case 1:
            print.place(1, 0);
            print.layers(.025f * s, 0, {}, 0, [&] { senseLines(print, s, color, .5f, 1.6f); });
            break;
        default:
            print.place(.6f, 0);
            print.layers(.035f * s, 0, {}, 0, [&] { senseLines(print, s, color); });
            break;
        }
        return;
    }
    const Landing land = landing(age);
    // The ring stands still while the lines boil.
    print.place(land.scale, land.turn);
    if (timed)
        print.layers(.045f * s, 0, {}, 0, [&] { senseRing(print, s, std::clamp(left, 0.f, 1.f), color); });
    const SenseBoil boil = senseBoil(static_cast<int>(age / plate::pose));
    print.place(land.scale, land.turn + boil.turn * plate::degree, boil.shift * s);
    print.layers(.035f * s, .055f * s, plate::ink, land.hit ? plate::misprint * s : 0, [&] {
        senseLines(print, s, color);
        if (answer == SenseAnswer::Jump) {
            print.line({-.22f * s, .66f * s}, {0, .86f * s}, .06f * s, plate::paper);
            print.line({0, .86f * s}, {.22f * s, .66f * s}, .06f * s, plate::paper, false);
        }
    });
    // The slab stands still, over them both.
    print.place(land.scale, land.turn);
    const bool now = timed && sense_badge::landing(left);
    senseSlab(print, answer, s, !now ? color : answer == SenseAnswer::Jump ? plate::paper : plate::yellow,
              land.hit ? plate::misprint * s : 0);
}
bool senseShows(SenseAnswer answer, float age, float left, float broken, float pixelAngle) {
    return answer != SenseAnswer::None && std::isfinite(age) && age >= 0 && std::isfinite(left) &&
           std::isfinite(broken) && broken < SenseView::brokenSeconds && std::isfinite(pixelAngle) &&
           pixelAngle > 0;
}
} // namespace
void appendSense(std::vector<Vertex>& out, const SenseView& sense, Vec3 viewer, float pixelAngle,
                 UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendSense(out, sense, viewer, pixelAngle);
    const float away = length(viewer - sense.point);
    if (!finite(sense.point) || !finite(viewer) || !(away >= .3f && away <= 60) ||
        !senseShows(sense.answer, sense.age, sense.left, sense.broken, pixelAngle))
        return;
    // It stands clear over his head, or lower for one close by.
    const float s = sense_badge::sizeOf(away);
    const Vec3 centre = sense_badge::placeOf(sense.point, s, viewer, sense.gaze);
    const float distance = length(viewer - centre);
    if (!(distance >= .15f))
        return;
    // Level and upright across the line of sight, as the bursts are.
    const Vec3 view = (viewer - centre) / distance;
    Vec3 right = cross(Vec3{0, 1, 0}, view);
    right = length(right) > .1f ? normalized(right) : perpendicular(view);
    const Vec3 up = cross(view, right);
    Print print(out, centre, right, up, view, pixelAngle * distance);
    senseMark(print, sense.answer, s, sense.left, sense.timed, sense.age, sense.broken);
}
void appendSenseSight(std::vector<Vertex>& out, const SenseSightView& view, Pose head, float pixelAngle,
                      const SenseSightConfig& config, UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendSenseSight(out, view, head, pixelAngle, config);
    const float across = std::sqrt(view.sight.x * view.sight.x + view.sight.y * view.sight.y);
    if (!view.sight.shown || !finite(head.position) || !(across > .5f && across < 2) ||
        !senseShows(view.answer, view.age, view.left, view.broken, pixelAngle))
        return;
    const Quat q = head.orientation;
    const Vec3 forward = q.rotate({0, 0, -1}), right = q.rotate({1, 0, 0}), up = q.rotate({0, 1, 0});
    if (!finite(forward) || !finite(right) || !finite(up))
        return;
    const Vec3 way = (right * view.sight.x + up * view.sight.y) / across;
    // A metre off, upright as the view is.
    constexpr float distance = 1, s = sense_badge::sightSize;
    const auto at = [&](float angle) {
        return head.position + (forward * std::cos(angle) + way * std::sin(angle)) * distance;
    };
    {
        const Vec3 centre = at(config.angle), facing = normalized(head.position - centre);
        const Vec3 r = normalized(cross(up, facing)), u = cross(facing, r);
        Print print(out, centre, r, u, facing, pixelAngle * distance);
        senseMark(print, view.answer, s, view.left, view.timed, view.age, view.broken);
        if (view.broken < 0) {
            // The arrowhead beyond the ring, pointing to him.
            const float fx = dot(way, r), fy = dot(way, u), f = std::sqrt(fx * fx + fy * fy);
            const Flat ahead{fx / std::max(f, 1e-4f), fy / std::max(f, 1e-4f)}, side{-ahead.y, ahead.x};
            const Landing land = landing(view.age);
            print.place(land.scale, 0);
            print.layers(.035f * s, .055f * s, plate::ink, 0, [&] {
                print.triangle(ahead * (1.95f * s) + side * (.5f * s), ahead * (2.75f * s),
                               ahead * (1.95f * s) - side * (.5f * s), senseColor(view.answer));
            });
        }
    }
    if (view.broken >= 0)
        return;
    // The rim's lines: three, wavy, out toward him, boiling.
    const Vec3 centre = at(config.rim), facing = normalized(head.position - centre);
    const Vec3 radial = normalized(way - facing * dot(way, facing));
    const Vec3 tangent = normalized(cross(radial, facing));
    if (!finite(radial) || !finite(tangent))
        return;
    Print print(out, centre, tangent, radial, facing, pixelAngle * distance);
    const SenseBoil boil = senseBoil(static_cast<int>(view.age / plate::pose));
    const Landing land = landing(view.age);
    print.place(land.scale, boil.turn * plate::degree, boil.shift * .02f);
    const Vec3 color = senseColor(view.answer);
    print.layers(.004f, .006f, plate::ink, 0, [&] {
        for (int i = -1; i <= 1; ++i) {
            const float tilt = static_cast<float>(i) * 14 * plate::degree;
            const Flat dir{std::sin(tilt), std::cos(tilt)}, side{dir.y, -dir.x};
            const Flat base{static_cast<float>(i) * .06f, -.04f};
            Flat before = base;
            for (int k = 1; k <= 6; ++k) {
                const float t = static_cast<float>(k) / 6;
                const Flat p = base + dir * (.085f * t) + side * (.009f * std::sin(t * 3 * pi));
                print.line(before, p, .0055f, color, k == 1);
                before = p;
            }
        }
    });
}
namespace {
// A gadget's picture on its badge, `s` the badge's radius, in strokes of
// `color`: what the gadget does, as a sign painter would draw it.
void gadgetPicture(Print& print, Gadget g, Flat at, float s, Vec3 color) {
    const auto p = [&](float x, float y) { return Flat{at.x + x * s, at.y + y * s}; };
    const auto round = [&](float r, float a) { return p(r * std::cos(a), r * std::sin(a)); };
    const float h = .085f * s; // a stroke's half width
    switch (g) {
    case Gadget::webShooter:
        // A web: six spokes and two rounds strung between them.
        for (int k = 0; k < 6; ++k) {
            const float a = pi / 2 + pi / 3 * static_cast<float>(k), b = a + pi / 3;
            print.line(at, round(.68f, a), h * .7f, color);
            print.line(round(.34f, a), round(.34f, b), h * .55f, color);
            print.line(round(.62f, a), round(.62f, b), h * .55f, color);
        }
        break;
    case Gadget::impactWeb:
        // The burst of a web ball that lands hard.
        print.star(at, .3f * s, .68f * s, 8, .4f, color);
        break;
    case Gadget::webBomb:
        // A round bomb, its fuse alight.
        print.disc(p(-.08f, -.12f), .42f * s, color);
        print.line(p(.2f, .2f), p(.34f, .4f), h, color);
        print.star(p(.4f, .48f), .06f * s, .18f * s, 6, 1.1f, color);
        break;
    case Gadget::electricWeb:
        // A bolt.
        print.line(p(.26f, .66f), p(-.18f, .06f), h * 1.4f, color);
        print.line(p(-.18f, .06f), p(.18f, .06f), h * 1.4f, color, false);
        print.line(p(.18f, .06f), p(-.26f, -.66f), h * 1.4f, color, false);
        break;
    case Gadget::tripMine:
        // A mine on a wall, its line across to the next.
        print.disc(p(-.36f, 0), .22f * s, color);
        print.line(p(-.36f, 0), p(.56f, 0), h * .7f, color);
        print.line(p(.56f, -.28f), p(.56f, .28f), h, color);
        break;
    case Gadget::concussionBlast:
        // A blast of air, its rings going out from where it went off.
        print.disc(p(-.44f, 0), .12f * s, color);
        for (int k = 0; k < 3; ++k)
            print.ring(p(-.44f, 0), (.34f + .22f * static_cast<float>(k)) * s, h * .75f, color, -.9f, .9f);
        break;
    case Gadget::spiderDrone: {
        // A spider: its body, its head and eight legs.
        print.disc(p(0, -.1f), .2f * s, color);
        print.disc(p(0, .16f), .12f * s, color);
        static constexpr Flat knees[4] = {{.3f, .24f}, {.36f, .1f}, {.36f, -.1f}, {.28f, -.26f}};
        static constexpr Flat feet[4] = {{.44f, .52f}, {.62f, .16f}, {.6f, -.24f}, {.44f, -.56f}};
        for (const float side : {-1.f, 1.f})
            for (int k = 0; k < 4; ++k) {
                const Flat knee = p(side * knees[k].x, knees[k].y), foot = p(side * feet[k].x, feet[k].y);
                print.line(p(side * .1f, -.04f), knee, h * .5f, color);
                print.line(knee, foot, h * .5f, color, false);
            }
        break;
    }
    case Gadget::suspensionMatrix:
        // The field that lifts what it catches: an orb, two orbits crossing
        // round it.
        print.disc(at, .2f * s, color);
        for (const float tilt : {.45f, -.45f}) {
            constexpr int pieces = 18;
            Flat from{};
            for (int k = 0; k <= pieces; ++k) {
                const float t = 2 * pi * static_cast<float>(k) / pieces;
                const float x = .64f * std::cos(t), y = .24f * std::sin(t);
                const Flat to =
                    p(x * std::cos(tilt) - y * std::sin(tilt), x * std::sin(tilt) + y * std::cos(tilt));
                if (k)
                    print.line(from, to, h * .55f, color, k == 1);
                from = to;
            }
        }
        break;
    default:
        break;
    }
}
} // namespace
void appendGadgetWheel(std::vector<Vertex>& out, const GadgetWheelView& view, Vec3 viewer, float pixelAngle,
                       UiStyle style) {
    if (style == UiStyle::tech)
        return tech::appendGadgetWheel(out, view, viewer, pixelAngle);
    const WheelFrame& f = view.frame;
    const float distance = length(viewer - f.centre);
    if (!view.open || !finite(f.centre) || !finite(f.right) || !finite(f.up) || !finite(f.out) ||
        !finite(viewer) || !std::isfinite(pixelAngle) || pixelAngle <= 0 || !std::isfinite(view.age) ||
        view.age < 0 || !(distance >= .05f && distance <= 5))
        return;
    // Sizes in metres in the wheel's plane: the places' ring, a badge, the lit
    // one, a bead where a place is empty, a charge's pip.
    constexpr float radius = .13f, badge = .03f, litBadge = .038f, bead = .006f, pip = .0042f;
    const float px = pixelAngle * distance;
    const int lit = view.lit >= 0 && view.lit < gadgetPlaces &&
                            view.places[static_cast<size_t>(view.lit)] != Gadget::none
                        ? view.lit
                        : -1;
    const auto place = [](int p, float r) {
        return Flat{r * std::sin(gadgetPlaceAngle(p)), r * std::cos(gadgetPlaceAngle(p))};
    };
    const auto spent = [&](int p) {
        return view.most[static_cast<size_t>(p)] && !view.ammo[static_cast<size_t>(p)];
    };
    // A badge's charges round its outer side, from `centre` (its own `s` the
    // badge's radius): yellow left, grey spent; eight at most.
    const auto charges = [&](Print& print, int p, Flat centre, float s) {
        const int most = std::min<int>(view.most[static_cast<size_t>(p)], 8);
        if (!most)
            return;
        const float outward = pi / 2 - gadgetPlaceAngle(p);
        const float step =
            std::min(21 * plate::degree, 160 * plate::degree / static_cast<float>(std::max(most - 1, 1)));
        for (int k = 0; k < most; ++k) {
            const float a = outward + step * (static_cast<float>(k) - .5f * static_cast<float>(most - 1));
            const Flat at = centre + Flat{std::cos(a), std::sin(a)} * (s + .0105f);
            if (k < view.ammo[static_cast<size_t>(p)])
                print.disc(at, pip, plate::yellow);
            else
                print.disc(at, pip * .75f, mix(plate::paper, plate::ink, .5f));
        }
    };
    // The wheel lands as the marks do, out of register on its first poses.
    const Landing land = landing(view.age);
    const float misprint = land.hit ? .006f : 0;
    Print wheel(out, f.centre, f.right, f.up, f.out, px);
    wheel.place(land.scale, land.turn);
    // The ring the places are on, a bead where one is empty, and the middle
    // while nothing is lit.
    wheel.layers(.0022f, 0, {}, misprint, [&] {
        wheel.ring({}, radius, .0016f, plate::paper);
        for (int p = 0; p < gadgetPlaces; ++p)
            if (view.places[static_cast<size_t>(p)] == Gadget::none)
                wheel.disc(place(p, radius), bead, plate::paper);
        if (lit < 0)
            wheel.disc({}, bead, plate::paper);
    });
    // The badges but the lit one, keyed with a hard drop; their charges,
    // keyed finer.
    wheel.layers(.0028f, .0045f, plate::ink, misprint, [&] {
        for (int p = 0; p < gadgetPlaces; ++p) {
            if (view.places[static_cast<size_t>(p)] == Gadget::none || p == lit)
                continue;
            const Vec3 plateColor = spent(p) ? mix(plate::paper, plate::ink, .5f)
                                    : p == view.equipped ? plate::yellow
                                                         : plate::paper;
            wheel.disc(place(p, radius), badge, plateColor);
        }
    });
    wheel.layers(.0012f, .002f, plate::ink, misprint, [&] {
        for (int p = 0; p < gadgetPlaces; ++p)
            if (view.places[static_cast<size_t>(p)] != Gadget::none && p != lit)
                charges(wheel, p, place(p, radius), badge);
    });
    for (int p = 0; p < gadgetPlaces; ++p)
        if (view.places[static_cast<size_t>(p)] != Gadget::none && p != lit)
            gadgetPicture(wheel, view.places[static_cast<size_t>(p)], place(p, radius), badge, plate::ink);
    // Words in a yellow caption across the middle, leaning as its lettering
    // does: the lit gadget's name, or what a bare wheel says.
    const auto caption = [&](const char* words, float scale, float turn, bool hit) {
        const float height = fittedHeight(words, .0135f, .15f);
        const float width = textWidth(words, height) + Print::lean * height;
        const float halfWidth = width * .5f + .008f, halfHeight = height * .5f + .0075f;
        const float slant = Print::lean * halfHeight;
        Print print(out, f.centre, f.right, f.up, f.out, px);
        print.place(scale, turn + 2 * plate::degree);
        print.layers(.003f, .0045f, plate::ink, hit ? .005f : 0, [&] {
            const Flat a{-halfWidth - slant, -halfHeight}, b{halfWidth - slant, -halfHeight},
                d{halfWidth + slant, halfHeight}, e{-halfWidth + slant, halfHeight};
            print.triangle(a, b, d, plate::yellow);
            print.triangle(a, d, e, plate::yellow);
        });
        print.text(words, {width * -.5f, height * -.5f}, height, .17f, plate::ink);
    };
    if (lit < 0) {
        if (view.bare)
            caption(bareWheelText, land.scale, land.turn, land.hit);
        return;
    }
    const Gadget chosen = view.places[static_cast<size_t>(lit)];
    // The lit badge: red and larger. It snaps on each time another gadget
    // lights - a pose wide and out of register, a pose short - and then
    // boils, as a held drawing does: drawn in three places by turns, two
    // poses each.
    const float litFor = std::isfinite(view.litAge) ? std::max(view.litAge, 0.f) : 1.f;
    const int pose = static_cast<int>(litFor / plate::pose);
    const Landing pop = pose == 0 ? Landing{1.16f, -4 * plate::degree, true}
                        : pose == 1 ? Landing{.95f, 2 * plate::degree, false}
                                    : Landing{};
    struct Boil {
        float turn;
        Flat shift;
    };
    static constexpr Boil boils[3] = {{0, {}}, {-.8f, {.015f, .022f}}, {.7f, {-.022f, -.015f}}};
    const Boil& boil = boils[pose < 3 ? 0 : (pose / 2) % 3];
    // Where the wheel's landing has its place.
    const float c = std::cos(land.turn), s = std::sin(land.turn);
    const Flat at = place(lit, radius);
    const Vec3 centre =
        f.centre + (f.right * (at.x * c - at.y * s) + f.up * (at.x * s + at.y * c)) * land.scale;
    Print badgePrint(out, centre, f.right, f.up, f.out, px);
    badgePrint.place(land.scale * pop.scale, land.turn + pop.turn + boil.turn * plate::degree,
                     boil.shift * (litBadge * land.scale));
    badgePrint.layers(.0034f, .0055f, plate::ink, pop.hit ? .006f : 0, [&] {
        badgePrint.disc({}, litBadge, plate::red);
        if (lit == view.equipped)
            badgePrint.ring({}, litBadge + .0048f, .0024f, plate::yellow);
    });
    const float pipsFrom = litBadge + (lit == view.equipped ? .0065f : 0.f);
    badgePrint.layers(.0012f, .002f, plate::ink, pop.hit ? .006f : 0,
                      [&] { charges(badgePrint, lit, {}, pipsFrom); });
    badgePrint.layers(.0016f, 0, {}, 0,
                      [&] { gadgetPicture(badgePrint, chosen, {}, litBadge, plate::paper); });
    // Its name, snapping on with the badge.
    caption(gadgetName(chosen), land.scale * pop.scale, land.turn + pop.turn, pop.hit);
}
void AimMarkerMotion::reset() {
    *this = {};
}
void AimMarkerMotion::begin(int64_t timeNs) {
    seconds_ = 0;
    if (timeNs <= time_)
        return; // the same image again
    if (time_ && static_cast<double>(timeNs - time_) * 1e-9 > gapSeconds)
        reset();
    else if (time_)
        seconds_ = static_cast<float>(static_cast<double>(timeNs - time_) * 1e-9);
    time_ = timeNs;
}
Vec3 AimMarkerMotion::aim(Vec3 direction, float yaw) {
    if (!std::isfinite(yaw))
        return direction;
    return aim(direction, Quat::yaw(yaw));
}
Vec3 AimMarkerMotion::aim(Vec3 direction, Quat turn) {
    const float n = turn.x * turn.x + turn.y * turn.y + turn.z * turn.z + turn.w * turn.w;
    if (!finite(direction) || length(direction) < .5f || !std::isfinite(n) || std::abs(n - 1) > .01f)
        return direction;
    const Vec3 raw = turn.conjugate().rotate(normalized(direction));
    if (!filtering_) {
        steady_ = raw;
        speed_ = {};
        filtering_ = true;
    } else if (seconds_ > 0) {
        // The share of the way to the raw direction a low-pass at `hz` takes
        // in this image's time; the cutoff rises with the aim's speed.
        const auto share = [dt = seconds_](float hz) { return dt / (dt + 1 / (2 * pi * hz)); };
        speed_ += ((raw - steady_) / seconds_ - speed_) * share(speedCutoffHz);
        const float cutoff = minCutoffHz + speedCutoff * std::max(length(speed_) - speedDeadband, 0.f);
        steady_ = normalized(steady_ + (raw - steady_) * share(cutoff));
    }
    return turn.rotate(steady_);
}
void AimMarkerMotion::markers(const AimMarker* wanted, Vec3 origin, Vec3 direction, std::vector<AimMarker>& out) {
    const bool ray = finite(origin) && finite(direction) && length(direction) > .5f;
    if (wanted && (wanted->kind > AimMark::target || !finite(wanted->point) || (wanted->kind != AimMark::target && !ray)))
        wanted = nullptr;
    direction = normalized(direction);
    const float dt = seconds_;
    // The share of the way to a new value an ease over `seconds` takes now.
    const auto ease = [dt](float seconds) { return 1 - std::exp(-dt / seconds); };
    for (unsigned k = 0; k < kinds_.size(); ++k) {
        auto& shown = kinds_[k];
        const bool target = k == static_cast<unsigned>(AimMark::target);
        if (wanted && static_cast<unsigned>(wanted->kind) == k) {
            const bool fresh = shown.weight <= 0;
            const AimMarker before = shown.marker;
            shown.marker = *wanted;
            if (target && !fresh) {
                // The ring slides to where the target is now, or to the next one.
                shown.marker.point = mix(before.point, wanted->point, ease(targetSeconds));
                shown.marker.radius = before.radius + (wanted->radius - before.radius) * ease(targetSeconds);
            } else if (!target) {
                // A marker on the ray eases to a new distance (its depth).
                const float distance = std::max(length(wanted->point - origin), .01f);
                shown.distance = fresh || !(shown.distance > 0)
                                     ? distance
                                     : std::exp(std::log(shown.distance) +
                                                (std::log(distance) - std::log(shown.distance)) * ease(distanceSeconds));
                shown.marker.point = origin + direction * shown.distance;
            }
            // A new marker shows at once, faintly, and is whole within fadeInSeconds.
            shown.weight = fresh ? .35f : std::min(1.f, shown.weight + dt / fadeInSeconds);
            shown.lock = fresh ? 0.f : std::min(1.f, shown.lock + dt / lockSeconds);
        } else if (shown.weight > 0) {
            shown.weight = std::max(0.f, shown.weight - dt / fadeOutSeconds);
            shown.lock = std::min(shown.lock, shown.weight); // a target's ring widens as it goes
        }
        if (shown.weight <= 0)
            continue;
        // A marker fading out stays where it was last wanted: where the web
        // just went, or where the aim left it.
        AimMarker marker = shown.marker;
        marker.opacity = shown.weight;
        marker.lock = target ? shown.lock : 1.f;
        marker.spin = spin_;
        out.push_back(marker);
    }
    // The target's ring turns, faster as the grip closes.
    const float squeeze = kinds_[static_cast<unsigned>(AimMark::target)].marker.squeeze;
    spin_ = std::fmod(spin_ + dt * (.8f + 2.4f * std::clamp(std::isfinite(squeeze) ? squeeze : 0.f, 0.f, 1.f)),
                      2 * pi);
}
} // namespace spidy
