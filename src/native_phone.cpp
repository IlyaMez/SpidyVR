// The phone in the hero's hand, in the game (native_phone.hpp).
#include "spidy/native_phone.hpp"
#include "spidy/diag_log.hpp"
#include "spidy/native_body.hpp"
#include "spidy/native_eye_gpu.hpp"
#include "spidy/native_hud.hpp"
#include "spidy/native_order.hpp"
#include "spidy/phone_grip.hpp"
#include "spidy/phone_renderer.hpp"
#include "spidy/phone_screen.hpp"
#include <MinHook.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>
#include <windows.h>
using Microsoft::WRL::ComPtr;
using namespace spidy;
extern "C" {
__declspec(dllexport) native_phone::Data SpidyPhoneData;
}
namespace {
using native_phone::Skip;
uintptr_t base{};
std::atomic<bool> wanted{};
std::atomic<int> drawing{};
HANDLE thread{}, quit{}, work{};
SRWLOCK dataLock = SRWLOCK_INIT, showLock = SRWLOCK_INIT, poseLock = SRWLOCK_INIT, eyesLock = SRWLOCK_INIT;

// A frame's steps: each view has a list for every stage of its picture, of entries {order and command, argument},
// and the game's render thread calls the command's handler with those of a kind that follow each other. Most ids
// have a handler of the game's; this one has none. Of the stages, the one behind the last of the scene's surfaces
// and before all that reads them ("Debug Depth") runs in every frame, for the game has steps of its own in it.
struct Entry {
    uint64_t order;
    void* argument;
};
static_assert(sizeof(Entry) == 16);
constexpr uint32_t command = 0xfe, knownCommand = 0x88; // the second's handler tells that the table is the one
constexpr uintptr_t handlers = 0x7a2d1a8, names = 0x7a2d9b8, knownHandler = 0x18490d0;
constexpr uintptr_t enqueue = 0x187e130, stage = 0x1380;
// The HUD is drawn on an image of its own, emptied before it ("Srgb Overlay Setup", knownCommand) and laid over the
// eye in the end ("Tone Mapping and AA"). Behind the last that draws on it there is a stage the game leaves empty
// ("Debug 2D"): there it is emptied again where the phone is.
constexpr uint32_t behindCommand = 0xfd;
constexpr uintptr_t behindStage = 0x15d0, overlay = 0x7a2f098;
constexpr unsigned char enqueueBytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c,
                                          0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
// The end of a frame's preparation: every pose is in the skins' cache, as the GPU is to have it. The cache's records
// lie in a table by the actor's index in it, each with its number and, behind it, a matrix a joint: from the pose
// the mesh was made in to the pose it is in, points as rows, in the actor's own space.
constexpr uintptr_t skinsDone = 0x1787e90;
constexpr unsigned char skinsDoneBytes[] = {0x48, 0x89, 0x54, 0x24, 0x10, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x55,
                                            0x53, 0x56, 0x57, 0x41, 0x54, 0x48, 0x8d, 0xac, 0x24, 0x50};
constexpr uintptr_t skinTable = 0x10, skinCount = 0x18, skinJoints = 2, skinMatrices = 0xc;
constexpr uintptr_t actorIndex = 0x86, actorNumber = 0x64, actorModel = 0x88, actorPose = 0xd8, actorShift = 0x40,
                    actorBias = 0x98, modelFlags = 0x40, modelSkeleton = 0x200, skeletonInverse = 0x20;
constexpr uint32_t shifted = 1u << 23; // of the model's flags: its matrices are relative to a point of the actor's
// The render job of the view being drawn: its camera's place and matrices, this frame's (with the frame's jitter and
// without) and the one's before, where on its images it lies, and its buffers. Points are rows, relative to the camera.
constexpr uintptr_t renderJob = 0x7a2e6b0, jobCamera = 0x30, jobClip = 0x140, jobStill = 0x180, jobJitter = 0x428,
                    jobPart = 0x440, jobCameraBefore = 0x560, jobClipBefore = 0x6b0, jobBuffers = 0x1640;
// Of its buffers' target sets, the surfaces' with their motion ("kMrtGBufferVel"): its images and its size.
constexpr uintptr_t surfaces = 0x3e90, setImages = 0x88, setDepth = 0x188, setCount = 0x1c8, setSize = 0x1cc;
constexpr uintptr_t textureClass = 0x4e56c80;
constexpr uint64_t patience = 45; // frames without it before the drawing over the eyes takes the phone back

// One eye of one frame it is to be in: from the game's main thread to its render thread.
struct Step {
    uint64_t generation{};
    unsigned eye{};
    int hand{};
    float share{}, lit{};
    uintptr_t hero{};
    Skip skip = native_phone::noPose;
    uint32_t detail = 1;
    // The phone in the hero's own space and he in the world, in this frame and in the one before.
    Mat4 phone{}, stands{}, phoneBefore{}, stoodBefore{};
};
std::array<Step, 32> steps; // more frames than the game has under way
unsigned nextStep{};        // main thread
std::vector<Step*> waiting; // poseLock: those of the frame being prepared
struct Pose16 {
    uint64_t generation{};
    uintptr_t hero{};
    int hand = -1;
    Mat4 phone{}, stands{};
};
Pose16 poseNow, poseBefore; // poseLock
native_phone::Finger tipNow; // poseLock

// One eye's drawing: from the render thread to the one that hands the game's lists to the GPU.
struct Order {
    uint64_t generation{};
    unsigned eye{};
    PhoneRenderer::Scene scene;
    PhoneRenderer::Body body;
    Mat4 still{};
    float light{};
    std::atomic<bool> waiting{};
};
std::array<Order, native_gpu::intoSlots> orders;
struct Panel {
    uint64_t generation{};
    unsigned eye{};
    ID3D12Resource* image{};
    std::atomic<bool> waiting{};
};
std::array<Panel, native_gpu::intoSlots> panels;
// The eyes as they were last drawn, for the light of the screen (eyesLock).
struct Drawn {
    uint64_t generation{};
    bool there{};
    Mat4 still{}, scene{};
    float light{};
} eyes[2];

native_phone::Show shown;                   // showLock
uint64_t shownMs{};                         // showLock
std::atomic<uint64_t> askedFrom{}, seenAt{}; // the generation it was first to be in, and the last it was in
std::atomic<bool> gaveUp{};
PhoneRenderer renderer;
enum class Shapes : int { making, ready, failed };
std::atomic<Shapes> shapes{Shapes::making};
std::atomic<uint64_t> roomFor{}; // width << 32 | height, asked for by the render thread

using SkinsDone = uintptr_t(__fastcall*)(uintptr_t, void*, uint32_t);
SkinsDone originalSkinsDone{};
void* skinsHook{};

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
uintptr_t pointer(uintptr_t p) {
    uintptr_t v{};
    read(p, &v, sizeof(v));
    return v;
}
template <size_t n> bool entry(uintptr_t rva, const unsigned char (&expected)[n]) {
    unsigned char b[n]{};
    return read(base + rva, b, n) && !std::memcmp(b, expected, n);
}
double seconds() {
    LARGE_INTEGER clock{}, frequency{};
    QueryPerformanceCounter(&clock);
    QueryPerformanceFrequency(&frequency);
    return static_cast<double>(clock.QuadPart) / static_cast<double>(frequency.QuadPart);
}
uint32_t micros(double from) {
    return static_cast<uint32_t>((seconds() - from) * 1e6);
}
template <class F> void publish(F&& change) {
    AcquireSRWLockExclusive(&dataLock);
    InterlockedIncrement64(&SpidyPhoneData.sequence);
    change(SpidyPhoneData);
    InterlockedIncrement64(&SpidyPhoneData.sequence);
    ReleaseSRWLockExclusive(&dataLock);
}
// Whether there is anything of it to draw (showLock).
bool isOut() {
    return (shown.hand == 0 || shown.hand == 1) && shown.share > 0 && GetTickCount64() - shownMs < native_phone::lease;
}
// How an eye went. Out of its view it is as much there as in it.
void note(uint64_t generation, Skip skip, uint32_t detail = 0) {
    static std::atomic<uint32_t> last{~0u};
    if (skip == native_phone::inHand || skip == native_phone::outOfView)
        for (auto at = seenAt.load(); at < generation && !seenAt.compare_exchange_weak(at, generation);)
            ;
    publish([&](native_phone::Data& d) {
        d.skip = skip;
        d.detail = detail;
    });
    const uint32_t word = skip | detail << 8;
    if (last.exchange(word) != word && skip != native_phone::outOfView)
        diag_log::writef("phone in the hand: %s (%u, %#x) %s", skip == native_phone::inHand ? "there" : "not there",
                         static_cast<uint32_t>(skip), detail,
                         skip == native_phone::noShapes || skip == native_phone::noDraw ? renderer.why() : "");
}
bool sound(const Mat4& m) {
    return std::all_of(m.begin(), m.end(), [](float v) { return std::isfinite(v) && std::abs(v) < 1e7f; });
}
Vec3 row(const Mat4& m, int r) {
    return {m[r * 4], m[r * 4 + 1], m[r * 4 + 2]};
}
Vec3 turned(const Mat4& m, Vec3 v) {
    return row(m, 0) * v.x + row(m, 1) * v.y + row(m, 2) * v.z;
}
Mat4 rows(Vec3 x, Vec3 y, Vec3 z, Vec3 at) {
    return {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, at.x, at.y, at.z, 1};
}
// What undoes a matrix of three axes and a place, whatever the axes' lengths. False when nothing does.
bool undone(const Mat4& m, Mat4& out) {
    const Vec3 x = row(m, 0), y = row(m, 1), z = row(m, 2), at = row(m, 3);
    const Vec3 a = cross(y, z), b = cross(z, x), c = cross(x, y);
    const float size = dot(x, a);
    if (!(std::abs(size) > 1e-9f))
        return false;
    const Vec3 r0{a.x / size, b.x / size, c.x / size}, r1{a.y / size, b.y / size, c.y / size},
        r2{a.z / size, b.z / size, c.z / size};
    out = rows(r0, r1, r2, -(r0 * at.x + r1 * at.y + r2 * at.z));
    return true;
}

// The joint of the hero's in the frame the GPU is to draw, in his own space: his skin's matrix of it, the pose the
// mesh was made in taken out. Where the cache has none of him, the pose as last made. 0, or what is missing.
uint32_t jointIn(uintptr_t cache, uintptr_t hero, int joint, Mat4& out, float& apart) {
    const auto model = pointer(hero + actorModel), skeleton = pointer(model + modelSkeleton);
    uint16_t count{}, index{};
    if (!skeleton || !read(skeleton + 2, &count, 2) || joint < 0 || joint >= count)
        return 2;
    Mat4 made{};
    const bool posed = read(pointer(hero + actorPose) + joint * 64ull, &made, sizeof(made)) && sound(made);
    uint32_t number{}, most{}, flags{};
    struct {
        uint32_t unused, number;
        uintptr_t record;
    } slot{};
    uint16_t joints{};
    int32_t offset{};
    Mat4 skin{}, bound{}, freed{};
    const bool cached =
        read(hero + actorIndex, &index, 2) && read(hero + actorNumber, &number, 4) &&
        read(cache + skinCount, &most, 4) && index < most &&
        read(pointer(cache + skinTable) + index * sizeof(slot), &slot, sizeof(slot)) && slot.number == number &&
        slot.record && read(slot.record + skinJoints, &joints, 2) && joint < joints &&
        read(slot.record + skinMatrices, &offset, 4) && offset > 0 &&
        read(slot.record + offset + joint * 64ull, &skin, sizeof(skin)) && sound(skin) &&
        read(pointer(skeleton + skeletonInverse) + joint * 64ull, &bound, sizeof(bound)) && sound(bound) &&
        undone(bound, freed);
    if (cached) {
        out = multiply(freed, skin);
        Vec3 from{};
        if (read(model + modelFlags, &flags, 4) && (flags & shifted) && read(hero + actorShift, &from, sizeof(from)))
            for (int i = 0; i < 3; ++i)
                out[12 + i] += (&from.x)[i];
        apart = posed ? length(row(out, 3) - row(made, 3)) : 0;
        if (sound(out) && apart < .25f)
            return 0;
    }
    if (!posed)
        return 3;
    out = made;
    return 0;
}
// The phone in the hand that holds it, in the hero's own space.
uint32_t held(uintptr_t cache, uintptr_t hero, int hand, Mat4& out) {
    native_body::HandJoint known;
    if (!native_body::handJoint(hand, known))
        return 1;
    Mat4 joint{};
    float apart{};
    if (const auto missing = jointIn(cache, hero, known.joint, joint, apart))
        return missing;
    const auto lies = phone_grip::lie({known.fingers, known.palm, known.thumb});
    // Straight and of its own size whatever the joint's.
    const Vec3 z = normalized(turned(joint, lies.out));
    Vec3 y = turned(joint, lies.up), x = turned(joint, lies.right);
    y = normalized(y - z * dot(y, z));
    x = normalized(x - z * dot(x, z) - y * dot(x, y));
    out = rows(x, y, z, row(joint, 3) + turned(joint, lies.centre));
    publish([&](native_phone::Data& d) { d.apart = apart; });
    return sound(out) && length(x) > .5f && length(y) > .5f && length(z) > .5f ? 0u : 4u;
}
// The tip of the other hand's index finger, in the phone's own frame.
native_phone::Finger pointed(uintptr_t cache, uintptr_t hero, int hand, const Mat4& phone, uint64_t generation) {
    native_phone::Finger out{generation, false, {}};
    native_body::HandJoint known;
    Mat4 tip{};
    float apart{};
    if (!native_body::handJoint(hand, known) || known.tip < 0 || jointIn(cache, hero, known.tip, tip, apart))
        return out;
    const Vec3 off = row(tip, 3) - row(phone, 3);
    out.at = {dot(off, row(phone, 0)), dot(off, row(phone, 1)), dot(off, row(phone, 2)) - known.back};
    out.seen = finite(out.at) && length(out.at) < 3;
    if (out.seen)
        publish([&](native_phone::Data& d) {
            d.tip[0] = out.at.x;
            d.tip[1] = out.at.y;
            d.tip[2] = out.at.z;
            d.stopped = known.back;
            ++d.fingers;
        });
    return out;
}
uintptr_t __fastcall skinsAreDone(uintptr_t cache, void* memory, uint32_t size) {
    const auto result = originalSkinsDone(cache, memory, size);
    AcquireSRWLockExclusive(&poseLock);
    for (Step* s : waiting) {
        if (poseNow.generation != s->generation || poseNow.hand != s->hand || poseNow.hero != s->hero) {
            Pose16 next{s->generation, s->hero, s->hand, {}, {}};
            const auto missing = held(cache, s->hero, s->hand, next.phone);
            if (missing || !read(s->hero, &next.stands, sizeof(next.stands)) || !sound(next.stands)) {
                s->skip = missing == 1 ? native_phone::noHand : native_phone::noPose;
                s->detail = missing ? missing : 5;
                continue;
            }
            poseBefore = poseNow;
            poseNow = next;
            tipNow = pointed(cache, s->hero, 1 - s->hand, next.phone, s->generation);
        }
        const bool moved = poseBefore.generation + 1 == s->generation && poseBefore.hero == s->hero &&
                           poseBefore.hand == s->hand;
        const auto& was = moved ? poseBefore : poseNow;
        s->phone = poseNow.phone;
        s->stands = poseNow.stands;
        s->phoneBefore = was.phone;
        s->stoodBefore = was.stands;
        s->skip = native_phone::inHand;
        s->detail = 0;
    }
    waiting.clear();
    ReleaseSRWLockExclusive(&poseLock);
    return result;
}

bool describe(ID3D12Resource* image, D3D12_RESOURCE_DESC& desc) {
    __try {
        desc = image->GetDesc();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// The images of the surfaces' set: 0, or which is not as known here and how it differs.
uint32_t images(uintptr_t set, ID3D12Resource* out[5], uint32_t size[2], uint32_t formats[5]) {
    static constexpr DXGI_FORMAT kinds[5][2] = {
        {DXGI_FORMAT_R16G16B16A16_UINT, DXGI_FORMAT_R16G16B16A16_TYPELESS},
        {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_TYPELESS},
        {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_TYPELESS},
        {DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R16G16_TYPELESS},
        {DXGI_FORMAT_D32_FLOAT_S8X24_UINT, DXGI_FORMAT_R32G8X24_TYPELESS}};
    uint32_t count{};
    if (!read(set + setCount, &count, 4) || count != 4)
        return 0x50 | std::min(count, 15u);
    if (!read(set + setSize, size, 8) || size[0] < 64 || size[1] < 64 || size[0] > 16384 || size[1] > 16384)
        return 0x60;
    for (uint32_t i = 0; i < 5; ++i) {
        const auto texture = pointer(set + (i < 4 ? setImages + 0x20ull * i : setDepth));
        if (!texture || pointer(texture) != base + textureClass)
            return i << 4 | 1;
        out[i] = reinterpret_cast<ID3D12Resource*>(pointer(pointer(texture + 0x38)));
        D3D12_RESOURCE_DESC d{};
        if (!out[i] || !describe(out[i], d))
            return i << 4 | 2;
        formats[i] = d.Format;
        if (d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.SampleDesc.Count != 1 || d.DepthOrArraySize != 1 ||
            d.MipLevels != 1)
            return i << 4 | 3;
        if (d.Width != size[0] || d.Height != size[1])
            return i << 4 | 4;
        if (d.Format != kinds[i][0] && d.Format != kinds[i][1])
            return i << 4 | 5;
        if (!(d.Flags & (i < 4 ? D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET : D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL)))
            return i << 4 | 6;
    }
    return 0;
}
// The game's submission thread, once everything before it is on the GPU's queue.
void __fastcall laid(void* argument) {
    auto& o = *static_cast<Order*>(argument);
    if (wanted) {
        const auto from = seconds();
        const auto& c = o.scene;
        const native_gpu::Into into[] = {
            {c.surface}, {c.diffuse}, {c.distance}, {c.motion}, {c.depth, D3D12_RESOURCE_STATE_DEPTH_WRITE}};
        const auto over = native_gpu::drawInto(into, [&](ID3D12GraphicsCommandList* list, unsigned) {
            return renderer.body(list, o.eye, o.scene, o.body, native_gpu::turn);
        });
        const bool there = over == native_gpu::Over::drawn;
        AcquireSRWLockExclusive(&eyesLock);
        eyes[o.eye] = {o.generation, there, o.still, o.body.clip, o.light};
        ReleaseSRWLockExclusive(&eyesLock);
        if (there)
            publish([&](native_phone::Data& d) {
                ++d.bodies;
                d.bodyMicros = micros(from);
            });
        note(o.generation,
             there                                ? native_phone::inHand
             : over == native_gpu::Over::nothing  ? native_phone::outOfView
                                                  : native_phone::noDraw,
             there || over == native_gpu::Over::nothing ? 0 : static_cast<uint32_t>(over));
    }
    o.waiting = false;
    --drawing;
}
// An eye's step, on the game's render thread: its images and its camera, and the order to draw into them.
void draw(const Step& s) {
    using namespace native_phone;
    const auto from = seconds();
    if (s.skip != inHand)
        return note(s.generation, s.skip, s.detail);
    const auto job = pointer(base + renderJob);
    uint32_t size[2]{}, formats[5]{};
    ID3D12Resource* own[5]{};
    const auto buffers = pointer(job + jobBuffers);
    const auto wrong = buffers ? images(buffers + surfaces, own, size, formats) : 0x70;
    Vec3 camera{}, cameraBefore{};
    float jitter[2]{}, part[4]{};
    Mat4 clip{}, still{}, clipBefore{};
    if (wrong || !read(job + jobCamera, &camera, sizeof(camera)) ||
        !read(job + jobCameraBefore, &cameraBefore, sizeof(cameraBefore)) ||
        !read(job + jobClip, &clip, sizeof(clip)) || !read(job + jobStill, &still, sizeof(still)) ||
        !read(job + jobClipBefore, &clipBefore, sizeof(clipBefore)) || !read(job + jobJitter, jitter, sizeof(jitter)) ||
        !read(job + jobPart, part, sizeof(part)) || !sound(clip) || !sound(still) || !finite(camera))
        return note(s.generation, noImages, wrong ? wrong : 0x80);
    if (!(part[0] >= 0) || !(part[1] >= 0) || !(part[2] >= 64) || !(part[3] >= 64) ||
        part[0] + part[2] > static_cast<float>(size[0]) + .5f || part[1] + part[3] > static_cast<float>(size[1]) + .5f)
        return note(s.generation, noImages, 0x90);
    const native_gpu::Into into[] = {
        {own[0]}, {own[1]}, {own[2]}, {own[3]}, {own[4], D3D12_RESOURCE_STATE_DEPTH_WRITE}};
    const auto state = shapes.load();
    if (state == Shapes::failed)
        return note(s.generation, noShapes);
    if (state != Shapes::ready || !renderer.ready(size[0], size[1])) {
        // Meanwhile the images' states are learnt.
        native_gpu::follow(into);
        const auto wide = static_cast<uint64_t>(size[0]) << 32 | size[1];
        if (roomFor.exchange(wide) != wide)
            SetEvent(work);
        return note(s.generation, preparing);
    }
    // From the phone's own space to the world about the camera, as the game has the hero's skin there.
    const auto about = [](const Mat4& phone, const Mat4& stands, Vec3 eye) {
        Mat4 place = stands;
        for (int i = 0; i < 3; ++i) {
            place[i * 4 + 3] = 0;
            place[12 + i] -= (&eye.x)[i];
        }
        place[15] = 1;
        return multiply(phone, place);
    };
    const Mat4 here = about(s.phone, s.stands, camera), was = about(s.phoneBefore, s.stoodBefore, cameraBefore);
    // The frame before with this one's jitter, as the game has it for what its surfaces moved.
    const Mat4 shifted4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, jitter[0], jitter[1], 0, 1};
    const auto free = std::find_if(orders.begin(), orders.end(), [](const Order& o) { return !o.waiting; });
    if (free == orders.end())
        return note(s.generation, noDraw, static_cast<uint32_t>(native_gpu::Over::busy));
    const auto queue = native_order::tasks(base);
    if (!queue)
        return note(s.generation, noDraw, 0xfe);
    free->generation = s.generation;
    free->eye = s.eye;
    free->scene = {own[0], own[1], own[2], own[3], own[4], part[0], part[1], part[2], part[3]};
    free->body = {multiply(here, clip),
                  sound(clipBefore) ? multiply(was, multiply(clipBefore, shifted4)) : multiply(here, clip),
                  normalized(row(here, 0)),
                  normalized(row(here, 1)),
                  normalized(row(here, 2)),
                  s.share,
                  static_cast<uint32_t>(s.generation)};
    free->still = multiply(here, still);
    free->light = s.lit;
    free->waiting = true;
    ++drawing;
    if (!native_order::after(base, queue, laid, &*free)) {
        free->waiting = false;
        --drawing;
        return note(s.generation, noDraw, 0xff);
    }
    int16_t bias{};
    uint32_t flags{};
    if (!read(s.hero + actorBias, &bias, 2) || !read(s.hero + 0x80, &flags, 4) || !(flags & 1u << 26))
        bias = 0;
    publish([&](Data& d) {
        d.width = size[0];
        d.height = size[1];
        std::copy(std::begin(formats), std::end(formats), d.formats);
        d.bias = bias;
        d.stepMicros = micros(from);
        if (!s.eye) {
            const auto& m = free->body.clip;
            d.metres = m[15];
            d.x = (m[12] / m[15] * .5f + .5f) * part[2] + part[0];
            d.y = (.5f - m[13] / m[15] * .5f) * part[3] + part[1];
        }
    });
}
void __fastcall handle(Entry* entries, int count) {
    if (!wanted)
        return;
    for (int i = 0; i < count; ++i) {
        const auto* step = static_cast<const Step*>(entries[i].argument);
        if (step >= steps.data() && step < steps.data() + steps.size())
            draw(*step);
    }
}
// The HUD taken off it: why the last eye's was not.
enum Uncovered : uint32_t { taken, noPhone, noPanel, unknownPanel, noOrder, notDrawn = 0x100 }; // + native_gpu::Over
void noteBehind(uint32_t why, uint32_t format = 0) {
    static std::atomic<uint32_t> last{taken};
    publish([&](native_phone::Data& d) {
        d.behind += why == taken;
        d.panel = why;
        if (format)
            d.panelFormat = format;
    });
    if (last.exchange(why) != why)
        diag_log::writef("phone in the hand: the HUD %s (%#x, format %u)", why == taken ? "behind it" : "as it was",
                         why, SpidyPhoneData.panelFormat);
}
void __fastcall laidBehind(void* argument) {
    auto& p = *static_cast<Panel*>(argument);
    if (wanted) {
        AcquireSRWLockShared(&eyesLock);
        const Drawn e = eyes[p.eye];
        ReleaseSRWLockShared(&eyesLock);
        if (e.generation != p.generation || !e.there) {
            noteBehind(noPhone);
        } else {
            const native_gpu::Into into[] = {{p.image}};
            const auto over = native_gpu::drawInto(
                into, [&](ID3D12GraphicsCommandList* list, unsigned) { return renderer.hide(list, p.image, e.still); });
            noteBehind(over == native_gpu::Over::drawn ? taken : notDrawn + static_cast<uint32_t>(over));
        }
    }
    p.waiting = false;
    --drawing;
}
// An eye's second step: the image its HUD is on, and the order to empty it where the phone is.
void drawBehind(const Step& s) {
    // Coming and going, it is not there enough to hide anything.
    if (s.skip != native_phone::inHand || s.share < .5f)
        return;
    uint32_t size[2]{};
    const auto set = base + overlay, texture = pointer(set + setImages);
    D3D12_RESOURCE_DESC d{};
    if (!read(set + setSize, size, 8) || !size[0] || !size[1] || !texture || pointer(texture) != base + textureClass)
        return noteBehind(noPanel);
    auto* const image = reinterpret_cast<ID3D12Resource*>(pointer(pointer(texture + 0x38)));
    if (!image || !describe(image, d) || d.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || d.Width != size[0] ||
        d.Height != size[1] || d.SampleDesc.Count != 1 || d.DepthOrArraySize != 1 || d.MipLevels != 1 ||
        !(d.Flags & D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET))
        return noteBehind(unknownPanel, d.Format);
    publish([&](native_phone::Data& data) { data.panelFormat = d.Format; });
    const auto free = std::find_if(panels.begin(), panels.end(), [](const Panel& p) { return !p.waiting; });
    const auto queue = native_order::tasks(base);
    if (free == panels.end() || !queue)
        return noteBehind(noOrder);
    free->generation = s.generation;
    free->eye = s.eye;
    free->image = image;
    free->waiting = true;
    ++drawing;
    if (!native_order::after(base, queue, laidBehind, &*free)) {
        free->waiting = false;
        --drawing;
        noteBehind(noOrder);
    }
}
void __fastcall handleBehind(Entry* entries, int count) {
    if (!wanted)
        return;
    for (int i = 0; i < count; ++i) {
        const auto* step = static_cast<const Step*>(entries[i].argument);
        if (step >= steps.data() && step < steps.data() + steps.size())
            drawBehind(*step);
    }
}
// Its lit screen, on the thread that has the finished pair (native_gpu::PairInk).
bool litIn(uint64_t generation) {
    AcquireSRWLockShared(&eyesLock);
    const bool lit = std::any_of(std::begin(eyes), std::end(eyes), [&](const Drawn& e) {
        return e.generation == generation && e.there && e.light > 0;
    });
    ReleaseSRWLockShared(&eyesLock);
    return lit && renderer.pictured();
}
void light(const native_gpu::Pair& pair) {
    AcquireSRWLockShared(&eyesLock);
    const Drawn both[2] = {eyes[0], eyes[1]};
    ReleaseSRWLockShared(&eyesLock);
    uint32_t drawn{};
    for (unsigned eye = 0; eye < 2; ++eye) {
        const auto& e = both[eye];
        if (e.generation == pair.generation && e.there && e.light > 0)
            drawn += renderer.screen(pair.list, pair.slot, eye, pair.eyes[eye], pair.width, pair.height,
                                     {e.still, e.scene, e.light, seconds(), pair.fence});
    }
    publish([&](native_phone::Data& d) { d.screens += drawn; });
}
constexpr native_gpu::PairInk ink{litIn, light};

// Spidy's own thread: makes the shapes, the shaders and the room, and brings the screen's pictures to the GPU.
DWORD WINAPI carry(void*) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    const HANDLE events[] = {quit, work};
    uint64_t there{}, usedMs{}; // the picture on the GPU, and when it was last wanted
    bool away = true;
    for (;;) {
        if (WaitForMultipleObjects(2, events, FALSE, away ? 250 : 100) == WAIT_OBJECT_0)
            return 0;
        if (shapes == Shapes::making)
            if (const auto device = native_gpu::gameDevice())
                shapes = renderer.prepare(device.Get()) ? Shapes::ready : Shapes::failed;
        if (shapes != Shapes::ready)
            continue;
        if (const auto size = roomFor.exchange(0))
            renderer.room(static_cast<unsigned>(size >> 32), static_cast<unsigned>(size));
        AcquireSRWLockShared(&showLock);
        const bool out = isOut();
        const auto picture = shown.picture;
        ReleaseSRWLockShared(&showLock);
        const auto now = GetTickCount64();
        if (out) {
            away = false;
            usedMs = now;
            if (!picture || picture->serial == there)
                continue;
            const auto sent = seconds();
            if (!renderer.picture(picture->pixels, PhonePainter::width, PhonePainter::height, seconds(),
                                  native_gpu::passed)) {
                // The last ones are still on their way to the eyes: again in a frame.
                Sleep(10);
                SetEvent(work);
                continue;
            }
            there = picture->serial;
            publish([&](native_phone::Data& d) {
                ++d.pictures;
                d.paintMicros = picture->micros;
                d.pictureMicros = micros(sent);
            });
        } else if (!away && now - usedMs > 1000) {
            // Put away: the game's barriers are followed no longer, and soon a game under way has the memory back.
            away = true;
            native_gpu::endOver();
        } else if (away && there && now - usedMs > 20000) {
            renderer.rest();
            there = 0;
        }
    }
}
} // namespace

void* native_phone::makeHook(uintptr_t imageBase) {
    if (skinsHook)
        return skinsHook;
    base = imageBase;
    // The table's slots are free, and the table is the one it is taken for.
    const auto free = [](uint32_t id) { return !pointer(base + handlers + id * 8) && !pointer(base + names + id * 8); };
    if (!base || !entry(skinsDone, skinsDoneBytes) || !entry(enqueue, enqueueBytes) || !native_order::known(base) ||
        pointer(base + handlers + knownCommand * 8) != base + knownHandler || !free(command) || !free(behindCommand))
        return nullptr;
    void* const at = reinterpret_cast<void*>(base + skinsDone);
    if (MH_CreateHook(at, reinterpret_cast<void*>(skinsAreDone), reinterpret_cast<void**>(&originalSkinsDone)) == MH_OK)
        skinsHook = at;
    return skinsHook;
}
uint32_t native_phone::start(uintptr_t imageBase) {
    if (wanted || thread || !skinsHook || base != imageBase)
        return wanted ? 0 : 9901;
    uint32_t result{};
    quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    work = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (quit && work) {
        // They stay for as long as the game runs: a step on its way always finds its handler.
        const auto known = [](uint32_t id, const char* name, void(__fastcall * handler)(Entry*, int)) {
            *reinterpret_cast<const char* volatile*>(base + names + id * 8) = name;
            *reinterpret_cast<void(__fastcall* volatile*)(Entry*, int)>(base + handlers + id * 8) = handler;
        };
        known(command, "SpidyPhone", handle);
        known(behindCommand, "SpidyPhoneBehind", handleBehind);
        wanted = true;
        native_gpu::inkPairs(&ink);
        thread = CreateThread(nullptr, 0, carry, nullptr, 0, nullptr);
    } else {
        result = 9902;
    }
    publish([&](Data& d) { d.status = result ? failed : on; });
    return result;
}
void native_phone::stop() {
    if (!wanted)
        return;
    wanted = false;
    native_gpu::inkPairs(nullptr);
    for (int i = 0; i < 200 && drawing; ++i)
        Sleep(5);
    if (thread) {
        SetEvent(quit);
        WaitForSingleObject(thread, 3000);
        CloseHandle(thread);
        thread = nullptr;
    }
    native_gpu::endOver();
    publish([](Data& d) { d.status = stopped; });
}
void native_phone::show(const Show& next) {
    if (!wanted)
        return;
    AcquireSRWLockExclusive(&showLock);
    const bool news = next.share > 0 && (!(shown.share > 0) || next.picture != shown.picture);
    shown = next;
    shownMs = GetTickCount64();
    ReleaseSRWLockExclusive(&showLock);
    if (news)
        SetEvent(work);
    publish([&](Data& d) {
        d.hand = next.share > 0 ? next.hand : -1;
        d.share = next.share;
        d.lit = next.lit;
    });
}
native_phone::Finger native_phone::finger() {
    AcquireSRWLockShared(&poseLock);
    const auto tip = tipNow;
    ReleaseSRWLockShared(&poseLock);
    return tip;
}
bool native_phone::here() {
    return wanted && !gaveUp && shapes != Shapes::failed;
}
void native_phone::queue(void* view, unsigned eye, uint64_t generation, uint64_t heroRecord) {
    if (!wanted || eye > 1)
        return;
    AcquireSRWLockShared(&showLock);
    const bool out = isOut();
    const int hand = shown.hand;
    const float share = shown.share, lit = shown.lit;
    ReleaseSRWLockShared(&showLock);
    if (!out) {
        askedFrom = 0;
        gaveUp = false;
        return;
    }
    if (!askedFrom) {
        askedFrom = generation;
        seenAt = generation;
    }
    if (gaveUp)
        return;
    if (generation > seenAt + patience) {
        gaveUp = true;
        publish([](Data& d) { ++d.gaveUp; });
        diag_log::writef("phone in the hand: given up for this time, over the eyes instead");
        return;
    }
    auto& step = steps[nextStep++ % steps.size()];
    step = {};
    step.generation = generation;
    step.eye = eye;
    step.hand = hand;
    step.share = std::min(share, 1.f);
    step.lit = std::clamp(lit, 0.f, 1.f);
    step.hero = pointer(heroRecord);
    AcquireSRWLockExclusive(&poseLock);
    // Of a frame whose preparation never came to its end.
    std::erase_if(waiting, [&](const Step* s) { return s->generation != generation; });
    waiting.push_back(&step);
    ReleaseSRWLockExclusive(&poseLock);
    const auto put = reinterpret_cast<void(__fastcall*)(void*, uint32_t, uint64_t, void*)>(base + enqueue);
    put(static_cast<uint8_t*>(view) + stage, command, 0, &step);
    if (native_hud::size())
        put(static_cast<uint8_t*>(view) + behindStage, behindCommand, 0, &step);
    publish([](Data& d) { ++d.steps; });
}
