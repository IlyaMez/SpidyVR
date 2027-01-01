#pragma once
#include <cstdint>

// The game's frame memory for rendering: "RenderAlloc", at 7938880 in Steam
// 4.0630. The draw lists, job data and render commands of every view come out
// of one ring each frame. A frame may use the whole ring except what the frame
// before it used, which the render thread is still drawing (1872b90). The ring
// is 128 MB, and the stock game uses 6-8 MB of it a frame. With the two eye
// views and the game view moved to the head, a frame uses 50-60 MB at Times
// Square, so two frames barely fit and a heavier view does not. A request that
// does not fit returns null (1872930). The game then leaves out that view's
// work for the frame (19206a0 drops the view, 1793be0 its actors), and callers
// that do not check the result crash. In the headset that was eye images
// arriving a quarter as often, missing buildings, and finally a crash.
//
// The ring cannot change while frames exist: render commands refer to frame
// memory by 32-bit offsets from the ring's base (179db08, 1770a33), and the
// address space around the ring is taken. So Spidy replaces the ring where the
// game creates it (1872d90), about three seconds after the process starts, and
// must be loaded before that.
namespace spidy::native_render_memory {
#pragma pack(push, 4)
// The allocator from +0x10: the two free regions of the current frame, the
// ring, four flag bytes, the last frame's use, and the most two consecutive
// frames have used.
struct Fields {
    uint64_t first{};
    uint32_t firstSize{}, firstUsed{};
    uint64_t second{};
    uint32_t secondSize{}, secondUsed{};
    uint64_t ring{};
    uint32_t reserved{}, committed{};
    uint8_t flags[4]{}; // +0x41 is set when a request did not fit; the game clears it each frame
    uint32_t lastFrame{}, worstPair{};
};
#pragma pack(pop)
static_assert(sizeof(Fields) == 0x3c);
// A ring this module understands.
inline bool usable(const Fields& f) {
    const auto inside = [&](uint64_t region, uint32_t size) {
        return !region || (region >= f.ring && region - f.ring + size <= f.committed);
    };
    return f.ring > 0x10000 && f.committed >= (16u << 20) && f.committed <= f.reserved &&
           f.reserved <= (1u << 30) && inside(f.first, f.firstSize) && inside(f.second, f.secondSize);
}
// The allocator as the game's own creation leaves it: nothing allocated, the
// whole ring free for the first frame.
inline bool untouched(const Fields& f) {
    return usable(f) && f.first == f.ring && f.firstSize == f.committed && !f.firstUsed && !f.second &&
           !f.secondSize && !f.secondUsed && !f.lastFrame && !f.worstPair;
}
// The same newly created allocator on another ring of `bytes`.
inline Fields replaced(Fields f, uint64_t ring, uint32_t bytes) {
    f.first = f.ring = ring;
    f.firstSize = f.reserved = f.committed = bytes;
    return f;
}
// Data::status for the allocator as a session finds it. `installed` is the
// ring this module put in place, 0 if none: the ring outlives the session
// that installed it, and a later session on the same game must recognize it.
inline uint32_t ringStatus(const Fields& f, uint64_t installed) {
    return !f.ring ? 1 : f.ring == installed ? 3 : 2;
}
// The scene's pools: places for the models, lights and visual effects of what
// is loaded around the player, and slots for the far buildings' full models and
// the props near the head (native_stream.hpp). Their sizes are settings of the
// game's (7a89770 on), fixed for its life and made for a city loaded 150 m
// around one flat view. VR fills them: the far buildings had 95% of the slots
// in a swing, and some were refused (November 1); and with the city loaded from
// farther out (native_city.hpp) the lights were full at 275 m and the models at
// 300 (December 31). The game takes that badly: what puts an actor into the
// world (159db20) does not look whether it got a place, and a parked car without
// one crashed the game.
struct ScenePools {
    int32_t slots{}, models{}, lights{}, effects{};
    friend bool operator==(const ScenePools&, const ScenePools&) = default;
};
inline constexpr ScenePools gamePools{409600, 204800, 10240, 8192}, spidyPools{655360, 327680, 20480, 16384};
// The game's code keeps an index into the registry of all of them on the
// graphics card in 20 bits; it holds 4,096 of another kind and 4,096 spare too
// (19116c0). Spidy's take 39 MB more of the PC's memory and 20 MB of the card's.
static_assert(spidyPools.slots + spidyPools.models + spidyPools.effects + 2 * 4096 < 1 << 20);
// One of the main thread's two scratch memories: a fixed block, filled from its
// start and from its end, and emptied by putting the two counts back (1756fe0,
// 1757030). Each frame the scene's update lists all of its objects in them, 8
// bytes for every place in the table (1914d70), without looking whether they
// had the room: with larger pools they did not.
struct Scratch {
    uint64_t block{};
    uint32_t bytes{}, used{}, usedFromEnd{}, align{}, flags{};
};
inline constexpr uint32_t scratchMore = 4u << 20;
// Whether it may be moved to a larger block: it reads as one, and all of its
// block is there from the start (flags 1 and 2: it is not). What is in the old
// block stays there, and stays right: the game keeps pointers to it, but for
// what comes next only the two counts.
inline bool movable(const Scratch& s) {
    return s.block > 0x10000 && s.bytes >= (256u << 10) && s.bytes <= (256u << 20) && !(s.flags & 3) &&
           s.used <= s.bytes && s.usedFromEnd <= s.bytes - s.used;
}
struct ScenePoolData {
    uint32_t magic = 0x53435050, version = 2, bytes = sizeof(ScenePoolData);
    // 0 not asked, 1 waiting for the renderer's start, 2 raised there, 3 the
    // game had started its renderer already, 4 the game's code or sizes read
    // otherwise.
    uint32_t status{};
    volatile int64_t sequence{};
    ScenePools game{}, now{};
    uint32_t scratchKb[2]{}; // the game's own; Spidy's have scratchMore on top
};
static_assert(sizeof(ScenePoolData) == 64);
// Telemetry, read by the session tools.
struct Data {
    uint32_t magic = 0x53524d44, version = 1, bytes = sizeof(Data);
    // 0 off, 1 waiting for the game to create its ring, 2 the game's own ring
    // (Spidy came too late or was told to keep it), 3 Spidy's ring.
    uint32_t status{};
    volatile int64_t sequence{};
    uint64_t frames{}, overflowFrames{}; // frames seen; frames in which a request did not fit
    uint32_t gameRingKb{}, ringKb{};     // the ring the game created; the ring in use
    uint32_t lastFrameKb{}, worstFrameKb{}, worstPairKb{};
    uint32_t error{};
};
static_assert(sizeof(Data) == 64);
} // namespace spidy::native_render_memory
