#include "spidy/phone_screen.hpp"
#include "spidy/phone_model.hpp"
#include "spidy/song_name.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4100 4244 4456 4457 4458 4459 4505 4701 4702 4996)
#endif
#include "imstb_truetype.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

namespace spidy {
namespace {
constexpr float pi = 3.14159265358979f;
constexpr int width = PhonePainter::width, height = PhonePainter::height;
constexpr float perMm = width / phone_layout::across; // pixels a millimetre
// Colours as a display takes them (sRGB), 0 to 1.
struct Color {
    float r{}, g{}, b{}, a = 1;
};
constexpr Color rgb(unsigned hex, float a = 1) {
    return {static_cast<float>(hex >> 16 & 255) / 255, static_cast<float>(hex >> 8 & 255) / 255,
            static_cast<float>(hex & 255) / 255, a};
}
// Spidy's own colours, as the launcher has them.
constexpr Color ink = rgb(0x0b0a14), paper = rgb(0xf7f5ee), quiet = rgb(0xb9b4d0), red = rgb(0xe3262f),
                redLift = rgb(0xff4850), redDeep = rgb(0xa8141f), cyan = rgb(0x12d6ff);
Color with(Color c, float a) {
    c.a *= a;
    return c;
}
Color mix(Color a, Color b, float t) {
    return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t};
}
// One colour, or a change from one to another along a line or out of a middle.
struct Paint {
    Color from, to;
    float x0{}, y0{}, x1{}, y1{};
    enum { flat, along, round } kind = flat;
    Paint(Color c) : from(c), to(c) {}
    Paint(Color a, Color b, float ax, float ay, float bx, float by, bool radial = false)
        : from(a), to(b), x0(ax), y0(ay), x1(bx), y1(by), kind(radial ? round : along) {}
    Color at(float x, float y) const {
        if (kind == flat)
            return from;
        const float dx = x1 - x0, dy = y1 - y0, size = dx * dx + dy * dy;
        const float t = kind == along ? ((x - x0) * dx + (y - y0) * dy) / size
                                      : std::hypot(x - x0, y - y0) / std::sqrt(size);
        return mix(from, to, std::clamp(t, 0.f, 1.f));
    }
};
struct Point {
    float x, y;
};
// Closed outlines, in millimetres. Overlapping ones going the same way round are one shape; one the other way
// round inside another is a hole.
class Path {
  public:
    struct Edge {
        Point a, b;
    };
    std::vector<Edge> edges;
    void move(float x, float y) {
        close();
        first_ = last_ = {x, y};
        open_ = true;
    }
    void line(float x, float y) {
        edges.push_back({last_, {x, y}});
        last_ = {x, y};
    }
    void curve(float cx, float cy, float x, float y) {
        const Point a = last_;
        const float size = std::hypot(x - a.x, y - a.y) + std::hypot(cx - a.x, cy - a.y);
        const int steps = std::clamp(static_cast<int>(std::sqrt(size * perMm) * .8f) + 1, 2, 24);
        for (int i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(steps), u = 1 - t;
            line(u * u * a.x + 2 * u * t * cx + t * t * x, u * u * a.y + 2 * u * t * cy + t * t * y);
        }
    }
    void close() {
        if (open_ && (last_.x != first_.x || last_.y != first_.y))
            line(first_.x, first_.y);
        open_ = false;
    }
    void polygon(std::initializer_list<Point> points) {
        bool started{};
        for (const Point& p : points) {
            started ? line(p.x, p.y) : move(p.x, p.y);
            started = true;
        }
        close();
    }
    // A circle or an oval; `hole`: the other way round.
    void oval(float x, float y, float rx, float ry, bool hole = false) {
        const int n = std::clamp(static_cast<int>(std::sqrt(std::max(rx, ry) * perMm) * 5), 12, 120);
        for (int i = 0; i <= n; ++i) {
            const float a = 2 * pi * static_cast<float>(i % n) / static_cast<float>(n) * (hole ? -1.f : 1.f);
            i ? line(x + rx * std::cos(a), y + ry * std::sin(a)) : move(x + rx, y);
        }
        close();
    }
    void circle(float x, float y, float r, bool hole = false) {
        oval(x, y, r, r, hole);
    }
    // A rectangle with a phone's corners: they bend in slowly.
    void rounded(float x, float y, float w, float h, float r, bool hole = false) {
        r = std::min({r, w / 2, h / 2});
        const float signs[4][2] = {{1, 1}, {-1, 1}, {-1, -1}, {1, -1}};
        const float cx = x + w / 2, cy = y + h / 2;
        constexpr int steps = 14;
        bool started{};
        for (int q = 0; q < 4; ++q)
            for (int s = 0; s <= steps; ++s) {
                const int k = hole ? 3 - q : q, i = hole ? steps - s : s;
                const float t = static_cast<float>(i) / steps * pi / 2, a = k % 2 ? pi / 2 - t : t;
                const float px = std::pow(std::max(std::cos(a), 0.f), 1 / 1.2f);
                const float py = std::pow(std::max(std::sin(a), 0.f), 1 / 1.2f);
                const float at[2] = {cx + signs[k][0] * (w / 2 - r + r * px), cy + signs[k][1] * (h / 2 - r + r * py)};
                started ? line(at[0], at[1]) : move(at[0], at[1]);
                started = true;
            }
        close();
    }
    void rect(float x, float y, float w, float h) {
        polygon({{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}});
    }
    // A line as a pen of `w` draws it, its ends and corners round.
    void stroke(std::initializer_list<Point> points, float w) {
        const Point* last{};
        for (const Point& p : points) {
            circle(p.x, p.y, w / 2);
            if (last)
                bar(*last, p, w, w);
            last = &p;
        }
    }
    // From one point to another, as wide as `wa` there and `wb` here.
    void bar(Point a, Point b, float wa, float wb) {
        const float size = std::hypot(b.x - a.x, b.y - a.y);
        if (size < 1e-5f)
            return;
        const float nx = -(b.y - a.y) / size / 2, ny = (b.x - a.x) / size / 2;
        polygon({{a.x - nx * wa, a.y - ny * wa}, {b.x - nx * wb, b.y - ny * wb}, {b.x + nx * wb, b.y + ny * wb},
                 {a.x + nx * wa, a.y + ny * wa}});
    }
    // An arc about (x, y) as a pen of `w` draws it, `half` to each side of straight right.
    void arc(float x, float y, float r, float half, float w) {
        constexpr int steps = 10;
        const auto at = [&](int i) {
            const float a = half * (2 * static_cast<float>(i) / steps - 1);
            return Point{x + r * std::cos(a), y + r * std::sin(a)};
        };
        for (int i = 0; i < steps; ++i)
            bar(at(i), at(i + 1), w, w);
    }
    // The spider of the case, `size` tall about (x, y).
    void spider(float x, float y, float size) {
        for (const auto& piece : phone_model::spider()) {
            bool started{};
            // Its y is up and the screen's down: the other way round, so every piece turns alike still.
            for (const Vec3& p : piece) {
                started ? line(x + p.x * size, y - p.y * size) : move(x + p.x * size, y - p.y * size);
                started = true;
            }
            close();
        }
    }

  private:
    Point first_{}, last_{};
    bool open_{};
};
// The picture as it is painted.
class Canvas {
  public:
    std::vector<uint32_t> pixels = std::vector<uint32_t>(static_cast<size_t>(width) * height, 0xff000000u);
    // Fills the path: each pixel by the share of it the path covers.
    void fill(const Path& path, const Paint& paint, float strength = 1) {
        float left = 1e9f, right = -1e9f, top = 1e9f, bottom = -1e9f;
        for (const auto& e : path.edges)
            for (const Point& p : {e.a, e.b}) {
                left = std::min(left, p.x * perMm);
                right = std::max(right, p.x * perMm);
                top = std::min(top, p.y * perMm);
                bottom = std::max(bottom, p.y * perMm);
            }
        const int x0 = std::clamp(static_cast<int>(std::floor(left)), 0, width),
                  x1 = std::clamp(static_cast<int>(std::ceil(right)), 0, width),
                  y0 = std::clamp(static_cast<int>(std::floor(top)), 0, height),
                  y1 = std::clamp(static_cast<int>(std::ceil(bottom)), 0, height);
        const int w = x1 - x0, h = y1 - y0;
        if (w <= 0 || h <= 0)
            return;
        // What each edge adds to the pixels right of it, a row at a time.
        const size_t stride = static_cast<size_t>(w) + 2;
        cover_.assign(stride * static_cast<size_t>(h), 0.f);
        for (const auto& e : path.edges)
            edge({e.a.x * perMm - static_cast<float>(x0), e.a.y * perMm - static_cast<float>(y0)},
                 {e.b.x * perMm - static_cast<float>(x0), e.b.y * perMm - static_cast<float>(y0)}, w, h, stride);
        for (int y = 0; y < h; ++y) {
            float sum = 0;
            const float* row = &cover_[static_cast<size_t>(y) * stride];
            uint32_t* out = &pixels[static_cast<size_t>(y + y0) * width + x0];
            const float my = (static_cast<float>(y + y0) + .5f) / perMm;
            for (int x = 0; x < w; ++x) {
                sum += row[x];
                const float share = std::min(std::abs(sum), 1.f) * strength;
                if (share > .002f)
                    blend(out[x], paint.at((static_cast<float>(x + x0) + .5f) / perMm, my), share, x + x0, y + y0);
            }
        }
    }

    // A soft light or shadow round a box with corners of `r`, `reach` far. Nothing but its rim lies under the box.
    void glow(const PhoneArea& a, float r, float reach, Color c) {
        const auto pixel = [](float mm, int most) { return std::clamp(static_cast<int>(mm * perMm), 0, most); };
        const int x0 = pixel(a.x - reach, width), x1 = pixel(a.x + a.w + reach, width - 1) + 1;
        const int y0 = pixel(a.y - reach, height), y1 = pixel(a.y + a.h + reach, height - 1) + 1;
        const float cx = a.x + a.w / 2, cy = a.y + a.h / 2;
        for (int y = y0; y < y1; ++y) {
            uint32_t* out = &pixels[static_cast<size_t>(y) * width];
            const float qy = std::abs((static_cast<float>(y) + .5f) / perMm - cy) - a.h / 2 + r;
            for (int x = x0; x < x1; ++x) {
                const float qx = std::abs((static_cast<float>(x) + .5f) / perMm - cx) - a.w / 2 + r;
                const float d = std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
                if (d < -1.5f || d >= reach)
                    continue;
                const float t = 1 - std::max(d, 0.f) / reach;
                blend(out[x], c, t * t, x, y);
            }
        }
    }

  private:
    std::vector<float> cover_;
    static void blend(uint32_t& pixel, Color c, float share, int x, int y) {
        const float a = c.a * share;
        // Half a step of noise keeps a slow change of colour from standing in bands.
        const uint32_t n = (static_cast<uint32_t>(x) * 1973u + static_cast<uint32_t>(y) * 9277u) * 26699u;
        const float noise = static_cast<float>(n >> 24) / 256.f;
        const float rounding = a < .999f ? noise : .5f;
        const auto one = [&](unsigned shift, float to) {
            const float was = static_cast<float>(pixel >> shift & 255);
            const float now = was + (to * 255 - was) * a;
            return static_cast<uint32_t>(std::clamp(now + rounding, 0.f, 255.f)) << shift;
        };
        pixel = one(0, c.r) | one(8, c.g) | one(16, c.b) | 0xff000000u;
    }
    void edge(Point p, Point q, int w, int h, size_t stride) {
        if (p.y == q.y)
            return;
        const float way = p.y < q.y ? 1.f : -1.f;
        if (p.y > q.y)
            std::swap(p, q);
        const float slope = (q.x - p.x) / (q.y - p.y);
        float x = p.x;
        if (p.y < 0)
            x -= p.y * slope;
        const int last = std::min(h, static_cast<int>(std::ceil(q.y)));
        for (int y = std::max(0, static_cast<int>(p.y)); y < last; ++y) {
            float* row = &cover_[static_cast<size_t>(y) * stride];
            const float dy = std::min(static_cast<float>(y + 1), q.y) - std::max(static_cast<float>(y), p.y);
            const float next = x + slope * dy, d = dy * way, wide = static_cast<float>(w);
            const float a = std::clamp(std::min(x, next), 0.f, wide), b = std::clamp(std::max(x, next), 0.f, wide);
            const float af = std::floor(a);
            const int ai = static_cast<int>(af), bi = static_cast<int>(std::ceil(b));
            if (bi <= ai + 1) {
                const float middle = .5f * (a + b) - af;
                row[ai] += d - d * middle;
                row[ai + 1] += d * middle;
            } else {
                const float s = 1 / (b - a), first = .5f * s * (1 - (a - af)) * (1 - (a - af));
                const float tail = b - static_cast<float>(bi) + 1, end = .5f * s * tail * tail;
                row[ai] += d * first;
                if (bi == ai + 2) {
                    row[ai + 1] += d * (1 - first - end);
                } else {
                    const float second = s * (1.5f - (a - af));
                    row[ai + 1] += d * (second - first);
                    for (int k = ai + 2; k < bi - 1; ++k)
                        row[k] += d * s;
                    row[bi - 1] += d * (1 - (second + static_cast<float>(bi - ai - 3) * s) - end);
                }
                row[bi] += d * end;
            }
            x = next;
        }
    }
};
enum Type { textType, strongType, labelType, bigType, types };
enum class Align { left, middle, right };
struct Face {
    stbtt_fontinfo info{};
    bool good{};
    float cap = 1; // its capitals' height, font units
    void open(PhonePainter::Bytes bytes) {
        if (bytes.size() < 12)
            return;
        const int at = stbtt_GetFontOffsetForIndex(bytes.data(), 0);
        good = at >= 0 && stbtt_InitFont(&info, bytes.data(), at) != 0;
        int x0{}, y0{}, x1{}, y1{};
        if (good && stbtt_GetCodepointBox(&info, 'H', &x0, &y0, &x1, &y1) && y1 > 0)
            cap = static_cast<float>(y1);
    }
};
} // namespace

struct PhonePainter::Tools {
    std::array<Face, types> faces;
    std::vector<Face> others;
    Canvas canvas;
    // What lies under a screen, kept so a change over it is quickly painted: the home screen's wallpaper, and
    // MUSIC's or GEAR's ground (`under` says whose: MUSIC's has the song's cover on it).
    std::vector<uint32_t> wallpaper, kept;
    std::string under;
    template <typename Draw> void below(const std::string& whose, Draw draw) {
        if (under != whose || kept.empty()) {
            draw();
            kept = canvas.pixels;
            under = whose;
        } else {
            canvas.pixels = kept;
        }
    }

    // ---- type
    struct Glyph {
        const Face* face;
        int index;
        float scale, wide;
    };
    // The letters of `s` as `type` has them at capital height 1 mm, and how wide each is.
    std::vector<Glyph> glyphs(const std::u32string& s, Type type) const {
        std::vector<Glyph> out;
        for (const char32_t letter : s) {
            const auto c = static_cast<int>(letter);
            const Face* face = &faces[type];
            int index = face->good ? stbtt_FindGlyphIndex(&face->info, c) : 0;
            for (const Face& other : others) {
                if (index)
                    break;
                if (other.good && (index = stbtt_FindGlyphIndex(&other.info, c)) != 0)
                    face = &other;
            }
            if (!index)
                continue;
            int advance{}, bearing{};
            stbtt_GetGlyphHMetrics(&face->info, index, &advance, &bearing);
            const float scale = 1 / face->cap;
            if (!out.empty() && out.back().face == face)
                out.back().wide +=
                    static_cast<float>(stbtt_GetGlyphKernAdvance(&face->info, out.back().index, index)) * scale;
            out.push_back({face, index, scale, static_cast<float>(advance) * scale});
        }
        return out;
    }
    static float wide(const std::vector<Glyph>& letters, float cap, float spacing) {
        float w = 0;
        for (const auto& g : letters)
            w += (g.wide + spacing) * cap;
        return letters.empty() ? 0 : w - spacing * cap;
    }
    float width(const char* s, Type type, float cap, float spacing) const {
        return wide(glyphs(letters(s), type), cap, spacing);
    }
    // Text on its baseline, `cap` its capitals' height (mm); wider than `most` it is set smaller, to three
    // quarters at the least, and then cut short with dots. The width it took.
    float text(const std::string& s, Type type, float x, float y, float cap, const Paint& paint,
               Align align = Align::left, float most = 1e9f, float spacing = 0) {
        const SeenLine seen = asSeen(s);
        auto letters = glyphs(seen.letters, type);
        float w = wide(letters, cap, spacing);
        if (w > most) {
            const float smaller = std::max(most / w, .75f);
            cap *= smaller;
            w = wide(letters, cap, spacing);
            if (w > most) {
                const auto dots = glyphs(U"...", type);
                const float room = most - wide(dots, cap, spacing);
                while (!letters.empty() && wide(letters, cap, spacing) > room)
                    letters.erase(seen.fromRight ? letters.begin() : letters.end() - 1);
                letters.insert(seen.fromRight ? letters.begin() : letters.end(), dots.begin(), dots.end());
                w = wide(letters, cap, spacing);
            }
        }
        x -= align == Align::middle ? w / 2 : align == Align::right ? w : 0;
        Path path;
        for (const auto& g : letters) {
            stbtt_vertex* shape{};
            const int n = stbtt_GetGlyphShape(&g.face->info, g.index, &shape);
            const float k = g.scale * cap;
            for (int i = 0; i < n; ++i) {
                const auto& v = shape[i];
                const float vx = x + static_cast<float>(v.x) * k, vy = y - static_cast<float>(v.y) * k;
                if (v.type == STBTT_vmove)
                    path.move(vx, vy);
                else if (v.type == STBTT_vline)
                    path.line(vx, vy);
                else
                    path.curve(x + static_cast<float>(v.cx) * k, y - static_cast<float>(v.cy) * k, vx, vy);
            }
            path.close();
            stbtt_FreeShape(&g.face->info, shape);
            x += (g.wide + spacing) * cap;
        }
        canvas.fill(path, paint);
        return w;
    }

    // ---- pieces
    void box(const PhoneArea& a, float r, const Paint& paint, float strength = 1) {
        Path p;
        p.rounded(a.x, a.y, a.w, a.h, r);
        canvas.fill(p, paint, strength);
    }
    void outline(const PhoneArea& a, float r, float w, const Paint& paint) {
        Path p;
        p.rounded(a.x - w, a.y - w, a.w + 2 * w, a.h + 2 * w, r + w);
        p.rounded(a.x, a.y, a.w, a.h, r, true);
        canvas.fill(p, paint);
    }
    // A card: dark glass, or red when it is picked, with a white ring round it.
    void card(const PhoneArea& a, float r, bool lit) {
        if (lit) {
            canvas.glow({a.x, a.y + .4f, a.w, a.h}, r, 5, with(redLift, .7f));
            box(a, r, Paint(redLift, redDeep, a.x, a.y, a.x + a.w * .35f, a.y + a.h));
            outline({a.x + .1f, a.y + .1f, a.w - .2f, a.h - .2f}, r, .75f, paper);
        } else {
            box(a, r, Paint(rgb(0x2a2342, .80f), rgb(0x141024, .86f), a.x, a.y, a.x, a.y + a.h));
            outline({a.x + .22f, a.y + .22f, a.w - .44f, a.h - .44f}, r - .2f, .22f, rgb(0xffffff, .13f));
        }
    }

    // ---- icons, white, `s` across, their middle at (x, y)
    void noteIcon(float x, float y, float s, const Paint& c) {
        Path p;
        p.oval(x - s * .27f, y + s * .30f, s * .165f, s * .135f);
        p.oval(x + s * .25f, y + s * .20f, s * .165f, s * .135f);
        p.bar({x - s * .145f, y + s * .30f}, {x - s * .145f, y - s * .34f}, s * .085f, s * .085f);
        p.bar({x + s * .375f, y + s * .20f}, {x + s * .375f, y - s * .44f}, s * .085f, s * .085f);
        p.polygon({{x - s * .1875f, y - s * .36f}, {x + s * .4175f, y - s * .47f}, {x + s * .4175f, y - s * .27f},
                   {x - s * .1875f, y - s * .16f}});
        canvas.fill(p, c);
    }
    // The game's menu: a map's sheet, folded, with a pin in it.
    void mapIcon(float x, float y, float s, const Paint& c, const Paint& behind) {
        Path sheet;
        const float l = x - s * .46f, t = y - s * .30f, w = s * .92f / 3, h = s * .64f, fold = s * .11f;
        for (int i = 0; i < 3; ++i) {
            const float a = l + w * static_cast<float>(i) + s * .018f, b = a + w - s * .036f;
            const float ya = i % 2 ? fold : 0, yb = i % 2 ? 0 : fold;
            sheet.polygon({{a, t + ya}, {b, t + yb}, {b, t + yb + h}, {a, t + ya + h}});
        }
        canvas.fill(sheet, c, .62f);
        const auto pin = [&](float grow) {
            Path p;
            const float px = x + s * .10f, py = y - s * .20f, r = s * .215f + grow;
            p.circle(px, py, r);
            const float foot = py + s * .46f + grow * 1.6f;
            p.polygon({{px - r * .93f, py + r * .36f}, {px + r * .93f, py + r * .36f}, {px, foot}});
            if (grow <= 0)
                p.circle(px, py, s * .085f, true);
            return p;
        };
        canvas.fill(pin(s * .06f), behind);
        canvas.fill(pin(0), c);
    }
    // GEAR: a web shooter's nozzle seen from the front, its threads out of it.
    void gearIcon(float x, float y, float s, const Paint& c) {
        Path p;
        constexpr int teeth = 8;
        for (int i = 0; i < teeth; ++i) {
            const float a = 2 * pi * static_cast<float>(i) / teeth, sx = std::sin(a), cy = std::cos(a);
            p.bar({x + sx * s * .27f, y - cy * s * .27f}, {x + sx * s * .47f, y - cy * s * .47f}, s * .21f, s * .15f);
        }
        p.circle(x, y, s * .355f);
        p.circle(x, y, s * .155f, true);
        // The teeth's feet lie under the hole too: their share is taken out again.
        canvas.fill(p, c);
    }
    void cameraIcon(float x, float y, float s, const Paint& c) {
        Path p;
        p.rounded(x - s * .47f, y - s * .24f, s * .94f, s * .62f, s * .13f);
        p.polygon({{x - s * .20f, y - s * .20f}, {x - s * .12f, y - s * .38f}, {x + s * .12f, y - s * .38f},
                   {x + s * .20f, y - s * .20f}});
        p.circle(x, y + s * .07f, s * .205f, true);
        canvas.fill(p, c);
        Path eye;
        eye.circle(x, y + s * .07f, s * .125f);
        eye.circle(x + s * .335f, y - s * .115f, s * .045f);
        canvas.fill(eye, c);
    }
    void playIcon(PhoneButton b, bool playing, float x, float y, float s, const Paint& c) {
        Path p;
        const auto triangle = [&](float ax, float bx, float half) {
            // Its corners round: a smaller one drawn with a pen.
            const float w = s * .10f, way = bx > ax ? 1.f : -1.f, foot = ax + way * w / 2, high = half - w * .7f;
            const Point a{foot, y - high}, m{bx - way * w * .8f, y}, d{foot, y + high};
            p.stroke({a, m, d, a}, w);
            if (way > 0)
                p.polygon({a, m, d});
            else
                p.polygon({d, m, a});
        };
        switch (b) {
        case PhoneButton::play:
            if (playing) {
                p.rounded(x - s * .34f, y - s * .42f, s * .24f, s * .84f, s * .07f);
                p.rounded(x + s * .10f, y - s * .42f, s * .24f, s * .84f, s * .07f);
            } else {
                triangle(x - s * .30f, x + s * .48f, s * .47f);
            }
            break;
        case PhoneButton::next:
            triangle(x - s * .44f, x + s * .04f, s * .36f);
            triangle(x - s * .04f, x + s * .44f, s * .36f);
            break;
        case PhoneButton::previous:
            triangle(x + s * .44f, x - s * .04f, s * .36f);
            triangle(x + s * .04f, x - s * .44f, s * .36f);
            break;
        default:
            break;
        }
        canvas.fill(p, c);
    }
    void speakerIcon(float x, float y, float s, bool sound, const Paint& c) {
        Path p;
        p.polygon({{x - s * .46f, y - s * .16f}, {x - s * .24f, y - s * .16f}, {x + s * .04f, y - s * .40f},
                   {x + s * .04f, y + s * .40f}, {x - s * .24f, y + s * .16f}, {x - s * .46f, y + s * .16f}});
        if (sound)
            for (const float r : {.24f, .42f})
                p.arc(x + s * .08f, y, s * r, .85f, s * .085f);
        canvas.fill(p, c);
    }

    // ---- what every screen has
    // The clock, the camera's eye, the signal and the battery along the top.
    void bar(const PhoneView& view, bool clock) {
        if (clock)
            text(view.clock, labelType, 6.5f, 7.4f, 2.7f, paper);
        Path eye;
        eye.circle(phone_layout::across / 2, 5.6f, 1.9f);
        canvas.fill(eye, rgb(0x000000));
        Path glint;
        glint.circle(phone_layout::across / 2 + .1f, 5.5f, .75f);
        canvas.fill(glint, rgb(0x1a2036));
        const float right = phone_layout::across - 6.5f;
        Path battery;
        battery.rounded(right - 6.4f, 4.5f, 5.6f, 3, .9f);
        battery.rounded(right - 6.05f, 4.85f, 4.9f, 2.3f, .6f, true);
        battery.rounded(right - 5.75f, 5.15f, 3.7f, 1.7f, .35f);
        battery.rounded(right - .55f, 5.35f, .5f, 1.3f, .2f);
        canvas.fill(battery, paper);
        Path signal;
        for (int i = 0; i < 4; ++i)
            signal.rounded(right - 12.3f + 1.15f * static_cast<float>(i), 7.5f - .75f * static_cast<float>(i + 1), .8f,
                           .75f * static_cast<float>(i + 1), .2f);
        canvas.fill(signal, paper);
    }
    // An app's name with the way back, and a word at the right.
    void title(const char* name, const std::string& note) {
        Path chevron;
        chevron.stroke({{8.6f, 13.6f}, {6.4f, 16}, {8.6f, 18.4f}}, .85f);
        canvas.fill(chevron, paper);
        text(name, bigType, 11.6f, 18.1f, 4.5f, paper);
        if (!note.empty())
            text(note, labelType, phone_layout::across - 6.5f, 17.7f, 2.7f, quiet, Align::right, 34, .06f);
    }
    // The controllers' buttons and what each does here, along the bottom.
    void hints(std::initializer_list<std::pair<const char*, const char*>> all) {
        constexpr float cap = 2.35f, r = 2.35f, y = 146.6f, apart = 5.5f;
        float w = -apart;
        for (const auto& [button, does] : all)
            w += (std::strlen(button) == 1 ? 2 * r + 1.5f : width(button, labelType, cap, .06f) + 1.6f) +
                 width(does, labelType, cap, .06f) + apart;
        float x = (phone_layout::across - w) / 2;
        for (const auto& [button, does] : all) {
            if (std::strlen(button) == 1) {
                Path ring;
                ring.circle(x + r, y, r);
                canvas.fill(ring, rgb(0xffffff, .16f));
                text(button, labelType, x + r, y + cap / 2, cap, paper, Align::middle);
                x += 2 * r + 1.5f;
            } else {
                x += text(button, labelType, x, y + cap / 2, cap, paper, Align::left, 1e9f, .06f) + 1.6f;
            }
            x += text(does, labelType, x, y + cap / 2, cap, quiet, Align::left, 1e9f, .06f) + apart;
        }
        Path home;
        home.rounded(phone_layout::across / 2 - 12, 154.2f, 24, 1.05f, .5f);
        canvas.fill(home, rgb(0xffffff, .55f));
    }

    // ---- pictures
    // The city at dusk: the sky, a web in its corner, two rows of buildings with their windows lit.
    void city() {
        const float w = phone_layout::across, h = phone_layout::down;
        Path all;
        all.rect(0, 0, w, h);
        canvas.fill(all, Paint(rgb(0x070611), rgb(0x1b1040), 0, 0, 0, h * .42f));
        Path low;
        low.rect(0, h * .42f, w, h * .58f);
        canvas.fill(low, Paint(rgb(0x1b1040), rgb(0x8c1638), 0, h * .42f, 0, h * .70f));
        Path glowing;
        glowing.rect(0, h * .70f, w, h * .30f);
        canvas.fill(glowing, Paint(rgb(0x8c1638), rgb(0xff7a4d), 0, h * .70f, 0, h * .90f));
        Path sun;
        sun.rect(0, h * .45f, w, h * .55f);
        canvas.fill(sun, Paint(rgb(0xffb35a, .55f), rgb(0xff5a3a, 0), w * .68f, h * .86f, w * .68f, h * .55f, true));
        // The web, from the top right corner.
        web(w + 2, -3, 78, 9, 1.62f, 3.06f, .22f, rgb(0xffffff, .10f));
        uint32_t seed = 20180907;
        const auto chance = [&] {
            seed = seed * 1664525u + 1013904223u;
            return static_cast<float>(seed >> 12 & 0xfff) / 4096.f;
        };
        for (int row = 0; row < 2; ++row) {
            const Color stone = row ? rgb(0x0a0813) : rgb(0x3a0f2f);
            Path houses, windows;
            for (float x = -2; x < w + 2;) {
                const float wide = (row ? 7.f : 5.f) + chance() * 6;
                const float tall = (row ? 16.f : 30.f) + chance() * (row ? 17.f : 24.f);
                const float top = h - tall;
                houses.rect(x, top, wide, tall + 1);
                const float kind = chance();
                if (kind < .22f) { // set back, with a mast
                    houses.rect(x + wide * .2f, top - 3.5f, wide * .6f, 3.6f);
                    houses.rect(x + wide * .36f, top - 6, wide * .28f, 2.6f);
                    houses.bar({x + wide / 2, top - 5}, {x + wide / 2, top - 14}, .5f, .12f);
                } else if (kind < .42f) { // a water tank on its legs
                    const float tx = x + wide * .62f;
                    houses.rect(tx - 1.2f, top - 3.6f, 2.4f, 2.3f);
                    houses.polygon({{tx - 1.4f, top - 3.6f}, {tx, top - 4.7f}, {tx + 1.4f, top - 3.6f}});
                    houses.rect(tx - 1.05f, top - 1.4f, .28f, 1.5f);
                    houses.rect(tx + .77f, top - 1.4f, .28f, 1.5f);
                } else if (kind < .55f) { // a slanted roof
                    houses.polygon({{x, top + .1f}, {x + wide, top - 3}, {x + wide, top + .1f}});
                }
                if (row)
                    for (float wy = top + 1.6f; wy < h - 1; wy += 2.3f)
                        for (float wx = x + .9f; wx + .8f < x + wide - .5f; wx += 1.6f)
                            if (chance() < .24f)
                                windows.rect(wx, wy, .8f, 1.15f);
                x += wide + (chance() < .3f ? chance() * 1.5f : 0);
            }
            canvas.fill(houses, stone);
            canvas.fill(windows, rgb(0xffc56b, .8f));
        }
        // The street in the dark, for the hints over it.
        Path street;
        street.rect(0, h * .82f, w, h * .18f);
        canvas.fill(street, Paint(rgb(0x0a0813, 0), rgb(0x0a0813, .93f), 0, h * .82f, 0, h * .905f));
        wallpaper = canvas.pixels;
    }
    // Threads of a web round (x, y) out to `r`, between two angles (from the right, clockwise).
    void web(float x, float y, float r, int spokes, float from, float to, float w, Color c) {
        Path p;
        const auto at = [&](float a, float d) { return Point{x + d * std::cos(a), y + d * std::sin(a)}; };
        const float step = (to - from) / static_cast<float>(spokes - 1);
        for (int i = 0; i < spokes; ++i)
            p.bar(at(from + step * static_cast<float>(i), 0), at(from + step * static_cast<float>(i), r), w, w);
        for (int k = 1; k <= 7; ++k) {
            const float d = r * std::pow(static_cast<float>(k) / 7.6f, 1.25f);
            for (int i = 0; i + 1 < spokes; ++i) {
                const float a = from + step * static_cast<float>(i);
                Point last = at(a, d);
                for (int s = 1; s <= 6; ++s) {
                    const float t = static_cast<float>(s) / 6, sag = 1 - .16f * 4 * t * (1 - t);
                    const Point next = at(a + step * t, d * sag);
                    p.bar(last, next, w * .8f, w * .8f);
                    last = next;
                }
            }
        }
        canvas.fill(p, c);
    }
    // A song's cover: colours of its own, by its name, a web and the spider.
    static uint32_t hash(const char* s) {
        uint32_t h = 2166136261u;
        for (; *s; ++s)
            h = (h ^ static_cast<unsigned char>(*s)) * 16777619u;
        return h ^ h >> 15;
    }
    static Color hue(float t, float light, float strong) {
        const auto part = [&](float o) {
            const float k = std::abs(std::fmod(t + o, 1.f) * 6 - 3) - 1;
            return light * (1 - strong + strong * std::clamp(k, 0.f, 1.f));
        };
        return {part(0), part(2 / 3.f), part(1 / 3.f), 1};
    }
    void cover(const PhoneArea& a, float r, const char* name) {
        const uint32_t h = hash(name);
        const float t = static_cast<float>(h & 0xffff) / 65536.f;
        // Clipped to its square by drawing its web short of the edge.
        box(a, r, Paint(hue(t, 1, .72f), hue(t + .16f, .42f, .85f), a.x, a.y, a.x + a.w, a.y + a.h));
        const float x = a.x + a.w / 2, y = a.y + a.h / 2;
        web(x, y, a.w * .485f, 17, 0, 2 * pi, a.w * .008f, rgb(0xffffff, .38f));
        Path spider;
        spider.spider(x, y, a.w * .56f);
        canvas.fill(spider, rgb(0x0b0a14, .92f));
    }

    // ---- the screens
    static bool sings(const PhoneView& view) {
        return view.tracks > 0;
    }
    // The song's name, or where it has none in letters there are here, which one it is.
    std::string songTitle(const PhoneView& view) const {
        if (!glyphs(letters(view.title), strongType).empty())
            return view.title;
        return view.pcMedia ? std::string("Playing in ") + view.source : "Track " + std::to_string(view.track + 1);
    }
    static const char* state(const PhoneView& view) {
        return view.failed ? "CAN'T PLAY THIS ONE" : view.playing ? "NOW PLAYING" : "PAUSED";
    }
    void home(const PhoneView& view) {
        if (wallpaper.empty())
            city();
        canvas.pixels = wallpaper;
        bar(view, false);
        const float middle = phone_layout::across / 2;
        text(view.clock, bigType, middle, 34.5f, 15.5f, paper, Align::middle, 66);
        text(view.date, labelType, middle, 42.6f, 3.1f, paper, Align::middle, 60, .12f);
        const char* const names[phoneApps] = {"MUSIC", "MENU", "GEAR", "CAMERA"};
        char songs[32];
        std::snprintf(songs, sizeof songs, view.tracks == 1 ? "%d song" : "%d songs", view.tracks);
        const std::string notes[phoneApps] = {view.pcMedia ? "What the PC plays" : songs, "Map, suits, skills",
                                              "Your gadgets", "Take a photo"};
        // The one picked last, so its glow lies over the others.
        for (int turn = 0; turn < 2; ++turn)
            for (int i = 0; i < phoneApps; ++i) {
                if ((view.app == i) != (turn == 1))
                    continue;
                PhoneArea a = phone_layout::app(i);
                const bool lit = turn == 1;
                if (lit)
                    a = {a.x - .7f, a.y - .7f, a.w + 1.4f, a.h + 1.4f};
                card(a, 6.4f, lit);
                const float ix = a.x + 9.6f, iy = a.y + 9.1f;
                const Paint white = paper, back = lit ? mix(redLift, redDeep, .3f) : rgb(0x221b38);
                if (i == 0)
                    noteIcon(ix, iy, 11.5f, white);
                else if (i == phoneMenuApp)
                    mapIcon(ix, iy, 12, white, back);
                else if (i == phoneCameraApp)
                    cameraIcon(ix, iy, 12, white);
                else
                    gearIcon(ix, iy, 11.5f, white);
                text(names[i], labelType, a.x + 4, a.y + a.h - 8.1f, 4, paper, Align::left, a.w - 7, .03f);
                text(notes[i], strongType, a.x + 4, a.y + a.h - 3.2f, 2.4f, lit ? paper : quiet, Align::left,
                     a.w - 6.5f);
            }
        if (sings(view)) {
            const PhoneArea a = phone_layout::song();
            card(a, 5.2f, false);
            cover({a.x + 2.4f, a.y + 2.4f, a.h - 4.8f, a.h - 4.8f}, 2.8f, view.title);
            text(songTitle(view), strongType, a.x + 18.4f, a.y + 8.3f, 3, paper, Align::left, a.w - 31);
            text(view.artist[0] ? view.artist : state(view), textType, a.x + 18.4f, a.y + 13.5f, 2.4f, quiet,
                 Align::left, a.w - 31);
            // Playing: a little row of bars; paused: the sign for it.
            const float x = a.x + a.w - 7.4f, y = a.y + a.h / 2;
            Path p;
            if (view.playing) {
                const float tall[] = {2.6f, 4.6f, 3.4f, 5.2f};
                for (int i = 0; i < 4; ++i)
                    p.rounded(x - 2.7f + 1.5f * static_cast<float>(i), y + 2.6f - tall[i], .95f, tall[i], .4f);
            } else {
                p.rounded(x - 1.9f, y - 2.3f, 1.25f, 4.6f, .4f);
                p.rounded(x + .6f, y - 2.3f, 1.25f, 4.6f, .4f);
            }
            canvas.fill(p, view.playing ? redLift : quiet);
        }
        hints({{"A", "OPEN"}, {"B", "PUT AWAY"}});
    }
    // An app's own ground: ink, with a breath of a colour from the top.
    void ground(Color c) {
        const float w = phone_layout::across, h = phone_layout::down;
        Path all;
        all.rect(0, 0, w, h);
        canvas.fill(all, Paint(mix(ink, c, .42f), ink, 0, 0, 0, h * .62f));
        web(w + 2, -3, 78, 9, 1.62f, 3.06f, .22f, rgb(0xffffff, .05f));
    }
    static std::string minutes(float seconds) {
        char s[16];
        const int all = std::max(0, static_cast<int>(seconds));
        std::snprintf(s, sizeof s, "%d:%02d", all / 60, all % 60);
        return s;
    }
    void music(const PhoneView& view) {
        const float w = phone_layout::across, middle = w / 2;
        const PhoneArea art{middle - 23, 23.5f, 46, 46};
        below(sings(view) ? std::string("MUSIC ") + view.title : "MUSIC", [&] {
            const float t = static_cast<float>(hash(view.title) & 0xffff) / 65536.f;
            ground(sings(view) ? hue(t, .8f, .75f) : red);
            canvas.glow({art.x, art.y + 1.5f, art.w, art.h}, 4.2f, 6, rgb(0x000000, .75f));
            if (sings(view)) {
                cover(art, 4.2f, view.title);
            } else {
                box(art, 4.2f, Paint(rgb(0x241d3c), rgb(0x141024), art.x, art.y, art.x, art.y + art.h));
                noteIcon(middle, art.y + art.h / 2, 21, rgb(0xffffff, .22f));
            }
        });
        bar(view, true);
        char count[24];
        std::snprintf(count, sizeof count, "%d / %d", view.track + 1, view.tracks);
        title("MUSIC", view.pcMedia ? std::string(view.source) : sings(view) ? count : "");
        const bool any = sings(view);
        text(any ? songTitle(view) : view.pcMedia ? "Nothing playing" : "No songs yet", strongType, middle, 78.4f, 4.3f,
             paper, Align::middle, 63);
        text(any               ? view.failed || !view.artist[0] ? state(view) : view.artist
             : view.pcMedia ? "Start music on the PC"
                            : "Put songs in Spidy's Music folder",
             textType, middle, 84.6f, 2.8f, any && view.failed ? redLift : quiet, Align::middle, 62);
        if (sings(view) && view.length > 0) {
            // By whole seconds, as same() has it.
            const float x = 9, y = 89.2f, all = w - 18,
                        part = std::clamp(std::floor(view.position) / view.length, 0.f, 1.f);
            box({x, y, all, 1.2f}, .6f, rgb(0xffffff, .2f));
            box({x, y, std::max(all * part, 1.2f), 1.2f}, .6f, paper);
            Path knob;
            knob.circle(x + all * part, y + .6f, 1.3f);
            canvas.fill(knob, paper);
            text(minutes(view.position), textType, x, 94.9f, 2.4f, quiet);
            text(minutes(view.length), textType, x + all, 94.9f, 2.4f, quiet, Align::right);
        }
        for (const auto b : {PhoneButton::previous, PhoneButton::play, PhoneButton::next}) {
            const PhoneArea a = phone_layout::music(b);
            const float x = a.x + a.w / 2, y = a.y + a.h / 2, r = a.w / 2;
            const bool lit = view.lit == b;
            Path disc;
            disc.circle(x, y, r);
            if (lit) {
                canvas.glow(a, r, 5, with(redLift, .7f));
                canvas.fill(disc, Paint(redLift, redDeep, x, y - r, x, y + r));
                Path ring;
                ring.circle(x, y, r + .8f);
                ring.circle(x, y, r, true);
                canvas.fill(ring, paper);
            } else {
                canvas.fill(disc, rgb(0xffffff, .13f));
            }
            playIcon(b, view.playing, x, y, r * (b == PhoneButton::play ? .92f : .98f), paper);
        }
        if (sings(view) && !view.noVolume) {
            const PhoneArea a = phone_layout::volume();
            const float part = static_cast<float>(std::clamp(view.volume, 0, 100)) / 100, y = a.y + a.h / 2;
            speakerIcon(10, y, 4.6f, view.volume > 0, quiet);
            box({a.x, y - .8f, a.w, 1.6f}, .8f, rgb(0xffffff, .2f));
            if (part > 0)
                box({a.x, y - .8f, std::max(a.w * part, 1.6f), 1.6f}, .8f, Paint(redLift, red, a.x, y, a.x + a.w, y));
            Path knob;
            knob.circle(a.x + a.w * part, y, 1.7f);
            canvas.fill(knob, paper);
            text(std::to_string(std::clamp(view.volume, 0, 100)) + "%", labelType, w - 7, y + 1.25f, 2.5f, paper,
                 Align::right);
        }
        const PhoneArea a = phone_layout::music(PhoneButton::autoplay);
        const bool lit = view.lit == PhoneButton::autoplay;
        card(a, 4.6f, lit);
        const float y = a.y + a.h / 2;
        if (view.pcMedia) {
            text("PLAYED BY THE PC", labelType, a.x + 4, y + 1.4f, 2.8f, paper, Align::left, 40, .05f);
            text(view.source, labelType, a.x + a.w - 4, y + 1.4f, 2.8f, lit ? paper : quiet, Align::right, 20, .05f);
        } else {
            text("AUTOPLAY", labelType, a.x + 4, y + 1.4f, 2.8f, paper, Align::left, 40, .05f);
            // A switch, over to the right when it is on.
            const PhoneArea s{a.x + a.w - 14, y - 2.9f, 10.4f, 5.8f};
            box(s, 2.9f, view.autoplay ? (lit ? paper : red) : rgb(0xffffff, .22f));
            Path knob;
            knob.circle(view.autoplay ? s.x + s.w - 2.9f : s.x + 2.9f, y, 2.2f);
            canvas.fill(knob, view.autoplay && lit ? red : paper);
        }
        hints({{"A", "PRESS"}, {"B", "BACK"}, {"TRIGGERS", "VOLUME"}});
    }
    // The gadgets' signs.
    void gadgetIcon(Gadget g, float x, float y, float s, const Paint& c) {
        Path p;
        switch (g) {
        case Gadget::impactWeb: // a web, flat on what it hit
            for (int i = 0; i < 8; ++i) {
                const float a = pi / 4 * static_cast<float>(i) + pi / 8;
                const auto at = [&](float r, float turn) {
                    return Point{x + s * r * std::cos(a + turn), y + s * r * std::sin(a + turn)};
                };
                p.bar(at(0, 0), at(i % 2 ? .50f : .42f, 0), s * .11f, s * .05f);
                p.bar(at(.33f, 0), at(.25f, pi / 8), s * .06f, s * .06f);
                p.bar(at(.25f, pi / 8), at(.33f, pi / 4), s * .06f, s * .06f);
            }
            p.circle(x, y, s * .15f);
            break;
        case Gadget::webBomb: { // a bomb, its fuse lit, with a web on it
            const float bx = x - s * .07f, by = y + s * .11f, r = s * .34f;
            p.circle(bx, by, r);
            p.bar({bx + s * .20f, by - s * .20f}, {bx + s * .31f, by - s * .31f}, s * .20f, s * .20f);
            p.stroke({{bx + s * .30f, by - s * .30f}, {bx + s * .37f, by - s * .43f}, {bx + s * .47f, by - s * .47f}},
                     s * .06f);
            canvas.fill(p, c);
            Path threads;
            for (int i = 0; i < 6; ++i) {
                const float a = pi / 3 * static_cast<float>(i) + .2f;
                const auto at = [&](float d, float turn) {
                    return Point{bx + d * std::cos(a + turn), by + d * std::sin(a + turn)};
                };
                threads.bar(at(0, 0), at(r * .96f, 0), s * .035f, s * .035f);
                for (const float d : {.40f, .72f}) {
                    threads.bar(at(r * d, 0), at(r * d * .82f, pi / 6), s * .035f, s * .035f);
                    threads.bar(at(r * d * .82f, pi / 6), at(r * d, pi / 3), s * .035f, s * .035f);
                }
            }
            canvas.fill(threads, rgb(0x1a1330, .75f));
            return;
        }
        case Gadget::electricWeb: // a bolt
            p.polygon({{x + s * .10f, y - s * .48f}, {x - s * .28f, y + s * .08f}, {x - s * .03f, y + s * .08f},
                       {x - s * .10f, y + s * .48f}, {x + s * .28f, y - s * .10f}, {x + s * .03f, y - s * .10f}});
            break;
        case Gadget::tripMine: // its eye, and the line out of it
            p.circle(x - s * .20f, y, s * .24f);
            p.circle(x - s * .20f, y, s * .11f, true);
            p.bar({x + s * .10f, y}, {x + s * .48f, y}, s * .08f, s * .08f);
            p.bar({x + s * .10f, y - s * .17f}, {x + s * .40f, y - s * .30f}, s * .06f, s * .06f);
            p.bar({x + s * .10f, y + s * .17f}, {x + s * .40f, y + s * .30f}, s * .06f, s * .06f);
            break;
        case Gadget::concussionBlast: // waves
            p.circle(x - s * .34f, y, s * .12f);
            for (const float r : {.30f, .52f, .74f})
                p.arc(x - s * .34f, y, s * r, .7f, s * .09f);
            break;
        case Gadget::spiderDrone:
            p.spider(x, y, s);
            break;
        case Gadget::suspensionMatrix: // up they go
            for (const float at : {-.26f, .06f, .38f})
                p.stroke({{x - s * .28f, y + s * at}, {x, y + s * (at - .22f)}, {x + s * .28f, y + s * at}}, s * .11f);
            break;
        default: // the web shooter: a line and the web at its end
            p.stroke({{x - s * .44f, y + s * .44f}, {x - s * .02f, y + s * .02f}}, s * .10f);
            for (int i = 0; i < 5; ++i) {
                constexpr float apart = .42f;
                const float a = -pi / 4 + apart * static_cast<float>(i - 2);
                const auto at = [&](float r, float turn) {
                    return Point{x + s * r * std::cos(a + turn), y + s * r * std::sin(a + turn)};
                };
                p.bar({x - s * .02f, y + s * .02f}, at(.50f, 0), s * .07f, s * .07f);
                if (i < 4)
                    for (const float r : {.24f, .42f})
                        p.bar(at(r, 0), at(r, apart), s * .055f, s * .055f);
            }
            break;
        }
        canvas.fill(p, c);
    }
    void gear(const PhoneView& view) {
        below("GEAR", [&] { ground(red); });
        bar(view, true);
        char count[24];
        std::snprintf(count, sizeof count, view.gearCount == 1 ? "%d GADGET" : "%d GADGETS", view.gearCount);
        title("GEAR", view.gearCount > 0 ? count : "");
        const float w = phone_layout::across;
        if (view.gearCount <= 0) {
            gadgetIcon(Gadget::webShooter, w / 2, 62, 26, rgb(0xffffff, .22f));
            text("No gadgets yet", strongType, w / 2, 90, 4.3f, paper, Align::middle, 63);
            text("New ones show up here", textType, w / 2, 96.4f, 2.8f, quiet, Align::middle, 60);
        }
        for (int r = 0; r < PhoneUi::gearShown; ++r) {
            const int i = view.gearTop + r;
            if (i < 0 || i >= view.gearCount || i >= gadgetPlaces)
                break;
            const auto& g = view.gear[i];
            const PhoneArea a = phone_layout::gear(r);
            card(a, 4.8f, false);
            const float y = a.y + a.h / 2;
            const PhoneArea tile{a.x + 2.3f, a.y + 2.3f, a.h - 4.6f, a.h - 4.6f};
            if (g.equipped)
                box(tile, 3.4f, Paint(redLift, redDeep, tile.x, tile.y, tile.x, tile.y + tile.h));
            else
                box(tile, 3.4f, rgb(0xffffff, .10f));
            gadgetIcon(g.gadget, tile.x + tile.w / 2, tile.y + tile.h / 2, 9.2f, paper);
            const float x = tile.x + tile.w + 3.2f;
            const bool charges = g.most > 0;
            text(g.name, labelType, x, charges || g.equipped ? y - .6f : y + 1.6f, 3.2f, paper, Align::left,
                 a.x + a.w - x - (charges ? 11.5f : 3.5f), .03f);
            if (charges) {
                // Its charges: a dash for each, those left lit.
                const int dashes = std::min(g.most, 10);
                const auto most = static_cast<float>(dashes);
                const float each = std::min((26 - (most - 1) * .8f) / most, 5.f);
                for (int k = 0; k < dashes; ++k)
                    box({x + static_cast<float>(k) * (each + .8f), y + 3, each, 1.7f}, .7f,
                        k < g.ammo ? (g.equipped ? redLift : paper) : rgb(0xffffff, .2f));
                char left[16];
                std::snprintf(left, sizeof left, "%d", g.ammo);
                text(left, bigType, a.x + a.w - 4.2f, y + 2.4f, 4.8f, g.ammo > 0 ? paper : redLift, Align::right);
            } else if (g.equipped) {
                text("IN YOUR HANDS", labelType, x, y + 4.4f, 2.1f, redLift, Align::left, 30, .06f);
            }
        }
        if (view.gearCount > PhoneUi::gearShown) {
            // Where in the list it is.
            const PhoneArea first = phone_layout::gear(0), last = phone_layout::gear(PhoneUi::gearShown - 1);
            const float tall = last.y + last.h - first.y, each = tall / static_cast<float>(view.gearCount);
            box({w - 3, first.y, 1, tall}, .5f, rgb(0xffffff, .14f));
            box({w - 3, first.y + each * static_cast<float>(view.gearTop), 1, each * PhoneUi::gearShown}, .5f, redLift);
            hints({{"STICK", "SCROLL"}, {"B", "BACK"}});
        } else {
            hints({{"B", "BACK"}});
        }
    }
};

PhonePainter::PhonePainter(Fonts fonts) : tools_(std::make_unique<Tools>()) {
    const Bytes all[types] = {fonts.text, fonts.strong, fonts.label, fonts.big};
    for (int i = 0; i < types; ++i)
        tools_->faces[static_cast<size_t>(i)].open(all[i]);
    for (const Bytes& b : fonts.others)
        tools_->others.emplace_back().open(b);
}
PhonePainter::~PhonePainter() = default;
bool PhonePainter::ready() const {
    return std::all_of(tools_->faces.begin(), tools_->faces.end(), [](const Face& f) { return f.good; });
}
const std::vector<uint32_t>& PhonePainter::paint(const PhoneView& view) {
    switch (view.screen) {
    case PhoneScreen::home:
        tools_->home(view);
        break;
    case PhoneScreen::music:
        tools_->music(view);
        break;
    case PhoneScreen::gear:
        tools_->gear(view);
        break;
    }
    return tools_->canvas.pixels;
}
bool PhonePainter::same(const PhoneView& a, const PhoneView& b) {
    const auto word = [](const char* x, const char* y) { return std::strcmp(x, y) == 0; };
    if (a.screen != b.screen || !word(a.clock, b.clock) || a.pcMedia != b.pcMedia)
        return false;
    const bool song = a.playing == b.playing && a.failed == b.failed && a.tracks == b.tracks && a.track == b.track &&
                      word(a.title, b.title) && word(a.artist, b.artist);
    switch (a.screen) {
    case PhoneScreen::home:
        return song && a.app == b.app && word(a.date, b.date);
    case PhoneScreen::music:
        return song && a.lit == b.lit && a.volume == b.volume && a.noVolume == b.noVolume &&
               a.autoplay == b.autoplay && word(a.source, b.source) &&
               static_cast<int>(a.position) == static_cast<int>(b.position) &&
               static_cast<int>(a.length) == static_cast<int>(b.length);
    case PhoneScreen::gear:
        if (a.gearCount != b.gearCount || a.gearTop != b.gearTop)
            return false;
        for (int i = 0; i < std::min(a.gearCount, gadgetPlaces); ++i) {
            const auto &x = a.gear[i], &y = b.gear[i];
            if (x.gadget != y.gadget || x.ammo != y.ammo || x.most != y.most || x.equipped != y.equipped ||
                !word(x.name, y.name))
                return false;
        }
        return true;
    }
    return false;
}
} // namespace spidy
