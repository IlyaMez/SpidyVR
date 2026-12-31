// Draws what the main menu's Spider-Man wears (title_costume.hpp, costume_renderer.hpp) without the game: on the
// GPU, as in the menu, over a picture of the menu or before a plain sky, and writes a 24-bit BMP.
//
//   spidy_costume_preview <out.bmp> [hat] [seconds=<n>] [shown=<0..1>] [picture=<menu.bmp> scene=<scene.txt>]
//
// With a picture (24-bit BMP) the scene file says what it shows, 52 numbers: the camera's pose (right, down,
// forward, place, four numbers each), its tangents (left, right, down, up), the actor's transform and his head
// joint's in it. Without one it draws a stand-in for his head eight times, turned by 45 degrees each, under the
// menu's light, then from above and from below.
#include "preview_image.hpp"
#include "spidy/costume_renderer.hpp"
#include "spidy/d3d12_renderer.hpp"
#include "spidy/native_view.hpp"
#include <cstring>
#include <iostream>
#include <stdexcept>
using namespace spidy;
using preview::Image;

namespace {
void require(HRESULT r, const char* what) {
    if (FAILED(r))
        throw std::runtime_error(std::string(what) + " failed, HRESULT " +
                                 std::to_string(static_cast<unsigned long>(r)));
}
struct Scene {
    CostumeRenderer::View view;
    title_costume::Head head;
};
Scene read(const std::string& file) {
    std::ifstream in(file);
    std::vector<float> v((std::istream_iterator<float>(in)), {});
    if (v.size() != 52)
        throw std::runtime_error("The scene file has " + std::to_string(v.size()) + " numbers, not 52");
    Mat4 camera;
    std::copy_n(v.begin(), 16, camera.begin());
    const auto head = title_costume::headOf(&v[36], &v[20]);
    if (!native_view::validPose(camera) || !head)
        throw std::runtime_error("The scene file has no camera's pose or no head in it");
    return {{native_view::view(camera), v[16], v[17], v[18], v[19]}, *head};
}
// His head as the costume takes it, lit by the same sun, for the views without a picture.
Vec3 standIn(const Scene& scene, float x, float y) {
    const Vec3 sun = normalized({.0790f, .5160f, .8530f}), up{0, 1, 0};
    const auto& m = scene.view.world;
    const Vec3 right{m[0], m[1], m[2]}, high{m[4], m[5], m[6]}, back{m[8], m[9], m[10]};
    const Vec3 eye = -(right * m[3] + high * m[7] + back * m[11]);
    const Vec3 ray = normalized(right * x + high * y - back);
    const Vec3 from = scene.head.in(eye - scene.head.at), way = scene.head.in(ray);
    Vec3 colour = Vec3{.62f, .50f, .46f} * (.75f + .25f * y);
    float nearest = 1e9f;
    for (const auto& ball : title_costume::skull) {
        const auto thin = [&](Vec3 p) { return Vec3{p.x / ball.radii.x, p.y / ball.radii.y, p.z / ball.radii.z}; };
        const Vec3 o = thin(from - ball.middle), d = thin(way);
        const float a = dot(d, d), b = dot(o, d), c = dot(o, o) - 1, inside = b * b - a * c;
        const float t = inside > 0 ? (-b - std::sqrt(inside)) / a : 1e9f;
        if (t > 0 && t < nearest) {
            nearest = t;
            const Vec3 n = scene.head.out(normalized(thin(o + d * t)));
            colour = Vec3{.42f, .035f, .025f} * (.55f + .25f * dot(n, up) + 1.9f * std::max(dot(n, sun), 0.f));
        }
    }
    return colour;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 2)
            throw std::runtime_error("spidy_costume_preview <out.bmp> [hat] [seconds=<n>] [shown=<0..1>] "
                                     "[picture=<menu.bmp> scene=<scene.txt>]");
        CostumeRenderer::Look look;
        look.seconds = 100;
        std::string picture, file;
        for (int i = 2; i < argc; ++i) {
            const std::string a = argv[i];
            const auto value = a.substr(std::min(a.find('=') + 1, a.size()));
            if (a == "hat")
                look.hat = true;
            else if (a.rfind("seconds=", 0) == 0)
                look.seconds += std::stod(value);
            else if (a.rfind("shown=", 0) == 0)
                look.shown = std::stof(value);
            else if (a.rfind("picture=", 0) == 0)
                picture = value;
            else if (a.rfind("scene=", 0) == 0)
                file = value;
            else
                throw std::runtime_error("What is " + a + "?");
        }
        ComPtr<IDXGIFactory4> factory;
        require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "The adapters' list");
        ComPtr<IDXGIAdapter1> gpu;
        require(factory->EnumAdapters1(0, &gpu), "The first adapter");
        DXGI_ADAPTER_DESC1 gpuDesc{};
        require(gpu->GetDesc1(&gpuDesc), "The first adapter's name");
        D3D12Renderer renderer;
        renderer.initialize(gpuDesc.AdapterLuid, D3D_FEATURE_LEVEL_11_0);
        auto* const device = renderer.device();
        CostumeRenderer costume;
        if (!costume.prepare(device, DXGI_FORMAT_R8G8B8A8_UNORM, false))
            throw std::runtime_error(std::string("The costume's renderer: ") + costume.why());

        const auto draw = [&](Image& image, const Scene& scene) {
            D3D12_HEAP_PROPERTIES heap{};
            heap.Type = D3D12_HEAP_TYPE_DEFAULT;
            D3D12_RESOURCE_DESC d{};
            d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
            d.Width = static_cast<UINT64>(image.w);
            d.Height = static_cast<UINT>(image.h);
            d.DepthOrArraySize = d.MipLevels = 1;
            d.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            d.SampleDesc.Count = 1;
            d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            ComPtr<ID3D12Resource> target, pixels;
            require(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST,
                                                    nullptr, IID_PPV_ARGS(&target)),
                    "The image");
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT print{};
            UINT64 bytes{};
            device->GetCopyableFootprints(&d, 0, 1, 0, &print, nullptr, nullptr, &bytes);
            heap.Type = D3D12_HEAP_TYPE_UPLOAD;
            auto b = d;
            b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            b.Width = bytes;
            b.Height = 1;
            b.Format = DXGI_FORMAT_UNKNOWN;
            b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            b.Flags = D3D12_RESOURCE_FLAG_NONE;
            require(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &b,
                                                    D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&pixels)),
                    "The picture's copy");
            uint8_t* to{};
            require(pixels->Map(0, nullptr, reinterpret_cast<void**>(&to)), "The picture's copy");
            for (int y = 0; y < image.h; ++y)
                for (int x = 0; x < image.w; ++x)
                    for (int c = 0; c < 4; ++c)
                        to[y * print.Footprint.RowPitch + x * 4 + c] =
                            c == 3 ? 255 : static_cast<uint8_t>(std::lround(preview::encode(image.at(x, y)[c]) * 255));
            ComPtr<ID3D12CommandAllocator> allocator;
            ComPtr<ID3D12GraphicsCommandList> list;
            require(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "A list");
            require(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                              IID_PPV_ARGS(&list)),
                    "A list");
            D3D12_TEXTURE_COPY_LOCATION into{target.Get(), D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}},
                from{pixels.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {}};
            from.PlacedFootprint = print;
            list->CopyTextureRegion(&into, 0, 0, 0, &from, nullptr);
            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            barrier.Transition = {target.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_RENDER_TARGET};
            list->ResourceBarrier(1, &barrier);
            if (!costume.record(list.Get(), 0, target.Get(), static_cast<unsigned>(image.w),
                                static_cast<unsigned>(image.h), scene.head, scene.view, look))
                std::cout << "Nothing drawn: " << costume.why() << '\n';
            require(list->Close(), "The list");
            ID3D12CommandList* lists[] = {list.Get()};
            renderer.queue()->ExecuteCommandLists(1, lists);
            renderer.waitIdle();
            const auto drawn = renderer.readback(target.Get());
            for (int i = 0; i < image.w * image.h; ++i)
                for (int c = 0; c < 3; ++c)
                    image.rgb[static_cast<size_t>(i) * 3 + c] =
                        preview::decode(drawn[static_cast<size_t>(i) * 4 + c] / 255.f);
        };

        Image out;
        if (!picture.empty()) {
            if (!preview::load(picture, out))
                throw std::runtime_error("No 24-bit BMP: " + picture);
            draw(out, read(file));
        } else {
            constexpr int cell = 460;
            out = Image(cell * 5, cell * 2);
            for (int n = 0; n < 10; ++n) {
                // The camera is the menu's; he stands upright before it, and turns.
                const Vec3 ahead = normalized({-.58f, .02f, .783f}), right = normalized(cross(ahead, {0, 1, 0}));
                const Vec3 up = cross(right, ahead);
                const float angle = n < 8 ? n * 3.14159265f / 4 : .5f, tilt = n == 8 ? 1.0f : n == 9 ? -.9f : 0;
                Scene scene;
                const Vec3 facing = -ahead * std::cos(angle) + right * std::sin(angle);
                scene.head.forward = normalized(facing * std::cos(tilt) - up * std::sin(tilt));
                scene.head.left = normalized(cross(up, facing));
                scene.head.up = cross(scene.head.forward, scene.head.left);
                scene.head.at = ahead * 1.7f - up * .09f - scene.head.out({0, 0, .03f});
                scene.view = {{right.x, right.y, right.z, 0, up.x, up.y, up.z, 0, -ahead.x, -ahead.y, -ahead.z, 0, 0, 0,
                               0, 1},
                              -.15f, .15f, -.15f, .15f};
                Image one(cell, cell);
                for (int y = 0; y < cell; ++y)
                    for (int x = 0; x < cell; ++x) {
                        const Vec3 c =
                            standIn(scene, ((x + .5f) / cell * 2 - 1) * .15f, (1 - (y + .5f) / cell * 2) * .15f);
                        one.at(x, y)[0] = c.x;
                        one.at(x, y)[1] = c.y;
                        one.at(x, y)[2] = c.z;
                    }
                draw(one, scene);
                for (int y = 0; y < cell; ++y)
                    std::memcpy(out.at(n % 5 * cell, n / 5 * cell + y), one.at(0, y), cell * 3 * sizeof(float));
            }
        }
        return preview::save(out, argv[1]) ? 0 : 1;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
