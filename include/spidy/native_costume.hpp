#pragma once
// The Spider-Man of the game's main menu in a VR headset, and over Christmas (season.hpp) in a Santa hat
// (title_costume.hpp): part of the game's own picture, on the PC's window and on the headset's screen alike.
//
// The menu's scene is the game's: he clings to a pole beside the list, an actor like any other, and moves a
// little. Spidy finds him by what he is, the visible figure with a mask's eyes and a head right in front of the
// menu's camera, reads where his head is each frame, and draws what he wears onto the finished picture of the
// scene just before the game draws its menu on it: a menu, a pop-up's dimming and a fade lie over the costume as
// they do over him. Anything not as expected leaves the menu as it is. menu_costume=0 in spidy_vr.ini
// (vr_settings.hpp) leaves all of it out.
#include <cstdint>

namespace spidy::native_costume {
// SpidyCostumeData, for probes and the session's report.
struct Data {
    uint32_t magic = 0x54534f43 /* COST */, version = 1, bytes = sizeof(Data), status{}; // Status
    int64_t sequence{};
    uint64_t object{};           // he, while found
    uint32_t found{}, hat{};     // how often he was, and whether he has the hat on
    uint64_t frames{}, drawn{};  // pictures of the menu since the start, and those with the costume on them
    uint32_t skip{}, detail{};   // why the last one went without (Skip), and more on it
    uint32_t width{}, height{}, format{}, look{}; // the picture; look: milliseconds the last look for him took
    float x{}, y{}, metres{};    // his head in the picture (pixels), and how far from the camera
    uint32_t micros{};           // the last costume's time on the game's render and submission threads
};
static_assert(sizeof(Data) == 96);
enum Status : uint32_t { off, on, stopped, noHook };
enum Skip : uint32_t {
    dressed = 0,
    noMan = 1,       // he is not found (yet)
    lostMan = 2,     // the actor found has gone
    noHead = 3,      // his head's joint is none to dress
    noCamera = 4,
    noPicture = 5,   // the menu draws into no image Spidy can name (detail: how far the way to it led)
    otherFormat = 6, // or into one it cannot draw on (detail: its DXGI_FORMAT)
    preparing = 7,   // the shapes and shaders are being made
    noShapes = 8,    // they could not be
    noDraw = 9,      // native_gpu::drawOver did not (detail: its Over; 254, 255: no way to the game's queue)
};
// Starts with the headset, at the main menu or later; 0, or the menu hook's error (native_hud::startMenus).
uint32_t start(uintptr_t base);
// Before native_hud and native_gpu stop.
void stop();
} // namespace spidy::native_costume
