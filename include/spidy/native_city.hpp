#pragma once
// The city ahead of you: where its buildings turn from cards into buildings, and how (src/native_city.cpp).
//
// The game keeps a card (an "impostor") of every far building, and loads the city itself a tile at a time: 729 of
// them, 128 m a side, each with its buildings, streets and props, once the player is within 150 m of its middle. A
// building that comes within ImpostorDrawDistance (145 m) fades in over its card in 24 steps, which hides the change
// on a television. In VR nothing hid it ("the worst thing is that the buildings in front of me (not that far) are
// rendering with like a low lod version and then pop in to full fidelity once we come closer": the user, December
// 31; at 4:58 of that recording a tower and all of its block changed in one frame):
//
// - A fade begins only where a building that is loaded already comes within that distance (16f900f). Spidy's is twice
//   the game's (SpidyImpostorReach), so nearly every tile finished loading inside it: no fade for any of it.
// - A fade's steps are the runs of the job that draws the cards (16f8ae0), one for each view: .8 s in the game's 30
//   frames a second, .13 s for two eyes at 90.
//
// A tile loads in a quarter of a second, half a second at most: what is seen is the change at 150 m, not a late load.
//
// While the eyes render: a building fades in when it has loaded, too; a fade takes fadeSeconds at any frame rate; and
// tiles load from farther out, as far as the frames, the memory and the scene's pools leave room for it (Ahead).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace spidy::native_city {
inline constexpr int fadeSteps = 24;
inline constexpr float fadeSeconds = .7f;
// Nearer than this a building changes at once, as the game has it within a quarter of its distance (36 m; with
// Spidy's, 72): a dissolve this close is a wall with holes in it.
inline constexpr float nearest = 12;

// Whose run of the job takes the fades' next step this frame: nobody's, one eye's, or both eyes' (as the game has it).
class FadeClock {
  public:
    enum class Step { none, oneEye, bothEyes };
    Step next(float seconds) {
        if (!(seconds > 0))
            return Step::none;
        owed_ += std::min(seconds, .1f) * fadeSteps / fadeSeconds;
        if (owed_ < 1)
            return Step::none;
        if (owed_ < 2) {
            owed_ -= 1;
            return Step::oneEye;
        }
        owed_ = std::min(owed_ - 2, 1.f); // what a slow frame owes beyond this is let go
        return Step::bothEyes;
    }

  private:
    float owed_{};
};

// The three places in that job where a fade is decided, each jumped out of to a few instructions of Spidy's and back
// in behind it. `at` arguments are the addresses of the values they read, `back` where the job goes on.
struct Code {
    std::array<uint8_t, 64> bytes{};
    size_t size{};
    void put(std::initializer_list<uint8_t> more) {
        for (const auto b : more)
            bytes[size++] = b;
    }
    void put(uint64_t address) {
        std::memcpy(bytes.data() + size, &address, sizeof(address));
        size += sizeof(address);
    }
    void leave(uint64_t back) { // jmp [rip]
        put({0xff, 0x25, 0, 0, 0, 0});
        put(back);
    }
};
// 16f8e41, mov [rbx+ad], cl: the step itself. *at 0: taken; else only by the view whose +30 (r15) it is. The game
// needs rax and the flags no longer.
inline Code stepCode(uint64_t at, uint64_t back) {
    Code c;
    c.put({0x48, 0xb8});
    c.put(at);                                    // mov rax, at
    c.put({0x48, 0x8b, 0x00});                    // mov rax, [rax]
    c.put({0x48, 0x85, 0xc0, 0x74, 0x05});        // test rax, rax; jz take
    c.put({0x4c, 0x3b, 0xf8, 0x75, 0x06});        // cmp r15, rax; jne leave
    c.put({0x88, 0x8b, 0xad, 0x00, 0x00, 0x00});  // take: mov [rbx+ad], cl
    c.leave(back);
    return c;
}
// 16f8fff, mov [rbx+bc], eax: this frame (eax) becomes the last one the building was within reach in. With *at set, a
// building that is not loaded (bpl) also counts as beyond reach (+b8), so the frame it has loaded in is its first
// within: 16f900f begins its fade. The game needs rcx no longer there.
inline Code withinCode(uint64_t at, uint64_t back) {
    Code c;
    c.put({0x89, 0x83, 0xbc, 0x00, 0x00, 0x00});  // mov [rbx+bc], eax
    c.put({0x40, 0x84, 0xed, 0x75, 0x15});        // test bpl, bpl; jnz leave
    c.put({0x48, 0xb9});
    c.put(at);                                    // mov rcx, at
    c.put({0x83, 0x39, 0x00, 0x74, 0x06});        // cmp dword [rcx], 0; je leave
    c.put({0x89, 0x83, 0xb8, 0x00, 0x00, 0x00});  // mov [rbx+b8], eax
    c.leave(back);
    return c;
}
// 16f8c9b, mulss xmm10, xmm2: the distance within which a fade is skipped, the reach (xmm10) times a quarter (xmm2);
// here times *at. rax is the job's.
inline Code nearCode(uint64_t at, uint64_t back) {
    Code c;
    c.put({0x50, 0x48, 0xb8});
    c.put(at);                                    // push rax; mov rax, at
    c.put({0xf3, 0x44, 0x0f, 0x59, 0x10, 0x58});  // mulss xmm10, [rax]; pop rax
    c.leave(back);
    return c;
}

// How far from its middle a tile loads and unloads, metres.
struct Distances {
    float load{}, unload{};
    friend bool operator==(const Distances&, const Distances&) = default;
};
// The city's blocks load at 150 m and unload at 170. Nine tiles of another kind (the bridges and islands around it)
// do at 750 m to 4 km and keep theirs.
inline constexpr float blocksUpTo = 200;
inline Distances distances(Distances game, float load) {
    if (!(game.load > 0) || !(game.unload >= game.load) || game.load > blocksUpTo || !(load > game.load))
        return game;
    return {load, load + std::max(game.unload - game.load, load * .12f)};
}
// The blocks' distances as last set here, and the game's own they were set from.
struct Blocks {
    Distances set{}, game{};
};
// A tile's own distances, from what it has now. `set`: what it was last given here, `game`: what it had before that;
// both 0 for one not seen yet. What is not as set here the game has set, and is its own. But the game may list its
// tiles anew and leave them their distances: a tile not seen yet with what the blocks were given has that from here.
// Taken for its own, it would stay out at 300 m for the rest of the level, whatever the pools said.
inline Distances gameOwn(Distances now, Distances set, Distances game, const Blocks& last) {
    if (set.load > 0 && now == set)
        return game;
    return last.game.load > 0 && now == last.set ? last.game : now;
}

// What is loaded lives in pools of a fixed size (native_render_memory.hpp: ScenePools), and a full one crashes the
// game. So: farther out only while each is less than `farther` full, and back in from `most` on, which leaves room for
// the tiles that are loading by then. Twice the distance is about twice the models, lights and what is counted with
// them; the others grow by a tenth, and are fuller to begin with.
struct Pool {
    uintptr_t capacity, used; // where the game counts it
    float farther, most;
};
enum class Room : uint32_t { none, enough, plenty };
inline Room room(float share, const Pool& pool) {
    return share < pool.farther ? Room::plenty : share < pool.most ? Room::enough : Room::none;
}

// How far out the tiles load: from the game's distance to the farthest wanted, by what the frames leave time for.
// Each look is at about a second of frames.
struct Signs {
    uint32_t frames{}, waits{}; // the frames that kept to the headset's, and those of them that waited for it
    float spare{};              // how much of the time they waited, 0 to 1
    Room pools = Room::plenty;  // what the fullest of the scene's pools leaves
    bool memory = true;         // the card and the PC have some left
};
enum class Why : uint32_t { none, frames, pool, memory };
// Loading farther out costs the frames little: the same rides on December 31, on a busy PC, had 72 and 74 frames a
// second at the game's 150 m, and 84 and 78 at 300. And nearer than `enough` a block changes where it is plainly seen.
// So it goes out to there whatever the frames do, and they only decide what is beyond; a pool that is full, or no
// memory left, takes it in all the way.
class Ahead {
  public:
    static constexpr float step = 25, enough = 225, patience = 60, fullPatience = 120;
    float look(const Signs& s, float seconds, float game, float farthest) {
        farthest = std::max(farthest, game);
        const float least = std::clamp(enough, game, farthest);
        if (!(at_ >= game))
            at_ = game;
        at_ = std::min(at_, farthest);
        limitFor_ = std::max(0.f, limitFor_ - std::max(seconds, 0.f));
        const float limit = limitFor_ > 0 ? std::min(limit_, farthest) : farthest;
        if (s.pools == Room::none || !s.memory) {
            calm_ = late_ = 0;
            lower(s.memory ? Why::pool : Why::memory, 2 * step, game, fullPatience);
            return at_;
        }
        // In a menu, a load or a scene on the screen the frames tell nothing.
        if (s.frames < 20)
            return at_;
        const float waited = static_cast<float>(s.waits) / static_cast<float>(s.frames);
        // A fight or a load costs a moment; frames late for four seconds are late.
        late_ = waited < .25f ? late_ + 1 : 0;
        calm_ = waited >= .6f && s.spare >= .08f ? calm_ + 1 : 0;
        if (late_ >= 4) {
            late_ = 0;
            lower(Why::frames, step, least, patience);
        } else if (s.pools == Room::plenty && at_ < limit && (at_ < least || calm_ >= 2)) {
            calm_ = 0;
            at_ = std::min(at_ + step, at_ < least ? std::min(least, limit) : limit);
            ++raised_;
        }
        return at_;
    }
    float at() const { return at_; }
    uint32_t raised() const { return raised_; }
    uint32_t lowered() const { return lowered_; }
    Why why() const { return why_; } // the last time it came down

  private:
    void lower(Why why, float by, float least, float patient) {
        if (at_ <= least)
            return;
        limit_ = std::max(least, at_ - step);
        limitFor_ = patient;
        at_ = std::max(least, at_ - by);
        ++lowered_;
        why_ = why;
    }
    float at_{}, limit_{}, limitFor_{};
    int calm_{}, late_{};
    uint32_t raised_{}, lowered_{};
    Why why_{};
};

// SpidyCityAhead's argument, packed.
struct Wanted {
    float farthest{}; // metres; 0 the game's own distance
    bool fixed{};     // there at once, whatever the frames do (tools/probe_city.py)
    bool fades = true;
};
inline constexpr uint32_t farthestLeast = 150, farthestMost = 500, fixedBit = 1u << 16, noFadesBit = 1u << 17;
inline bool unpack(uint32_t packed, Wanted& out) {
    const uint32_t metres = packed & 0xffff;
    if ((metres && (metres < farthestLeast || metres > farthestMost)) || packed & ~(0xffff | fixedBit | noFadesBit))
        return false;
    out = {static_cast<float>(metres), (packed & fixedBit) != 0, !(packed & noFadesBit)};
    return true;
}
// 300 m: a building changes two blocks farther off, at half the size.
inline constexpr uint32_t defaultWanted = 300;

// SpidyCityData, for the session's report and probes.
struct Data {
    // features: 1 the fades, 2 the tiles' distances, where the game's code reads as native_city.cpp expects it.
    uint32_t magic = 0x59544943 /* CITY */, version = 1, bytes = sizeof(Data), features{};
    int64_t sequence{};
    uint32_t wanted = defaultWanted; // as SpidyCityAhead has it
    float fade = fadeSeconds;
    float gameLoad{}, gameUnload{}, load{}, unload{}; // a block's distances, metres: the game's, and now
    uint32_t tiles{}, blocks{};                       // in the level, and those of them that are blocks
    uint32_t asked{}, there{}, mostAsked{};           // tiles the game wants loaded, those that are, the most wanted
    uint32_t raised{}, lowered{}, why{};              // Ahead's
    // Tiles that finished loading: how many, how long they took from being wanted, seconds, and how far the player
    // was from the middle of each by then, metres: in all (for the means), and the longest and the nearest.
    uint32_t loads{};
    float took{}, tookMost{}, farOff{}, farOffLeast{};
    // Ahead's last look; how full the scene's fullest pool was, 0 to 1, and which it is (native_city.cpp: pools).
    float waited{}, spare{}, pool{};
    uint32_t freeVideo{}, freeMemory{}; // MB
    uint32_t restored{};                // 1 once the tiles have the game's own distances back
    uint32_t fullest{};
};
static_assert(sizeof(Data) == 128);

// In the game (src/native_city.cpp).
// The hooks, made but not on: the caller turns them on and off with its own. Null, all or some of them, where the
// game's code is not the one known here.
std::array<void*, 4> makeHooks(uintptr_t base);
void started(bool fades, bool tiles); // which of them are on: the first three, and the fourth
struct Frame {
    bool eyes{};         // both eyes render
    uintptr_t leftEye{}; // its view
    uint64_t frames{}, waits{}, waitedUs{}; // native_pace::Data's
};
void frame(const Frame& now); // the game's main thread, before a frame's render jobs
// How far off a loaded building is drawn whole, given how far it would be without this, metres: as far as tiles load.
float reach(float without);
void stop(); // the game's own distances and fades again; the hooks are still on, and the eyes at rest
} // namespace spidy::native_city
