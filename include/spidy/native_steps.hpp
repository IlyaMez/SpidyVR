#pragma once
#include "native_movement.hpp"
#include <cstdint>

// The view over the feet on uneven ground, in the game (QUICK WALK's other
// half; ground_walk::StepSmoother). The eyes, the body's hands and the starts
// of the webs are each placed from the hero's feet, at different moments of a
// frame. All of them take this frame's one lift, so that the hands stay with
// the eyes while the ground under them jumps, and the legs take the step.
//
// They could not while the game moved the hero in between: once his pose is
// made it shifts him up or down for his feet's sake, by a spring of its own.
// On foot in VR that shift is taken out again, so his place is where his
// collision stands for all of them.
namespace spidy::native_steps {
// The hook that takes the game's shift out; null in another build of the game.
void* makeHook(uintptr_t imageBase);
void started(bool on);
// Where the hero's steps are told: SpidyMotionWalkData, the movement module's.
// Null: none are, and nothing is lifted.
void legs(const native_movement::WalkData* steps);
void set(bool on);
// The game goes on to its next frame: the next lift is that frame's. record:
// the player's actor; immersive: the headset shows his own eyes.
void frame(uintptr_t record, bool immersive);
// What is placed with it, in the order the game comes to them.
enum class Use : uint32_t { head, body, webs, eyes, count };
// How far over its place the view is held in this frame, m (under it:
// negative), the hero's feet at `height`.
float lift(float height, Use use);
// The newest lift, for what is placed before the frame has moved him.
float newest();
// What it did (the SpidyStepsData export): the session report's.
struct Data {
    uint32_t magic = 0x534d5659, version = 1, bytes = sizeof(Data), on{}; // 1 QUICK WALK, 2 the hook is in
    int64_t sequence{};
    // Frames asked for, those with the view held off its place, and those with
    // the game's own shift taken out.
    uint64_t frames{}, lifted{}, levelled{};
    float lift{}, most{}, offset{}, offsetMost{};
    // Each use (Use) against the eyes', the frame's last: the frames it was
    // over a millimetre off theirs, the hero having moved in between, and the
    // most it was.
    uint32_t off[4]{};
    float apart[4]{};
};
static_assert(sizeof(Data) == 96);
} // namespace spidy::native_steps
