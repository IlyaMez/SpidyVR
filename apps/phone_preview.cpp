// Draws the phone (phone.hpp) without a headset, to look at its design: its body as the drawing over the eyes has it
// (appendPhone), the painted screen on its glass (phone_screen.hpp). Side by side the home screen, MUSIC and GEAR face
// on, the phone turned 35 degrees for its depth, and its back, with a sample song and gadgets, as a BMP. Seen from
// 10 m off, where the eye's perspective is next to none: 5000 pixels a metre.
//
//   spidy_phone_preview <out.bmp> [the launcher's fonts folder]
#include "preview_image.hpp"
#include "spidy/phone.hpp"
#include "spidy/phone_model.hpp"
#include "spidy/phone_screen.hpp"
#include "spidy/song_name.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
using namespace spidy;
using namespace spidy::preview;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "spidy_phone_preview <out.bmp> [the launcher's fonts folder]\n");
        return 1;
    }
    const std::string folder = argc > 2 ? argv[2] : "apps/launcher/fonts";
    std::vector<std::vector<unsigned char>> files;
    for (const char* name :
         {"Barlow-Medium", "Barlow-SemiBold", "BarlowCondensed-Bold", "BarlowCondensed-BlackItalic"}) {
        std::ifstream in(folder + "/" + name + ".ttf", std::ios::binary);
        files.emplace_back(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    PhonePainter painter({files[0], files[1], files[2], files[3], {}});
    if (!painter.ready()) {
        std::fprintf(stderr, "No fonts in %s\n", folder.c_str());
        return 1;
    }
    constexpr float pixels = 5000, distance = 10;
    constexpr int each = 520, shots = 5, w = each * shots, h = 960;
    Image image(w, h);
    for (float& c : image.rgb)
        c = .03f;
    std::vector<float> nearest(image.rgb.size() / 3);
    PhoneView view;
    view.open = true;
    view.age = 1;
    view.tracks = 42;
    view.track = 2;
    view.playing = true;
    view.volume = 70;
    view.position = 83;
    view.length = 214;
    fill(view.title, "Rooftops");
    fill(view.artist, "The Night Shift");
    fill(view.clock, "9:41");
    fill(view.date, "FRIDAY, SEPTEMBER 7");
    view.gearCount = 8;
    for (int i = 0; i < 8; ++i) {
        auto& row = view.gear[i];
        row.gadget = static_cast<Gadget>(static_cast<int>(Gadget::webShooter) + i);
        fill(row.name, gadgetName(row.gadget));
        row.most = i ? 4 + i % 3 : 0;
        row.ammo = i ? 2 + i % 2 : 0;
        row.equipped = i == 2;
    }
    const struct {
        PhoneScreen screen;
        float turn; // about its up, radians, its right edge away
    } all[shots] = {{PhoneScreen::home, 0}, {PhoneScreen::music, 0}, {PhoneScreen::gear, 0},
                    {PhoneScreen::home, .61f}, {PhoneScreen::home, 3.14159265f + .4f}};
    for (int s = 0; s < shots; ++s) {
        const float turn = all[s].turn;
        view.frame = {{0, 0, -distance},
                      {std::cos(turn), 0, -std::sin(turn)},
                      {0, 1, 0},
                      {std::sin(turn), 0, std::cos(turn)}};
        view.screen = all[s].screen;
        std::vector<Vertex> body;
        appendPhone(body, view, {0, 0, 0});
        // The phone's middle at its cell's.
        const Camera camera{pixels * distance, each * (s + .5f), h / 2.f};
        draw(image, body, camera, 0, 0, 0, 0, w, h, &nearest);
        const auto corners = phoneScreenCorners(view);
        const Vec3 across = corners[1] - corners[0], up = corners[3] - corners[0], out = view.frame.out;
        if (out.z <= 0)
            continue;
        // The screen: each pixel the middle of nine places of the picture.
        const auto& picture = painter.paint(view);
        for (int y = 0; y < h; ++y)
            for (int x = each * s; x < each * (s + 1); ++x) {
                Vec3 sum{};
                int hits{};
                for (int k = 0; k < 9; ++k) {
                    const Vec3 ray = camera.ray(static_cast<float>(x) + (static_cast<float>(k % 3) + .5f) / 3,
                                                static_cast<float>(y) + (static_cast<float>(k / 3) + .5f) / 3);
                    const Vec3 at = ray * (dot(corners[0], out) / dot(ray, out)) - corners[0];
                    const float u = dot(at, across) / dot(across, across), v = 1 - dot(at, up) / dot(up, up);
                    // The glass rounds the picture's corners.
                    const float half[2] = {phone_model::screenHalfWidth, phone_model::screenHalfHeight};
                    const float r = phone_model::screenCorner;
                    const float cx = std::max(std::abs(u - .5f) * 2 * half[0] - half[0] + r, 0.f),
                                cy = std::max(std::abs(v - .5f) * 2 * half[1] - half[1] + r, 0.f);
                    if (std::hypot(cx, cy) > r)
                        continue;
                    constexpr int pw = PhonePainter::width, ph = PhonePainter::height;
                    const uint32_t c =
                        picture[static_cast<size_t>(v * (ph - 1)) * pw + static_cast<size_t>(u * (pw - 1))];
                    const auto light = [&](int shift) { return decode(static_cast<float>(c >> shift & 255) / 255); };
                    sum += Vec3{light(0), light(8), light(16)};
                    ++hits;
                }
                float* o = image.at(x, y);
                const float rest = 1 - static_cast<float>(hits) / 9;
                o[0] = o[0] * rest + sum.x / 9;
                o[1] = o[1] * rest + sum.y / 9;
                o[2] = o[2] * rest + sum.z / 9;
            }
    }
    return save(image, argv[1]) ? 0 : 1;
}
