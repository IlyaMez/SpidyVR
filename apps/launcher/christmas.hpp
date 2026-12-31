#pragma once
// The launcher's Christmas look, from December 1 to January 6 (spidy/season.hpp): what it draws between and over
// what ui.cpp draws, in the same print - flat colours, ink and held poses. `scale` is the DPI scaling; everything
// is drawn from the time alone, so any window of the launcher shows its part of one snowfall.
#include "imgui.h"

namespace launcher::christmas {

// The colours that take the place of the print's violet dots, and of the misprint's cyan and magenta.
inline constexpr int kDots[3] = {17, 56, 50}, kDotsStrong[3] = {18, 82, 66}, kGreen[3] = {22, 196, 118},
                     kRed[3] = {255, 58, 70}, kPine[3] = {14, 116, 78};

// The snowfall of a window from `min` to `max` at `seconds`, as far as it shows inside `clipMin`..`clipMax`;
// `strength` 0 to 1. `behindWords`: dots alone, as a flake with arms beside small print reads as an asterisk.
void snow(ImDrawList* draw, ImVec2 min, ImVec2 max, ImVec2 clipMin, ImVec2 clipMax, float scale, double seconds,
          float strength, bool behindWords);
// A string of lights on a strand of web, hung along `y` from `left` to `right`; it takes 17 of the 18 (before
// scaling) under the line it hangs from. One light or another rests on each second.
void lights(ImDrawList* draw, float left, float right, float y, float scale, double seconds);
// Snow lying on the upper edge of a box `width` wide, its upper left corner at `at`; `seed` picks its shape.
void snowOn(ImDrawList* draw, ImVec2 at, float width, float scale, unsigned seed);
// A Santa hat on a disc (Spidy's badge), worn to the left, its bobble hanging beside the disc.
void hat(ImDrawList* draw, ImVec2 center, float radius);
// A leaning bar in a candy cane's red and white, where the print puts a red swipe.
void candyCane(ImDrawList* draw, ImVec2 min, ImVec2 max, float scale);

} // namespace launcher::christmas
