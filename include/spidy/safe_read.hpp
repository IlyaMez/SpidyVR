#pragma once
#include <cstddef>
#include <cstdint>

// The game's memory, copied by Windows, which says no where reading it would fault: the game's own handler ends the
// process at a fault, before any guard of the reader's. And it says so at once. To ask first (VirtualQuery) is to ask
// about the whole region the bytes are in, and in the game's heap, a gigabyte and more, that takes 5 to 20 ms: every
// second the VR loop lost a frame of the headset's to it, looking who the player is (December 31).
namespace spidy::safe_read {
// All of it, or false (`to` may have been written in part). About a microsecond.
bool copy(uintptr_t from, void* to, size_t size);
// The text at `from`: up to its end, as far as it can be read, and no more than `room` with the 0 that always closes
// it here. Returns its length.
size_t text(uintptr_t from, char* to, size_t room);
} // namespace spidy::safe_read
