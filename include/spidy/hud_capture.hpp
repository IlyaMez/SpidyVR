#pragma once
#include <algorithm>
#include <cstdint>
#include <dxgiformat.h>

namespace spidy::hud_capture {
// The game's HUD panel texture (native_hud.hpp) on the GPU, for STEADY HUD
// (steady_hud.hpp), which copies it with every eye pair; only while that is
// on. While immersive, the panel's colour texture is found from the stream
// native_hud resizes, and its D3D12 resource is followed through the game's
// barriers (native_eye_gpu.cpp). Once a second, at a Present of the game's
// frame, some of its rows are copied back to memory to see whether anything is
// on it, and now and then enough of them for a picture in the session report
// (SpidyHudCapture).

// How the D3D12 resource was reached from the stream's colour texture (+10).
enum Path : uint32_t {
    pathNone = 0,
    pathTexture = 1, // the colour texture is the game's texture object itself
    pathWrapped = 2, // a wrapper whose +40 is the texture object, as the eye views' are
    pathTarget = 3,  // the same through the render target (+20)
};
// Why the last copy did not happen (0: it did).
enum Skip : uint32_t {
    skipNone = 0,
    skipNoResource = 1, // no panel texture registered
    skipUnknownState = 2,
    skipOtherDevice = 3,
    skipBusy = 4,   // the last copy is still on the GPU
    skipFormat = 5, // not a format the probe reads back
    skipFailed = 6, // a D3D12 call failed
    skipStale = 7,  // the game stopped drawing into the followed texture (remade): the eyes show the panel
    skipBlank = 8,  // the followed texture is empty (alpha 0) for two looks: the eyes show the panel
};
// Neither a barrier on the followed texture nor a drawing into it for this long while its copies were wanted:
// the game draws the panel into another texture, and the copy would show the layer an empty panel.
inline constexpr uint64_t staleMs = 2000;
// `barrierMs`: when the game last executed a barrier on it. `drawnMs`: when the game's render command last had
// the panel's movie to draw into it (native_hud.cpp). Barriers alone do not tell: while the layer shows, the
// eyes leave the panel out, nothing samples its texture, and the game keeps it in the state it is drawn in,
// with no barrier to make, though it draws the panel anew every frame. Judged by its barriers it was given up
// every 2.5 s, and the HUD was gone for a quarter of a second until the eyes had drawn the panel again.
inline bool stale(uint64_t nowMs, uint64_t barrierMs, uint64_t drawnMs) {
    const uint64_t last = barrierMs > drawnMs ? barrierMs : drawnMs;
    return nowMs > last && nowMs - last > staleMs;
}
// How often the panel is looked at, and how often the look is a picture for the report. It is done where the game
// presents its frame, for every player (STEADY HUD is on by default): a look takes `lookRows` of the panel's rows
// at most, spread over its height, so that it costs next to nothing in a window of any size. All of a panel in a
// 4K window was 33 MB through the GPU's queue and the game's thread, once a second (the review, January 1).
inline constexpr uint64_t lookMs = 1000, pictureMs = 30000;
inline constexpr uint32_t lookRows = 90, pictureRows = 540;
// Every how manieth of the panel's rows is taken, and how many that makes.
inline constexpr uint32_t rowsApart(uint32_t height, uint32_t rows) {
    return std::max(1u, (height + rows - 1) / rows);
}
inline constexpr uint32_t rowsTaken(uint32_t height, uint32_t apart) {
    return (height + apart - 1) / apart;
}
inline constexpr bool due(uint64_t nowMs, uint64_t lastMs, uint64_t everyMs, bool any) {
    return !any || nowMs - lastMs >= everyMs;
}
// The share of every fourth pixel of those rows (8-bit colour, 4 bytes a pixel, alpha last) that is not
// transparent. A panel with something on it has far more than one of them: a line of text is 20 rows high and more.
inline float covered(const uint8_t* pixels, uint32_t width, uint32_t rows, uint32_t rowBytes) {
    uint32_t seen{}, all{};
    for (uint32_t y = 0; y < rows; ++y)
        for (uint32_t x = 0; x < width; x += 4, ++all)
            seen += pixels[static_cast<size_t>(y) * rowBytes + static_cast<size_t>(x) * 4 + 3] != 0;
    return all ? static_cast<float>(seen) / static_cast<float>(all) : 0.f;
}
// Looks in a row that found nothing before the panel counts as empty (a HUD fading out for a moment is not).
inline constexpr uint32_t blankLooks = 2;
// Bytes per pixel of a format the probe copies back, 0 for others. `swap`:
// stored blue first, so the picture needs red and blue swapped.
inline uint32_t readableBytes(DXGI_FORMAT format, bool& swap) {
    swap = false;
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return 4;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        swap = true;
        return 4;
    default:
        return 0;
    }
}
// SpidyHudCapture: what the probe found, its newest look and its newest picture.
struct Data {
    uint32_t magic = 0x53484350, version = 4, bytes = sizeof(Data), path{};
    int64_t sequence{};
    // The resource and its description (DXGI format, mips, flags).
    uint64_t resource{};
    uint32_t width{}, height{}, format{}, mips{}, flags{}, samples{};
    // The game's barriers on it: seen in its command lists, executed on the
    // game's queue and on another queue, those with flags or one subresource,
    // and those whose state before was not the one followed. The state after
    // the newest executed one, and whether it is known.
    uint64_t barriers{}, executed{}, otherQueue{}, odd{}, mismatched{};
    uint32_t state{}, known{};
    // Presents of the game's frame seen while wanted, copies back to memory
    // (looks and pictures), why the last was skipped, and failed
    // registrations (a texture object of another kind, a resource of another
    // device or shape).
    uint64_t presents{}, copies{};
    uint32_t skip{}, refused{};
    // The newest picture: RGBA8 rows (`swap`: BGRA) of `rowPitch` bytes,
    // `rows` of them (below), unchanged until `snapshots` grows.
    uint64_t snapshots{}, pixels{};
    uint32_t rowPitch{}, swap{};
    // STEADY HUD: the panel copied with the eye pairs for its layer, the
    // copies into the layer's image, the headset frames that showed the
    // layer, and why the last pair's copy was skipped (0: it was made).
    // `registered`: how many times the panel's texture was followed anew (a
    // death, a checkpoint or a scene's end makes the game remake it).
    // `drawn`: the frames whose render command drew the panel's movie into
    // the followed texture. A session whose `drawn` stopped growing while
    // `registered` did not has a panel nobody follows. (`executed` stops
    // while the layer shows: nothing samples the texture then.)
    uint64_t staged{}, layerCopies{}, layerFrames{};
    uint32_t stageSkip{}, registered{};
    uint64_t drawn{};
    // The looks that came back, and how much of the panel the newest found
    // covered (0 to 1); the newest picture's rows, every `apart`-th of the
    // panel's.
    uint64_t looks{};
    float covered{};
    uint32_t rows{}, apart{}, reserved{};
};
static_assert(sizeof(Data) == 216);
} // namespace spidy::hud_capture
