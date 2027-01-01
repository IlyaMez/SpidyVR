#pragma once
#include "steady_hud.hpp"
#include <cstdint>
#include <d3d12.h>
#include <functional>
#include <span>
#include <wrl/client.h>

namespace spidy::native_gpu {
struct Config {
    uint32_t magic = 0x53475043, version = 3, bytes = sizeof(Config), pid{};
    uint64_t base{}, queue{};
    uint32_t durationMs = 10000, copyToXr{}; // 0 capture, 1 direct, 2 staged
    uint32_t captureImages = 1, reserved{};
};
struct Data {
    uint32_t magic = 0x53475044, version = 2, bytes = sizeof(Data), status{};
    int64_t sequence{};
    uint32_t error{}, reserved{};
    uint64_t executes{}, markers{}, matchedMarkers{}, pairs{}, serial{}, generation{}, fence{}, completed{};
    uint64_t begins[2]{}, ends[2]{}, resources[2]{}, pixels[2]{};
    uint32_t states[2]{}, known[2]{}, width{}, height{};
    uint64_t captured{}, reused{}, capturedSerial{};
};
static_assert(sizeof(Config) == 48 && sizeof(Data) == 208);
// Called around the engine's timestamp operation. The D3D12 EndQuery detour
// attaches the stamp to its actual command list, without adding game commands.
void enterMarker(unsigned eye, uint64_t serial, uint64_t generation, bool ended);
void leaveMarker();
void registerEye(unsigned eye, ID3D12Resource* resource);
// Targets have been acquired and waited by OpenXR. They enter and leave in
// RENDER_TARGET state. Arm before publishing the corresponding eye command.
bool arm(uint64_t serial, ID3D12Resource* left, ID3D12Resource* right);
// Wait for copy submission on the OpenXR-bound queue. GPU dependencies remain
// ordered on that queue; allocator reuse and final readback check completion.
bool waitCopy(uint64_t serial, uint32_t timeoutMs);
// Nonblocking copy of the newest complete native pair. Output identifies the
// exact poses required for projection-layer submission, including on reuse.
bool copyLatest(ID3D12Resource* left, ID3D12Resource* right, uint64_t& serial, uint64_t& generation);
uint32_t error();
// Capture mode only: copies the newest captured pair into the pixel buffers
// that Data publishes, without stopping. Returns 0, or why nothing was copied.
DWORD freeze();
// The game's own presented frame, as its window shows it. Pause menus, hint
// cards, subtitles and world markers are drawn only into this image, never
// into the eye views. While wanted, each Present of a swapchain on the game's
// device first copies its back buffer into `texture`, on the game's queue.
struct Screen {
    Microsoft::WRL::ComPtr<ID3D12Resource> texture; // PIXEL_SHADER_RESOURCE between copies
    DXGI_FORMAT view{};                           // read it as this
    bool linear{};                                // light values (float), not display-encoded
    uint32_t width{}, height{};
    uint64_t frame{};
};
void wantScreen(bool wanted);
// Whether the screen's copies are wanted now (wantScreen).
bool screenRequested();
// Presents of any swapchain in the process since start() (diagnostic).
uint32_t presents();
// While wanted and no screen copy is, each Present of the game's swapchain
// first draws the newest left eye over its back buffer, cut to the window's
// shape: the game's window in immersive VR while the game renders no view of
// its own. mirrored() counts those presents (diagnostic).
void mirror(bool wanted);
// At most this many presents a second reach the window while it mirrors the
// left eye (monitor_rate.hpp), and how many were held back.
void monitorRate(uint32_t rate);
uint32_t heldPresents();
uint32_t mirrored();
// The left image the headset is about to show: the one copyLatest filled this
// frame, the overlay's drawings on it, in RENDER_TARGET state. The window's
// mirror shows a copy of it while one is fresh (monitor_rate.hpp), so Spidy's
// own marks are on the monitor too. A copy is made only once the window has
// shown the last one: one eye-sized copy on the game's queue for each picture
// the window gets, none while it mirrors nothing. `hud`: where that eye sees
// STEADY HUD's layer, which the headset lays over the image and the window has
// to lay on itself (not valid: no layer on this frame). mirroredShown() counts
// the presents that drew such a copy, mirroredHud() those with the HUD on it
// (diagnostic).
void keepShownEye(ID3D12Resource* left, const steady_hud::OnEye& hud);
uint32_t mirroredShown();
uint32_t mirroredHud();
// The game's adapter's local memory as DXGI gives it to the game: its budget
// and the game's use of it, bytes. False before start() or where DXGI cannot
// say. The game's main thread only.
bool videoMemory(uint64_t& budget, uint64_t& usage);
// The newest copied frame, if one was copied within maxAgeMs.
bool latestScreen(Screen& out, uint64_t maxAgeMs);
// How the copy is read: the encoded format of the back buffer's family, or
// UNKNOWN for a format the screen does not show.
DXGI_FORMAT screenView(DXGI_FORMAT backBuffer, bool& linear);
// SpidyScreenData, for probes: status 1 once Present is hooked; the copies
// made, and the rows of the newest one SpidyGpuScreen(2) read back. Also the
// presents seen while wanted, why the last one was not copied (ScreenSkip),
// and the format of the last back buffer seen.
enum ScreenSkip : uint32_t {
    screenCopied = 0,
    screenOtherDevice = 1,
    screenNoBuffer = 2,
    screenFormat = 3,
    screenShape = 4,
    screenStopped = 5,
    screenTexture = 6,
    screenBusy = 7,
};
struct ScreenData {
    uint32_t magic = 0x53475353, version = 2, bytes = sizeof(ScreenData), status{};
    int64_t sequence{};
    uint64_t frames{}, pixels{};
    uint32_t width{}, height{}, format{}, rowBytes{};
    uint64_t presents{};
    uint32_t skip{}, backBufferFormat{};
};
static_assert(sizeof(ScreenData) == 72);
// The HUD panel's texture (hud_capture.hpp, SpidyHudCapture), only while
// STEADY HUD is on (hudLayerOn). native_hud (main thread) registers it as it
// finds it (`path`: how; false: it is not followed), and says whether it is
// wanted; while it is, a Present now and then copies some of its rows back to
// memory, in the state the game's executed barriers left it. Nothing here
// can stop the eye views: its own failures only skip.
bool registerHud(ID3D12Resource* resource, uint32_t path);
void refuseHud();
void wantHud(bool wanted);
// STEADY HUD (steady_hud.hpp). While wanted, the copy of each new eye pair
// also copies the registered panel texture, as the pair's frame left it.
// latestHud: the newest such copy's size, how many were made and when
// (GetTickCount64); false before the first. fillHudLayer: that copy into
// `target` (the layer's image: RENDER_TARGET state, RGBA8, the same size), on
// the game's queue; false when it was not. hudLayerReady: there is room for
// that copy now; asked before an image of the layer is taken for it, as an
// image taken and not filled shows nothing. hudLayerShown counts a headset
// frame that showed the layer (SpidyHudCapture).
void wantHudLayer(bool wanted);
// STEADY HUD is on: the game's barriers on the panel are followed (and only
// then), and native_hud looks for its texture.
bool hudLayerOn();
bool latestHud(uint32_t& width, uint32_t& height, uint64_t& copies, uint64_t& copiedMs);
bool hudLayerReady();
bool fillHudLayer(ID3D12Resource* target);
void hudLayerShown();
// The game's render command has the panel's movie to draw into the registered
// texture this frame (native_hud.cpp, a render worker; not when it draws into
// one that was refused): the texture is alive though no barrier tells of it
// (hud_capture::stale).
void hudDrawn();
// Something of Spidy's drawn onto an image of the game's between the game's own draws (the main menu's costume,
// native_costume.hpp): over all that is on the GPU's queue, under all that comes to it next. For the thread that
// hands the game's lists to that queue: from another one it overtakes those still on their way there
// (native_costume.cpp has the game call it in their order). `record` gets a list to draw with and a slot (below
// overSlots) whose last list the GPU has finished; the image comes to it in RENDER_TARGET state and must be left so.
// What state the game has the image in is learnt from its barriers, followed only while there is such drawing: the
// first frames on an image draw nothing (unknownState). `nothing`: record had nothing to draw. endOver: no more of it.
inline constexpr unsigned overSlots = 6; // more than the frames the game lets wait for the GPU
enum class Over : uint32_t { drawn, stopped, unknownState, busy, nothing };
// The game's device, once started: to make things to draw with ahead of time.
Microsoft::WRL::ComPtr<ID3D12Device> gameDevice();
Over drawOver(ID3D12Resource* image, const std::function<bool(ID3D12GraphicsCommandList*, unsigned)>& record);
void endOver();
// The same into several of the game's images at once, each brought to the state wanted of it and put back after (the
// phone in the hero's hand, native_phone.hpp: the scene's surfaces and depth, between the game's own). Slots of
// their own, below intoSlots: two for each eye of more frames than wait for the GPU. follow() has the images' states
// learnt ahead of it, for a moment before there is anything to draw; any thread.
inline constexpr unsigned intoSlots = 24;
struct Into {
    ID3D12Resource* image{};
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_RENDER_TARGET;
};
void follow(std::span<const Into> images);
Over drawInto(std::span<const Into> images, const std::function<bool(ID3D12GraphicsCommandList*, unsigned)>& record);
// A barrier on a list of Spidy's own, for `record`: the hooks do not see it.
void turn(ID3D12GraphicsCommandList* list, ID3D12Resource* image, D3D12_RESOURCE_STATES from,
          D3D12_RESOURCE_STATES to);
// Something of Spidy's laid on every new pair of eyes, after all the game does to them, on the copies the headset
// and the window are then shown (the phone's lit screen). `wanted` says whether there is anything for that
// generation's pair; `draw` gets both, each in RENDER_TARGET state (R8G8B8A8_UNORM, display-encoded) to be left so,
// a slot below pairSlots whose last list the GPU has finished, and the fence this list will have passed (passed()).
// Both on the thread that hands the game's lists to the GPU, native_gpu's locks held: neither may call into it but
// for turn() and passed().
inline constexpr unsigned pairSlots = 3;
struct Pair {
    ID3D12GraphicsCommandList* list{};
    unsigned slot{};
    uint64_t generation{}, fence{};
    ID3D12Resource* eyes[2]{};
    uint32_t width{}, height{};
};
struct PairInk {
    bool (*wanted)(uint64_t generation){};
    void (*draw)(const Pair&){};
};
void inkPairs(const PairInk* ink); // null: none. It stays the caller's.
// The GPU has gone past that fence (Pair::fence, intoFence): what was drawn with then is free.
bool passed(uint64_t fence);
// The fence the list `record` of drawInto fills will have passed. In `record` only.
uint64_t intoFence();
DWORD start(void* input);
DWORD stop();
} // namespace spidy::native_gpu
