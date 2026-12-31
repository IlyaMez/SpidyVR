#pragma once
// Draws Spidy's phone (phone_model.hpp) as a thing of the game's world, into the pictures the game makes of that
// world (native_phone.hpp). Its body goes into the images in which the game keeps what its light is to fall on,
// before the light does: so the sun, the lamps, the shadows and what the glass mirrors are the game's own, and a
// finger in front of it hides it. Its lit screen goes onto the finished eye, as sharp as the headset can show it,
// wherever nothing is in front of it.
//
// The drawing calls only record commands, into lists of the caller's: the game's queue (native_eye_gpu.cpp), the
// graphics test's own otherwise. prepare(), room() and picture() take their time, and are for a thread of the caller's
// own; the others may run meanwhile. Matrices are the game's: a point (a row) times the matrix.
#include "math.hpp"
#include <array>
#include <atomic>
#include <cstdint>
#include <d3d12.h>
#include <iterator>
#include <mutex>
#include <span>
#include <wrl/client.h>

namespace spidy {
class PhoneRenderer {
  public:
    static constexpr unsigned slots = 3; // frames of the screen that may be in flight together
    // A barrier on an image, recorded so that whoever follows the game's own does not take it for one of them.
    using Turn = void (*)(ID3D12GraphicsCommandList*, ID3D12Resource*, D3D12_RESOURCE_STATES, D3D12_RESOURCE_STATES);
    // Whether the GPU has gone past a fence (Screen::fence).
    using Passed = bool (*)(uint64_t);
    PhoneRenderer() = default;
    ~PhoneRenderer();
    PhoneRenderer(const PhoneRenderer&) = delete;
    PhoneRenderer& operator=(const PhoneRenderer&) = delete;

    // What every frame draws with, made once for the device: shapes and shaders. False when it refuses: nothing is
    // drawn then.
    bool prepare(ID3D12Device* device);
    // Room for the scene's distances about the phone, of eyes rendered at this size. Again for another size.
    bool room(unsigned width, unsigned height);
    // A new picture for the screen (display-encoded RGBA, rows from the top left), brought to the GPU on a queue of
    // its own; it takes the place of the last one at `seconds`, over fadeSeconds. False when there is no free place
    // for it yet, or it could not be made.
    static constexpr float fadeSeconds = .12f;
    bool picture(std::span<const uint32_t> pixels, unsigned width, unsigned height, double seconds, Passed passed);

    // Lets go of the pictures and the room, once nothing drawn with them is on its way to the GPU any more. The next
    // use makes them again.
    void rest();

    // One eye's images as the game renders them: every surface's normal and what it mirrors (R16G16B16A16_UINT), what
    // it scatters (R8G8B8A8, sRGB), how far ahead it is (R32_FLOAT, metres), how far it moved since the last frame
    // (R16G16_FLOAT, pixels), all in RENDER_TARGET state, and the depth (D32_FLOAT_S8X24_UINT) in DEPTH_WRITE.
    struct Scene {
        ID3D12Resource* surface{};
        ID3D12Resource* diffuse{};
        ID3D12Resource* distance{};
        ID3D12Resource* motion{};
        ID3D12Resource* depth{};
        float x{}, y{}, width{}, height{}; // the part of them the eye is
    };
    struct Body {
        // From the phone's own space to the eye's image, this frame and the one before, both with this frame's jitter.
        Mat4 clip{}, clipBefore{};
        Vec3 right{1, 0, 0}, up{0, 1, 0}, out{0, 0, 1}; // its axes in the world
        float share = 1;                                // how much of it is there: it comes and goes as fine grain
        uint32_t frame{};
    };
    // Records the body, and keeps the distances about it for the screen. False when it is out of the picture, or
    // something is not made yet.
    bool body(ID3D12GraphicsCommandList* list, unsigned eye, const Scene& scene, const Body& body, Turn turn);
    struct Screen {
        // To the finished eye, without the jitter, and as the body was drawn.
        Mat4 clip{}, clipScene{};
        float light = 1; // 0 off
        double seconds{};
        uint64_t fence{}; // the one the list will have passed
    };
    // Records the lit screen over `target` (R8G8B8A8_UNORM, display-encoded, in RENDER_TARGET state), the eye the last
    // body() was of. `slot`: one whose last list the GPU has finished. False when there is nothing to draw.
    bool screen(ID3D12GraphicsCommandList* list, unsigned slot, unsigned eye, ID3D12Resource* target, unsigned width,
                unsigned height, const Screen& screen);
    // Empties `image` (in RENDER_TARGET state) where the phone is in the finished eye: one the game lays over the eye
    // in the end, its HUD, which is behind the phone. `clip` as Screen's. False when it is not of a kind known here.
    bool hide(ID3D12GraphicsCommandList* list, ID3D12Resource* image, const Mat4& clip);
    // Why the last call drew or made nothing: a short word for the log.
    const char* why() const {
        return why_;
    }
    // Whether body() has all it needs for eyes of that size, and screen() a picture.
    bool ready(unsigned width, unsigned height) const;
    bool pictured() const;

  private:
    template <class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    static constexpr int levels = 6; // the picture and its smaller selves
    // The kinds of images hide() knows.
    static constexpr DXGI_FORMAT hidden[] = {
        DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM,
        DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT};
    struct Upload {
        ComPtr<ID3D12Resource> resource;
        uint8_t* bytes{};
        uint64_t size{};
    };
    struct Shot {
        ComPtr<ID3D12Resource> texture;
        uint64_t fence{}; // the last list that shows it
    };
    struct Room {
        ComPtr<ID3D12Resource> distances[2];
        unsigned width{}, height{};
    };
    bool shaders();
    bool shapes();
    bool buffer(ComPtr<ID3D12Resource>& out, D3D12_HEAP_TYPE type, uint64_t size) const;
    bool upload(uint64_t size);
    // What `record` puts on the list of the renderer's own queue, done when it is back.
    template <class F> bool carry(F&& record);

    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<ID3D12CommandAllocator> allocator_;
    ComPtr<ID3D12GraphicsCommandList> list_;
    ComPtr<ID3D12Fence> fence_;
    uint64_t carried_{};
    HANDLE done_{};
    Upload upload_;
    ComPtr<ID3D12RootSignature> bodyRoot_, screenRoot_;
    ComPtr<ID3D12PipelineState> body_[2], screen_; // the body's second: where what is nearer has the greater depth
    ComPtr<ID3D12PipelineState> hide_[std::size(hidden)];
    ComPtr<ID3D12DescriptorHeap> targets_, depths_, sources_;
    ComPtr<ID3D12Resource> points_, corners_;
    D3D12_VERTEX_BUFFER_VIEW pointsView_{};
    D3D12_INDEX_BUFFER_VIEW cornersView_{};
    unsigned count_{};
    // What the two threads share.
    mutable std::mutex shared_;
    bool made_{};
    std::array<Shot, 3> shots_;
    int now_ = -1, before_ = -1;
    double since_{};
    Room room_, outgrown_;
    struct Kept {
        bool there{};
        float x{}, y{}, width{}, height{};
    } kept_[2];
    std::atomic<const char*> why_{"not prepared"};
};
} // namespace spidy
