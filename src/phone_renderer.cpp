// Spidy's phone drawn into the game's picture of its world (phone_renderer.hpp).
#include "spidy/phone_renderer.hpp"
#include "spidy/phone_model.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <d3dcompiler.h>
#include <iterator>
#include <limits>
#include <memory>
#include <vector>

namespace spidy {
PhoneRenderer::~PhoneRenderer() {
    if (done_)
        CloseHandle(done_);
}
namespace {
constexpr DXGI_FORMAT pictureFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, targetFormat = DXGI_FORMAT_R8G8B8A8_UNORM,
                      distanceFormat = DXGI_FORMAT_R32_FLOAT, depthFormat = DXGI_FORMAT_D32_FLOAT_S8X24_UINT;
constexpr DXGI_FORMAT sceneFormats[] = {DXGI_FORMAT_R16G16B16A16_UINT, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,
                                        distanceFormat, DXGI_FORMAT_R16G16_FLOAT};
// A corner of the body: where, its normal, and square roots of what it scatters and mirrors, its gloss last.
struct Corner {
    float at[3];
    int16_t normal[4];
    uint8_t diffuse[4], mirror[4];
};
static_assert(sizeof(Corner) == 28);
struct BodyConstants {
    Mat4 clip, clipBefore;
    float right[3], share;
    float up[3], frame;
    float out[3], unused;
    float place[2], size[2];
};
static_assert(sizeof(BodyConstants) == 48 * 4);
struct ScreenConstants {
    Mat4 clip, clipScene;
    float plane[3], light;
    float half[2], corner, front;
    float place[2], size[2];
    float shift, unused[3];
};
static_assert(sizeof(ScreenConstants) == 48 * 4);

const char* const shader = R"(
#if defined(HIDE)
cbuffer Hide : register(b0) { row_major float4x4 toClip; };
float4 vs(float3 at : POSITION) : SV_Position { return mul(float4(at, 1), toClip); }
float4 ps() : SV_Target { return 0; }
#elif defined(BODY)
cbuffer Body : register(b0) {
    row_major float4x4 toClip; row_major float4x4 toClipBefore;
    float3 right; float share; float3 up; float frame; float3 outward; float unused;
    float2 place; float2 size;
};
struct In { float3 at : POSITION; float4 normal : NORMAL; float4 diffuse : DIFFUSE; float4 mirror : MIRROR; };
struct Mid {
    float4 at : SV_Position; float4 before : BEFORE; float3 normal : NORMAL; float3 diffuse : DIFFUSE;
    float4 mirror : MIRROR;
};
Mid vs(In v) {
    Mid o;
    o.at = mul(float4(v.at, 1), toClip);
    o.before = mul(float4(v.at, 1), toClipBefore);
    o.normal = right * v.normal.x + up * v.normal.y + outward * v.normal.z;
    o.diffuse = v.diffuse.rgb * v.diffuse.rgb;
    o.mirror = v.mirror;
    return o;
}
// What the game's own surfaces write (its "GBuffer" shaders, December 30): the normal laid flat, 12 bits a way, with
// what kind of surface it is; the square roots of what it mirrors, and its gloss; what it scatters, and how open it
// lies; how far ahead; how many pixels it moved.
struct Surface {
    uint4 normal : SV_Target0; float4 diffuse : SV_Target1; float distance : SV_Target2; float2 motion : SV_Target3;
};
Surface ps(Mid i) {
    // Coming and going it is there in some of a pixel's frames and not in others, which the game's smoothing joins.
    const float grain = frac(52.9829189 * frac(dot(i.at.xy + 5.588238 * frame, float2(.06711056, .00583715))));
    clip(share < 1 ? share - grain - .0001 : 1);
    const float3 n = normalize(i.normal);
    const float2 flat2 = n.xy / sqrt(8 * abs(n.z) + 8) * 5791.204590 + 2048;
    const uint4 mirror = uint4(saturate(i.mirror) * 255 + .5);
    Surface o;
    o.normal = uint4(uint(flat2.x) | 0x1000, uint(flat2.y) | 0x3000 | (n.z < 0 ? 0x8000 : 0),
                     mirror.r << 8 | mirror.g, mirror.b << 8 | mirror.a);
    o.diffuse = float4(i.diffuse, 1);
    o.distance = i.at.w;
    const float2 before = i.before.xy / i.before.w * float2(.5, -.5) + .5;
    o.motion = i.at.xy - place - before * size;
    return o;
}
#else
cbuffer Screen : register(b0) {
    row_major float4x4 toClip; row_major float4x4 toScene;
    float3 plane; float light; float2 extent; float corner; float front;
    float2 place; float2 size; float shift; float3 unused;
};
Texture2D now : register(t0);
Texture2D before : register(t1);
Texture2D<float> distances : register(t2);
SamplerState sharp : register(s0);
struct Mid { float4 at : SV_Position; float2 uv : UV; float4 scene : SCENE; };
Mid vs(uint id : SV_VertexID) {
    const float2 c = float2((id & 1) ? 1 : -1, (id & 2) ? 1 : -1);
    const float4 p = float4(c * extent, front, 1);
    Mid o;
    o.at = mul(p, toClip);
    o.uv = c * float2(.5, -.5) + .5;
    o.scene = mul(p, toScene);
    return o;
}
// How much of the screen is seen here: nothing of the scene nearer than the glass, over nine of the scene's own
// pixels, which are larger than the eye's. How far the glass is at each of them follows from its plane.
float seen(float4 scene) {
    const float2 at = (scene.xy / scene.w * float2(.5, -.5) + .5) * size - .5;
    const float2 middle = floor(at + .5), f = at - middle;
    const float3 across = float3(.5 * (.5 - f.x) * (.5 - f.x), .75 - f.x * f.x, .5 * (.5 + f.x) * (.5 + f.x));
    const float3 down = float3(.5 * (.5 - f.y) * (.5 - f.y), .75 - f.y * f.y, .5 * (.5 + f.y) * (.5 + f.y));
    float all = 0;
    [unroll] for (int y = 0; y < 3; ++y)
        [unroll] for (int x = 0; x < 3; ++x) {
            const float2 p = clamp(middle + float2(x - 1, y - 1), 0, size - 1);
            const float2 way = ((p + .5) / size - .5) * float2(2, -2);
            const float glass = 1 / max(dot(plane, float3(way, 1)), 1e-4);
            all += across[x] * down[y] * (distances.Load(int3(p + place, 0)) > glass * .9995 - .0012 ? 1 : 0);
        }
    return all;
}
float4 ps(Mid i) : SV_Target {
    const float2 q = abs(i.uv - .5) * 2 * extent - extent + corner;
    const float beyond = length(max(q, 0)) + min(max(q.x, q.y), 0) - corner;
    const float inside = saturate(.5 - beyond / max(fwidth(beyond), 1e-6));
    float3 c = now.Sample(sharp, i.uv).rgb;
    if (shift < 1) c = lerp(before.Sample(sharp, i.uv).rgb, c, shift);
    c = saturate(c * light) * inside * seen(i.scene);
    return float4(lerp(c * 12.92, 1.055 * pow(max(c, 1e-5), 1 / 2.4) - .055, step(.0031308, c)), 0);
}
#endif
)";

uint8_t toByte(float v) {
    return static_cast<uint8_t>(std::clamp(v, 0.f, 1.f) * 255 + .5f);
}
int16_t signedShare(float v) {
    return static_cast<int16_t>(std::lround(std::clamp(v, -1.f, 1.f) * 32767));
}
struct Clip {
    float x{}, y{}, z{}, w{};
};
Clip onto(const Mat4& m, Vec3 p) {
    const auto of = [&](int c) { return p.x * m[c] + p.y * m[4 + c] + p.z * m[8 + c] + m[12 + c]; };
    return {of(0), of(1), of(2), of(3)};
}
// The kind of view an image is drawn on through.
DXGI_FORMAT drawnAs(DXGI_FORMAT image) {
    switch (image) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    default:
        return image;
    }
}
// Whether of two things the nearer has the greater depth, which is how a view's projection has it: the game's own, and
// not that of its shadows (December 31: tested the usual way round, the phone was only to be seen where the hand was
// in front of it).
bool nearerIsGreater(const Mat4& m) {
    // Before its division by w, how far ahead a point is, its depth is a w + b: divided, b / w is what falls or rises.
    const Vec3 ahead{m[3], m[7], m[11]}, deep{m[2], m[6], m[10]};
    return m[14] - m[15] * dot(deep, ahead) / dot(ahead, ahead) > 0;
}
// The phone's glass as an eye sees it: one over how far ahead it is, a x + b y + c over the picture's x and y (-1 to 1,
// y up). `front`: it is seen from its front, x to the right as y goes up.
struct Glass {
    Vec3 plane{};
    bool front{};
};
Glass glassOf(const Mat4& m) {
    const float z = phone_model::halfDepth;
    const Clip o = onto(m, {0, 0, z}), a = onto(m, {.1f, 0, z}), b = onto(m, {0, .1f, z});
    const Vec3 p{o.x, o.y, o.w}, q{a.x, a.y, a.w}, r{b.x, b.y, b.w};
    // (p, q, r as rows) times the plane is (1, 1, 1); from its edge there is no such plane.
    const float d = dot(p, cross(q, r));
    if (!(d > 1e-9f) || !(o.w > 0))
        return {};
    return {(cross(q, r) + cross(r, p) + cross(p, q)) * (1 / d), true};
}
float toLight(uint8_t v) {
    const float c = static_cast<float>(v) / 255;
    return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
}
uint8_t toDisplay(float c) {
    return toByte(c <= .0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - .055f);
}
// A picture at half its size, each pixel the light of four.
std::vector<uint32_t> halved(std::span<const uint32_t> from, unsigned width, unsigned height) {
    static const auto light = [] {
        std::array<float, 256> t{};
        for (int i = 0; i < 256; ++i)
            t[i] = toLight(static_cast<uint8_t>(i));
        return t;
    }();
    static const auto display = [] {
        std::array<uint8_t, 4097> t{};
        for (int i = 0; i < 4097; ++i)
            t[i] = toDisplay(static_cast<float>(i) / 4096);
        return t;
    }();
    const unsigned w = std::max(width / 2, 1u), h = std::max(height / 2, 1u);
    std::vector<uint32_t> out(static_cast<size_t>(w) * h);
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
            const auto* a = &from[static_cast<size_t>(y * 2) * width + x * 2];
            const auto* b = y * 2 + 1 < height ? a + width : a;
            const unsigned right = x * 2 + 1 < width ? 1 : 0;
            uint32_t pixel = 0xff000000u;
            for (int c = 0; c < 24; c += 8) {
                const float sum = light[a[0] >> c & 255] + light[a[right] >> c & 255] + light[b[0] >> c & 255] +
                                  light[b[right] >> c & 255];
                pixel |= static_cast<uint32_t>(display[static_cast<size_t>(sum * 1024 + .5f)]) << c;
            }
            out[static_cast<size_t>(y) * w + x] = pixel;
        }
    return out;
}
} // namespace

bool PhoneRenderer::buffer(ComPtr<ID3D12Resource>& out, D3D12_HEAP_TYPE type, uint64_t size) const {
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = type;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size;
    d.Height = d.DepthOrArraySize = d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    return SUCCEEDED(device_->CreateCommittedResource(
        &heap, D3D12_HEAP_FLAG_NONE, &d,
        type == D3D12_HEAP_TYPE_UPLOAD ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COMMON, nullptr,
        IID_PPV_ARGS(out.ReleaseAndGetAddressOf())));
}
bool PhoneRenderer::upload(uint64_t size) {
    if (upload_.resource && upload_.size >= size)
        return true;
    upload_ = {};
    const D3D12_RANGE none{};
    if (!buffer(upload_.resource, D3D12_HEAP_TYPE_UPLOAD, size) ||
        FAILED(upload_.resource->Map(0, &none, reinterpret_cast<void**>(&upload_.bytes)))) {
        upload_ = {};
        return false;
    }
    upload_.size = size;
    return true;
}
// The images and buffers it fills stay in their common state: a copy queue writes them from it, any other queue
// reads them from it, and neither leaves them in another.
template <class F> bool PhoneRenderer::carry(F&& record) {
    if (FAILED(allocator_->Reset()) || FAILED(list_->Reset(allocator_.Get(), nullptr)))
        return false;
    record(list_.Get());
    if (FAILED(list_->Close()))
        return false;
    ID3D12CommandList* lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    if (FAILED(queue_->Signal(fence_.Get(), ++carried_)))
        return false;
    return fence_->GetCompletedValue() >= carried_ ||
           (SUCCEEDED(fence_->SetEventOnCompletion(carried_, done_)) &&
            WaitForSingleObject(done_, 2000) == WAIT_OBJECT_0 && fence_->GetCompletedValue() != UINT64_MAX);
}
bool PhoneRenderer::shaders() {
    const auto signature = [&](const D3D12_ROOT_SIGNATURE_DESC& d, ComPtr<ID3D12RootSignature>& out) {
        ComPtr<ID3DBlob> bytes, error;
        return SUCCEEDED(D3D12SerializeRootSignature(&d, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &error)) &&
               SUCCEEDED(device_->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(),
                                                      IID_PPV_ARGS(out.ReleaseAndGetAddressOf())));
    };
    D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0, 0, 0};
    D3D12_ROOT_PARAMETER parameters[2]{};
    parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameters[0].Constants.Num32BitValues = 48;
    parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameters[1].DescriptorTable = {1, &range};
    parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_ANISOTROPIC;
    sampler.MaxAnisotropy = 8;
    sampler.MipLODBias = -.4f; // letters crisp rather than calm
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    if (!signature({1, parameters, 0, nullptr, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT},
                   bodyRoot_) ||
        !signature({2, parameters, 1, &sampler, D3D12_ROOT_SIGNATURE_FLAG_NONE}, screenRoot_))
        return false;
    // Shader model 5.0: the game brings an old compiler, which knows no later one.
    const auto compiled = [&](const char* entry, const char* model, const char* kind) {
        const D3D_SHADER_MACRO macros[] = {{kind, "1"}, {}};
        ComPtr<ID3DBlob> code, error;
        if (FAILED(D3DCompile(shader, std::strlen(shader), "spidy_phone", macros, nullptr, entry, model,
                              D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &error))) {
            code.Reset();
            if (error)
                OutputDebugStringA(static_cast<const char*>(error->GetBufferPointer()));
        }
        return code;
    };
    const auto bytes = [](const ComPtr<ID3DBlob>& code) {
        return D3D12_SHADER_BYTECODE{code->GetBufferPointer(), code->GetBufferSize()};
    };
    const D3D12_INPUT_ELEMENT_DESC input[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(Corner, at),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R16G16B16A16_SNORM, 0, offsetof(Corner, normal),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"DIFFUSE", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(Corner, diffuse),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"MIRROR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(Corner, mirror),
         D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    // `each` is told which of `out` is being made, to set what they differ in.
    const auto make = [&](const char* kind, D3D12_GRAPHICS_PIPELINE_STATE_DESC& d,
                          std::span<ComPtr<ID3D12PipelineState>> out, const auto& each) {
        const auto v = compiled("vs", "vs_5_0", kind), p = compiled("ps", "ps_5_0", kind);
        why_ = kind;
        if (!v || !p)
            return false;
        d.VS = bytes(v);
        d.PS = bytes(p);
        for (size_t i = 0; i < out.size(); ++i) {
            each(i);
            if (FAILED(device_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(out[i].ReleaseAndGetAddressOf()))))
                return false;
        }
        return true;
    };
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.SampleDesc.Count = 1;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    for (auto& b : d.BlendState.RenderTarget) {
        b.SrcBlend = b.SrcBlendAlpha = D3D12_BLEND_ONE;
        b.DestBlend = b.DestBlendAlpha = D3D12_BLEND_ZERO;
        b.BlendOp = b.BlendOpAlpha = D3D12_BLEND_OP_ADD;
        b.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    }
    auto screen = d;
    d.pRootSignature = bodyRoot_.Get();
    d.InputLayout = {input, static_cast<UINT>(std::size(input))};
    auto hiding = d;
    hiding.NumRenderTargets = 1;
    d.NumRenderTargets = static_cast<UINT>(std::size(sceneFormats));
    std::copy(std::begin(sceneFormats), std::end(sceneFormats), d.RTVFormats);
    d.DSVFormat = depthFormat;
    auto& depth = d.DepthStencilState;
    depth.DepthEnable = TRUE;
    depth.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    // The stencil says what a surface is for: the phone is nothing special, whatever was there before it.
    depth.StencilEnable = TRUE;
    depth.StencilReadMask = depth.StencilWriteMask = 0xff;
    depth.FrontFace = depth.BackFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_REPLACE,
                                        D3D12_COMPARISON_FUNC_ALWAYS};
    // The second for a depth that is greater the nearer (nearerIsGreater).
    if (!make("BODY", d, body_, [&](size_t i) {
            depth.DepthFunc = i ? D3D12_COMPARISON_FUNC_GREATER_EQUAL : D3D12_COMPARISON_FUNC_LESS_EQUAL;
        }))
        return false;
    if (!make("HIDE", hiding, hide_, [&](size_t i) { hiding.RTVFormats[0] = hidden[i]; }))
        return false;
    // Its light adds to what the glass mirrors, and never past white.
    screen.pRootSignature = screenRoot_.Get();
    screen.NumRenderTargets = 1;
    screen.RTVFormats[0] = targetFormat;
    screen.BlendState.RenderTarget[0].BlendEnable = TRUE;
    screen.BlendState.RenderTarget[0].DestBlend = D3D12_BLEND_INV_SRC_COLOR;
    screen.BlendState.RenderTarget[0].DestBlendAlpha = D3D12_BLEND_ONE;
    return make("SCREEN", screen, {std::addressof(screen_), 1}, [](size_t) {});
}
bool PhoneRenderer::shapes() {
    const auto& mesh = phone_model::mesh();
    std::vector<Corner> points;
    points.reserve(mesh.points.size());
    for (const auto& p : mesh.points) {
        const auto& m = p.material;
        const auto root = [](float v) { return toByte(std::sqrt(std::max(v, 0.f))); };
        points.push_back({{p.at.x, p.at.y, p.at.z},
                          {signedShare(p.normal.x), signedShare(p.normal.y), signedShare(p.normal.z), 0},
                          {root(m.diffuse.x), root(m.diffuse.y), root(m.diffuse.z), 255},
                          {root(m.mirror.x), root(m.mirror.y), root(m.mirror.z), toByte(m.gloss)}});
    }
    if (points.empty() || points.size() > 0xffff)
        return false;
    std::vector<uint16_t> corners;
    corners.reserve(mesh.corners.size());
    for (const auto c : mesh.corners)
        corners.push_back(static_cast<uint16_t>(c));
    const auto pointBytes = static_cast<UINT>(points.size() * sizeof(Corner)),
               cornerBytes = static_cast<UINT>(corners.size() * sizeof(uint16_t));
    if (!upload(pointBytes + cornerBytes) || !buffer(points_, D3D12_HEAP_TYPE_DEFAULT, pointBytes) ||
        !buffer(corners_, D3D12_HEAP_TYPE_DEFAULT, cornerBytes))
        return false;
    std::memcpy(upload_.bytes, points.data(), pointBytes);
    std::memcpy(upload_.bytes + pointBytes, corners.data(), cornerBytes);
    if (!carry([&](ID3D12GraphicsCommandList* list) {
            list->CopyBufferRegion(points_.Get(), 0, upload_.resource.Get(), 0, pointBytes);
            list->CopyBufferRegion(corners_.Get(), 0, upload_.resource.Get(), pointBytes, cornerBytes);
        }))
        return false;
    pointsView_ = {points_->GetGPUVirtualAddress(), pointBytes, sizeof(Corner)};
    cornersView_ = {corners_->GetGPUVirtualAddress(), cornerBytes, DXGI_FORMAT_R16_UINT};
    count_ = static_cast<unsigned>(corners.size());
    return true;
}
bool PhoneRenderer::prepare(ID3D12Device* device) {
    if (!device || device_)
        return device_ && made_;
    device_ = device;
    why_ = "queue";
    D3D12_COMMAND_QUEUE_DESC q{};
    q.Type = D3D12_COMMAND_LIST_TYPE_COPY;
    done_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!done_ || FAILED(device_->CreateCommandQueue(&q, IID_PPV_ARGS(&queue_))) ||
        FAILED(device_->CreateCommandAllocator(q.Type, IID_PPV_ARGS(&allocator_))) ||
        FAILED(device_->CreateCommandList(0, q.Type, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_))) ||
        FAILED(list_->Close()) || FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_))))
        return false;
    const auto heap = [&](D3D12_DESCRIPTOR_HEAP_TYPE type, UINT count, bool seen, ComPtr<ID3D12DescriptorHeap>& out) {
        D3D12_DESCRIPTOR_HEAP_DESC d{};
        d.Type = type;
        d.NumDescriptors = count;
        d.Flags = seen ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        return SUCCEEDED(device_->CreateDescriptorHeap(&d, IID_PPV_ARGS(&out)));
    };
    why_ = "heaps";
    if (!heap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, static_cast<UINT>(std::size(sceneFormats)) + 2, false, targets_) ||
        !heap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false, depths_) ||
        !heap(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, slots * 2 * 3, true, sources_) || !shaders())
        return false;
    why_ = "shapes";
    if (!shapes())
        return false;
    std::lock_guard lock(shared_);
    made_ = true;
    why_ = "";
    return true;
}
bool PhoneRenderer::room(unsigned width, unsigned height) {
    if (!device_ || !width || !height)
        return false;
    {
        std::lock_guard lock(shared_);
        if (room_.width == width && room_.height == height)
            return true;
    }
    Room next;
    next.width = width;
    next.height = height;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = width;
    d.Height = height;
    d.DepthOrArraySize = d.MipLevels = 1;
    d.Format = distanceFormat;
    d.SampleDesc.Count = 1;
    for (auto& distances : next.distances)
        if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                                                    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                                    IID_PPV_ARGS(&distances)))) {
            why_ = "room";
            return false;
        }
    std::lock_guard lock(shared_);
    outgrown_ = std::move(room_); // a list may still read it: kept until this one is outgrown in its turn
    room_ = std::move(next);
    kept_[0] = kept_[1] = {};
    return true;
}
bool PhoneRenderer::picture(std::span<const uint32_t> pixels, unsigned width, unsigned height, double seconds,
                            Passed passed) {
    if (!device_ || !made_ || pixels.size() != static_cast<size_t>(width) * height || !width || !height)
        return false;
    int at = -1;
    {
        std::lock_guard lock(shared_);
        for (int i = 0; i < static_cast<int>(shots_.size()); ++i)
            if (i != now_ && i != before_ && (!shots_[i].fence || passed(shots_[i].fence)))
                at = i;
    }
    if (at < 0) {
        why_ = "pictures in use";
        return false;
    }
    auto& texture = shots_[at].texture;
    why_ = "picture";
    if (texture && (texture->GetDesc().Width != width || texture->GetDesc().Height != height))
        texture.Reset();
    if (!texture) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = width;
        d.Height = height;
        d.DepthOrArraySize = 1;
        d.MipLevels = levels;
        d.Format = pictureFormat;
        d.SampleDesc.Count = 1;
        if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COMMON,
                                                    nullptr, IID_PPV_ARGS(&texture))))
            return false;
    }
    const auto desc = texture->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT places[levels]{};
    UINT64 total{};
    device_->GetCopyableFootprints(&desc, 0, levels, 0, places, nullptr, nullptr, &total);
    if (!upload(total))
        return false;
    std::vector<uint32_t> smaller;
    for (int level = 0; level < levels; ++level) {
        const auto& f = places[level].Footprint;
        if (level)
            smaller = level == 1 ? halved(pixels, width, height)
                                 : halved(smaller, places[level - 1].Footprint.Width,
                                          places[level - 1].Footprint.Height);
        const uint32_t* rows = level ? smaller.data() : pixels.data();
        for (UINT y = 0; y < f.Height; ++y)
            std::memcpy(upload_.bytes + places[level].Offset + static_cast<size_t>(y) * f.RowPitch,
                        rows + static_cast<size_t>(y) * f.Width, f.Width * 4ull);
    }
    if (!carry([&](ID3D12GraphicsCommandList* list) {
            for (UINT level = 0; level < static_cast<UINT>(levels); ++level) {
                D3D12_TEXTURE_COPY_LOCATION to{texture.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}},
                    from{upload_.resource.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
                to.SubresourceIndex = level;
                from.PlacedFootprint = places[level];
                list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            }
        }))
        return false;
    std::lock_guard lock(shared_);
    before_ = now_;
    now_ = at;
    since_ = seconds;
    why_ = "";
    return true;
}
void PhoneRenderer::rest() {
    std::lock_guard lock(shared_);
    shots_ = {};
    now_ = before_ = -1;
    room_ = outgrown_ = {};
    kept_[0] = kept_[1] = {};
    upload_ = {};
}
bool PhoneRenderer::ready(unsigned width, unsigned height) const {
    std::lock_guard lock(shared_);
    return made_ && room_.width == width && room_.height == height;
}
bool PhoneRenderer::pictured() const {
    std::lock_guard lock(shared_);
    return now_ >= 0;
}
bool PhoneRenderer::body(ID3D12GraphicsCommandList* list, unsigned eye, const Scene& scene, const Body& body,
                         Turn turn) {
    if (eye > 1)
        return false;
    std::lock_guard lock(shared_);
    auto& kept = kept_[eye];
    kept = {};
    why_ = "not made yet";
    if (!made_ || !room_.width || !(scene.width >= 1) || !(scene.height >= 1))
        return false;
    // The pixels it can be on: those of the box about it. Partly behind the eye, all of them.
    using namespace phone_model;
    constexpr float none = std::numeric_limits<float>::infinity();
    float x0 = none, y0 = none, x1 = -none, y1 = -none;
    bool behind{}, ahead{};
    for (int i = 0; i < 8; ++i) {
        const Clip c = onto(body.clip, {(i & 1 ? 1 : -1) * (halfWidth + .003f), (i & 2 ? 1 : -1) * (halfHeight + .003f),
                                        (i & 4 ? 1 : -1) * (halfDepth + .004f)});
        if (!(c.w > .01f)) {
            behind = true;
            continue;
        }
        ahead = true;
        x0 = std::min(x0, c.x / c.w);
        x1 = std::max(x1, c.x / c.w);
        y0 = std::min(y0, c.y / c.w);
        y1 = std::max(y1, c.y / c.w);
    }
    why_ = "out of the picture";
    if (!ahead || (!behind && (x0 > 1 || x1 < -1 || y0 > 1 || y1 < -1)))
        return false;
    if (behind)
        x0 = y0 = -1, x1 = y1 = 1;
    const auto increment = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    ID3D12Resource* const images[] = {scene.surface, scene.diffuse, scene.distance, scene.motion};
    const auto targets = targets_->GetCPUDescriptorHandleForHeapStart(),
               depth = depths_->GetCPUDescriptorHandleForHeapStart();
    for (size_t i = 0; i < std::size(images); ++i) {
        D3D12_RENDER_TARGET_VIEW_DESC view{};
        view.Format = sceneFormats[i];
        view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        device_->CreateRenderTargetView(images[i], &view, {targets.ptr + i * increment});
    }
    D3D12_DEPTH_STENCIL_VIEW_DESC deep{};
    deep.Format = depthFormat;
    deep.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    device_->CreateDepthStencilView(scene.depth, &deep, depth);
    BodyConstants c{};
    c.clip = body.clip;
    c.clipBefore = body.clipBefore;
    const auto put = [](float* to, Vec3 v) { to[0] = v.x, to[1] = v.y, to[2] = v.z; };
    put(c.right, body.right);
    put(c.up, body.up);
    put(c.out, body.out);
    c.share = body.share;
    c.frame = static_cast<float>(body.frame % 64);
    c.place[0] = scene.x;
    c.place[1] = scene.y;
    c.size[0] = scene.width;
    c.size[1] = scene.height;
    const D3D12_VIEWPORT viewport{scene.x, scene.y, scene.width, scene.height, 0, 1};
    const D3D12_RECT all{static_cast<LONG>(scene.x), static_cast<LONG>(scene.y),
                         static_cast<LONG>(scene.x + scene.width), static_cast<LONG>(scene.y + scene.height)};
    list->SetPipelineState(body_[nearerIsGreater(body.clip) ? 1 : 0].Get());
    list->SetGraphicsRootSignature(bodyRoot_.Get());
    list->SetGraphicsRoot32BitConstants(0, 48, &c, 0);
    list->OMSetRenderTargets(static_cast<UINT>(std::size(images)), &targets, TRUE, &depth);
    list->OMSetStencilRef(0);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &all);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->IASetVertexBuffers(0, 1, &pointsView_);
    list->IASetIndexBuffer(&cornersView_);
    list->DrawIndexedInstanced(count_, 1, 0, 0, 0);
    // What is about it, for the screen: a few pixels more, for those between them.
    const auto pixel = [](float share, float from, float size, unsigned most) {
        return static_cast<UINT>(std::clamp(from + share * size, 0.f, static_cast<float>(most)));
    };
    const D3D12_BOX box{pixel(x0 * .5f + .5f, scene.x - 4, scene.width, room_.width),
                        pixel(.5f - y1 * .5f, scene.y - 4, scene.height, room_.height), 0,
                        pixel(x1 * .5f + .5f, scene.x + 5, scene.width, room_.width),
                        pixel(.5f - y0 * .5f, scene.y + 5, scene.height, room_.height), 1};
    why_ = "";
    if (box.left >= box.right || box.top >= box.bottom)
        return true;
    auto* const distances = room_.distances[eye].Get();
    turn(list, scene.distance, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
    turn(list, distances, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    D3D12_TEXTURE_COPY_LOCATION to{distances, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}},
        from{scene.distance, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
    list->CopyTextureRegion(&to, box.left, box.top, 0, &from, &box);
    turn(list, distances, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    turn(list, scene.distance, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    kept = {true, scene.x, scene.y, scene.width, scene.height};
    return true;
}
bool PhoneRenderer::screen(ID3D12GraphicsCommandList* list, unsigned slot, unsigned eye, ID3D12Resource* target,
                           unsigned width, unsigned height, const Screen& screen) {
    if (eye > 1 || slot >= slots || !(screen.light > 0))
        return false;
    std::lock_guard lock(shared_);
    const auto& kept = kept_[eye];
    why_ = "no picture yet";
    if (!made_ || now_ < 0 || !kept.there)
        return false;
    using namespace phone_model;
    ScreenConstants c{};
    c.clip = screen.clip;
    c.clipScene = screen.clipScene;
    const Glass glass = glassOf(screen.clipScene);
    why_ = "seen from behind";
    if (!glass.front)
        return false;
    c.plane[0] = glass.plane.x;
    c.plane[1] = glass.plane.y;
    c.plane[2] = glass.plane.z;
    c.light = screen.light;
    c.half[0] = screenHalfWidth;
    c.half[1] = screenHalfHeight;
    c.corner = screenCorner;
    c.front = halfDepth;
    c.place[0] = kept.x;
    c.place[1] = kept.y;
    c.size[0] = kept.width;
    c.size[1] = kept.height;
    c.shift = before_ < 0 ? 1.f
                          : std::clamp(static_cast<float>((screen.seconds - since_) / fadeSeconds), 0.f, 1.f);
    auto& now = shots_[now_];
    auto& before = shots_[before_ < 0 ? now_ : before_];
    now.fence = std::max(now.fence, screen.fence);
    before.fence = std::max(before.fence, screen.fence);
    const auto step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    const auto first = static_cast<UINT64>((slot * 2 + eye) * 3) * step;
    const auto cpu = sources_->GetCPUDescriptorHandleForHeapStart();
    const auto gpu = sources_->GetGPUDescriptorHandleForHeapStart();
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Format = pictureFormat;
    view.Texture2D.MipLevels = levels;
    device_->CreateShaderResourceView(now.texture.Get(), &view, {cpu.ptr + static_cast<SIZE_T>(first)});
    device_->CreateShaderResourceView(before.texture.Get(), &view, {cpu.ptr + static_cast<SIZE_T>(first + step)});
    view.Format = distanceFormat;
    view.Texture2D.MipLevels = 1;
    device_->CreateShaderResourceView(room_.distances[eye].Get(), &view,
                                      {cpu.ptr + static_cast<SIZE_T>(first + 2ull * step)});
    D3D12_RENDER_TARGET_VIEW_DESC onto2{};
    onto2.Format = targetFormat;
    onto2.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv{
        targets_->GetCPUDescriptorHandleForHeapStart().ptr +
        std::size(sceneFormats) * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV)};
    device_->CreateRenderTargetView(target, &onto2, rtv);
    const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    const D3D12_RECT all{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    ID3D12DescriptorHeap* heaps[] = {sources_.Get()};
    list->SetPipelineState(screen_.Get());
    list->SetGraphicsRootSignature(screenRoot_.Get());
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRoot32BitConstants(0, 48, &c, 0);
    list->SetGraphicsRootDescriptorTable(1, {gpu.ptr + first});
    list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &all);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    list->DrawInstanced(4, 1, 0, 0);
    why_ = "";
    return true;
}
bool PhoneRenderer::hide(ID3D12GraphicsCommandList* list, ID3D12Resource* image, const Mat4& clip) {
    std::lock_guard lock(shared_);
    if (!made_)
        return false;
    const auto desc = image->GetDesc();
    const auto kind = std::find(std::begin(hidden), std::end(hidden), drawnAs(desc.Format));
    if (kind == std::end(hidden) || desc.Width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION)
        return false;
    D3D12_RENDER_TARGET_VIEW_DESC view{};
    view.Format = *kind;
    view.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    const D3D12_CPU_DESCRIPTOR_HANDLE target{
        targets_->GetCPUDescriptorHandleForHeapStart().ptr +
        (std::size(sceneFormats) + 1) * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV)};
    device_->CreateRenderTargetView(image, &view, target);
    const D3D12_VIEWPORT viewport{0, 0, static_cast<float>(desc.Width), static_cast<float>(desc.Height), 0, 1};
    const D3D12_RECT all{0, 0, static_cast<LONG>(desc.Width), static_cast<LONG>(desc.Height)};
    list->SetPipelineState(hide_[kind - std::begin(hidden)].Get());
    list->SetGraphicsRootSignature(bodyRoot_.Get());
    list->SetGraphicsRoot32BitConstants(0, 16, &clip, 0);
    list->OMSetRenderTargets(1, &target, FALSE, nullptr);
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &all);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    list->IASetVertexBuffers(0, 1, &pointsView_);
    list->IASetIndexBuffer(&cornersView_);
    list->DrawIndexedInstanced(count_, 1, 0, 0, 0);
    return true;
}
} // namespace spidy
