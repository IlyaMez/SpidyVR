#pragma once
// Work of Spidy's own on the GPU between what the game has recorded so far and all it records after: what the main
// menu's Spider-Man wears (native_costume.hpp), the phone in the hero's hand (native_phone.hpp).
//
// The game's render thread records, and submits. Submitted is not yet on the GPU's queue: the game's queues are
// objects of its own, and a thread of theirs hands the lists on one after the other. A list given to the D3D12 queue
// directly overtakes those still waiting there (December 30: the scene came over the costume on one picture in
// thirteen). The game has a call of its own made between them, for its Present: so has Spidy.
#include <cstdint>

namespace spidy::native_order {
// Whether the game's code is the one known here: only then the calls below.
bool known(uintptr_t base);
// The tasks of the queue the game's context records for; 0 when that is not the one it draws on.
uintptr_t tasks(uintptr_t base);
// Everything recorded so far to that queue, the way the game's own steps do it amid a frame (their targets stay
// what they are), and `call` right behind it, on the thread that hands the lists on. For the render thread, within a
// step of the game's. False when the game's code failed at it.
bool after(uintptr_t base, uintptr_t tasks, void(__fastcall* call)(void*), void* argument);
} // namespace spidy::native_order
