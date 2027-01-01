#pragma once

#include <cstdint>

// The shared memory of the simulated headset (apps/sim_headset.cpp), an OpenXR
// runtime for tests of Spidy's own VR loop in the real game with no headset
// connected. tools/sim_headset.py writes `Input` and reads `Output`; it mirrors
// this layout by offset, so change both together and raise `version`.
//
// For developers: tools/package.ps1 does not ship it, and nothing in Spidy
// looks for it. A session uses it only when asked to by its manifest
// (run_game_vr.py --xr-runtime build/windows-ninja/spidy_sim_headset.json).
namespace spidy::sim {
inline constexpr wchar_t mappingName[] = L"Local\\SpidySimHeadset";
inline constexpr uint32_t magic = 0x48535053; // "SPSH"
inline constexpr uint32_t version = 3;

struct Pose7 {
    float x, y, z, qx, qy, qz, qw;
};
enum Button : uint32_t { a = 1, b = 2, x = 4, y = 8, menu = 16 };
enum class Controllers : uint32_t { touch, index };
struct HandInput {
    // OpenXR's grip pose, in the play space (y up, metres, the floor at 0).
    // The aim pose follows it, turned as Meta's runtime turns it.
    Pose7 grip;
    float trigger, squeeze, stickX, stickY;
    uint32_t stickClick;
    // 0: the controller is not tracked.
    uint32_t tracked;
};
struct Input {
    uint32_t magic, version;
    uint32_t eyeWidth, eyeHeight; // 0: the defaults. Read when the session starts.
    uint32_t hertz;               // 0: 90
    Controllers controllers;
    Pose7 head;
    HandInput hands[2]; // left, right
    uint32_t buttons;
    // 0: the headset's own menu is open, or it is off the player's head.
    uint32_t focused;
    // Raised by one for each recentring.
    uint32_t recenters;
    // Raised by one for each picture asked for: `picturePath`.0 and .1 (left, right),
    // and .2 for the layer the HUD is on, in a frame with one.
    uint32_t pictures;
    char picturePath[260];
    // Each of its pixels the mean of so many a side. 0 or 1: all of them.
    uint32_t pictureShrink;
    uint32_t reserved;
};
enum Layer : uint32_t { layerNone, layerProjection = 1, layerScreen = 2, layerHud = 4 };
struct Output {
    uint32_t sessions, state;
    uint64_t frames, submitted;
    // Frames whose wait began after their display time had passed.
    uint64_t late;
    uint32_t layers; // Layer bits of the last frame
    uint32_t picturesDone;
    uint32_t pictureResult; // 0, or the HRESULT that stopped the last one
    uint32_t haptics[2];
    float hapticStrength[2], hapticSeconds[2];
    // The last projection layer's left view, in the play space, and its field of view.
    Pose7 leftView;
    float fov[4]; // left, right, up, down (radians)
    // The last game screen (quad layer): its pose and size.
    Pose7 screen;
    float screenSize[2];
    // The same frame's right view, and the last HUD layer (STEADY HUD): what laying it over the pictures takes.
    Pose7 rightView;
    float rightFov[4];
    Pose7 hud;
    float hudSize[2];
    // Pictures copied from their frame: the next can be asked for. picturesDone: their files are written.
    uint32_t picturesTaken;
    uint32_t reserved;
};
struct Shared {
    Input input;
    Output output;
};
static_assert(sizeof(HandInput) == 52 && sizeof(Input) == 440 && sizeof(Output) == 240);
} // namespace spidy::sim
