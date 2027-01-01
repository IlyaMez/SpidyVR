#include "spidy/window_mirror.hpp"
#include <algorithm>
#include <cstring>
#include <d3dcompiler.h>

using Microsoft::WRL::ComPtr;
namespace spidy {
namespace {
// The eye and the window hold display-encoded values and neither view is sRGB, so what is sampled is what is
// stored. The HUD is laid on in light, as the headset does, from four points of each of the window's pixels: the
// window shows the panel at about half its size, where one point skips the thin strokes of its letters.
constexpr char shader[] = R"(
Texture2D eye : register(t0);
Texture2D hud : register(t1);
SamplerState scaled : register(s0);
cbuffer Part : register(b0) {
    float2 targetPixel; float2 offset; float2 scale; float2 unused;
    float4 across; float4 down; float4 depth; // steady_hud::OnEye; depth.w: there is a panel
};
float4 vs(uint id : SV_VertexID) : SV_POSITION {
    const float2 corner = float2((id << 1) & 2, id & 2);
    return float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
}
float3 light(float3 c) { return c <= .04045 ? c / 12.92 : pow(abs(c + .055) / 1.055, 2.4); }
float3 stored(float3 c) { return c <= .0031308 ? c * 12.92 : 1.055 * pow(abs(c), 1 / 2.4) - .055; }
float4 ps(float4 position : SV_POSITION) : SV_TARGET {
    const float3 seen = eye.SampleLevel(scaled, offset + position.xy * targetPixel * scale, 0).rgb;
    if (depth.w == 0)
        return float4(seen, 1);
    float4 panel = 0;
    for (uint i = 0; i < 4; ++i) {
        const float2 within = float2(i & 1, i >> 1) * .5 - .25;
        const float3 at = float3(offset + (position.xy + within) * targetPixel * scale, 1);
        const float far = dot(depth.xyz, at);
        if (far > 0) {
            const float2 place = float2(dot(across.xyz, at), dot(down.xyz, at)) / far;
            if (all(place >= 0) && all(place <= 1)) {
                const float4 h = hud.SampleLevel(scaled, place, 0);
                panel += float4(light(h.rgb), h.a) / 4;
            }
        }
    }
    if (!any(panel))
        return float4(seen, 1);
    return float4(stored(saturate(panel.rgb + light(seen) * (1 - panel.a))), 1);
}
)";
constexpr UINT constants = 20;
} // namespace
bool WindowMirror::prepare(ID3D12Device* device, DXGI_FORMAT window) {
    if (failed_ || !device)
        return false;
    if (state_ && format_ == window)
        return true;
    failed_ = true; // cleared at the end: a failure is not tried again every frame
    if (!root_) {
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 0, 0, 0};
        D3D12_ROOT_PARAMETER parameters[2]{};
        parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[0].DescriptorTable = {1, &range};
        parameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        parameters[1].Constants.Num32BitValues = constants;
        parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_STATIC_SAMPLER_DESC sampler{};
        sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        sampler.MaxLOD = D3D12_FLOAT32_MAX;
        sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rs{2, parameters, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE};
        ComPtr<ID3DBlob> signature, error;
        D3D12_DESCRIPTOR_HEAP_DESC views{};
        views.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        views.NumDescriptors = 2 * slots;
        views.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        D3D12_DESCRIPTOR_HEAP_DESC targets{};
        targets.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        targets.NumDescriptors = slots;
        if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error)) ||
            FAILED(device->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
                                               IID_PPV_ARGS(&root_))) ||
            FAILED(device->CreateDescriptorHeap(&views, IID_PPV_ARGS(&sources_))) ||
            FAILED(device->CreateDescriptorHeap(&targets, IID_PPV_ARGS(&targets_))))
            return false;
        sourceStep_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
        targetStep_ = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        device_ = device;
    }
    ComPtr<ID3DBlob> vs, ps, error;
    if (FAILED(D3DCompile(shader, std::strlen(shader), "spidy_mirror", nullptr, nullptr, "vs", "vs_5_0",
                          D3DCOMPILE_ENABLE_STRICTNESS, 0, &vs, &error)) ||
        FAILED(D3DCompile(shader, std::strlen(shader), "spidy_mirror", nullptr, nullptr, "ps", "ps_5_0",
                          D3DCOMPILE_ENABLE_STRICTNESS, 0, &ps, &error)))
        return false;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root_.Get();
    d.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    d.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = window;
    d.SampleDesc.Count = 1;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    auto& blend = d.BlendState.RenderTarget[0];
    blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_ZERO;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    state_.Reset();
    if (FAILED(device->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(&state_))))
        return false;
    format_ = window;
    failed_ = false;
    return true;
}
void WindowMirror::record(ID3D12GraphicsCommandList* list, unsigned slot, const Picture& picture) {
    if (!state_ || slot >= slots || !picture.eye || !picture.window)
        return;
    D3D12_SHADER_RESOURCE_VIEW_DESC sv{};
    sv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    sv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    sv.Texture2D.MipLevels = 1;
    const bool panel = picture.hud && picture.place.valid;
    auto source = sources_->GetCPUDescriptorHandleForHeapStart();
    source.ptr += static_cast<SIZE_T>(slot) * 2 * sourceStep_;
    device_->CreateShaderResourceView(picture.eye, &sv, source);
    source.ptr += sourceStep_;
    device_->CreateShaderResourceView(panel ? picture.hud : nullptr, &sv, source);
    D3D12_RENDER_TARGET_VIEW_DESC rv{};
    rv.Format = format_;
    rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    auto target = targets_->GetCPUDescriptorHandleForHeapStart();
    target.ptr += static_cast<SIZE_T>(slot) * targetStep_;
    device_->CreateRenderTargetView(picture.window, &rv, target);
    const auto eye = picture.eye->GetDesc(), window = picture.window->GetDesc();
    const float wide = static_cast<float>(window.Width), high = static_cast<float>(window.Height);
    // The part of the eye with the window's shape, about its middle.
    const float shape = wide / high, image = static_cast<float>(eye.Width) / static_cast<float>(eye.Height);
    const float across = shape < image ? shape / image : 1, down = shape < image ? 1 : image / shape;
    float part[constants]{1 / wide, 1 / high, (1 - across) / 2, (1 - down) / 2, across, down};
    if (panel) {
        std::copy_n(picture.place.across.begin(), 3, part + 8);
        std::copy_n(picture.place.down.begin(), 3, part + 12);
        std::copy_n(picture.place.depth.begin(), 3, part + 16);
        part[19] = 1;
    }
    list->SetPipelineState(state_.Get());
    list->SetGraphicsRootSignature(root_.Get());
    ID3D12DescriptorHeap* heaps[] = {sources_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    auto table = sources_->GetGPUDescriptorHandleForHeapStart();
    table.ptr += static_cast<UINT64>(slot) * 2 * sourceStep_;
    list->SetGraphicsRootDescriptorTable(0, table);
    list->SetGraphicsRoot32BitConstants(1, constants, part, 0);
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    const D3D12_VIEWPORT viewport{0, 0, wide, high, 0, 1};
    const D3D12_RECT rect{0, 0, static_cast<LONG>(window.Width), static_cast<LONG>(window.Height)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &rect);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->DrawInstanced(3, 1, 0, 0);
}
} // namespace spidy
