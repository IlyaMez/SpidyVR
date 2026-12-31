#pragma once
// Spidy's phone (phone.hpp) as a thing of the game's own world, in the hero's hand: "make it a real ingame object in
// my hand" (the user, December 31). Not a picture over the finished eye, but a body among the game's surfaces: drawn
// into the eyes' images of what there is to light, right behind the game's own and before its light falls on them.
// So the sun, the lamps, the shadows and what its glass mirrors are the game's, the hero's fingers are in front of
// it where they hold it, and it sits in his palm to the frame, wherever the game's animation or the body
// (native_body.hpp) has the hand. Its lit screen goes onto the finished pair of eyes (phone_renderer.hpp), and the
// game's HUD, drawn over all of its world however near, is taken off it: it is behind the phone.
//
// How: a frame's lists of steps ("RenderGateway") have room for one of Spidy's between the surfaces and the depth
// the rest of the frame reads, and for one behind the HUD. queue() puts them there; once the frame's poses are final,
// the hook on the end of its preparation takes the hand's place from them; the game's render thread comes to the
// steps, and the drawing goes to the GPU in the game's order (native_order.hpp).
//
// Anything not as expected, for longer than a moment, and here() says so: the phone is then drawn over the eyes as
// it was before (game_xr.cpp). phone_in_game=0 in spidy_vr.ini (vr_settings.hpp) leaves all of it out.
#include "math.hpp"
#include "phone_painting.hpp"
#include <cstdint>
#include <memory>

namespace spidy::native_phone {
// SpidyPhoneData, for probes and the session's report.
struct Data {
    uint32_t magic = 0x4e4f4850 /* PHON */, version = 1, bytes = sizeof(Data), status{}; // Status
    int64_t sequence{};
    uint64_t steps{}, bodies{}, screens{}, pictures{}; // eyes it was to be in, was drawn in, was lit in; its pictures
    uint32_t skip{}, detail{};                         // why the last eye went without (Skip), and more on it
    uint32_t gaveUp{};                                 // openings that went back to the drawing over the eyes
    int32_t hand = -1;                                 // 0 the left, 1 the right, -1 away
    float share{}, lit{};
    uint32_t width{}, height{}, formats[5]{};          // the scene's images
    float x{}, y{}, metres{}; // where its middle is in the left eye's image (pixels), and how far from the eye
    float apart{};            // between the hand in the pose drawn and in the pose last made, metres
    int32_t bias{};           // the hero's own depth bias, where the game gives him one
    uint32_t stepMicros{}, bodyMicros{}, paintMicros{}, pictureMicros{};
    uint64_t behind{};      // eyes whose HUD was taken off it
    uint32_t panel{};       // why the last one's was not (0: it was)
    uint32_t panelFormat{}; // the format of the HUD's image
    float tip[3]{};         // the other hand's index fingertip in its own frame, metres (finger())
    uint32_t fingers{};     // frames that had one
    float stopped{};        // how far its glass held the drawn one back from there, metres
    uint32_t reserved{};
};
static_assert(sizeof(Data) == 184);
enum Status : uint32_t { off, on, stopped, failed };
enum Skip : uint32_t {
    inHand = 0,
    outOfView = 1, // of this eye
    noHand = 2,    // the hero's hand is not known (native_body::handJoint)
    noPose = 3,    // nor its place in this frame (detail)
    noImages = 4,  // the scene's images are not as known here (detail: which, and how it differs)
    preparing = 5, // the shapes, the shaders or the room for the distances are being made
    noShapes = 6,  // they could not be
    noDraw = 7,    // native_gpu::drawInto did not (detail: its Over; 254, 255: no way to the game's queue)
};
// The hook on the end of a frame's preparation, made but not on: the caller turns it on and off with its own. Null
// where the game's code is not the one known here: then no start() either.
void* makeHook(uintptr_t base);
// With the hook on, while the eyes run. 0, or why not.
uint32_t start(uintptr_t base);
void stop(); // before native_gpu, and before the hook is off
struct Show {
    int hand = -1;        // whose it is in: 0 the left, 1 the right; -1 away
    float share{}, lit{}; // how much of it is there, and of its screen's light: 0 to 1 (PhonePresence)
    std::shared_ptr<const PhonePicture> picture; // what the screen shows, null before there is one
};
// Where the tip of the other hand's index finger is, as a frame has both (the newest one prepared): in the phone's own
// frame (phone_model.hpp), metres. For PhoneTouch: what the player sees touch it, does. On the glass, where it would be
// without that stopping it (body::Result::heldBack): how far the player's own hand is into it.
struct Finger {
    uint64_t frame{}; // the game's frame, another for every one
    bool seen{};
    Vec3 at{};
};
Finger finger();
// The VR worker's word, every frame while there is anything to show and once when there no longer is. Without one for
// `lease` milliseconds, the phone is away.
constexpr uint64_t lease = 250;
void show(const Show& show);
// Whether the phone is this module's: it is started, and has not given this opening up.
bool here();
// The game's main thread, as an eye's view queues its steps for the frame.
void queue(void* view, unsigned eye, uint64_t generation, uint64_t heroRecord);
} // namespace spidy::native_phone
