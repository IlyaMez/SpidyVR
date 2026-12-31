#pragma once
// Draws the main menu's costume (title_costume.hpp) over an image of the menu's scene: the headset, and over
// Christmas the hat, in the light of that scene. The image itself is never read: his mask stands in for its
// depth, hiding what is behind his head and taking the pieces' shadows. Everything is drawn into a small image
// of its own about his head, smoothed (8 samples a pixel), then laid over the target.
//
// It only records commands, into a list of the caller's: the game's queue in the menu (native_eye_gpu.cpp),
// spidy_costume_preview's and the graphics test's own otherwise.
#include "title_costume.hpp"
#include <array>
#include <cstdint>
#include <d3d12.h>
#include <wrl/client.h>

namespace spidy {
class CostumeRenderer {
  public:
    static constexpr unsigned slots = 6; // frames that may be in flight together
    // The camera: world to its right, up and back (native_view::view), and the tangents of its field of view,
    // left and down negative.
    struct View {
        Mat4 world{};
        float left{}, right{}, down{}, up{};
    };
    struct Look {
        bool hat{};
        float shown = 1; // 0 not at all, 1 whole
        double seconds{};
    };
    // Makes what every frame draws with, for a target seen as `format`; `light`: that holds light values
    // (scRGB), not display-encoded ones. Takes a good part of a second the first time, on any thread; for another
    // format later far less. False when the device refuses: nothing is drawn then.
    bool prepare(ID3D12Device* device, DXGI_FORMAT format, bool light);
    // Records one frame over `target`, which is in RENDER_TARGET state before and after. `slot`: 0 to
    // slots - 1, one whose last list the GPU has finished. False when there is nothing to draw (he is out of
    // the view, too near or too large) or something could not be made.
    bool record(ID3D12GraphicsCommandList* list, unsigned slot, ID3D12Resource* target, unsigned width,
                unsigned height, const title_costume::Head& head, const View& view, const Look& look);
    // Why the last prepare() or record() drew nothing: a short word for the log.
    const char* why() const {
        return why_;
    }

  private:
    template <class T> using ComPtr = Microsoft::WRL::ComPtr<T>;
    struct Buffer {
        ComPtr<ID3D12Resource> resource;
        uint8_t* bytes{};
        uint64_t size{};
    };
    struct Range {
        D3D12_VERTEX_BUFFER_VIEW points{};
        D3D12_INDEX_BUFFER_VIEW corners{};
        UINT count{};
    };
    bool upload(Buffer& buffer, uint64_t size);
    static Range put(Buffer& buffer, uint64_t& at, const title_costume::Mesh& mesh);
    bool pipelines(DXGI_FORMAT format);
    bool tile(unsigned side);
    bool worn(bool hat);

    ComPtr<ID3D12Device> device_;
    ComPtr<ID3D12RootSignature> root_;
    ComPtr<ID3D12PipelineState> hide_, shade_, solid_, fur_, lay_;
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
    bool light_{};
    UINT samples_{};
    // The image about his head: drawn, its depth, and smoothed.
    ComPtr<ID3D12Resource> drawn_, depth_, smoothed_;
    ComPtr<ID3D12DescriptorHeap> targets_, depths_, sources_;
    unsigned side_{}, tiles_{};
    // The smaller one it replaced, which a list may still use.
    std::array<ComPtr<ID3D12Resource>, 3> old_;
    // The headset and the mask, bareheaded and under the hat with its brim, and each slot's constants and hat.
    struct Worn {
        Buffer buffer;
        Range mask, headset, brim;
    };
    std::array<Worn, 2> worn_;
    std::array<Buffer, slots> frames_;
    title_costume::Hat hat_;
    title_costume::Tip tip_;
    const char* why_ = "not prepared";
};
} // namespace spidy
