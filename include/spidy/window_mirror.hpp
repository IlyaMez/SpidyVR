#pragma once
#include "steady_hud.hpp"
#include <d3d12.h>
#include <wrl/client.h>

// What the game's window shows while the headset is on: the left eye as the headset shows it, cut to the window's
// shape about its middle, not stretched. With STEADY HUD the headset lays the game's HUD over the eyes as a layer of
// its own, so the eye's picture has none; the window gets it here, where the eye sees that layer and blended as the
// headset blends it. Without it whoever records or streams the window showed a game without a HUD (January 1).
namespace spidy {
class WindowMirror {
  public:
    // Pictures drawn at once, each with a slot of its own until the GPU has finished it.
    static constexpr unsigned slots = 3;
    struct Picture {
        // The eye and the HUD's panel (null: none): R8G8B8A8 that may be read as UNORM, display-encoded, in
        // PIXEL_SHADER_RESOURCE state. The panel's colour is already multiplied by its cover (alpha).
        ID3D12Resource *eye{}, *hud{};
        steady_hud::OnEye place{};
        ID3D12Resource* window{}; // in RENDER_TARGET state, seen as prepare()'s format
    };
    // Makes what drawing on a window of this format takes. False: it cannot be made, and is not tried again.
    bool prepare(ID3D12Device* device, DXGI_FORMAT window);
    // Draws the picture over the whole window.
    void record(ID3D12GraphicsCommandList* list, unsigned slot, const Picture& picture);

  private:
    Microsoft::WRL::ComPtr<ID3D12Device> device_;
    Microsoft::WRL::ComPtr<ID3D12RootSignature> root_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState> state_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> sources_, targets_;
    UINT sourceStep_{}, targetStep_{};
    DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
    bool failed_{};
};
} // namespace spidy
