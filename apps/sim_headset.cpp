// A simulated headset: an OpenXR runtime for tests of Spidy's own VR loop in
// the real game with no headset connected. Spidy's XR worker
// (src/game_xr.cpp) runs only inside an OpenXR session, so before this every
// change to what the hands and buttons do there waited for a player.
//
// It implements what Spidy uses (src/xr_session.cpp and
// apps/xr_headset_probe.cpp) and no more. The head, the hands and their
// buttons come from shared memory (spidy/sim_headset.hpp, written by
// tools/sim_headset.py); through the same bindings a real runtime would use,
// so a control a layout leaves unbound reads as not there. What Spidy shows
// goes nowhere but back into that memory, and to a file when asked.
//
// Loaded only by a session told to (XR_RUNTIME_JSON); not shipped.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#ifndef XR_USE_PLATFORM_WIN32
#define XR_USE_PLATFORM_WIN32
#endif
#ifndef XR_USE_GRAPHICS_API_D3D12
#define XR_USE_GRAPHICS_API_D3D12
#endif
#include "spidy/math.hpp"
#include "spidy/sim_headset.hpp"
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {
using Microsoft::WRL::ComPtr;
using spidy::Pose;
using spidy::Quat;
using spidy::Vec3;
namespace sim = spidy::sim;

// Quest 3's, as Virtual Desktop gives them at its medium quality.
constexpr uint32_t defaultWidth = 1680, defaultHeight = 1760, defaultHertz = 90;
constexpr float eyeApart = .064f;
constexpr XrFovf leftFov{-.942f, .698f, .768f, -.960f};
// Meta's aim pose: 30 degrees from the hand's own direction (the grip's -y) toward the thumb (its -z).
const Quat aimFromGrip = Quat::around({1, 0, 0}, -1.0471976f);

struct Action {
    XrActionType type{};
    std::string name;
};
struct ActionSet {
    std::vector<std::unique_ptr<Action>> actions;
};
struct Space {
    enum class Kind { stage, local, view, action } kind{};
    Action* action{};
    XrPath hand{};
    Pose offset{};
};
struct Swapchain {
    std::vector<ComPtr<ID3D12Resource>> images;
    uint32_t next{}, held{}, last{};
};
struct Binding {
    XrAction action{};
    std::string path;
};

std::recursive_mutex mutex;
sim::Shared* shared{};
HANDLE mapping{};
std::map<XrPath, std::string> paths;
std::map<std::string, XrPath> pathIds;
std::vector<std::unique_ptr<ActionSet>> sets;
std::vector<std::unique_ptr<Space>> spaces;
std::vector<std::unique_ptr<Swapchain>> swapchains;
std::map<std::string, std::vector<Binding>> profiles;
std::deque<XrEventDataBuffer> events;
ComPtr<ID3D12Device> device;
ComPtr<ID3D12CommandQueue> queue;
bool instanceMade{}, sessionMade{}, running{};
XrSessionState sessionState = XR_SESSION_STATE_UNKNOWN;
uint32_t recentersSeen{}, picturesSeen{};
sim::Controllers controllersSeen{};
// One sample of the input for each xrSyncActions, as a real runtime's states hold between them.
sim::Input synced{};
XrTime nextDisplay{};

const auto instanceHandle = reinterpret_cast<XrInstance>(static_cast<uintptr_t>(0x5350'4901));
const auto sessionHandle = reinterpret_cast<XrSession>(static_cast<uintptr_t>(0x5350'5301));

template <class T, class H> T* object(H handle) {
    return reinterpret_cast<T*>(handle);
}
template <class H, class T> H handle(T* value) {
    return reinterpret_cast<H>(value);
}
XrTime now() {
    static const int64_t frequency = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f.QuadPart;
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return c.QuadPart / frequency * 1'000'000'000 + c.QuadPart % frequency * 1'000'000'000 / frequency;
}
bool connect() {
    if (shared)
        return true;
    mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(sim::Shared),
                                 sim::mappingName);
    if (!mapping)
        return false;
    const bool fresh = GetLastError() != ERROR_ALREADY_EXISTS;
    shared = static_cast<sim::Shared*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(sim::Shared)));
    if (!shared) {
        CloseHandle(mapping);
        mapping = nullptr;
        return false;
    }
    if (fresh || shared->input.magic != sim::magic) {
        // Nobody drives it yet: a player standing still, hands by the hips.
        sim::Input& in = shared->input;
        in = {};
        in.head = {0, 1.7f, 0, 0, 0, 0, 1};
        for (unsigned i = 0; i < 2; ++i) {
            in.hands[i].grip = {i ? .22f : -.22f, 1.f, -.15f, 0, 0, 0, 1};
            in.hands[i].tracked = 1;
        }
        in.focused = 1;
        in.version = sim::version;
        in.magic = sim::magic;
    }
    return true;
}
uint32_t or_(uint32_t value, uint32_t otherwise) {
    return value ? value : otherwise;
}
Pose pose(const sim::Pose7& p) {
    return {{p.x, p.y, p.z}, {p.qx, p.qy, p.qz, p.qw}};
}
Pose pose(const XrPosef& p) {
    return {{p.position.x, p.position.y, p.position.z},
            {p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w}};
}
XrPosef pose(const Pose& p) {
    return {{p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w},
            {p.position.x, p.position.y, p.position.z}};
}
sim::Pose7 pose7(const XrPosef& p) {
    return {p.position.x, p.position.y, p.position.z,
            p.orientation.x, p.orientation.y, p.orientation.z, p.orientation.w};
}
template <class T> void queueEvent(const T& event) {
    static_assert(sizeof(T) <= sizeof(XrEventDataBuffer));
    XrEventDataBuffer buffer{XR_TYPE_EVENT_DATA_BUFFER};
    std::memcpy(&buffer, &event, sizeof(event));
    events.push_back(buffer);
}
void setState(XrSessionState state) {
    sessionState = state;
    XrEventDataSessionStateChanged event{XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED};
    event.session = sessionHandle;
    event.state = state;
    event.time = now();
    queueEvent(event);
    if (shared)
        shared->output.state = state;
}
const char* profileName(sim::Controllers kind) {
    return kind == sim::Controllers::index ? "/interaction_profiles/valve/index_controller"
                                           : "/interaction_profiles/oculus/touch_controller";
}
std::string pathName(XrPath path) {
    const auto found = paths.find(path);
    return found == paths.end() ? std::string{} : found->second;
}
int handOf(XrPath path) {
    const auto name = pathName(path);
    return name == "/user/hand/left" ? 0 : name == "/user/hand/right" ? 1 : -1;
}
// The path this controller's layout binds the action to, under the hand asked for ("" none).
std::string bound(XrAction action, XrPath sub) {
    const auto found = profiles.find(profileName(synced.controllers));
    if (found == profiles.end())
        return {};
    const std::string under = pathName(sub);
    for (const auto& b : found->second)
        if (b.action == action && b.path.compare(0, under.size(), under) == 0)
            return b.path;
    return {};
}
struct Reading {
    bool active{};
    float x{}, y{};
};
Reading read(XrAction action, XrPath sub) {
    const auto path = bound(action, sub);
    if (path.empty())
        return {};
    const unsigned hand = path.compare(0, 15, "/user/hand/left") == 0 ? 0 : 1;
    const auto& h = synced.hands[hand];
    if (!h.tracked)
        return {};
    const auto input = path.substr(hand ? 16 : 15); // "/input/..."
    if (input == "/input/trigger/value")
        return {true, h.trigger};
    if (input == "/input/squeeze/value" || input == "/input/squeeze/force")
        return {true, h.squeeze};
    if (input == "/input/thumbstick")
        return {true, h.stickX, h.stickY};
    if (input == "/input/thumbstick/click")
        return {true, h.stickClick ? 1.f : 0.f};
    if (input == "/input/aim/pose" || input == "/input/grip/pose")
        return {true};
    // Index has A and B on both hands; the left ones are Spidy's X and Y.
    const bool index = synced.controllers == sim::Controllers::index;
    uint32_t button = 0;
    if (input == "/input/a/click")
        button = index && !hand ? sim::x : sim::a;
    else if (input == "/input/b/click")
        button = index && !hand ? sim::y : sim::b;
    else if (input == "/input/x/click")
        button = sim::x;
    else if (input == "/input/y/click")
        button = sim::y;
    else if (input == "/input/menu/click")
        button = sim::menu;
    else
        return {};
    return {true, synced.buttons & button ? 1.f : 0.f};
}
bool where(const Space& space, Pose& out) {
    if (!shared)
        return false;
    const auto& in = shared->input;
    switch (space.kind) {
    case Space::Kind::stage:
        out = space.offset;
        return true;
    case Space::Kind::local:
        out = spidy::compose({{0, 1.7f, 0}, {}}, space.offset);
        return true;
    case Space::Kind::view:
        out = spidy::compose(pose(in.head), space.offset);
        return true;
    default: {
        const int hand = handOf(space.hand);
        const auto path = bound(reinterpret_cast<XrAction>(space.action), space.hand);
        if (hand < 0 || path.empty() || !in.hands[hand].tracked)
            return false;
        Pose grip = pose(in.hands[hand].grip);
        if (path.find("/aim/pose") != std::string::npos)
            grip.orientation = grip.orientation * aimFromGrip;
        out = spidy::compose(grip, space.offset);
        return true;
    }
    }
}

// What Spidy handed in for an eye on its way to a file. The GPU copies it while the frame goes on, and a thread of
// its own writes the file: waited for in the frame, each picture took over a tenth of a second, and after a break
// that long Spidy's webs let go (WebGrab::claim), so no fight and no pull could be looked at.
struct Copy {
    ComPtr<ID3D12Resource> readback;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    UINT64 bytes{}, copied{}; // the buffer's size; pictureFence's value once the picture is in it
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    uint32_t width{}, height{}, format{};
    std::string file;
};
struct Picture {
    uint32_t asked{}, shrink{};
    HRESULT result{};
    std::vector<Copy> copies;
};
constexpr size_t mostPictures = 6; // at once; one more waits for a later frame
std::mutex picturesLock;
std::condition_variable picturesChanged;
std::deque<Picture> pictures;
std::vector<Copy> spareCopies;
size_t picturesWaiting{};
bool picturesEnd{};
// Not a std::thread: one still running when the game quits would end it with an error.
std::thread* pictureWriter{};
ComPtr<ID3D12Fence> pictureFence;
UINT64 pictureValue{};

HRESULT copyPicture(const XrSwapchainSubImage& image, Copy& copy) {
    auto* chain = object<Swapchain>(image.swapchain);
    if (!chain || !device || !queue || chain->last >= chain->images.size())
        return E_INVALIDARG;
    ID3D12Resource* source = chain->images[chain->last].Get();
    const auto desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
    UINT64 bytes{};
    device->GetCopyableFootprints(&desc, 0, 1, 0, &layout, nullptr, nullptr, &bytes);
    {
        std::lock_guard lock(picturesLock);
        const auto spare = std::find_if(spareCopies.begin(), spareCopies.end(),
                                        [&](const Copy& c) { return c.bytes == bytes; });
        if (spare != spareCopies.end()) {
            copy = std::move(*spare);
            spareCopies.erase(spare);
        }
    }
    HRESULT hr = S_OK;
    if (!pictureFence)
        hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&pictureFence));
    if (SUCCEEDED(hr) && copy.list) {
        if (SUCCEEDED(hr = copy.allocator->Reset()))
            hr = copy.list->Reset(copy.allocator.Get(), nullptr);
    } else if (SUCCEEDED(hr)) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = bytes;
        buffer.Height = buffer.DepthOrArraySize = buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        hr = device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_COPY_DEST,
                                             nullptr, IID_PPV_ARGS(&copy.readback));
        if (SUCCEEDED(hr))
            hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&copy.allocator));
        if (SUCCEEDED(hr))
            hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, copy.allocator.Get(), nullptr,
                                           IID_PPV_ARGS(&copy.list));
    }
    if (FAILED(hr))
        return hr;
    copy.bytes = bytes;
    copy.layout = layout;
    copy.width = static_cast<uint32_t>(desc.Width);
    copy.height = desc.Height;
    copy.format = static_cast<uint32_t>(desc.Format);
    auto& list = copy.list;
    // Swapchain images are handed over as render targets, and go back the same way.
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition = {source, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE};
    list->ResourceBarrier(1, &barrier);
    D3D12_TEXTURE_COPY_LOCATION to{}, from{};
    to.pResource = copy.readback.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = layout;
    from.pResource = source;
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(1, &barrier);
    if (FAILED(hr = list->Close()))
        return hr;
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    copy.copied = ++pictureValue;
    return queue->Signal(pictureFence.Get(), copy.copied);
}
// The file: "SPIM", width, height, DXGI format, then the rows, four bytes a pixel.
HRESULT savePicture(Copy& copy, uint32_t shrink) {
    HANDLE done = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!done)
        return E_OUTOFMEMORY;
    HRESULT hr = pictureFence->SetEventOnCompletion(copy.copied, done);
    if (SUCCEEDED(hr) && WaitForSingleObject(done, 5000) != WAIT_OBJECT_0)
        hr = HRESULT_FROM_WIN32(WAIT_TIMEOUT);
    CloseHandle(done);
    if (FAILED(hr)) {
        // The GPU may still write to it.
        copy.readback.Detach();
        copy.allocator.Detach();
        copy.list.Detach();
        copy = {};
        return hr;
    }
    const uint8_t* data{};
    if (FAILED(hr = copy.readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&data)))))
        return hr;
    const uint32_t side = std::clamp(shrink, 1u, 16u), width = copy.width / side, height = copy.height / side;
    const size_t pitch = copy.layout.Footprint.RowPitch;
    std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
    std::vector<uint32_t> sums(static_cast<size_t>(width) * 4);
    for (uint32_t row = 0; row < height; ++row) {
        uint8_t* to = pixels.data() + static_cast<size_t>(row) * width * 4;
        if (side == 1) {
            std::memcpy(to, data + row * pitch, static_cast<size_t>(width) * 4);
            continue;
        }
        std::fill(sums.begin(), sums.end(), 0);
        for (uint32_t line = 0; line < side; ++line) {
            const uint8_t* from = data + (static_cast<size_t>(row) * side + line) * pitch;
            for (uint32_t x = 0; x < width; ++x)
                for (uint32_t n = 0; n < side; ++n, from += 4)
                    for (uint32_t c = 0; c < 4; ++c)
                        sums[x * 4ull + c] += from[c];
        }
        for (size_t i = 0; i < sums.size(); ++i)
            to[i] = static_cast<uint8_t>((sums[i] + side * side / 2) / (side * side));
    }
    copy.readback->Unmap(0, nullptr);
    FILE* out{};
    if (fopen_s(&out, copy.file.c_str(), "wb") || !out)
        return E_ACCESSDENIED;
    const uint32_t header[] = {0x4D495053, width, height, copy.format};
    const bool written = fwrite(header, sizeof(header), 1, out) == 1 &&
                         fwrite(pixels.data(), 1, pixels.size(), out) == pixels.size();
    return fclose(out) == 0 && written ? S_OK : E_FAIL;
}
void writePictures() {
    for (std::unique_lock lock(picturesLock);;) {
        picturesChanged.wait(lock, [] { return picturesEnd || !pictures.empty(); });
        if (pictures.empty())
            return;
        Picture next = std::move(pictures.front());
        pictures.pop_front();
        lock.unlock();
        for (auto& copy : next.copies)
            if (SUCCEEDED(next.result))
                next.result = savePicture(copy, next.shrink);
        shared->output.pictureResult = FAILED(next.result) ? static_cast<uint32_t>(next.result) : 0;
        shared->output.picturesDone = next.asked;
        lock.lock();
        --picturesWaiting;
        for (auto& copy : next.copies)
            if (copy.list)
                spareCopies.push_back(std::move(copy));
    }
}
// Every picture taken is written, and nothing of the session's is left.
void endPictures() {
    {
        std::lock_guard lock(picturesLock);
        picturesEnd = true;
    }
    picturesChanged.notify_all();
    if (pictureWriter) {
        pictureWriter->join();
        delete std::exchange(pictureWriter, nullptr);
    }
    spareCopies.clear();
    pictureFence.Reset();
    pictureValue = 0;
    picturesEnd = false;
}

template <class T> XrResult list(const std::vector<T>& values, uint32_t capacity, uint32_t* count, T* out) {
    *count = static_cast<uint32_t>(values.size());
    if (!capacity)
        return XR_SUCCESS;
    if (capacity < values.size())
        return XR_ERROR_SIZE_INSUFFICIENT;
    std::copy(values.begin(), values.end(), out);
    return XR_SUCCESS;
}
using Lock = std::lock_guard<std::recursive_mutex>;

XRAPI_ATTR XrResult XRAPI_CALL enumerateExtensions(const char* layer, uint32_t capacity, uint32_t* count,
                                                   XrExtensionProperties* out) {
    if (layer)
        return XR_ERROR_API_LAYER_NOT_PRESENT;
    *count = 1;
    if (!capacity)
        return XR_SUCCESS;
    out->extensionVersion = XR_KHR_D3D12_enable_SPEC_VERSION;
    strcpy_s(out->extensionName, XR_KHR_D3D12_ENABLE_EXTENSION_NAME);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL createInstance(const XrInstanceCreateInfo* info, XrInstance* out) {
    Lock lock(mutex);
    for (uint32_t i = 0; i < info->enabledExtensionCount; ++i)
        if (std::strcmp(info->enabledExtensionNames[i], XR_KHR_D3D12_ENABLE_EXTENSION_NAME))
            return XR_ERROR_EXTENSION_NOT_PRESENT;
    if (instanceMade)
        return XR_ERROR_LIMIT_REACHED;
    if (!connect())
        return XR_ERROR_RUNTIME_FAILURE;
    instanceMade = true;
    *out = instanceHandle;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL destroySession(XrSession) {
    Lock lock(mutex);
    sessionMade = running = false;
    sessionState = XR_SESSION_STATE_UNKNOWN;
    if (shared)
        shared->output.state = 0;
    endPictures();
    spaces.clear();
    swapchains.clear();
    device.Reset();
    queue.Reset();
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL destroyInstance(XrInstance) {
    Lock lock(mutex);
    destroySession(sessionHandle);
    sets.clear();
    profiles.clear();
    events.clear();
    instanceMade = false;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL instanceProperties(XrInstance, XrInstanceProperties* out) {
    out->runtimeVersion = XR_MAKE_VERSION(1, 0, 0);
    strcpy_s(out->runtimeName, "Spidy simulated headset");
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL resultToString(XrInstance, XrResult value, char out[XR_MAX_RESULT_STRING_SIZE]) {
    sprintf_s(out, XR_MAX_RESULT_STRING_SIZE, "XrResult %d", static_cast<int>(value));
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL structureToString(XrInstance, XrStructureType value,
                                                 char out[XR_MAX_STRUCTURE_NAME_SIZE]) {
    sprintf_s(out, XR_MAX_STRUCTURE_NAME_SIZE, "XrStructureType %d", static_cast<int>(value));
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL getSystem(XrInstance, const XrSystemGetInfo* info, XrSystemId* out) {
    if (info->formFactor != XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY)
        return XR_ERROR_FORM_FACTOR_UNSUPPORTED;
    *out = 1;
    return XR_SUCCESS;
}
uint32_t eyeWidth() {
    return std::clamp(or_(shared->input.eyeWidth, defaultWidth), 64u, 4096u);
}
uint32_t eyeHeight() {
    return std::clamp(or_(shared->input.eyeHeight, defaultHeight), 64u, 4096u);
}
XRAPI_ATTR XrResult XRAPI_CALL systemProperties(XrInstance, XrSystemId, XrSystemProperties* out) {
    out->systemId = 1;
    out->vendorId = 0;
    strcpy_s(out->systemName, "Spidy simulated headset");
    out->graphicsProperties = {4096, 4096, 16};
    out->trackingProperties = {XR_TRUE, XR_TRUE};
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL viewConfigurations(XrInstance, XrSystemId, uint32_t capacity, uint32_t* count,
                                                  XrViewConfigurationType* out) {
    return list<XrViewConfigurationType>({XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO}, capacity, count, out);
}
XRAPI_ATTR XrResult XRAPI_CALL configurationViews(XrInstance, XrSystemId, XrViewConfigurationType, uint32_t capacity,
                                                  uint32_t* count, XrViewConfigurationView* out) {
    *count = 2;
    if (!capacity)
        return XR_SUCCESS;
    if (capacity < 2)
        return XR_ERROR_SIZE_INSUFFICIENT;
    for (uint32_t i = 0; i < 2; ++i) {
        out[i].recommendedImageRectWidth = eyeWidth();
        out[i].recommendedImageRectHeight = eyeHeight();
        out[i].maxImageRectWidth = out[i].maxImageRectHeight = 4096;
        out[i].recommendedSwapchainSampleCount = 1;
        out[i].maxSwapchainSampleCount = 1;
    }
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL blendModes(XrInstance, XrSystemId, XrViewConfigurationType, uint32_t capacity,
                                          uint32_t* count, XrEnvironmentBlendMode* out) {
    return list<XrEnvironmentBlendMode>({XR_ENVIRONMENT_BLEND_MODE_OPAQUE}, capacity, count, out);
}
XRAPI_ATTR XrResult XRAPI_CALL d3d12Requirements(XrInstance, XrSystemId, XrGraphicsRequirementsD3D12KHR* out) {
    // The fastest card, which the game takes too.
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter1> adapter;
    DXGI_ADAPTER_DESC1 desc{};
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) ||
        FAILED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter))) ||
        FAILED(adapter->GetDesc1(&desc)))
        return XR_ERROR_RUNTIME_FAILURE;
    out->adapterLuid = desc.AdapterLuid;
    out->minFeatureLevel = D3D_FEATURE_LEVEL_11_0;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL createSession(XrInstance, const XrSessionCreateInfo* info, XrSession* out) {
    Lock lock(mutex);
    if (sessionMade)
        return XR_ERROR_LIMIT_REACHED;
    auto* next = static_cast<const XrBaseInStructure*>(info->next);
    while (next && next->type != XR_TYPE_GRAPHICS_BINDING_D3D12_KHR)
        next = next->next;
    if (!next)
        return XR_ERROR_GRAPHICS_DEVICE_INVALID;
    const auto* binding = reinterpret_cast<const XrGraphicsBindingD3D12KHR*>(next);
    device = binding->device;
    queue = binding->queue;
    sessionMade = true;
    nextDisplay = 0;
    recentersSeen = shared->input.recenters;
    picturesSeen = shared->input.pictures;
    shared->output = {};
    shared->output.sessions = 1;
    shared->output.picturesDone = shared->output.picturesTaken = picturesSeen;
    synced = shared->input;
    controllersSeen = synced.controllers;
    *out = sessionHandle;
    setState(XR_SESSION_STATE_IDLE);
    setState(XR_SESSION_STATE_READY);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL beginSession(XrSession, const XrSessionBeginInfo*) {
    Lock lock(mutex);
    running = true;
    setState(XR_SESSION_STATE_SYNCHRONIZED);
    setState(XR_SESSION_STATE_VISIBLE);
    if (shared->input.focused)
        setState(XR_SESSION_STATE_FOCUSED);
    XrEventDataInteractionProfileChanged event{XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED};
    event.session = sessionHandle;
    queueEvent(event);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL endSession(XrSession) {
    Lock lock(mutex);
    running = false;
    setState(XR_SESSION_STATE_IDLE);
    setState(XR_SESSION_STATE_EXITING);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL requestExit(XrSession) {
    Lock lock(mutex);
    setState(XR_SESSION_STATE_STOPPING);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL referenceSpaces(XrSession, uint32_t capacity, uint32_t* count,
                                               XrReferenceSpaceType* out) {
    return list<XrReferenceSpaceType>(
        {XR_REFERENCE_SPACE_TYPE_VIEW, XR_REFERENCE_SPACE_TYPE_LOCAL, XR_REFERENCE_SPACE_TYPE_STAGE}, capacity, count,
        out);
}
XRAPI_ATTR XrResult XRAPI_CALL createReferenceSpace(XrSession, const XrReferenceSpaceCreateInfo* info, XrSpace* out) {
    Lock lock(mutex);
    auto space = std::make_unique<Space>();
    space->kind = info->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_VIEW    ? Space::Kind::view
                  : info->referenceSpaceType == XR_REFERENCE_SPACE_TYPE_LOCAL ? Space::Kind::local
                                                                              : Space::Kind::stage;
    space->offset = pose(info->poseInReferenceSpace);
    *out = handle<XrSpace>(space.get());
    spaces.push_back(std::move(space));
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL createActionSpace(XrSession, const XrActionSpaceCreateInfo* info, XrSpace* out) {
    Lock lock(mutex);
    auto space = std::make_unique<Space>();
    space->kind = Space::Kind::action;
    space->action = object<Action>(info->action);
    space->hand = info->subactionPath;
    space->offset = pose(info->poseInActionSpace);
    *out = handle<XrSpace>(space.get());
    spaces.push_back(std::move(space));
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL destroySpace(XrSpace space) {
    Lock lock(mutex);
    std::erase_if(spaces, [&](const auto& s) { return s.get() == object<Space>(space); });
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL locateSpace(XrSpace space, XrSpace base, XrTime, XrSpaceLocation* out) {
    Lock lock(mutex);
    Pose a, b;
    out->locationFlags = 0;
    out->pose = pose(Pose{});
    if (!where(*object<Space>(space), a) || !where(*object<Space>(base), b))
        return XR_SUCCESS;
    out->pose = pose(spidy::compose(spidy::inverse(b), a));
    out->locationFlags = XR_SPACE_LOCATION_POSITION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_VALID_BIT |
                         XR_SPACE_LOCATION_POSITION_TRACKED_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL locateViews(XrSession, const XrViewLocateInfo* info, XrViewState* state,
                                           uint32_t capacity, uint32_t* count, XrView* out) {
    Lock lock(mutex);
    *count = 2;
    if (!capacity)
        return XR_SUCCESS;
    if (capacity < 2)
        return XR_ERROR_SIZE_INSUFFICIENT;
    Pose base;
    where(*object<Space>(info->space), base);
    const Pose head = spidy::compose(spidy::inverse(base), pose(shared->input.head));
    for (unsigned i = 0; i < 2; ++i) {
        out[i].pose = pose(spidy::compose(head, {{(i ? .5f : -.5f) * eyeApart, 0, 0}, {}}));
        out[i].fov = leftFov;
        if (i)
            out[i].fov.angleLeft = -leftFov.angleRight, out[i].fov.angleRight = -leftFov.angleLeft;
    }
    state->viewStateFlags = XR_VIEW_STATE_POSITION_VALID_BIT | XR_VIEW_STATE_ORIENTATION_VALID_BIT |
                            XR_VIEW_STATE_POSITION_TRACKED_BIT | XR_VIEW_STATE_ORIENTATION_TRACKED_BIT;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL swapchainFormats(XrSession, uint32_t capacity, uint32_t* count, int64_t* out) {
    return list<int64_t>({DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM}, capacity, count, out);
}
XRAPI_ATTR XrResult XRAPI_CALL createSwapchain(XrSession, const XrSwapchainCreateInfo* info, XrSwapchain* out) {
    Lock lock(mutex);
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = info->width;
    desc.Height = info->height;
    desc.DepthOrArraySize = static_cast<UINT16>(info->arraySize);
    desc.MipLevels = static_cast<UINT16>(info->mipCount);
    desc.Format = static_cast<DXGI_FORMAT>(info->format);
    desc.SampleDesc.Count = info->sampleCount;
    desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    auto chain = std::make_unique<Swapchain>();
    chain->images.resize(3);
    for (auto& image : chain->images)
        if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc,
                                                   D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr, IID_PPV_ARGS(&image))))
            return XR_ERROR_RUNTIME_FAILURE;
    *out = handle<XrSwapchain>(chain.get());
    swapchains.push_back(std::move(chain));
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL destroySwapchain(XrSwapchain chain) {
    Lock lock(mutex);
    std::erase_if(swapchains, [&](const auto& s) { return s.get() == object<Swapchain>(chain); });
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL swapchainImages(XrSwapchain chain, uint32_t capacity, uint32_t* count,
                                               XrSwapchainImageBaseHeader* out) {
    Lock lock(mutex);
    const auto& images = object<Swapchain>(chain)->images;
    *count = static_cast<uint32_t>(images.size());
    if (!capacity)
        return XR_SUCCESS;
    if (capacity < images.size())
        return XR_ERROR_SIZE_INSUFFICIENT;
    auto* to = reinterpret_cast<XrSwapchainImageD3D12KHR*>(out);
    for (size_t i = 0; i < images.size(); ++i)
        to[i].texture = images[i].Get();
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL acquireImage(XrSwapchain chain, const XrSwapchainImageAcquireInfo*, uint32_t* index) {
    Lock lock(mutex);
    auto& s = *object<Swapchain>(chain);
    if (s.held)
        return XR_ERROR_CALL_ORDER_INVALID;
    s.held = 1;
    *index = s.next;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL waitImage(XrSwapchain, const XrSwapchainImageWaitInfo*) {
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL releaseImage(XrSwapchain chain, const XrSwapchainImageReleaseInfo*) {
    Lock lock(mutex);
    auto& s = *object<Swapchain>(chain);
    if (!s.held)
        return XR_ERROR_CALL_ORDER_INVALID;
    s.held = 0;
    s.last = s.next;
    s.next = (s.next + 1) % static_cast<uint32_t>(s.images.size());
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL stringToPath(XrInstance, const char* text, XrPath* out) {
    Lock lock(mutex);
    auto [at, made] = pathIds.try_emplace(text, static_cast<XrPath>(pathIds.size() + 1));
    if (made)
        paths[at->second] = text;
    *out = at->second;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL pathToString(XrInstance, XrPath path, uint32_t capacity, uint32_t* count, char* out) {
    Lock lock(mutex);
    const auto text = pathName(path);
    *count = static_cast<uint32_t>(text.size() + 1);
    if (!capacity)
        return XR_SUCCESS;
    return strcpy_s(out, capacity, text.c_str()) ? XR_ERROR_SIZE_INSUFFICIENT : XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL createActionSet(XrInstance, const XrActionSetCreateInfo*, XrActionSet* out) {
    Lock lock(mutex);
    sets.push_back(std::make_unique<ActionSet>());
    *out = handle<XrActionSet>(sets.back().get());
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL destroyActionSet(XrActionSet set) {
    Lock lock(mutex);
    std::erase_if(sets, [&](const auto& s) { return s.get() == object<ActionSet>(set); });
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL createAction(XrActionSet set, const XrActionCreateInfo* info, XrAction* out) {
    Lock lock(mutex);
    auto& actions = object<ActionSet>(set)->actions;
    actions.push_back(std::make_unique<Action>());
    actions.back()->type = info->actionType;
    actions.back()->name = info->actionName;
    *out = handle<XrAction>(actions.back().get());
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL destroyAction(XrAction) {
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL suggestBindings(XrInstance, const XrInteractionProfileSuggestedBinding* info) {
    Lock lock(mutex);
    std::vector<Binding> bindings;
    for (uint32_t i = 0; i < info->countSuggestedBindings; ++i)
        bindings.push_back({info->suggestedBindings[i].action, pathName(info->suggestedBindings[i].binding)});
    profiles[pathName(info->interactionProfile)] = std::move(bindings);
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL attachSets(XrSession, const XrSessionActionSetsAttachInfo*) {
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL currentProfile(XrSession, XrPath hand, XrInteractionProfileState* out) {
    Lock lock(mutex);
    out->interactionProfile = XR_NULL_PATH;
    const int i = handOf(hand);
    if (i < 0 || !shared->input.hands[i].tracked)
        return XR_SUCCESS;
    return stringToPath(instanceHandle, profileName(shared->input.controllers), &out->interactionProfile);
}
XRAPI_ATTR XrResult XRAPI_CALL syncActions(XrSession, const XrActionsSyncInfo*) {
    Lock lock(mutex);
    synced = shared->input;
    return sessionState == XR_SESSION_STATE_FOCUSED ? XR_SUCCESS : XR_SESSION_NOT_FOCUSED;
}
XRAPI_ATTR XrResult XRAPI_CALL stateBoolean(XrSession, const XrActionStateGetInfo* info, XrActionStateBoolean* out) {
    Lock lock(mutex);
    const auto r = read(info->action, info->subactionPath);
    out->isActive = r.active;
    out->currentState = r.x > .5f;
    out->changedSinceLastSync = XR_FALSE;
    out->lastChangeTime = 0;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL stateFloat(XrSession, const XrActionStateGetInfo* info, XrActionStateFloat* out) {
    Lock lock(mutex);
    const auto r = read(info->action, info->subactionPath);
    out->isActive = r.active;
    out->currentState = r.x;
    out->changedSinceLastSync = XR_FALSE;
    out->lastChangeTime = 0;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL stateVector(XrSession, const XrActionStateGetInfo* info, XrActionStateVector2f* out) {
    Lock lock(mutex);
    const auto r = read(info->action, info->subactionPath);
    out->isActive = r.active;
    out->currentState = {r.x, r.y};
    out->changedSinceLastSync = XR_FALSE;
    out->lastChangeTime = 0;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL statePose(XrSession, const XrActionStateGetInfo* info, XrActionStatePose* out) {
    Lock lock(mutex);
    out->isActive = read(info->action, info->subactionPath).active;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL applyHaptic(XrSession, const XrHapticActionInfo* info, const XrHapticBaseHeader* what) {
    Lock lock(mutex);
    const int hand = handOf(info->subactionPath);
    if (hand >= 0 && what->type == XR_TYPE_HAPTIC_VIBRATION) {
        const auto& v = *reinterpret_cast<const XrHapticVibration*>(what);
        ++shared->output.haptics[hand];
        shared->output.hapticStrength[hand] = v.amplitude;
        shared->output.hapticSeconds[hand] = static_cast<float>(static_cast<double>(v.duration) * 1e-9);
    }
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL stopHaptic(XrSession, const XrHapticActionInfo*) {
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL pollEvent(XrInstance, XrEventDataBuffer* out) {
    Lock lock(mutex);
    if (running) {
        const auto& in = shared->input;
        if (in.focused && sessionState == XR_SESSION_STATE_VISIBLE)
            setState(XR_SESSION_STATE_FOCUSED);
        else if (!in.focused && sessionState == XR_SESSION_STATE_FOCUSED)
            setState(XR_SESSION_STATE_VISIBLE);
        if (in.recenters != recentersSeen) {
            recentersSeen = in.recenters;
            XrEventDataReferenceSpaceChangePending event{XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING};
            event.session = sessionHandle;
            event.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_STAGE;
            event.changeTime = now();
            event.poseInPreviousSpace.orientation.w = 1;
            queueEvent(event);
        }
        if (in.controllers != controllersSeen) {
            controllersSeen = in.controllers;
            XrEventDataInteractionProfileChanged event{XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED};
            event.session = sessionHandle;
            queueEvent(event);
        }
    }
    if (events.empty())
        return XR_EVENT_UNAVAILABLE;
    *out = events.front();
    events.pop_front();
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL waitFrame(XrSession, const XrFrameWaitInfo*, XrFrameState* out) {
    const XrDuration period = 1'000'000'000 / std::clamp(or_(shared->input.hertz, defaultHertz), 30u, 240u);
    // Not under the lock: the wait is most of the frame.
    static HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, SYNCHRONIZE | TIMER_MODIFY_STATE);
    XrTime at = now();
    if (!nextDisplay || at - nextDisplay > 1'000'000'000)
        nextDisplay = at;
    nextDisplay += period;
    if (at > nextDisplay) {
        const auto missed = (at - nextDisplay) / period + 1;
        nextDisplay += missed * period;
        shared->output.late += static_cast<uint64_t>(missed);
    }
    if (const XrDuration left = nextDisplay - at; left > 0) {
        LARGE_INTEGER due;
        due.QuadPart = -(left / 100);
        if (timer && SetWaitableTimer(timer, &due, 0, nullptr, nullptr, FALSE))
            WaitForSingleObject(timer, 100);
        else
            Sleep(static_cast<DWORD>(left / 1'000'000));
    }
    out->predictedDisplayTime = nextDisplay + 2 * period;
    out->predictedDisplayPeriod = period;
    out->shouldRender = XR_TRUE;
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL beginFrame(XrSession, const XrFrameBeginInfo*) {
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL endFrame(XrSession, const XrFrameEndInfo* info) {
    Lock lock(mutex);
    auto& out = shared->output;
    uint32_t layers = 0;
    XrSwapchainSubImage eyes[2]{}, hud{};
    for (uint32_t i = 0; i < info->layerCount; ++i) {
        const auto* layer = info->layers[i];
        if (layer->type == XR_TYPE_COMPOSITION_LAYER_PROJECTION) {
            const auto& p = *reinterpret_cast<const XrCompositionLayerProjection*>(layer);
            layers |= sim::layerProjection;
            for (uint32_t eye = 0; eye < 2 && eye < p.viewCount; ++eye)
                eyes[eye] = p.views[eye].subImage;
            Pose base;
            where(*object<Space>(p.space), base);
            for (uint32_t eye = 0; eye < 2 && eye < p.viewCount; ++eye) {
                (eye ? out.rightView : out.leftView) = pose7(pose(spidy::compose(base, pose(p.views[eye].pose))));
                const auto& f = p.views[eye].fov;
                float* fov = eye ? out.rightFov : out.fov;
                fov[0] = f.angleLeft, fov[1] = f.angleRight, fov[2] = f.angleUp, fov[3] = f.angleDown;
            }
        } else if (layer->type == XR_TYPE_COMPOSITION_LAYER_QUAD) {
            const auto& q = *reinterpret_cast<const XrCompositionLayerQuad*>(layer);
            if (layers & sim::layerProjection) {
                layers |= sim::layerHud;
                hud = q.subImage;
                Pose base;
                where(*object<Space>(q.space), base);
                out.hud = pose7(pose(spidy::compose(base, pose(q.pose))));
                out.hudSize[0] = q.size.width;
                out.hudSize[1] = q.size.height;
                continue;
            }
            layers |= sim::layerScreen;
            if (q.eyeVisibility != XR_EYE_VISIBILITY_RIGHT)
                eyes[0] = q.subImage;
            if (q.eyeVisibility != XR_EYE_VISIBILITY_LEFT)
                eyes[1] = q.subImage;
            out.screen = pose7(q.pose);
            out.screenSize[0] = q.size.width;
            out.screenSize[1] = q.size.height;
        }
    }
    ++out.frames;
    out.submitted += info->layerCount != 0;
    out.layers = layers;
    bool room = false;
    if (shared->input.pictures != picturesSeen && info->layerCount) {
        std::lock_guard pictureLock(picturesLock);
        if ((room = picturesWaiting < mostPictures))
            ++picturesWaiting;
    }
    if (room) {
        Picture next;
        next.asked = shared->input.pictures;
        next.shrink = shared->input.pictureShrink;
        char file[sizeof(shared->input.picturePath)];
        std::memcpy(file, shared->input.picturePath, sizeof(file));
        file[sizeof(file) - 1] = 0;
        const auto take = [&](const XrSwapchainSubImage& image, const char* end) {
            Copy copy;
            if (SUCCEEDED(next.result) && SUCCEEDED(next.result = copyPicture(image, copy))) {
                copy.file = std::string(file) + end;
                next.copies.push_back(std::move(copy));
            }
        };
        take(eyes[0], ".0");
        take(eyes[1], ".1");
        if (hud.swapchain)
            take(hud, ".2");
        picturesSeen = next.asked;
        out.picturesTaken = next.asked;
        {
            std::lock_guard pictureLock(picturesLock);
            pictures.push_back(std::move(next));
        }
        if (!pictureWriter)
            pictureWriter = new std::thread(writePictures);
        picturesChanged.notify_all();
    }
    return XR_SUCCESS;
}
XRAPI_ATTR XrResult XRAPI_CALL getProc(XrInstance, const char* name, PFN_xrVoidFunction* out) {
    static const std::map<std::string, PFN_xrVoidFunction> functions = {
#define SPIDY_SIM(name, function) {name, reinterpret_cast<PFN_xrVoidFunction>(function)}
        SPIDY_SIM("xrGetInstanceProcAddr", getProc),
        SPIDY_SIM("xrEnumerateInstanceExtensionProperties", enumerateExtensions),
        SPIDY_SIM("xrCreateInstance", createInstance),
        SPIDY_SIM("xrDestroyInstance", destroyInstance),
        SPIDY_SIM("xrGetInstanceProperties", instanceProperties),
        SPIDY_SIM("xrResultToString", resultToString),
        SPIDY_SIM("xrStructureTypeToString", structureToString),
        SPIDY_SIM("xrPollEvent", pollEvent),
        SPIDY_SIM("xrGetSystem", getSystem),
        SPIDY_SIM("xrGetSystemProperties", systemProperties),
        SPIDY_SIM("xrEnumerateEnvironmentBlendModes", blendModes),
        SPIDY_SIM("xrEnumerateViewConfigurations", viewConfigurations),
        SPIDY_SIM("xrEnumerateViewConfigurationViews", configurationViews),
        SPIDY_SIM("xrGetD3D12GraphicsRequirementsKHR", d3d12Requirements),
        SPIDY_SIM("xrCreateSession", createSession),
        SPIDY_SIM("xrDestroySession", destroySession),
        SPIDY_SIM("xrBeginSession", beginSession),
        SPIDY_SIM("xrEndSession", endSession),
        SPIDY_SIM("xrRequestExitSession", requestExit),
        SPIDY_SIM("xrEnumerateReferenceSpaces", referenceSpaces),
        SPIDY_SIM("xrCreateReferenceSpace", createReferenceSpace),
        SPIDY_SIM("xrCreateActionSpace", createActionSpace),
        SPIDY_SIM("xrDestroySpace", destroySpace),
        SPIDY_SIM("xrLocateSpace", locateSpace),
        SPIDY_SIM("xrLocateViews", locateViews),
        SPIDY_SIM("xrEnumerateSwapchainFormats", swapchainFormats),
        SPIDY_SIM("xrCreateSwapchain", createSwapchain),
        SPIDY_SIM("xrDestroySwapchain", destroySwapchain),
        SPIDY_SIM("xrEnumerateSwapchainImages", swapchainImages),
        SPIDY_SIM("xrAcquireSwapchainImage", acquireImage),
        SPIDY_SIM("xrWaitSwapchainImage", waitImage),
        SPIDY_SIM("xrReleaseSwapchainImage", releaseImage),
        SPIDY_SIM("xrStringToPath", stringToPath),
        SPIDY_SIM("xrPathToString", pathToString),
        SPIDY_SIM("xrCreateActionSet", createActionSet),
        SPIDY_SIM("xrDestroyActionSet", destroyActionSet),
        SPIDY_SIM("xrCreateAction", createAction),
        SPIDY_SIM("xrDestroyAction", destroyAction),
        SPIDY_SIM("xrSuggestInteractionProfileBindings", suggestBindings),
        SPIDY_SIM("xrAttachSessionActionSets", attachSets),
        SPIDY_SIM("xrGetCurrentInteractionProfile", currentProfile),
        SPIDY_SIM("xrSyncActions", syncActions),
        SPIDY_SIM("xrGetActionStateBoolean", stateBoolean),
        SPIDY_SIM("xrGetActionStateFloat", stateFloat),
        SPIDY_SIM("xrGetActionStateVector2f", stateVector),
        SPIDY_SIM("xrGetActionStatePose", statePose),
        SPIDY_SIM("xrApplyHapticFeedback", applyHaptic),
        SPIDY_SIM("xrStopHapticFeedback", stopHaptic),
        SPIDY_SIM("xrWaitFrame", waitFrame),
        SPIDY_SIM("xrBeginFrame", beginFrame),
        SPIDY_SIM("xrEndFrame", endFrame),
#undef SPIDY_SIM
    };
    const auto found = functions.find(name);
    *out = found == functions.end() ? nullptr : found->second;
    return *out ? XR_SUCCESS : XR_ERROR_FUNCTION_UNSUPPORTED;
}
} // namespace

extern "C" __declspec(dllexport) XrResult XRAPI_CALL
xrNegotiateLoaderRuntimeInterface(const XrNegotiateLoaderInfo* loader, XrNegotiateRuntimeRequest* request) {
    if (!loader || !request || loader->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
        request->structType != XR_LOADER_INTERFACE_STRUCT_RUNTIME_REQUEST ||
        loader->minInterfaceVersion > XR_CURRENT_LOADER_RUNTIME_VERSION)
        return XR_ERROR_INITIALIZATION_FAILED;
    request->runtimeInterfaceVersion = XR_CURRENT_LOADER_RUNTIME_VERSION;
    request->runtimeApiVersion = XR_MAKE_VERSION(1, 0, 34);
    request->getInstanceProcAddr = getProc;
    return XR_SUCCESS;
}
