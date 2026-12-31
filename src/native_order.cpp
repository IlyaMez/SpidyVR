// Work of Spidy's own in the game's order (native_order.hpp).
#include "spidy/native_order.hpp"
#include <cstring>
#include <windows.h>

namespace {
// The engine's context, and what the menu command itself does first with it: a state of it off, everything recorded
// so far submitted, and at its end the state back. The current target stays what it is.
constexpr uintptr_t context = 0x7a41430, contextState = 0x18f0ca0, setContextState = 0x18f1210, submit = 0x18f0890;
constexpr unsigned char stateBytes[] = {0x0f, 0xb6, 0x81, 0xc8, 0x05, 0x00, 0x00, 0x48, 0x8b, 0x0c, 0xc1};
constexpr unsigned char setStateBytes[] = {0x0f, 0xb6, 0x81, 0xc8, 0x05, 0x00, 0x00, 0x4c, 0x8b, 0x04, 0xc1};
constexpr unsigned char submitBytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x48, 0x8b, 0xd9, 0x84, 0xd2};
// The queues, which of them the context records for (0: the one the game draws on), and the call made between their
// lists: inOrder(the queue's tasks, a function, its argument).
constexpr uintptr_t queues = 0x7a2cf10, queueBytes = 0x60, queueClass = 0x4e570c0, queueTasks = 0x28;
constexpr uintptr_t contextQueue = 0x5c8, inOrder = 0x18d83a0;
constexpr unsigned char inOrderBytes[] = {0x48, 0x83, 0xec, 0x78, 0x48, 0x89, 0x54, 0x24, 0x20, 0x48, 0x8d, 0x05};

bool read(uintptr_t p, void* out, size_t n) {
    __try {
        if (p < 0x10000)
            return false;
        std::memcpy(out, reinterpret_cast<void*>(p), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
template <size_t n> bool entry(uintptr_t at, const unsigned char (&expected)[n]) {
    unsigned char b[n]{};
    return read(at, b, n) && !std::memcmp(b, expected, n);
}
} // namespace

bool spidy::native_order::known(uintptr_t base) {
    return entry(base + contextState, stateBytes) && entry(base + setContextState, setStateBytes) &&
           entry(base + submit, submitBytes) && entry(base + inOrder, inOrderBytes);
}
uintptr_t spidy::native_order::tasks(uintptr_t base) {
    uint8_t kind = 0xff;
    if (!read(base + context + contextQueue, &kind, 1) || kind)
        return 0;
    uintptr_t queue{}, type{};
    return read(base + queues + kind * queueBytes, &queue, 8) && read(queue, &type, 8) && type == base + queueClass
               ? queue + queueTasks
               : 0;
}
bool spidy::native_order::after(uintptr_t base, uintptr_t tasks, void(__fastcall* call)(void*), void* argument) {
    __try {
        auto* const c = reinterpret_cast<void*>(base + context);
        const auto was = reinterpret_cast<uint8_t(__fastcall*)(void*)>(base + contextState)(c);
        const auto set = reinterpret_cast<void(__fastcall*)(void*, uint8_t)>(base + setContextState);
        set(c, 0);
        reinterpret_cast<bool(__fastcall*)(void*, uint8_t)>(base + submit)(c, 1);
        set(c, was);
        reinterpret_cast<void(__fastcall*)(uintptr_t, void(__fastcall*)(void*), void*)>(base + inOrder)(tasks, call,
                                                                                                         argument);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
