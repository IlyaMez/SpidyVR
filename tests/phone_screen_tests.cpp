// The phone's screen (phone_screen.hpp), by the pixels of its pictures: each screen shows what it has, a picture is
// painted anew when it would be another and only then, names too long for their places stay in them, and a song in
// another alphabet has its letters.
#include "spidy/phone_screen.hpp"
#include "spidy/song_name.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <vector>
using namespace spidy;
namespace {
using Pixels = std::vector<uint32_t>;
int failures{};
void check(bool right, const std::string& what) {
    if (right)
        return;
    ++failures;
    std::fprintf(stderr, "FAIL %s\n", what.c_str());
}
std::vector<unsigned char> file(const std::string& name) {
    std::ifstream in(name, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
// Where two pictures differ, in millimetres from the top left; w 0: nowhere.
PhoneArea differs(const Pixels& a, const Pixels& b) {
    constexpr int w = PhonePainter::width, h = PhonePainter::height;
    int left = w, right = -1, top = h, bottom = -1;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (a[static_cast<size_t>(y) * w + x] != b[static_cast<size_t>(y) * w + x]) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = y;
            }
    if (right < 0)
        return {};
    constexpr float mm = phone_layout::across / w;
    return {static_cast<float>(left) * mm, static_cast<float>(top) * mm, static_cast<float>(right - left + 1) * mm,
            static_cast<float>(bottom - top + 1) * mm};
}
bool within(const PhoneArea& a, const PhoneArea& place) {
    constexpr float edge = .15f; // of a pixel, and of a letter's own
    return a.w > 0 && a.x >= place.x - edge && a.y >= place.y - edge && a.x + a.w <= place.x + place.w + edge &&
           a.y + a.h <= place.y + place.h + edge;
}
std::string said(const PhoneArea& a) {
    char text[80];
    std::snprintf(text, sizeof text, " (%.1f to %.1f mm across, %.1f to %.1f mm down)", a.x, a.x + a.w, a.y, a.y + a.h);
    return text;
}
PhoneView sample() {
    PhoneView v;
    v.open = true;
    v.age = 1;
    v.tracks = 42;
    v.track = 2;
    v.playing = true;
    v.volume = 70;
    v.position = 83;
    v.length = 214;
    fill(v.title, "Rooftops");
    fill(v.artist, "The Night Shift");
    fill(v.clock, "9:41");
    fill(v.date, "FRIDAY, SEPTEMBER 7");
    fill(v.source, "SPOTIFY");
    v.gearCount = 8;
    for (int i = 0; i < 8; ++i) {
        auto& row = v.gear[i];
        row.gadget = static_cast<Gadget>(static_cast<int>(Gadget::webShooter) + i);
        fill(row.name, gadgetName(row.gadget));
        row.most = i ? 4 + i % 3 : 0;
        row.ammo = i ? 2 + i % 2 : 0;
        row.equipped = i == 2;
    }
    return v;
}
constexpr PhoneScreen screens[] = {PhoneScreen::home, PhoneScreen::music, PhoneScreen::gear};
constexpr const char* named[] = {"the home screen", "MUSIC", "GEAR"};
enum On : unsigned { home = 1, music = 2, gear = 4, all = 7 };

// What changes on the phone, on which screens it is to be seen, and on which it is no reason to paint again.
struct Change {
    const char* what;
    std::function<void(PhoneView&)> make;
    unsigned seen, idle{};
};
const Change changes[] = {
    {"the time", [](PhoneView& v) { fill(v.clock, "10:05"); }, all},
    {"the day", [](PhoneView& v) { fill(v.date, "SUNDAY, MAY 1"); }, home, music | gear},
    {"MENU picked", [](PhoneView& v) { v.app = 1; }, home, music | gear},
    {"GEAR picked", [](PhoneView& v) { v.app = 2; }, home, music | gear},
    {"CAMERA picked", [](PhoneView& v) { v.app = 3; }, home, music | gear},
    {"another song", [](PhoneView& v) { fill(v.title, "Bridges"); }, home | music, gear},
    {"another artist", [](PhoneView& v) { fill(v.artist, "The Day Shift"); }, home | music, gear},
    {"no artist", [](PhoneView& v) { fill(v.artist, ""); }, home | music, gear},
    {"paused", [](PhoneView& v) { v.playing = false; }, home | music, gear},
    {"a song that can't be played", [](PhoneView& v) { v.failed = true; }, music, gear},
    {"no songs", [](PhoneView& v) { v.tracks = 0; }, home | music, gear},
    {"another track", [](PhoneView& v) { v.track = 7; }, music, gear},
    {"a second later", [](PhoneView& v) { v.position += 1; }, music, home | gear},
    {"a tenth of a second later", [](PhoneView& v) { v.position += .1f; }, 0, all},
    {"a longer song", [](PhoneView& v) { v.length = 300; }, music, home | gear},
    {"a song of no known length", [](PhoneView& v) { v.length = 0; }, music, home | gear},
    {"the volume", [](PhoneView& v) { v.volume = 40; }, music, home | gear},
    {"no volume", [](PhoneView& v) { v.noVolume = true; }, music, home | gear},
    {"PREVIOUS picked", [](PhoneView& v) { v.lit = PhoneButton::previous; }, music, home | gear},
    {"NEXT picked", [](PhoneView& v) { v.lit = PhoneButton::next; }, music, home | gear},
    {"AUTOPLAY picked", [](PhoneView& v) { v.lit = PhoneButton::autoplay; }, music, home | gear},
    {"autoplay off", [](PhoneView& v) { v.autoplay = false; }, music, home | gear},
    {"PC MEDIA", [](PhoneView& v) { v.pcMedia = true; }, home | music},
    {"a charge spent", [](PhoneView& v) { --v.gear[1].ammo; }, gear, home | music},
    {"another gadget in hand", [](PhoneView& v) { std::swap(v.gear[2].equipped, v.gear[3].equipped); }, gear,
     home | music},
    {"the list scrolled", [](PhoneView& v) { v.gearTop = 1; }, gear, home | music},
    {"fewer gadgets", [](PhoneView& v) { v.gearCount = 3; }, gear, home | music},
    {"no gadgets", [](PhoneView& v) { v.gearCount = 0; }, gear, home | music},
};
} // namespace

int main(int argc, char** argv) {
    const std::string folder = argc > 1 ? argv[1] : SPIDY_FONTS;
    std::vector<std::vector<unsigned char>> files;
    for (const char* name :
         {"Barlow-Medium", "Barlow-SemiBold", "BarlowCondensed-Bold", "BarlowCondensed-BlackItalic"})
        files.push_back(file(folder + "/" + name + ".ttf"));
    const PhonePainter::Fonts fonts{files[0], files[1], files[2], files[3], {}};
    check(!PhonePainter({}).ready(), "a painter without fonts is not ready");
    PhonePainter painter(fonts);
    if (!painter.ready()) {
        std::fprintf(stderr, "FAIL no fonts in %s\n", folder.c_str());
        return 1;
    }
    const auto clock = [] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    };
    int pictures{};
    double longest{};
    const auto paint = [&](const PhoneView& v) {
        const double from = clock();
        const Pixels& pixels = painter.paint(v);
        if (++pictures > 1) // the first makes the wallpaper
            longest = std::max(longest, clock() - from);
        return pixels;
    };

    for (int s = 0; s < 3; ++s) {
        PhoneView base = sample();
        base.screen = screens[s];
        const Pixels first = paint(base);
        check(first.size() == static_cast<size_t>(PhonePainter::width) * PhonePainter::height,
              std::string(named[s]) + ": not of its size");
        check(std::all_of(first.begin(), first.end(), [](uint32_t p) { return p >> 24 == 255; }),
              std::string(named[s]) + ": see-through somewhere");
        for (const auto& c : changes) {
            PhoneView other = base;
            c.make(other);
            const bool seen = (c.seen >> s & 1) != 0, idle = (c.idle >> s & 1) != 0;
            const bool same = PhonePainter::same(base, other);
            const std::string what = std::string(named[s]) + ", " + c.what;
            check(same == PhonePainter::same(other, base), what + ": the same one way round only");
            check(!seen || !same, what + ": not painted anew");
            check(!idle || same, what + ": painted anew for nothing");
            const bool changed = paint(other) != first;
            check(!seen || changed, what + ": not to be seen");
            check(!changed || !same, what + ": looks different, and is not painted anew");
        }
        // Whatever was painted in between, nothing of it stays.
        for (const PhoneScreen between : screens) {
            PhoneView other = base;
            other.screen = between;
            other.app = 3;
            other.gearTop = 2;
            fill(other.title, "Something else");
            paint(other);
            check(PhonePainter::same(base, base) && paint(base) == first,
                  std::string(named[s]) + ": not the same picture after " + named[static_cast<int>(between)]);
        }
    }

    // Names longer than their places.
    const std::string longName = "The Wonderful and Rather Long Story of a Neighbourhood, from the Rooftops Down";
    {
        PhoneView v = sample();
        fill(v.artist, "A");
        const Pixels before = paint(v);
        PhoneView w = v;
        fill(w.artist, longName);
        const auto at = differs(before, paint(w));
        check(within(at, phone_layout::song()), "a long artist leaves the home screen's card" + said(at));
        fill(w.title, longName);
        const auto all3 = differs(before, paint(w));
        check(within(all3, phone_layout::song()), "a long title leaves the home screen's card" + said(all3));
        v.screen = PhoneScreen::music;
        w = v;
        const Pixels shortOne = paint(v);
        fill(w.artist, longName);
        const auto line = differs(shortOne, paint(w));
        check(within(line, {5, 78, phone_layout::across - 10, 10}),
              "a long artist leaves its line in MUSIC" + said(line));
        v.screen = PhoneScreen::gear;
        w = v;
        const Pixels list = paint(v);
        fill(w.gear[1].name, "WWWWWWWWWWWWWWWWWWWWWWW");
        const auto row = differs(list, paint(w));
        check(within(row, phone_layout::gear(1)), "a long name leaves its row in GEAR" + said(row));
        w = v;
        w.gear[1].most = w.gear[1].ammo = 99;
        const auto charges = differs(list, paint(w));
        check(within(charges, phone_layout::gear(1)), "many charges leave their row in GEAR" + said(charges));
    }

    // Songs in other alphabets: with a font that has their letters they are painted, and without one the song goes by
    // its number.
    std::string alphabets = "no font here for other alphabets";
    if (const auto segoe = file("C:/Windows/Fonts/segoeui.ttf"); !segoe.empty()) {
        auto more = fonts;
        more.others.push_back(segoe);
        PhonePainter wide(more);
        for (const char* title :
             {"\xd7\xa9\xd7\x99\xd7\xa8 \xd7\x9c\xd7\x9c\xd7\x90 \xd7\xa9\xd7\x9d",
              "\xd8\xa3\xd8\xba\xd9\x86\xd9\x8a\xd8\xa9", "\xd0\x9f\xd0\xb5\xd1\x81\xd0\xbd\xd1\x8f"}) {
            PhoneView v = sample();
            fill(v.title, title);
            const auto place = differs(paint(v), wide.paint(v));
            const PhoneArea card = phone_layout::song();
            check(within(place, card), "a song's name in another alphabet, on the home screen" + said(place));
            // As wide as a name of so many letters is.
            check(place.w > 6, "too little of a name in another alphabet" + said(place));
        }
        PhoneView latin = sample();
        check(paint(latin) == wide.paint(latin), "more fonts change what the launcher's own can write");
        alphabets = "Hebrew, Arabic and Cyrillic names";
    }
    if (failures)
        return 1;
    std::printf("PASS the phone's screen: %d pictures, %zu changes on three screens, long names in their places, %s "
                "(%.0f ms at most for one).\n",
                pictures, std::size(changes), alphabets.c_str(), longest);
    return 0;
}
