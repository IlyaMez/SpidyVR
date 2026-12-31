#pragma once
// What the player sees, where the game asks for it (the hooks: src/stereo_probe.cpp).
//
// Its scripts, photos, rescues and prompts ask the game's own view how much of a thing is in sight: 1890880 takes
// the question, that view's render job draws the thing against the scene's depth and counts, and 188e4e0 has the
// count of one of the last three frames. In VR that view rests (restGameView), so nothing was ever counted and
// every answer was "not seen": a lesson that waits for a look never went on, a photo had something in its way.
// Every view has its own questions (view +1df0), the eyes too, so the left eye answers while the game's view rests.
//
// A script that asks whether the player looks at something draws a line: its direction is the view's, in VR the
// head's, but it starts at the game's camera, some two metres behind and above the head. Its checks get a Looker
// for the player instead, whose line starts at the eyes.
#include <cstddef>
#include <cstdint>

namespace spidy::native_sight {
enum Part : uint32_t { questions = 1, looks = 2 };
// SpidySightData, for probes and the session's report.
struct Data {
    uint32_t magic = 0x54484753 /* SGHT */, version = 1, bytes = sizeof(Data);
    uint32_t on{}, mode = questions | looks, reserved{}; // Parts in place, and those wanted (SpidySight)
    volatile int64_t asked{}, taken{};             // things the left eye was asked about; those in its picture
    volatile int64_t lookups{}, answers{}, seen{}; // counts asked for, those there were, and those above 0
    volatile int64_t boxes{};                      // a photo's boxes
    volatile int64_t lines{};                      // looks that started at the eyes
};
static_assert(sizeof(Data) == 80);
// Stands in for the player's record in a look's check, which reads only this from it: the record's table of
// components (+80, +88 entries of a type and a component; 16799a0), there HeroSyncedCameraData, and the line's start,
// the place of the component's owner (+8, *, *, +30; 1676930) plus the camera's offset from it (+54).
class Looker {
public:
    Looker(uintptr_t cameraType, const float* eyes) : found{cameraType, &component} {
        for (int i = 0; i < 3; ++i)
            instance.place[i] = eyes[i];
        component.owner = &owner;
        player.components = &found;
    }
    Looker(const Looker&) = delete;
    Looker& operator=(const Looker&) = delete;
    void* record() {
        return &player;
    }

private:
    struct Instance {
        uint8_t before[0x30]{};
        float place[4]{};
    };
    struct Component {
        uint8_t before[8]{};
        Instance** owner{};
        uint8_t between[0x44]{};
        float camera[3]{};
        uint8_t after[0x20]{};
    };
    struct Entry {
        uintptr_t type{};
        Component* component{};
    };
    struct Record {
        uint8_t before[0x80]{};
        Entry* components{};
        uint16_t count = 1;
        uint8_t after[0x36]{};
    };
    static_assert(offsetof(Instance, place) == 0x30 && offsetof(Component, owner) == 8 &&
                  offsetof(Component, camera) == 0x54 && offsetof(Record, components) == 0x80 &&
                  offsetof(Record, count) == 0x88);
    Instance instance;
    Instance* owner = &instance;
    Component component;
    Entry found;
    Record player;
};
} // namespace spidy::native_sight
