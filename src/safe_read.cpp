// The game's memory, copied by Windows (safe_read.hpp).
#include "spidy/safe_read.hpp"
#include <algorithm>
#include <cstring>
#include <windows.h>

bool spidy::safe_read::copy(uintptr_t from, void* to, size_t size) {
    SIZE_T got{};
    return from >= 0x10000 && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(from), to, size, &got) &&
           got == size;
}
size_t spidy::safe_read::text(uintptr_t from, char* to, size_t room) {
    // A page at a time: of a copy that runs into a page that is not there, nothing counts.
    constexpr size_t page = 0x1000;
    size_t length = 0;
    while (length + 1 < room) {
        const size_t part = (std::min)(page - (from + length) % page, room - 1 - length);
        if (!copy(from + length, to + length, part))
            break;
        if (const auto end = static_cast<const char*>(std::memchr(to + length, 0, part)))
            return static_cast<size_t>(end - to);
        length += part;
    }
    if (room)
        to[length] = 0;
    return length;
}
