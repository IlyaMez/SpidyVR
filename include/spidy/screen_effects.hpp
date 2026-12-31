#pragma once
// The game's visual effects that stand on the screen instead of in the world: the aim's slow motion (a ripple
// about the rim), the smear of a dive or a zip, water on the lens, a flashbang, the red of low health, the look of
// the Spider-Sense. Those that rework the finished picture (bend it, smear it, drain it) are made for one flat
// picture. In a headset each eye got one of its own about the middle of its own picture, some 12 degrees outward
// of where it looks ahead, so the two never met, and those made for a narrow view ended in a straight edge in the
// middle of sight. The eyes go without them, as without the speed blur (stereo_probe.cpp, radialBlur and
// drawPart). What stands in the world stays, and so does what only lays something over the picture (a white
// flash, smoke, an overlay of a camera's), and what the player asked to see (askedFor).
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string_view>

namespace spidy::screen_effects {
// A part's flags (its record in the effect's asset, +18): bits 8 and 9 say it follows the screen.
inline constexpr uint64_t onScreen = 0x300;

// Whether a material's shader reads the picture drawn so far, for an effect's sprite: what the game asks of every
// draw of an effect (174c8e0 with pass 2 and vertex kind 3). material +60 says it is one that may; its shader
// (+40) has +82 sets of variants at +40, 0x180 bytes each, the last for any pass beyond them, and in a set a word
// for each vertex kind, whose bit 2 is the answer.
inline bool readsPicture(const uint8_t* material) {
    constexpr uint32_t may = 0x880;
    constexpr int pass = 2, vertexKind = 3;
    const auto at = [](const uint8_t* p, size_t offset, auto value) {
        std::memcpy(&value, p + offset, sizeof(value));
        return value;
    };
    if (!material || (at(material, 0x60, uint32_t{}) & may) != may)
        return false;
    const auto shader = at(material, 0x40, static_cast<const uint8_t*>(nullptr));
    if (!shader || !shader[0x82])
        return false;
    const auto sets = at(shader, 0x40, static_cast<const uint8_t*>(nullptr));
    return sets && (at(sets, std::min(pass, shader[0x82] - 1) * 0x180 + vertexKind * 4, uint32_t{}) >> 2 & 1);
}

// The effects the eyes keep although they rework the picture, by their asset's id (made from its path): what they
// show is what the player asked for. hero_mj_eagleeye_screenoverlay is MJ's look round for clues (the game's R3):
// for three seconds the world is grey and only the clues have their colour. hero_high_contrast_vignette_screenoverlay
// is High Contrast Background, one of the game's accessibility settings. Without them the clues were lost in a
// coloured room and the setting did nothing (both seen in the game, December 30).
inline constexpr uint64_t asked[]{0x9c5b81d1f9a507de, 0x916695abd241ac48};
constexpr bool askedFor(uint64_t id) {
    return std::find(std::begin(asked), std::end(asked), id) != std::end(asked);
}

// An effect the eyes went without, for the report: its asset's id, how many of its draws (one a part, an eye and a
// frame), and its name, the last part of the asset's path without the extension.
struct Effect {
    uint64_t id{}, draws{};
    char name[48]{};
};
static_assert(sizeof(Effect) == 64);
inline void nameOf(std::string_view path, char (&out)[48]) {
    if (const auto slash = path.find_last_of("\\/"); slash != path.npos)
        path.remove_prefix(slash + 1);
    path = path.substr(0, std::min(path.find('.'), sizeof(out) - 1));
    std::memset(out, 0, sizeof(out));
    std::memcpy(out, path.data(), path.size());
}
} // namespace spidy::screen_effects
