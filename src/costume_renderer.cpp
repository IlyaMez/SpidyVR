// The main menu's costume drawn over its scene (costume_renderer.hpp).
#include "spidy/costume_renderer.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <d3dcompiler.h>

namespace spidy {
using title_costume::Mesh;
using title_costume::Part;
using title_costume::Point;
using title_costume::reach;
namespace {
static_assert(sizeof(Point) == 44 && offsetof(Point, grain) == 24 && offsetof(Point, part) == 40);
constexpr DXGI_FORMAT tileFormat = DXGI_FORMAT_R16G16B16A16_FLOAT, depthFormat = DXGI_FORMAT_D32_FLOAT;
constexpr UINT hairs = 20; // the fur's layers, from its skin to its tips
constexpr UINT views = 4;  // the smoothed tile's views: a new tile's never takes the place of one still in use
struct Constants {
    Mat4 toClip;
    Vec3 eye;
    float hairs;
    Vec3 sun;
    float shown;
    Vec3 up;
    float light;
    float origin[2];
    float unused[2];
};
static_assert(sizeof(Constants) == 128);

// The scene's light, as the menu's pictures have it (December 30): a low sun behind him to the right through
// bright clouds, and the city's dimmer light from below. The way to the sun is the world's, at the menu's camera.
constexpr Vec3 toSun{.0790f, .5160f, .8530f};

const char* const shader = R"(
cbuffer Scene : register(b0) {
    row_major float4x4 toClip;
    float3 eye; float hairs;
    float3 sun; float shown;
    float3 up; float light;
    float2 origin; float2 unused;
};
Texture2D smoothed : register(t0);
static const uint MASK = 0, SHELL = 1, FOAM = 2, ARM = 3, STRAP = 4, CLOTH = 5, FUR = 6;
struct In {
    float3 at : POSITION; float3 normal : NORMAL; float3 grain : GRAIN; float open : OPEN; uint part : PART;
};
struct Mid {
    float4 clip : SV_POSITION; float3 at : AT; float3 normal : NORMAL; float3 grain : GRAIN; float open : OPEN;
    float hair : HAIR; nointerpolation uint part : PART;
};
float hash(float3 p) {
    p = frac(p * float3(.1031, .1030, .0973));
    p += dot(p, p.yxz + 33.33);
    return frac((p.x + p.y) * p.z);
}
float lumps(float3 p) {
    const float3 i = floor(p); float3 f = frac(p); f = f * f * (3 - 2 * f);
    return lerp(lerp(lerp(hash(i), hash(i + float3(1, 0, 0)), f.x),
                     lerp(hash(i + float3(0, 1, 0)), hash(i + float3(1, 1, 0)), f.x), f.y),
                lerp(lerp(hash(i + float3(0, 0, 1)), hash(i + float3(1, 0, 1)), f.x),
                     lerp(hash(i + float3(0, 1, 1)), hash(i + float3(1, 1, 1)), f.x), f.y), f.z);
}
Mid vs(In v) {
    Mid o;
    o.clip = mul(toClip, float4(v.at, 1));
    o.at = v.at; o.normal = v.normal; o.grain = v.grain; o.open = v.open; o.hair = 0; o.part = v.part;
    return o;
}
// The fur: its skin drawn again and again, each layer further out along the hairs, which lean about in tufts and
// hang a little.
Mid vsFur(In v, uint layer : SV_InstanceID) {
    Mid o;
    o.hair = (layer + .5) / hairs;
    float3 lean = float3(lumps(v.grain * 130 + 11), lumps(v.grain * 130 + 37), lumps(v.grain * 130 + 71)) * 2 - 1;
    lean -= v.normal * dot(lean, v.normal);
    o.at = v.at + (v.normal + (lean * 1.1 - up * .35) * o.hair) * (.0105 * o.hair);
    o.clip = mul(toClip, float4(o.at, 1));
    o.normal = v.normal; o.grain = v.grain; o.open = v.open; o.part = v.part;
    return o;
}
// The light that comes from a way: `soft` 0 as a mirror sees it, 1 as a dull surface gathers it.
float3 around(float3 way, float soft) {
    const float high = dot(way, up);
    const float3 sky = float3(1.04, .82, .75), city = float3(.50, .355, .30);
    float3 c = lerp(city, sky, smoothstep(-.10 - soft, .06 + soft, high));
    c += float3(.95, .70, .46) * pow(saturate(dot(way, sun) * .5 + .5), lerp(26, 6, soft));
    return c * lerp(1, .74, soft);
}
static const float3 sunLight = float3(1.6, 1.22, .80);
float3 lit(float3 albedo, float3 n, float open) {
    return albedo * (around(n, 1) * open + sunLight * saturate(dot(n, sun)) * lerp(.35, 1, open));
}
// A shiny surface's own: what it mirrors, more of it at a glancing look.
float3 shine(float3 n, float3 v, float dull, float open) {
    const float f = .04 + .96 * pow(1 - saturate(dot(n, v)), 5);
    const float3 r = reflect(-v, n);
    const float spot = pow(saturate(dot(r, sun)), lerp(400, 22, dull)) * lerp(9, .9, dull);
    return (around(r, dull) * f * lerp(1, .5, dull) + sunLight * spot * (.3 + f)) * open;
}
float3 display(float3 c) {
    // The scene's haze and its soft highlights, then as the screen stores it.
    c = lerp(c, float3(.80, .60, .52), .022);
    c = min(c, .45) + .49 * (1 - exp(-max(c - .45, 0) / .49));
    if (light > .5) return c;
    c = saturate(c);
    return lerp(c * 12.92, 1.055 * pow(max(c, 1e-5), 1 / 2.4) - .055, step(.0031308, c));
}
// How far a front plate's spot is from one of its three upright windows (less than 0: inside).
float window(float2 q) {
    q.y -= clamp(q.y, -.0125, .0125);
    return length(q) - .0118;
}
float edge(float d) { return saturate(.5 - d / max(fwidth(d), 1e-6)); }
float4 psHide(Mid i) : SV_TARGET { return 0; }
// The pieces' shadows on his mask: none toward its outline, where the real one may end a pixel sooner.
float4 psShade(Mid i) : SV_TARGET {
    const float3 v = normalize(eye - i.at);
    const float a = pow(1 - i.open, 1.15) * .86 * smoothstep(.10, .42, dot(normalize(i.normal), v)) * shown;
    return float4(display(float3(.010, .004, .004)) * a, a);
}
float4 psSolid(Mid i, bool front : SV_IsFrontFace) : SV_TARGET {
    const float3 v = normalize(eye - i.at);
    float3 n = normalize(i.normal);
    if (dot(n, v) < 0) n = normalize(n - v * dot(n, v) * 1.02);
    float3 c;
    if (i.part == SHELL) {
        c = lit(.95, n, i.open) + shine(n, v, .55, i.open);
        // The seam behind the front plate.
        const float seam = edge(abs(i.grain.z - .1690) - .00055) * step(.45, dot(n.xy, n.xy));
        c *= 1 - .5 * seam;
        if (n.z > .55) {
            float2 q = i.grain.xy - float2(0, .001);
            const float column = clamp(round(q.x / .052), -1, 1);
            q.x -= column * .052;
            const float d = window(q);
            c *= 1 - .42 * edge(abs(d - .0010) - .0007);
            // Dark glass, two lenses behind the outer ones, one behind the middle one's.
            float2 lens = q; lens.y = column == 0 ? q.y - .0070 : abs(q.y) - .0100;
            const float eyeOf = length(lens);
            float3 glass = float3(.012, .011, .014) + shine(n, v, 0, 1) * 1.15;
            glass = lerp(glass, glass * .55 + float3(.020, .014, .040), edge(eyeOf - .0070));
            glass = lerp(glass, float3(.004, .004, .006) + shine(n, v, 0, 1), edge(eyeOf - .0046));
            glass += edge(length(lens - float2(-.0017, .0019)) - .0011) * float3(.34, .30, .42);
            c = lerp(c, glass, edge(d));
        }
    } else if (i.part == ARM) {
        c = lit(.52, n, i.open) + shine(n, v, .6, i.open);
    } else if (i.part == FOAM) {
        c = lit(.034, n, i.open) + shine(n, v, 1, i.open) * .3;
    } else if (i.part == STRAP) {
        // Woven, with a paler thread along each edge.
        c = lit(.060 + .07 * edge(abs(abs(i.grain.x) - .0092) - .0007), n, i.open) + shine(n, v, 1, i.open) * .3;
    } else {
        // Felt: dull, with a bloom at a glancing look, and the sun a little through it.
        const float weave = lumps(i.grain * 330) * .5 + lumps(i.grain * 120) * .5;
        const float3 red = float3(.36, .0085, .012) * (.84 + .32 * weave);
        const float glance = pow(1 - saturate(dot(n, v)), 2.6);
        c = lit(red, n, i.open) + red * sunLight * saturate(dot(-n, sun)) * .16 * i.open;
        c += (red * 1.2 + .014) * glance * around(n, .8) * i.open * .8;
    }
    return float4(display(c) * shown, shown);
}
// A hair is a spot of the skin that goes through every layer up to its length, thinner toward its tip; each of
// a pixel's samples looks for its own.
struct Strand {
    float4 clip : SV_POSITION; sample float3 at : AT; sample float3 normal : NORMAL; sample float3 grain : GRAIN;
    sample float open : OPEN; sample float hair : HAIR; nointerpolation uint part : PART;
};
float4 psFur(Strand i) : SV_TARGET {
    // (Turned out of the mesh's own directions, which would show as rows.)
    const float3x3 askew = {.36, .48, -.80, -.80, .60, 0, .48, .64, .60};
    const float3 place = mul(askew, i.grain) * 880;
    const float3 cell = floor(place);
    float3 from = frac(place) - .5 - (float3(hash(cell), hash(cell + 7.1), hash(cell + 3.7)) - .5) * .6;
    const float3 out3 = mul(askew, normalize(i.normal)); // beside the hair only: it stands on the skin
    from -= out3 * dot(from, out3);
    const float tuft = lumps(i.grain * 210 + 5) * .65 + lumps(i.grain * 95) * .35;
    const float tall = lerp(.22, 1, smoothstep(.22, .78, tuft)) * lerp(.55, 1, hash(cell + 1.3));
    if (i.hair > .05 && (i.hair > tall || length(from) > .66 * (1 - .6 * i.hair / tall)))
        discard;
    const float3 v = normalize(eye - i.at);
    const float3 n = normalize(normalize(i.normal) + from * .5);
    const float deep = lerp(.38, 1.08, smoothstep(0, .62, i.hair)); // less light down among the hairs
    const float3 white = float3(.96, .91, .92);
    // Wool glows where the light comes through it: at its edge, toward the sun.
    const float wrapped = saturate(dot(n, sun) * .6 + .4);
    const float through = pow(1 - saturate(dot(normalize(i.normal), v)), 1.6) * saturate(.25 + .9 * dot(-v, sun));
    float3 c = white * around(n, 1) * i.open * deep * 1.36;
    c += white * sunLight * (wrapped * wrapped * .50 + through * .45) * lerp(.4, 1, i.open) * deep;
    return float4(display(c) * shown, shown);
}
float4 vsLay(uint id : SV_VertexID) : SV_POSITION {
    const float2 corner = float2((id << 1) & 2, id & 2);
    return float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 psLay(float4 position : SV_POSITION) : SV_TARGET { return smoothed.Load(int3(position.xy - origin, 0)); }
)";

uint64_t bytes(const Mesh& mesh) {
    return mesh.points.size() * sizeof(Point) + mesh.corners.size() * sizeof(uint32_t);
}
D3D12_RESOURCE_BARRIER from(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    D3D12_RESOURCE_BARRIER b{};
    b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    b.Transition = {resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, before, after};
    return b;
}
} // namespace

bool CostumeRenderer::upload(Buffer& buffer, uint64_t size) {
    if (buffer.resource && buffer.size >= size)
        return true;
    buffer = {};
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    d.Width = size;
    d.Height = d.DepthOrArraySize = d.MipLevels = 1;
    d.SampleDesc.Count = 1;
    d.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    const D3D12_RANGE none{};
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                nullptr, IID_PPV_ARGS(&buffer.resource))) ||
        FAILED(buffer.resource->Map(0, &none, reinterpret_cast<void**>(&buffer.bytes))))
        return false;
    buffer.size = size;
    return true;
}
CostumeRenderer::Range CostumeRenderer::put(Buffer& buffer, uint64_t& at, const Mesh& mesh) {
    const auto points = static_cast<UINT>(mesh.points.size() * sizeof(Point));
    const auto corners = static_cast<UINT>(mesh.corners.size() * sizeof(uint32_t));
    const auto base = buffer.resource->GetGPUVirtualAddress();
    std::memcpy(buffer.bytes + at, mesh.points.data(), points);
    std::memcpy(buffer.bytes + at + points, mesh.corners.data(), corners);
    const Range range{{base + at, points, sizeof(Point)},
                      {base + at + points, corners, DXGI_FORMAT_R32_UINT},
                      static_cast<UINT>(mesh.corners.size())};
    at += points + corners;
    return range;
}
bool CostumeRenderer::pipelines(DXGI_FORMAT format) {
    if (!root_) {
        D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
        D3D12_ROOT_PARAMETER parameters[2]{};
        parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
        parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        parameters[1].DescriptorTable = {1, &range};
        parameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        D3D12_ROOT_SIGNATURE_DESC rs{2, parameters, 0, nullptr,
                                     D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT};
        ComPtr<ID3DBlob> signature, error;
        D3D12_DESCRIPTOR_HEAP_DESC heap{};
        heap.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        heap.NumDescriptors = 1 + slots;
        D3D12_DESCRIPTOR_HEAP_DESC depths{};
        depths.Type = D3D12_DESCRIPTOR_HEAP_TYPE_DSV;
        depths.NumDescriptors = 1;
        D3D12_DESCRIPTOR_HEAP_DESC sources{};
        sources.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        sources.NumDescriptors = views;
        sources.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        if (FAILED(D3D12SerializeRootSignature(&rs, D3D_ROOT_SIGNATURE_VERSION_1, &signature, &error)) ||
            FAILED(device_->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
                                                IID_PPV_ARGS(&root_))) ||
            FAILED(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&targets_))) ||
            FAILED(device_->CreateDescriptorHeap(&depths, IID_PPV_ARGS(&depths_))) ||
            FAILED(device_->CreateDescriptorHeap(&sources, IID_PPV_ARGS(&sources_)))) {
            root_.Reset();
            return false;
        }
        samples_ = 4;
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS eight{tileFormat, 8,
                                                            D3D12_MULTISAMPLE_QUALITY_LEVELS_FLAG_NONE, 0};
        auto eightDeep = eight;
        eightDeep.Format = depthFormat;
        if (SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &eight,
                                                   sizeof(eight))) &&
            SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &eightDeep,
                                                   sizeof(eightDeep))) &&
            eight.NumQualityLevels && eightDeep.NumQualityLevels)
            samples_ = 8;
    }
    // Shader model 5.0: the game brings an old compiler, which knows no later one.
    const auto compiled = [&](const char* entry, const char* model) {
        ComPtr<ID3DBlob> code, error;
        if (FAILED(D3DCompile(shader, std::strlen(shader), "spidy_costume", nullptr, nullptr, entry, model,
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
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"GRAIN", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"OPEN", 0, DXGI_FORMAT_R32_FLOAT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        {"PART", 0, DXGI_FORMAT_R32_UINT, 0, 40, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
    D3D12_GRAPHICS_PIPELINE_STATE_DESC d{};
    d.pRootSignature = root_.Get();
    d.InputLayout = {input, static_cast<UINT>(std::size(input))};
    d.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    d.NumRenderTargets = 1;
    d.RTVFormats[0] = tileFormat;
    d.DSVFormat = depthFormat;
    d.SampleDesc.Count = samples_;
    d.SampleMask = UINT_MAX;
    d.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    d.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    d.RasterizerState.DepthClipEnable = TRUE;
    d.RasterizerState.MultisampleEnable = TRUE;
    d.DepthStencilState.DepthEnable = TRUE;
    d.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
    d.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
    auto& blend = d.BlendState.RenderTarget[0];
    blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_ZERO;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    const auto make = [&](const ComPtr<ID3DBlob>& v, const ComPtr<ID3DBlob>& p, ComPtr<ID3D12PipelineState>& state) {
        if (!v || !p)
            return false;
        d.VS = bytes(v);
        d.PS = bytes(p);
        return SUCCEEDED(device_->CreateGraphicsPipelineState(&d, IID_PPV_ARGS(state.ReleaseAndGetAddressOf())));
    };
    if (!hide_) {
        const auto vs = compiled("vs", "vs_5_0");
        if (!make(vs, compiled("psHide", "ps_5_0"), hide_)) // writes no colour, only what is nearest
            return false;
        blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        if (!make(vs, compiled("psShade", "ps_5_0"), shade_) || !make(vs, compiled("psSolid", "ps_5_0"), solid_) ||
            !make(compiled("vsFur", "vs_5_0"), compiled("psFur", "ps_5_0"), fur_)) {
            hide_.Reset();
            return false;
        }
    }
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    blend.BlendEnable = TRUE;
    blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
    d.InputLayout = {};
    d.RTVFormats[0] = format;
    d.DSVFormat = DXGI_FORMAT_UNKNOWN;
    d.DepthStencilState = {};
    d.SampleDesc.Count = 1;
    d.RasterizerState.MultisampleEnable = FALSE;
    return make(compiled("vsLay", "vs_5_0"), compiled("psLay", "ps_5_0"), lay_);
}
bool CostumeRenderer::prepare(ID3D12Device* device, DXGI_FORMAT format, bool light) {
    if (!device)
        return false;
    if (device != device_.Get()) {
        *this = {};
        device_ = device;
    }
    light_ = light;
    if (lay_ && format == format_)
        return true;
    why_ = "pipelines";
    if (!pipelines(format))
        return false;
    why_ = "shapes";
    if (!worn(false) || !worn(true))
        return false;
    format_ = format;
    why_ = "";
    return true;
}
bool CostumeRenderer::tile(unsigned side) {
    if (side <= side_)
        return true;
    // The one before may still be drawn from: kept until the next time one is outgrown.
    old_ = {drawn_, depth_, smoothed_};
    side_ = 0;
    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC d{};
    d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    d.Width = d.Height = side;
    d.DepthOrArraySize = d.MipLevels = 1;
    d.Format = tileFormat;
    d.SampleDesc.Count = samples_;
    d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE clear{};
    clear.Format = tileFormat;
    D3D12_CLEAR_VALUE deepest{};
    deepest.Format = depthFormat;
    deepest.DepthStencil.Depth = 1;
    auto depth = d, flat = d;
    depth.Format = depthFormat;
    depth.Flags = D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL;
    flat.SampleDesc.Count = 1;
    flat.Flags = D3D12_RESOURCE_FLAG_NONE;
    if (FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                                &clear, IID_PPV_ARGS(drawn_.ReleaseAndGetAddressOf()))) ||
        FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &depth,
                                                D3D12_RESOURCE_STATE_DEPTH_WRITE, &deepest,
                                                IID_PPV_ARGS(depth_.ReleaseAndGetAddressOf()))) ||
        FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &flat,
                                                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                                                IID_PPV_ARGS(smoothed_.ReleaseAndGetAddressOf()))))
        return false;
    device_->CreateRenderTargetView(drawn_.Get(), nullptr, targets_->GetCPUDescriptorHandleForHeapStart());
    device_->CreateDepthStencilView(depth_.Get(), nullptr, depths_->GetCPUDescriptorHandleForHeapStart());
    auto view = sources_->GetCPUDescriptorHandleForHeapStart();
    view.ptr += static_cast<SIZE_T>(++tiles_ % views) *
                device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    device_->CreateShaderResourceView(smoothed_.Get(), nullptr, view);
    side_ = side;
    return true;
}
bool CostumeRenderer::worn(bool hat) {
    auto& w = worn_[hat];
    if (w.headset.count)
        return true;
    const auto mask = title_costume::mask(hat), headset = title_costume::headset(hat);
    const auto brim = hat ? title_costume::brim() : Mesh{};
    if (!upload(w.buffer, bytes(mask) + bytes(headset) + bytes(brim)))
        return false;
    uint64_t at = 0;
    w.mask = put(w.buffer, at, mask);
    w.brim = put(w.buffer, at, brim);
    w.headset = put(w.buffer, at, headset);
    return true;
}
bool CostumeRenderer::record(ID3D12GraphicsCommandList* list, unsigned slot, ID3D12Resource* target, unsigned width,
                             unsigned height, const title_costume::Head& head, const View& view, const Look& look) {
    why_ = "nothing to draw on";
    if (!list || !lay_ || slot >= slots || !target || !width || !height || !(view.right > view.left) ||
        !(view.up > view.down))
        return false;
    // Where he is in the view: right, up, and how far ahead.
    const auto seen = [&](Vec3 p) {
        const auto& m = view.world;
        return Vec3{m[0] * p.x + m[1] * p.y + m[2] * p.z + m[3], m[4] * p.x + m[5] * p.y + m[6] * p.z + m[7],
                    -(m[8] * p.x + m[9] * p.y + m[10] * p.z + m[11])};
    };
    const Vec3 centre = seen(head.at + head.out(title_costume::about));
    why_ = "not in the view";
    if (!(centre.z > reach * 2) || !(centre.z < 40))
        return false;
    // The square of the target about him, whole pixels.
    const float wide = static_cast<float>(width) / (view.right - view.left),
                high = static_cast<float>(height) / (view.up - view.down);
    const float x = (centre.x / centre.z - view.left) * wide, y = (view.up - centre.y / centre.z) * high;
    const float half = std::ceil(reach / (centre.z - reach) * std::max(wide, high)) + 2;
    if (x + half < 0 || y + half < 0 || x - half > static_cast<float>(width) || y - half > static_cast<float>(height))
        return false;
    why_ = "too large";
    if (half * 2 > 2048)
        return false;
    const auto side = static_cast<unsigned>(half * 2);
    const float left = std::floor(x - half), top = std::floor(y - half);
    why_ = "memory";
    if (!tile((side + 127) / 128 * 128))
        return false;
    if (look.hat)
        title_costume::hat(tip_.update(head, look.seconds), hat_);
    auto& frame = frames_[slot];
    if (!upload(frame, 256 + (look.hat ? bytes(hat_.cloth) + bytes(hat_.bobble) : 0)))
        return false;
    // Head space to the target's clip space.
    Constants c{};
    const Mat4 place{head.left.x, head.up.x, head.forward.x, head.at.x, head.left.y, head.up.y, head.forward.y,
                     head.at.y,   head.left.z, head.up.z,    head.forward.z, head.at.z, 0, 0, 0, 1};
    c.toClip = multiply(projection(std::atan(view.left), std::atan(view.right), std::atan(view.down),
                                   std::atan(view.up), .05f, 100),
                        multiply(view.world, place));
    const auto& m = view.world;
    const Vec3 eye{-(m[0] * m[3] + m[4] * m[7] + m[8] * m[11]), -(m[1] * m[3] + m[5] * m[7] + m[9] * m[11]),
                   -(m[2] * m[3] + m[6] * m[7] + m[10] * m[11])};
    c.eye = head.in(eye - head.at);
    c.hairs = static_cast<float>(hairs);
    c.sun = head.in(normalized(toSun));
    c.shown = std::clamp(look.shown, 0.f, 1.f);
    c.up = head.in({0, 1, 0});
    c.light = light_;
    c.origin[0] = left;
    c.origin[1] = top;
    std::memcpy(frame.bytes, &c, sizeof(c));
    uint64_t at = 256;
    Range cloth, bobble;
    if (look.hat) {
        cloth = put(frame, at, hat_.cloth);
        bobble = put(frame, at, hat_.bobble);
    }

    const auto drawn = targets_->GetCPUDescriptorHandleForHeapStart();
    const auto depth = depths_->GetCPUDescriptorHandleForHeapStart();
    const float nothing[4]{};
    list->OMSetRenderTargets(1, &drawn, FALSE, &depth);
    // The target's whole viewport, moved so that his square of it lies on the tile.
    const D3D12_VIEWPORT viewport{-left, -top, static_cast<float>(width), static_cast<float>(height), 0, 1};
    const D3D12_RECT rect{0, 0, static_cast<LONG>(side), static_cast<LONG>(side)};
    list->RSSetViewports(1, &viewport);
    list->RSSetScissorRects(1, &rect);
    list->ClearRenderTargetView(drawn, nothing, 0, nullptr);
    list->ClearDepthStencilView(depth, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr);
    list->SetGraphicsRootSignature(root_.Get());
    ID3D12DescriptorHeap* heaps[] = {sources_.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetGraphicsRootConstantBufferView(0, frame.resource->GetGPUVirtualAddress());
    auto smoothed = sources_->GetGPUDescriptorHandleForHeapStart();
    smoothed.ptr += static_cast<UINT64>(tiles_ % views) *
                    device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    list->SetGraphicsRootDescriptorTable(1, smoothed);
    list->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto draw = [&](ID3D12PipelineState* state, const Range& range, UINT times) {
        list->SetPipelineState(state);
        list->IASetVertexBuffers(0, 1, &range.points);
        list->IASetIndexBuffer(&range.corners);
        list->DrawIndexedInstanced(range.count, times, 0, 0, 0);
    };
    const auto& w = worn_[look.hat];
    draw(hide_.Get(), w.mask, 1);
    draw(shade_.Get(), w.mask, 1);
    draw(solid_.Get(), w.headset, 1);
    if (look.hat) {
        draw(solid_.Get(), cloth, 1);
        draw(fur_.Get(), w.brim, hairs);
        draw(fur_.Get(), bobble, hairs);
    }
    D3D12_RESOURCE_BARRIER b[2] = {
        from(drawn_.Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_RESOLVE_SOURCE),
        from(smoothed_.Get(), D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RESOLVE_DEST)};
    list->ResourceBarrier(2, b);
    list->ResolveSubresource(smoothed_.Get(), 0, drawn_.Get(), 0, tileFormat);
    for (auto& one : b)
        std::swap(one.Transition.StateBefore, one.Transition.StateAfter);
    list->ResourceBarrier(2, b);
    // Over the target, only that square of it.
    auto rtv = drawn;
    rtv.ptr += static_cast<SIZE_T>(1 + slot) *
               device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    D3D12_RENDER_TARGET_VIEW_DESC rv{};
    rv.Format = format_;
    rv.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    device_->CreateRenderTargetView(target, &rv, rtv);
    const D3D12_VIEWPORT whole{0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    const D3D12_RECT square{std::max(static_cast<LONG>(left), 0L), std::max(static_cast<LONG>(top), 0L),
                            std::min(static_cast<LONG>(left) + static_cast<LONG>(side), static_cast<LONG>(width)),
                            std::min(static_cast<LONG>(top) + static_cast<LONG>(side), static_cast<LONG>(height))};
    list->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    list->RSSetViewports(1, &whole);
    list->RSSetScissorRects(1, &square);
    list->SetPipelineState(lay_.Get());
    list->DrawInstanced(3, 1, 0, 0);
    why_ = "";
    return true;
}
} // namespace spidy
