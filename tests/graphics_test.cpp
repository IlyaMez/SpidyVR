#include "spidy/body_calibration.hpp"
#include "spidy/copy_eye_texture.hpp"
#include "spidy/costume_renderer.hpp"
#include "spidy/d3d12_renderer.hpp"
#include "spidy/gadget_wheel.hpp"
#include "spidy/lab_world.hpp"
#include "spidy/native_hud.hpp"
#include "spidy/phone.hpp"
#include "spidy/phone_model.hpp"
#include "spidy/phone_renderer.hpp"
#include "spidy/tracking.hpp"
#include "spidy/web_visual.hpp"
#include "spidy/window_mirror.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <d3d12sdklayers.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
using namespace spidy;
void require(HRESULT r) {
    if (FAILED(r))
        throw std::runtime_error("D3D12 smoke test HRESULT=" + std::to_string(static_cast<unsigned long>(r)));
}
void saveBmp(const std::filesystem::path& file, const std::vector<unsigned char>& rgba, unsigned width,
             unsigned height) {
    BITMAPFILEHEADER fh{};
    BITMAPINFOHEADER ih{};
    fh.bfType = 0x4d42;
    fh.bfOffBits = sizeof(fh) + sizeof(ih);
    fh.bfSize = fh.bfOffBits + width * height * 4;
    ih.biSize = sizeof(ih);
    ih.biWidth = width;
    ih.biHeight = -static_cast<LONG>(height);
    ih.biPlanes = 1;
    ih.biBitCount = 32;
    ih.biCompression = BI_RGB;
    auto bgra = rgba;
    for (size_t i = 0; i < bgra.size(); i += 4)
        std::swap(bgra[i], bgra[i + 2]);
    std::ofstream f(file, std::ios::binary);
    f.write(reinterpret_cast<char*>(&fh), sizeof(fh));
    f.write(reinterpret_cast<char*>(&ih), sizeof(ih));
    f.write(reinterpret_cast<const char*>(bgra.data()), bgra.size());
    if (!f)
        throw std::runtime_error("Failed to save diagnostic image");
}
// The main menu's costume over a plain picture, as the game's frame gets it: about his head only, in its slot's
// memory while the frames before are still being drawn, and nothing where he is not to be seen.
void costume(D3D12Renderer& renderer, const char* folder) {
    constexpr unsigned width = 640, height = 360;
    constexpr float sky[4]{.72f, .58f, .53f, 1};
    auto* const device = renderer.device();
    const auto make = [&](DXGI_FORMAT format) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = width;
        d.Height = height;
        d.DepthOrArraySize = d.MipLevels = 1;
        d.Format = format;
        d.SampleDesc.Count = 1;
        d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        D3D12_CLEAR_VALUE clear{};
        clear.Format = format;
        std::copy_n(sky, 4, clear.Color);
        ComPtr<ID3D12Resource> image;
        require(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                                &clear, IID_PPV_ARGS(&image)));
        return image;
    };
    struct Frame {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        ComPtr<ID3D12DescriptorHeap> rtv;
    };
    CostumeRenderer worn;
    // One frame: the plain sky, then the costume. True when it drew.
    const auto draw = [&](Frame& f, unsigned slot, ID3D12Resource* image, const title_costume::Head& head,
                          const CostumeRenderer::Look& look) {
        require(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&f.allocator)));
        require(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, f.allocator.Get(), nullptr,
                                          IID_PPV_ARGS(&f.list)));
        const D3D12_DESCRIPTOR_HEAP_DESC h{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
        require(device->CreateDescriptorHeap(&h, IID_PPV_ARGS(&f.rtv)));
        const auto rtv = f.rtv->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(image, nullptr, rtv);
        f.list->ClearRenderTargetView(rtv, sky, 0, nullptr);
        // The camera at the origin, looking along -z.
        const CostumeRenderer::View view{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, -.32f, .32f, -.18f, .18f};
        const bool drew = worn.record(f.list.Get(), slot, image, width, height, head, view, look);
        require(f.list->Close());
        ID3D12CommandList* lists[] = {f.list.Get()};
        renderer.queue()->ExecuteCommandLists(1, lists);
        return drew;
    };
    const auto wrong = [](const char* what) { throw std::runtime_error(std::string("The menu's costume: ") + what); };
    // He faces the camera, 1.7 m off, right of the middle.
    const auto facing = [](Vec3 at) { return title_costume::Head{at, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}}; };
    const auto him = facing({.25f, -.07f, -1.7f});
    const auto image = make(DXGI_FORMAT_R8G8B8A8_UNORM);
    Frame frame;
    const CostumeRenderer::Look bare{false, 1, 10}, hat{true, 1, 10};
    if (draw(frame, 0, image.Get(), him, bare))
        wrong("drawn before it was prepared");
    renderer.waitIdle();
    const auto plain = renderer.readback(image.Get());
    if (!worn.prepare(device, DXGI_FORMAT_R8G8B8A8_UNORM, false) ||
        !worn.prepare(device, DXGI_FORMAT_R8G8B8A8_UNORM, false)) // again, with nothing left to do
        wrong(worn.why());
    const auto picture = [&](const title_costume::Head& head, const CostumeRenderer::Look& look, bool drawn) {
        if (draw(frame, 0, image.Get(), head, look) != drawn)
            wrong(drawn ? worn.why() : "drawn where there is nothing to draw");
        renderer.waitIdle();
        return renderer.readback(image.Get());
    };
    // A place of head space in the picture.
    const auto pixel = [&](Vec3 p) {
        const Vec3 q = him.at + him.out(p);
        return std::pair{static_cast<int>((q.x / -q.z / .32f + 1) / 2 * width),
                         static_cast<int>((1 - q.y / -q.z / .18f) / 2 * height)};
    };
    const auto colour = [&](const std::vector<unsigned char>& p, Vec3 at) {
        const auto [x, y] = pixel(at);
        const auto* c = &p[(static_cast<size_t>(y) * width + x) * 4];
        return std::array<int, 3>{c[0], c[1], c[2]};
    };
    // How much of the picture changed, and that all of it is about his head.
    const auto changed = [&](const std::vector<unsigned char>& p) {
        const auto [cx, cy] = pixel(title_costume::about);
        const int room = static_cast<int>(title_costume::reach / 1.4f / .32f * width / 2) + 2;
        int count{};
        for (int y = 0; y < static_cast<int>(height); ++y)
            for (int x = 0; x < static_cast<int>(width); ++x) {
                const size_t i = (static_cast<size_t>(y) * width + x) * 4;
                if (!std::equal(&p[i], &p[i] + 3, &plain[i])) {
                    ++count;
                    if (std::abs(x - cx) > room || std::abs(y - cy) > room)
                        wrong("something drawn away from his head");
                }
            }
        return count;
    };
    const auto inHeadset = picture(him, bare, true), inHat = picture(him, hat, true);
    if (folder) {
        saveBmp(std::filesystem::path(folder) / "menu-headset.bmp", inHeadset, width, height);
        saveBmp(std::filesystem::path(folder) / "menu-hat.bmp", inHat, width, height);
    }
    const int bareCount = changed(inHeadset), hatCount = changed(inHat);
    const Vec3 plate{.026f, .06f, .185f}, lens{0, .061f, .187f}, crown{-.02f, .185f, .02f}, fur{0, .125f, .115f};
    const auto shell = colour(inHeadset, plate), glass = colour(inHeadset, lens), cloth = colour(inHat, crown),
               white = colour(inHat, fur), bareCrown = colour(inHeadset, crown);
    if (!(shell[0] > 120 && shell[1] > 100 && shell[2] > 90) || !(glass[0] < 90 && glass[1] < 90 && glass[2] < 100))
        wrong("no pale front plate with dark glass in it");
    if (!(cloth[0] > 110 && cloth[1] < 70 && cloth[2] < 80) || !(white[0] > 110 && white[1] > 95 && white[2] > 85))
        wrong("no red hat with a pale brim");
    if (bareCrown != colour(plain, crown) || hatCount < bareCount * 5 / 4)
        wrong("a hat where there is none");
    // Not put on yet: exactly the picture as it was. Half way: between the two.
    if (picture(him, {true, 0, 10}, true) != plain)
        wrong("seen before he put it on");
    const auto half = colour(picture(him, {false, .5f, 10}, true), plate), was = colour(plain, plate);
    for (int c = 0; c < 3; ++c)
        if (std::abs(half[c] - (shell[c] + was[c]) / 2) > 3)
            wrong("it does not come up evenly");
    // Behind the camera, beside the view, too far, in the camera's face: nothing, and nothing spoilt.
    for (const Vec3 at : {Vec3{0, 0, 1.7f}, {3, 0, -1.7f}, {0, 0, -60}, {0, 0, -.3f}})
        if (picture(facing(at), hat, false) != plain)
            wrong("the picture changed without it");
    // Six frames under way together, each in its own slot; one of them needs a larger image of its own.
    std::array<Frame, CostumeRenderer::slots> frames;
    std::array<ComPtr<ID3D12Resource>, CostumeRenderer::slots> images;
    for (unsigned i = 0; i < frames.size(); ++i) {
        images[i] = make(DXGI_FORMAT_R8G8B8A8_UNORM);
        if (!draw(frames[i], i, images[i].Get(), i == 2 ? facing({.05f, -.07f, -.7f}) : him, i % 2 ? bare : hat))
            wrong(worn.why());
    }
    renderer.waitIdle();
    for (unsigned i = 1; i < frames.size(); i += 2)
        if (renderer.readback(images[i].Get()) != inHeadset)
            wrong("frames under way together mixed");
    // Another kind of picture: light itself, ten bits.
    for (const auto& [format, light] :
         {std::pair{DXGI_FORMAT_R16G16B16A16_FLOAT, true}, {DXGI_FORMAT_R10G10B10A2_UNORM, false}}) {
        const auto other = make(format);
        if (!worn.prepare(device, format, light) || !draw(frame, 0, other.Get(), him, hat))
            wrong(worn.why());
        renderer.waitIdle();
    }
    std::cout << "PASS the main menu's costume: a headset (" << bareCount << " pixels) and a hat (" << hatCount
              << ") about his head only, six frames at once, nothing out of view.\n";
}
// The phone in the hand (phone_renderer.hpp): its body written into the scene's images as the game writes its own
// surfaces, with a finger in front of it, and its lit screen over the finished eye wherever nothing hides it.
void phoneInScene(D3D12Renderer& renderer, const char* folder) {
    constexpr unsigned scene = 512, whole = 1024; // what the game renders, and the eye it makes of it
    constexpr float lens = 2.2f, nearest = .05f, farthest = 1000, wall = 2, finger = .3f;
    // Where the finger is in the scene: it hides the picture's lower left part.
    constexpr D3D12_RECT hidden{150, 270, 240, 340};
    auto* const device = renderer.device();
    const auto wrong = [](const std::string& what) { throw std::runtime_error("The phone in the scene: " + what); };
    const auto make = [&](DXGI_FORMAT format, unsigned size, bool depth = false) {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = d.Height = size;
        d.DepthOrArraySize = d.MipLevels = 1;
        d.Format = format;
        d.SampleDesc.Count = 1;
        d.Flags = depth ? D3D12_RESOURCE_FLAG_ALLOW_DEPTH_STENCIL : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        ComPtr<ID3D12Resource> image;
        require(device->CreateCommittedResource(
            &heap, D3D12_HEAP_FLAG_NONE, &d,
            depth ? D3D12_RESOURCE_STATE_DEPTH_WRITE : D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
            IID_PPV_ARGS(&image)));
        return image;
    };
    const auto surface = make(DXGI_FORMAT_R16G16B16A16_UINT, scene),
               diffuse = make(DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, scene), distance = make(DXGI_FORMAT_R32_FLOAT, scene),
               motion = make(DXGI_FORMAT_R16G16_FLOAT, scene),
               depth = make(DXGI_FORMAT_D32_FLOAT_S8X24_UINT, scene, true),
               eye = make(DXGI_FORMAT_R8G8B8A8_UNORM, whole);
    ComPtr<ID3D12DescriptorHeap> targets, depths;
    const D3D12_DESCRIPTOR_HEAP_DESC six{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 6, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0},
        oneDepth{D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0};
    require(device->CreateDescriptorHeap(&six, IID_PPV_ARGS(&targets)));
    require(device->CreateDescriptorHeap(&oneDepth, IID_PPV_ARGS(&depths)));
    const auto target = [&](unsigned i) {
        return D3D12_CPU_DESCRIPTOR_HANDLE{
            targets->GetCPUDescriptorHandleForHeapStart().ptr +
            static_cast<SIZE_T>(i) * device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV)};
    };
    ID3D12Resource* const images[] = {surface.Get(), diffuse.Get(), distance.Get(), motion.Get(), eye.Get()};
    for (unsigned i = 0; i < 5; ++i)
        device->CreateRenderTargetView(images[i], nullptr, target(i));
    device->CreateDepthStencilView(depth.Get(), nullptr, depths->GetCPUDescriptorHandleForHeapStart());
    const auto run = [&](const auto& record) {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        require(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
        require(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                          IID_PPV_ARGS(&list)));
        record(list.Get());
        require(list->Close());
        ID3D12CommandList* lists[] = {list.Get()};
        renderer.queue()->ExecuteCommandLists(1, lists);
        renderer.waitIdle();
    };
    const auto turn = [](ID3D12GraphicsCommandList* list, ID3D12Resource* image, D3D12_RESOURCE_STATES from,
                         D3D12_RESOURCE_STATES to) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition = {image, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, from, to};
        list->ResourceBarrier(1, &b);
    };
    // An image's pixels as they lie in it.
    const auto read = [&]<class T>(ID3D12Resource* image, T) {
        const auto d = image->GetDesc();
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT place{};
        UINT64 total{};
        device->GetCopyableFootprints(&d, 0, 1, 0, &place, nullptr, nullptr, &total);
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_READBACK;
        D3D12_RESOURCE_DESC b{};
        b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        b.Width = total;
        b.Height = b.DepthOrArraySize = b.MipLevels = 1;
        b.SampleDesc.Count = 1;
        b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> buffer;
        require(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_COPY_DEST,
                                                nullptr, IID_PPV_ARGS(&buffer)));
        run([&](ID3D12GraphicsCommandList* list) {
            turn(list, image, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE);
            D3D12_TEXTURE_COPY_LOCATION to{buffer.Get(), D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, {place}},
                from{image, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, {}};
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            turn(list, image, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
        });
        std::vector<T> pixels(static_cast<size_t>(d.Width) * d.Height);
        unsigned char* bytes{};
        require(buffer->Map(0, nullptr, reinterpret_cast<void**>(&bytes)));
        for (UINT y = 0; y < d.Height; ++y)
            std::memcpy(&pixels[y * d.Width], bytes + place.Offset + static_cast<size_t>(y) * place.Footprint.RowPitch,
                        d.Width * sizeof(T));
        buffer->Unmap(0, nullptr);
        return pixels;
    };
    using Four = std::array<uint16_t, 4>;
    using Bytes = std::array<uint8_t, 4>;
    using Two = std::array<uint16_t, 2>;
    // The game's matrices take a point as a row: the phone's place, then the camera at the origin looking along -z.
    const auto times = [](const Mat4& a, const Mat4& b) {
        Mat4 m{};
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 4; ++c)
                for (int k = 0; k < 4; ++k)
                    m[r * 4 + c] += a[r * 4 + k] * b[k * 4 + c];
        return m;
    };
    struct Place {
        Vec3 right, up, out, at;
    };
    const auto turned = [](float side, float tip, Vec3 at) {
        const Quat q = Quat{0, std::sin(side / 2), 0, std::cos(side / 2)} *
                       Quat{std::sin(tip / 2), 0, 0, std::cos(tip / 2)};
        return Place{q.rotate({1, 0, 0}), q.rotate({0, 1, 0}), q.rotate({0, 0, 1}), at};
    };
    // The depth from 0 at the nearest to 1 at the farthest; the other way round, as the game's own views have it.
    bool nearIsOne{};
    const auto clip = [&](const Place& p, float jitter) {
        const Mat4 there{p.right.x, p.right.y, p.right.z, 0, p.up.x, p.up.y, p.up.z, 0,
                         p.out.x,   p.out.y,   p.out.z,   0, p.at.x, p.at.y, p.at.z, 1};
        const float zero = nearIsOne ? farthest : nearest, one = nearIsOne ? nearest : farthest,
                    a = one / (zero - one);
        const Mat4 seen{lens, 0, 0, 0, 0, lens, 0, 0, 0, 0, a, -1, 0, 0, zero * a, 0},
            jittered{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, jitter, -jitter, 0, 1};
        return times(times(there, seen), jittered);
    };
    const auto held = turned(.3f, -.25f, {.01f, -.01f, -.42f});
    constexpr float jitter = .7f / scene;
    PhoneRenderer phone;
    const auto clearScene = [&](ID3D12GraphicsCommandList* list) {
        // The eye's grey is a whole level: half way between two, one card clears to 127 and another to 128.
        constexpr float level = 128 / 255.f;
        const float none[4]{}, plain[4]{.2f, .2f, .2f, 1}, far4[4]{wall}, near4[4]{finger},
            grey[4]{level, level, level, 1};
        list->ClearRenderTargetView(target(0), none, 0, nullptr);
        list->ClearRenderTargetView(target(1), plain, 0, nullptr);
        list->ClearRenderTargetView(target(2), far4, 0, nullptr);
        list->ClearRenderTargetView(target(2), near4, 1, &hidden);
        list->ClearRenderTargetView(target(3), none, 0, nullptr);
        list->ClearRenderTargetView(target(4), grey, 0, nullptr);
        const auto dsv = depths->GetCPUDescriptorHandleForHeapStart();
        const float farOff = nearIsOne ? 0.f : 1.f;
        list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH | D3D12_CLEAR_FLAG_STENCIL, farOff, 128, 0, nullptr);
        list->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1 - farOff, 0, 1, &hidden);
    };
    const PhoneRenderer::Scene into{surface.Get(), diffuse.Get(), distance.Get(), motion.Get(), depth.Get(),
                                    0,             0,             scene,          scene};
    // One frame: the scene, the phone in it, the finished eye and the phone's light. Which of the two were drawn.
    const auto frame = [&](const Place& now, const Place& before, float share, float light, double seconds,
                           uint64_t fence) {
        std::pair<bool, bool> drew{};
        run([&](ID3D12GraphicsCommandList* list) {
            clearScene(list);
            PhoneRenderer::Body body{clip(now, jitter), clip(before, jitter), now.right, now.up, now.out, share, 3};
            drew.first = phone.body(list, 0, into, body, turn);
            drew.second = phone.screen(list, 0, 0, eye.Get(), whole, whole,
                                       {clip(now, 0), body.clip, light, seconds, fence});
        });
        return drew;
    };
    if (frame(held, held, 1, 1, 0, 0) != std::pair{false, false})
        wrong("drawn before it was made");
    if (!phone.prepare(device) || !phone.room(scene, scene) || !phone.ready(scene, scene) || phone.pictured())
        wrong(phone.why());
    // A picture of four colours, the first letter's corner red.
    constexpr unsigned across = 120, down = 256;
    constexpr Bytes colours[2][2] = {{{200, 40, 30, 255}, {30, 180, 60, 255}},
                                     {{20, 60, 210, 255}, {230, 220, 90, 255}}};
    std::vector<uint32_t> four(across * down), black(across * down, 0xff000000u);
    for (unsigned y = 0; y < down; ++y)
        for (unsigned x = 0; x < across; ++x)
            std::memcpy(&four[y * across + x], colours[y * 2 / down][x * 2 / across].data(), 4);
    static uint64_t done;
    const auto passed = [](uint64_t fence) { return fence <= done; };
    if (!phone.picture(four, across, down, 1, passed) || !phone.pictured())
        wrong(phone.why());
    // It moved a centimetre to the right since the frame before.
    auto before = held;
    before.at.x -= .01f;
    if (frame(held, before, 1, 1, 5, 7) != std::pair{true, true})
        wrong(phone.why());
    const auto normals = read(surface.Get(), Four{});
    const auto scattered = read(diffuse.Get(), Bytes{});
    const auto distances = read(distance.Get(), float{});
    const auto moved = read(motion.Get(), Two{});
    const auto shown = read(eye.Get(), Bytes{});
    // A place of the phone's, x and y from its middle on its glass, in the scene's pixels.
    const auto pixel = [&](const Place& p, float x, float y, float jittered) {
        const auto m = clip(p, jittered);
        const float z = phone_model::halfDepth;
        const auto of = [&](int c) { return x * m[c] + y * m[4 + c] + z * m[8 + c] + m[12 + c]; };
        return std::array{(of(0) / of(3) * .5f + .5f) * scene, (.5f - of(1) / of(3) * .5f) * scene, of(3)};
    };
    const auto half = [](uint16_t h) {
        const int e = h >> 10 & 31, m = h & 1023;
        const float v = e ? std::ldexp(1.f + m / 1024.f, e - 15) : std::ldexp(static_cast<float>(m), -24);
        return h & 0x8000 ? -v : v;
    };
    const auto light = [](uint8_t v) {
        const float c = v / 255.f;
        return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
    };
    // Its glass: the surface it wrote, read back the way the game's lighting reads it.
    unsigned looked{};
    for (const auto& [x, y] : {std::pair{0.f, 0.f}, {.025f, .05f}, {-.025f, .06f}, {.02f, -.06f}}) {
        const auto at = pixel(held, x, y, jitter);
        const auto i = static_cast<size_t>(at[1]) * scene + static_cast<size_t>(at[0]);
        const auto n = normals[i];
        const float ex = ((n[0] & 0xfff) - 2048) / 5791.20459f, ey = ((n[1] & 0xfff) - 2048) / 5791.20459f;
        const float s = 8 * (ex * ex + ey * ey), z = 1 - s, w = std::sqrt(std::max(0.f, 1 - z * z));
        const float flat = std::hypot(ex, ey);
        const Vec3 normal{flat > 1e-6f ? ex / flat * w : 0, flat > 1e-6f ? ey / flat * w : 0, n[1] & 0x8000 ? -z : z};
        if (length(normal - held.out) > .01f || (n[0] & 0xf000) != 0x1000 || (n[1] & 0x7000) != 0x3000)
            wrong("its glass does not face the way it does");
        const float mirror = std::pow((n[2] >> 8) / 255.f, 2.f), gloss = (n[3] & 255) / 255.f;
        if (mirror < .03f || mirror > .06f || gloss < .9f || scattered[i][0] > 30 || scattered[i][3] != 255)
            wrong("its glass is not black glass");
        if (std::abs(distances[i] - at[2]) > .002f)
            wrong("it is not as far ahead as it is");
        const auto was = pixel(before, x, y, jitter);
        if (std::abs(half(moved[i][0]) - (at[0] - was[0])) > .1f ||
            std::abs(half(moved[i][1]) - (at[1] - was[1])) > .1f)
            wrong("it did not move as it did");
        ++looked;
    }
    // The finger before it hides all of that, and nothing is written where the phone is not.
    const auto inFinger = [&](unsigned px, unsigned py, LONG inside) {
        const auto x = static_cast<LONG>(px), y = static_cast<LONG>(py);
        return x >= hidden.left + inside && x < hidden.right - inside && y >= hidden.top + inside &&
               y < hidden.bottom - inside;
    };
    unsigned body{}, away{};
    for (unsigned y = 0; y < scene; ++y)
        for (unsigned x = 0; x < scene; ++x) {
            const size_t i = static_cast<size_t>(y) * scene + x;
            const bool under = inFinger(x, y, 0);
            body += distances[i] < 1 && !under;
            away += (under && distances[i] != finger) || (normals[i][0] != 0 && !(distances[i] < 1));
        }
    if (away || body < 20000)
        wrong("drawn over what is in front of it, or not drawn: " + std::to_string(away) + ", " + std::to_string(body));
    // The lit picture, its colours where they belong and only there.
    const auto over = [&](Bytes c, float share) {
        std::array<int, 3> out{};
        for (int k = 0; k < 3; ++k) {
            const float l = light(c[k]) * share,
                        d = l <= .0031308f ? l * 12.92f : 1.055f * std::pow(l, 1 / 2.4f) - .055f;
            out[k] = static_cast<int>(std::lround((d + 128 / 255.f * (1 - d)) * 255));
        }
        return out;
    };
    const auto eyeAt = [&](const std::vector<Bytes>& p, float x, float y) {
        const auto at = pixel(held, x, y, 0);
        return p[static_cast<size_t>(at[1] * 2) * whole + static_cast<size_t>(at[0] * 2)];
    };
    const auto near3 = [](Bytes c, std::array<int, 3> want, int room) {
        for (int k = 0; k < 3; ++k)
            if (std::abs(c[k] - want[k]) > room)
                return false;
        return true;
    };
    constexpr float sx = phone_model::screenHalfWidth, sy = phone_model::screenHalfHeight;
    for (int r = 0; r < 2; ++r)
        for (int c = 0; c < 2; ++c)
            if (!(r == 1 && c == 0) &&
                !near3(eyeAt(shown, sx * (c ? .5f : -.5f), sy * (r ? -.8f : .5f)), over(colours[r][c], 1), 3))
                wrong("its picture is not where it belongs");
    const Bytes grey{128, 128, 128, 255};
    unsigned lit{}, through{};
    for (unsigned y = 0; y < whole; ++y)
        for (unsigned x = 0; x < whole; ++x) {
            const bool changed = std::memcmp(shown[static_cast<size_t>(y) * whole + x].data(), grey.data(), 3) != 0;
            lit += changed;
            // Three of the scene's pixels inside the finger's edge.
            through += changed && inFinger(x / 2, y / 2, 3);
        }
    if (through || lit < 70000)
        wrong("its light goes through a finger, or it has none: " + std::to_string(through) + ", " +
              std::to_string(lit));
    for (const auto& [x, y] : {std::pair{1.03f, 0.f}, {-1.03f, 0.f}, {0.f, 1.02f}, {.99f, .995f}, {-.99f, .995f}})
        if (!near3(eyeAt(shown, sx * x, sy * y), {128, 128, 128}, 0))
            wrong("lit beyond its glass");
    if (folder) {
        std::vector<unsigned char> flat(shown.size() * 4);
        std::memcpy(flat.data(), shown.data(), flat.size());
        saveBmp(std::filesystem::path(folder) / "phone-in-scene.bmp", flat, whole, whole);
    }
    // Half there: half of its pixels.
    if (frame(held, held, .5f, 0, 5, 7) != std::pair{true, false})
        wrong("switched off, it shines");
    unsigned grains{};
    for (const auto d : read(distance.Get(), float{}))
        grains += d < 1 && d != finger;
    if (std::abs(static_cast<float>(grains) / static_cast<float>(body) - .5f) > .04f)
        wrong("half of it is " + std::to_string(grains) + " of " + std::to_string(body) + " pixels");
    // The next picture takes over evenly, in light.
    if (!phone.picture(black, across, down, 10, passed) ||
        frame(held, held, 1, 1, 10 + PhoneRenderer::fadeSeconds / 2, 8) != std::pair{true, true})
        wrong(phone.why());
    if (!near3(eyeAt(read(eye.Get(), Bytes{}), -sx * .5f, sy * .5f), over(colours[0][0], .5f), 4))
        wrong("the picture before does not fade");
    if (frame(held, held, 1, 1, 11, 9) != std::pair{true, true} ||
        !near3(eyeAt(read(eye.Get(), Bytes{}), -sx * .5f, sy * .5f), {128, 128, 128}, 1))
        wrong("the picture before stays");
    // A picture's place is free again once the GPU is past the last frame that showed it.
    if (!phone.picture(four, across, down, 12, passed) || phone.picture(four, across, down, 13, passed))
        wrong("a picture on its way to the eye was painted over");
    done = 9;
    if (!phone.picture(four, across, down, 13, passed))
        wrong(phone.why());
    // Its back to the eye it is still there, and dark; beside the view and behind it there is nothing.
    if (frame(turned(3, 0, held.at), held, 1, 1, 20, 10) != std::pair{true, false})
        wrong("lit from behind");
    for (const Vec3 at : {Vec3{2, 0, -.42f}, {0, 0, .42f}})
        if (frame(turned(0, 0, at), held, 1, 1, 20, 11) != std::pair{false, false})
            wrong("drawn where it is not");
    if (frame(held, held, 1, 1, 20, 12) != std::pair{true, true})
        wrong(phone.why());
    // With the depth the other way round it is the same phone, behind the same finger.
    nearIsOne = true;
    if (frame(held, before, 1, 1, 20, 12) != std::pair{true, true})
        wrong(phone.why());
    unsigned other{};
    const auto alike = [&](const auto& now, const auto& then) {
        for (size_t i = 0; i < now.size(); ++i)
            other += now[i] != then[i];
    };
    alike(read(surface.Get(), Four{}), normals);
    alike(read(diffuse.Get(), Bytes{}), scattered);
    alike(read(distance.Get(), float{}), distances);
    alike(read(eye.Get(), Bytes{}), shown);
    if (other > 200) // of parts of it that lie in one another
        wrong("another picture with the depth the other way round: " + std::to_string(other) + " pixels");
    // The HUD the game lays over the eye in the end is behind it: nothing left where the phone is, all of it elsewhere.
    const auto hides = [&](ID3D12Resource* panel) {
        bool did{};
        run([&](ID3D12GraphicsCommandList* list) {
            const float card[4]{.2f, .4f, .6f, .8f};
            device->CreateRenderTargetView(panel, nullptr, target(5));
            list->ClearRenderTargetView(target(5), card, 0, nullptr);
            did = phone.hide(list, panel, clip(held, 0));
        });
        return did;
    };
    unsigned hollow{};
    const auto emptied = [&](const auto& pixels) {
        const auto card = pixels[0];
        const auto empty = [&](float x, float y) {
            const auto at = pixel(held, x, y, 0);
            const auto& p = pixels[static_cast<size_t>(at[1] * 2) * whole + static_cast<size_t>(at[0] * 2)];
            return std::all_of(p.begin(), p.end(), [](auto v) { return v == 0; }) ? 1 : p == card ? 0 : -1;
        };
        constexpr float bx = phone_model::halfWidth, by = phone_model::halfHeight;
        for (const auto& [x, y] : {std::pair{0.f, 0.f}, {.97f, 0.f}, {-.97f, .5f}, {0.f, .985f}, {.3f, -.985f}})
            if (empty(bx * x, by * y) != 1 || empty(bx * (x < 0 ? -1.2f : 1.2f), by * y) || empty(bx * x, by * 1.1f))
                return false;
        hollow = 0;
        for (const auto& p : pixels)
            hollow += p != card;
        return hollow > body * 4 && hollow < (body + 90 * 70) * 4;
    };
    const auto panel = make(DXGI_FORMAT_R8G8B8A8_UNORM, whole), deep = make(DXGI_FORMAT_R16G16B16A16_FLOAT, whole);
    if (!hides(panel.Get()) || !emptied(read(panel.Get(), Bytes{})) || !hides(deep.Get()) ||
        !emptied(read(deep.Get(), Four{})))
        wrong("the game's HUD is not behind it, or not whole beside it: " + std::to_string(hollow) + " pixels empty");
    if (hides(distance.Get()))
        wrong("an image of another kind taken for the HUD's");
    std::cout << "PASS the phone in the scene: " << body << " pixels of its body as the game's own surfaces at "
              << looked << " places, " << lit << " of its light, a finger before both, pictures that fade, and the "
              << "same with the depth the other way round (" << other << " pixels differ), the HUD behind it ("
              << hollow << ").\n";
}
// The game's window in VR (window_mirror.hpp): the middle of the left eye in the window's shape, and with STEADY HUD
// the game's HUD on it where the eye sees the headset's layer, blended as the headset blends it.
void windowPicture(D3D12Renderer& renderer, const char* folder) {
    const auto wrong = [](const std::string& what) { throw std::runtime_error("The window's picture: " + what); };
    auto* const device = renderer.device();
    D3D12_HEAP_PROPERTIES own{}, upload{};
    own.Type = D3D12_HEAP_TYPE_DEFAULT;
    upload.Type = D3D12_HEAP_TYPE_UPLOAD;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    require(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)));
    require(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr,
                                      IID_PPV_ARGS(&list)));
    require(list->Close());
    const auto run = [&](const auto& record) {
        require(allocator->Reset());
        require(list->Reset(allocator.Get(), nullptr));
        record();
        require(list->Close());
        ID3D12CommandList* lists[] = {list.Get()};
        renderer.queue()->ExecuteCommandLists(1, lists);
        renderer.waitIdle();
    };
    // A texture with these pixels, resting as the bridge's own copies do.
    const auto filled = [&](unsigned width, unsigned height, const auto& colour) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = width;
        d.Height = height;
        d.DepthOrArraySize = d.MipLevels = 1;
        d.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
        d.SampleDesc.Count = 1;
        ComPtr<ID3D12Resource> texture, buffer;
        require(device->CreateCommittedResource(&own, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_COPY_DEST,
                                                nullptr, IID_PPV_ARGS(&texture)));
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout{};
        UINT64 size{};
        device->GetCopyableFootprints(&d, 0, 1, 0, &layout, nullptr, nullptr, &size);
        D3D12_RESOURCE_DESC b{};
        b.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        b.Width = size;
        b.Height = b.DepthOrArraySize = b.MipLevels = 1;
        b.SampleDesc.Count = 1;
        b.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        require(device->CreateCommittedResource(&upload, D3D12_HEAP_FLAG_NONE, &b, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                nullptr, IID_PPV_ARGS(&buffer)));
        uint8_t* rows{};
        require(buffer->Map(0, nullptr, reinterpret_cast<void**>(&rows)));
        for (unsigned y = 0; y < height; ++y)
            for (unsigned x = 0; x < width; ++x) {
                const std::array<uint8_t, 4> c = colour(x, y);
                std::memcpy(rows + y * static_cast<size_t>(layout.Footprint.RowPitch) + x * 4, c.data(), 4);
            }
        buffer->Unmap(0, nullptr);
        run([&] {
            D3D12_TEXTURE_COPY_LOCATION from{}, to{};
            from.pResource = buffer.Get();
            from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            from.PlacedFootprint = layout;
            to.pResource = texture.Get();
            to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
            D3D12_RESOURCE_BARRIER turn{};
            turn.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
            turn.Transition = {texture.Get(), 0, D3D12_RESOURCE_STATE_COPY_DEST,
                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
            list->ResourceBarrier(1, &turn);
        });
        return texture;
    };
    // An eye of a Quest 3's shape and lens, each place its own colour; the HUD's panel: nothing but a white frame,
    // a solid blue square right of its middle and one left of it that half covers.
    constexpr unsigned eyeWide = 672, eyeHigh = 720, wide = 960, high = 540, panelWide = 1920, panelHigh = 1080;
    const auto sky = [](unsigned x, unsigned y) {
        return std::array<uint8_t, 4>{static_cast<uint8_t>(40 + x * 150 / eyeWide),
                                      static_cast<uint8_t>(60 + y * 150 / eyeHigh), 90, 255};
    };
    const auto inside = [](unsigned x, unsigned y, unsigned left, unsigned top, unsigned side) {
        return x >= left && x < left + side && y >= top && y < top + side;
    };
    const auto eye = filled(eyeWide, eyeHigh, sky);
    const auto hud = filled(panelWide, panelHigh, [&](unsigned x, unsigned y) {
        if (x < 24 || x >= panelWide - 24 || y < 24 || y >= panelHigh - 24)
            return std::array<uint8_t, 4>{255, 255, 255, 255};
        if (inside(x, y, 1200, 500, 160))
            return std::array<uint8_t, 4>{20, 40, 220, 255};
        if (inside(x, y, 560, 500, 160))
            return std::array<uint8_t, 4>{0, 0, 0, 128}; // black that lets half the light through
        return std::array<uint8_t, 4>{0, 0, 0, 0};
    });
    const std::array<float, 4> lens{-1.3723f, .8385f, .9657f, -1.4284f};
    const Pose pose{{-.032f, 1.6f, 0}, Quat::yaw(.1f) * Quat::around({1, 0, 0}, -.25f)};
    const Quat facing = Quat::yaw(.05f) * Quat::around({1, 0, 0}, -.3f);
    const auto quad = steady_hud::quad({0, 1.6f, 0}, facing, native_hud::halfWidth(2), 2, panelWide, panelHigh);
    const auto place = steady_hud::onEye(quad, pose, lens);
    if (!place.valid)
        wrong("the eye does not see the panel");
    WindowMirror mirror;
    const auto window = [&](DXGI_FORMAT format, ID3D12Resource* panel, unsigned slot) {
        D3D12_RESOURCE_DESC d{};
        d.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        d.Width = wide;
        d.Height = high;
        d.DepthOrArraySize = d.MipLevels = 1;
        d.Format = format;
        d.SampleDesc.Count = 1;
        d.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        ComPtr<ID3D12Resource> target;
        require(device->CreateCommittedResource(&own, D3D12_HEAP_FLAG_NONE, &d, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                                nullptr, IID_PPV_ARGS(&target)));
        if (!mirror.prepare(device, format) || !mirror.prepare(device, format))
            wrong("it could not be made");
        run([&] { mirror.record(list.Get(), slot, {eye.Get(), panel, place, target.Get()}); });
        return target;
    };
    const auto bare = renderer.readback(window(DXGI_FORMAT_R8G8B8A8_UNORM, nullptr, 0).Get());
    const auto with = renderer.readback(window(DXGI_FORMAT_R8G8B8A8_UNORM, hud.Get(), 1).Get());
    if (folder)
        saveBmp(std::filesystem::path(folder) / "window-hud.bmp", with, wide, high);
    // The eye's whole width, and as much of its height as the window's shape has, about its middle.
    const float part = (static_cast<float>(eyeWide) / eyeHigh) / (static_cast<float>(wide) / high);
    const auto at = [&](const std::vector<unsigned char>& p, float x, float y) {
        const auto* c = &p[(static_cast<size_t>(y) * wide + static_cast<size_t>(x)) * 4];
        return std::array<int, 3>{c[0], c[1], c[2]};
    };
    for (const auto [x, y] : {std::pair{2.5f, 2.5f}, {957.5f, 2.5f}, {480.5f, 270.5f}, {100.5f, 530.5f}}) {
        const auto seen = at(bare, x, y);
        const auto meant = sky(static_cast<unsigned>(x / wide * eyeWide),
                               static_cast<unsigned>(((1 - part) / 2 + y / high * part) * eyeHigh));
        for (size_t c = 0; c < 3; ++c)
            if (std::abs(seen[c] - meant[c]) > 2)
                wrong("the eye is not where it belongs");
    }
    // Places of the panel through the room and the lens, onto the eye and the window.
    const auto pixel = [&](float u, float v) {
        const Vec3 p = quad.pose.position + quad.pose.orientation.rotate({(u - .5f) * quad.width,
                                                                          (.5f - v) * quad.height, 0});
        const Vec3 q = pose.orientation.conjugate().rotate(p - pose.position);
        const float x = (q.x / -q.z - lens[0]) / (lens[1] - lens[0]), y = (lens[2] - q.y / -q.z) / (lens[2] - lens[3]);
        return std::pair{x * wide, ((y - .5f) / part + .5f) * high};
    };
    const auto light = [](float c) { return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f); };
    const auto stored = [](float c) { return c <= .0031308f ? c * 12.92f : 1.055f * std::pow(c, 1 / 2.4f) - .055f; };
    const auto alike = [](const std::array<int, 3>& a, const std::array<int, 3>& b, int most) {
        return std::abs(a[0] - b[0]) <= most && std::abs(a[1] - b[1]) <= most && std::abs(a[2] - b[2]) <= most;
    };
    const auto [bx, by] = pixel(1280.f / panelWide, 580.f / panelHigh);
    const auto [hx, hy] = pixel(640.f / panelWide, 580.f / panelHigh);
    const auto [cx, cy] = pixel(960.f / panelWide, 300.f / panelHigh);
    if (!alike(at(with, bx, by), {20, 40, 220}, 2))
        wrong("the HUD's solid square is not where the eye sees it, or not of its colour");
    auto half = at(bare, hx, hy);
    for (auto& c : half)
        c = static_cast<int>(std::lround(255 * stored(light(c / 255.f) * (1 - 128 / 255.f))));
    if (!alike(at(with, hx, hy), half, 2))
        wrong("the HUD's half cover is not blended in light, as the headset does");
    if (at(with, cx, cy) != at(bare, cx, cy))
        wrong("the eye changed where the HUD has nothing");
    // The frame's upper edge, a few pixels high here, and nothing beyond it.
    const auto [ex, ey] = pixel(.5f, 12.f / panelHigh);
    const auto [ox, oy] = pixel(.5f, -12.f / panelHigh);
    if (!alike(at(with, ex, ey), {255, 255, 255}, 2) || at(with, ox, oy) != at(bare, ox, oy))
        wrong("the HUD does not end where the panel does");
    // A window of ten bits a colour shows the same (blit, tested above, brings it to eight).
    const auto deep = window(DXGI_FORMAT_R10G10B10A2_UNORM, hud.Get(), 2);
    auto eightDesc = deep->GetDesc();
    eightDesc.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    ComPtr<ID3D12Resource> eight;
    require(device->CreateCommittedResource(&own, D3D12_HEAP_FLAG_NONE, &eightDesc, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                            nullptr, IID_PPV_ARGS(&eight)));
    run([&] {
        D3D12_RESOURCE_BARRIER turn{};
        turn.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        turn.Transition = {deep.Get(), 0, D3D12_RESOURCE_STATE_RENDER_TARGET,
                           D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
        list->ResourceBarrier(1, &turn);
    });
    renderer.blit(deep.Get(), DXGI_FORMAT_R10G10B10A2_UNORM, false,
                  {eight.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, wide, high, {}});
    renderer.waitIdle();
    const auto same = renderer.readback(eight.Get());
    for (size_t i = 0; i < same.size(); ++i)
        if (i % 4 != 3 && std::abs(int(same[i]) - int(with[i])) > 2)
            wrong("another window's format changed it");
    std::cout << "PASS the game's window in VR: the left eye's middle, the HUD's layer on it where that eye sees it, "
                 "blended in light.\n";
}
int main(int argc, char** argv) {
    try {
        ComPtr<ID3D12Debug> debug;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))))
            debug->EnableDebugLayer();
        ComPtr<IDXGIFactory4> factory;
        require(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        ComPtr<IDXGIAdapter1> gpu;
        require(factory->EnumAdapters1(0, &gpu));
        DXGI_ADAPTER_DESC1 gpuDesc{};
        require(gpu->GetDesc1(&gpuDesc));
        D3D12Renderer renderer;
        renderer.initialize(gpuDesc.AdapterLuid, D3D_FEATURE_LEVEL_11_0);
        ComPtr<ID3D12InfoQueue> diagnostics;
        renderer.device()->QueryInterface(IID_PPV_ARGS(&diagnostics));
        const unsigned width = argc > 2 ? std::stoul(argv[2]) : 960;
        const unsigned height = argc > 3 ? std::stoul(argv[3]) : argc > 2 ? width : 720;
        if (!validEyeSize(width) || !validEyeSize(height))
            throw std::runtime_error("Unsupported diagnostic resolution");
        D3D12_RESOURCE_DESC td{};
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = width;
        td.Height = height;
        td.DepthOrArraySize = 1;
        td.MipLevels = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        td.SampleDesc.Count = 1;
        td.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        for (auto invalid :
             {DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R32_TYPELESS}) {
            auto incompatible = td;
            incompatible.Format = invalid;
            if (rgba8CopyTarget(incompatible))
                throw std::runtime_error("Incompatible eye format accepted");
        }
        auto layered = td;
        layered.DepthOrArraySize = 2;
        if (rgba8CopyTarget(layered))
            throw std::runtime_error("Array eye copy accepted as a single texture");
        auto oversized = td;
        oversized.Width = maximumEyeSize + 1;
        if (rgba8CopyTarget(oversized))
            throw std::runtime_error("Unbounded eye dimensions accepted");
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;
        heap.CreationNodeMask = heap.VisibleNodeMask = 1;
        std::array<ComPtr<ID3D12Resource>, 2> targets, copied;
        for (unsigned i = 0; i < 2; ++i) {
            td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            require(renderer.device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &td,
                                                               D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                                               IID_PPV_ARGS(&targets[i])));
            // Exercise both typed sRGB and the actual VDXR typeless backing format.
            td.Format = i ? DXGI_FORMAT_R8G8B8A8_TYPELESS : DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            if (!rgba8CopyTarget(td))
                throw std::runtime_error("Compatible eye texture rejected");
            require(renderer.device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &td,
                                                               D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                                               IID_PPV_ARGS(&copied[i])));
        }
        LabWorld world;
        std::vector<Vertex> vertices;
        for (const auto& box : world.boxes())
            addBox(vertices, box.min, box.max, box.color);
        addBox(vertices, {-.08f, 18, 17}, {.08f, 20, 17.16f}, {1, .05f, .05f});
        addBeam(vertices, {.3f, 19.2f, 18.5f}, {17, 30, -5}, .04f, {.85f, .92f, 1});
        std::array<std::vector<unsigned char>, 2> pixels;
        for (int eye = 0; eye < 2; ++eye) {
            Pose camera{{eye ? .032f : -.032f, 19.7f, 19}, {}};
            auto vp = multiply(projection(-.8f, .8f, -.65f, .65f), viewMatrix(camera));
            renderer.render(targets[eye].Get(), DXGI_FORMAT_R8G8B8A8_UNORM, width, height, vp, vertices);
            pixels[eye] = renderer.readback(targets[eye].Get());
        }
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        require(renderer.device()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                          IID_PPV_ARGS(&allocator)));
        require(renderer.device()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(),
                                                     nullptr, IID_PPV_ARGS(&list)));
        for (unsigned i = 0; i < 2; ++i)
            copyEyeTexture(list.Get(), targets[i].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, copied[i].Get(),
                           [](ID3D12GraphicsCommandList* cmd, UINT n, const D3D12_RESOURCE_BARRIER* b) {
                               cmd->ResourceBarrier(n, b);
                           });
        require(list->Close());
        ID3D12CommandList* cmd = list.Get();
        renderer.queue()->ExecuteCommandLists(1, &cmd);
        renderer.waitIdle();
        for (unsigned i = 0; i < 2; ++i) {
            if (renderer.readback(copied[i].Get()) != pixels[i] ||
                renderer.readback(targets[i].Get()) != pixels[i])
                throw std::runtime_error("Paired eye copy changed pixels or source images");
        }
        // Queue six changing native pairs through the same staging textures.
        // Each pair is read twice before the next overwrite, without a CPU drain.
        // Keeping separate output textures lets us check every queued result.
        {
            std::array<ComPtr<ID3D12Resource>, 2> staging;
            auto stageDesc = targets[0]->GetDesc();
            stageDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
            for (auto& image : staging)
                require(renderer.device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &stageDesc,
                                                                   D3D12_RESOURCE_STATE_COPY_SOURCE, nullptr,
                                                                   IID_PPV_ARGS(&image)));
            struct Batch {
                ComPtr<ID3D12CommandAllocator> allocator;
                ComPtr<ID3D12GraphicsCommandList> commands;
                std::array<ComPtr<ID3D12Resource>, 2> outputs;
            };
            std::array<Batch, 12> batches;
            auto barriers = [](ID3D12GraphicsCommandList* list, UINT n, const D3D12_RESOURCE_BARRIER* b) {
                list->ResourceBarrier(n, b);
            };
            for (unsigned n = 0; n < batches.size(); ++n) {
                auto& batch = batches[n];
                require(renderer.device()->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                                  IID_PPV_ARGS(&batch.allocator)));
                require(renderer.device()->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                                             batch.allocator.Get(), nullptr,
                                                             IID_PPV_ARGS(&batch.commands)));
                for (unsigned eye = 0; eye < 2; ++eye) {
                    const auto outputDesc = copied[eye]->GetDesc();
                    require(renderer.device()->CreateCommittedResource(
                        &heap, D3D12_HEAP_FLAG_NONE, &outputDesc, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                        IID_PPV_ARGS(&batch.outputs[eye])));
                    if (n % 2 == 0)
                        copyEyeTexture(batch.commands.Get(), targets[(eye + n / 2) % 2].Get(),
                                       D3D12_RESOURCE_STATE_RENDER_TARGET, staging[eye].Get(), barriers,
                                       D3D12_RESOURCE_STATE_COPY_SOURCE);
                    copyEyeTexture(batch.commands.Get(), staging[eye].Get(), D3D12_RESOURCE_STATE_COPY_SOURCE,
                                   batch.outputs[eye].Get(), barriers);
                }
                require(batch.commands->Close());
                ID3D12CommandList* commands = batch.commands.Get();
                renderer.queue()->ExecuteCommandLists(1, &commands);
            }
            renderer.waitIdle();
            for (unsigned n = 0; n < batches.size(); ++n)
                for (unsigned eye = 0; eye < 2; ++eye)
                    if (renderer.readback(batches[n].outputs[eye].Get()) != pixels[(eye + n / 2) % 2])
                        throw std::runtime_error("Staged image reused a newer generation or mixed eyes");
        }
        size_t changed = 0, redPixels = 0;
        double xsum[2]{};
        size_t counts[2]{};
        for (size_t p = 0; p < pixels[0].size(); p += 4) {
            if (pixels[0][p] != pixels[1][p] || pixels[0][p + 1] != pixels[1][p + 1] ||
                pixels[0][p + 2] != pixels[1][p + 2])
                ++changed;
            for (int eye = 0; eye < 2; ++eye) {
                if (pixels[eye][p] > 180 && pixels[eye][p] > pixels[eye][p + 1] * 1.5) {
                    xsum[eye] += static_cast<double>((p / 4) % width);
                    ++counts[eye];
                }
            }
        }
        redPixels = counts[0] + counts[1];
        if (changed < 500 || redPixels < 100 || counts[0] == 0 || counts[1] == 0)
            throw std::runtime_error("Stereo output missing geometry or disparity");
        const double disparity = xsum[0] / counts[0] - xsum[1] / counts[1];
        if (disparity < 2)
            throw std::runtime_error("Eye parallax is reversed or missing");
        D3D12Renderer overlay;
        overlay.initialize(renderer.device(), renderer.queue());
        // Two hand-sized blocks, one either side, in the overlay.
        std::vector<Vertex> hands;
        const Vec3 red{.65f, .025f, .035f}, blue{.035f, .06f, .24f};
        addBox(hands, {-.19f, 19.48f, 18.4f}, {-.11f, 19.52f, 18.59f}, red);
        addBox(hands, {.11f, 19.48f, 18.4f}, {.19f, 19.52f, 18.59f}, red);
        addBeam(hands, {.15f, 19.5f, 18.5f}, {.15f, 19.47f, 18.35f}, .012f, blue);
        std::array<std::vector<unsigned char>, 2> overlayPixels;
        std::array<D3D12Renderer::ViewTarget, 2> pairedViews;
        for (unsigned eye = 0; eye < 2; ++eye) {
            const Pose camera{{eye ? .032f : -.032f, 19.7f, 19}, {}};
            const auto vp = multiply(projection(-.8f, .8f, -.65f, .65f), viewMatrix(camera));
            pairedViews[eye] = {copied[eye].Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, vp};
            overlay.render(copied[eye].Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, vp, {}, true);
            if (overlay.readback(copied[eye].Get()) != pixels[eye])
                throw std::runtime_error("Empty overlay cleared the native scene");
            overlay.render(copied[eye].Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, vp, hands,
                           true);
            const auto combined = overlay.readback(copied[eye].Get());
            overlayPixels[eye] = combined;
            size_t differences{};
            for (size_t i = 0; i < combined.size(); i += 4)
                differences +=
                    !std::equal(combined.begin() + i, combined.begin() + i + 4, pixels[eye].begin() + i);
            if (differences < 100 || differences > width * height / 4)
                throw std::runtime_error("Hand overlay missing or overwrote the scene");
            if (renderer.readback(targets[eye].Get()) != pixels[eye])
                throw std::runtime_error("Overlay changed native source image");
            if (argc >= 2) {
                std::filesystem::create_directories(argv[1]);
                saveBmp(std::filesystem::path(argv[1]) / (eye ? "right-overlay.bmp" : "left-overlay.bmp"),
                        combined, width, height);
            }
        }
        // Reuse upload memory and allocator across asynchronous stereo batches.
        // Both eyes must match the independently rendered synchronous reference.
        for (unsigned frame = 0; frame < 16; ++frame)
            overlay.renderViews(pairedViews, hands, true, false);
        for (unsigned eye = 0; eye < 2; ++eye)
            if (overlay.readback(copied[eye].Get()) != overlayPixels[eye])
                throw std::runtime_error("Asynchronous stereo overlay changed the reference image");
        // Session snapshots: a nonblocking copy queued behind an asynchronous
        // overlay returns the submitted image exactly, from typed and typeless
        // targets, and leaves the target as it was.
        for (unsigned eye = 0; eye < 2; ++eye) {
            overlay.renderViews(pairedViews, hands, true, false);
            const auto ticket = overlay.capture(copied[eye].Get());
            D3D12Renderer::Captured shot;
            for (unsigned waited = 0; ticket && waited < 5000 && !overlay.captured(ticket, shot); ++waited)
                Sleep(1);
            if (!ticket || !overlay.captured(ticket, shot) || shot.width != width || shot.height != height ||
                shot.rowPitch < width * 4)
                throw std::runtime_error("Eye snapshot was not captured");
            for (unsigned y = 0; y < height; ++y)
                if (std::memcmp(shot.pixels + static_cast<size_t>(y) * shot.rowPitch,
                                overlayPixels[eye].data() + static_cast<size_t>(y) * width * 4, width * 4))
                    throw std::runtime_error("Eye snapshot differs from the submitted image");
            if (overlay.captured(ticket + 1, shot) || overlay.captured(0, shot) || overlay.capture(nullptr))
                throw std::runtime_error("Eye snapshot accepted an unknown ticket or target");
            if (overlay.readback(copied[eye].Get()) != overlayPixels[eye])
                throw std::runtime_error("Eye snapshot changed the submitted image");
        }
        std::cout << "PASS nonblocking eye snapshots after asynchronous overlays: exact pixels.\n";
        {
            // The window's mirror: the image the headset is about to show goes to a
            // texture of the bridge's own right behind an asynchronous overlay, as
            // native_gpu::keepShownEye copies it, from a typed and a typeless image.
            // The copy rests as a copy source and is read as a shader resource; it
            // has the overlay's drawings exactly, and the headset's image stays.
            auto shownDesc = targets[0]->GetDesc();
            shownDesc.Flags = D3D12_RESOURCE_FLAG_NONE;
            ComPtr<ID3D12Resource> shown;
            require(renderer.device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &shownDesc,
                                                               D3D12_RESOURCE_STATE_COPY_SOURCE, nullptr,
                                                               IID_PPV_ARGS(&shown)));
            auto barriers = [](ID3D12GraphicsCommandList* commands, UINT n, const D3D12_RESOURCE_BARRIER* b) {
                commands->ResourceBarrier(n, b);
            };
            for (unsigned eye = 0; eye < 2; ++eye) {
                const auto windowDesc = copied[eye]->GetDesc();
                ComPtr<ID3D12Resource> window;
                require(renderer.device()->CreateCommittedResource(
                    &heap, D3D12_HEAP_FLAG_NONE, &windowDesc, D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                    IID_PPV_ARGS(&window)));
                renderer.waitIdle();
                require(allocator->Reset());
                require(list->Reset(allocator.Get(), nullptr));
                overlay.renderViews(pairedViews, hands, true, false);
                copyEyeTexture(list.Get(), copied[eye].Get(), D3D12_RESOURCE_STATE_RENDER_TARGET, shown.Get(),
                               barriers, D3D12_RESOURCE_STATE_COPY_SOURCE);
                D3D12_RESOURCE_BARRIER read{};
                read.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                read.Transition = {shown.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                   D3D12_RESOURCE_STATE_COPY_SOURCE,
                                   D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
                list->ResourceBarrier(1, &read);
                std::swap(read.Transition.StateBefore, read.Transition.StateAfter);
                list->ResourceBarrier(1, &read);
                copyEyeTexture(list.Get(), shown.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, window.Get(),
                               barriers);
                require(list->Close());
                ID3D12CommandList* commands = list.Get();
                renderer.queue()->ExecuteCommandLists(1, &commands);
                renderer.waitIdle();
                if (renderer.readback(window.Get()) != overlayPixels[eye])
                    throw std::runtime_error("The window's copy differs from the image the headset got");
                if (overlay.readback(copied[eye].Get()) != overlayPixels[eye])
                    throw std::runtime_error("The window's copy changed the image the headset got");
            }
            std::cout << "PASS the window's copy of the shown eye behind an asynchronous overlay: exact "
                         "pixels.\n";
        }
        {
            // Game-style webs: a taut web with its splat, a slack web, and one
            // still being shot. Drawn over the left eye for visual inspection.
            const Pose camera{{-.032f, 19.7f, 19}, {}};
            const auto vp = multiply(projection(-.8f, .8f, -.65f, .65f), viewMatrix(camera));
            const float pixelAngle = 2 * std::tan(.8f) / width;
            const Pose right{{.15f, 19.45f, 18.55f}, Quat{0, 0, 0, 1}};
            const Pose left{{-.17f, 19.4f, 18.5f}, Quat{0, 0, 0, 1}};
            std::vector<Vertex> webs = hands;
            WebLine line;
            line.start = webShooter(right, 1).position;
            line.end = {17, 30, -5};
            appendWeb(webs, line, camera.position, pixelAngle);
            line = {};
            line.start = webShooter(left, 0).position;
            line.end = {-12, 26, -20};
            line.slack = 3;
            line.seed = 1.7f;
            appendWeb(webs, line, camera.position, pixelAngle);
            line = {};
            line.start = webShooter(right, 1).position;
            line.end = {5, 35, -40};
            line.extended = .6f;
            appendWeb(webs, line, camera.position, pixelAngle);
            overlay.render(copied[0].Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, vp, webs, true);
            const auto image = overlay.readback(copied[0].Get());
            size_t drawn{}, white{};
            for (size_t i = 0; i < image.size(); i += 4) {
                if (!std::equal(image.begin() + i, image.begin() + i + 4, overlayPixels[0].begin() + i)) {
                    ++drawn;
                    white += image[i] > 200 && image[i + 1] > 200 && image[i + 2] > 200;
                }
            }
            if (drawn < 300 || white < 100 || drawn > width * height / 4)
                throw std::runtime_error("Web overlay missing, dark, or overwrote the scene");
            if (argc >= 2)
                saveBmp(std::filesystem::path(argv[1]) / "web-overlay.bmp", image, width, height);
            std::cout << "PASS game-style web overlay: " << drawn << " pixels, " << white << " bright.\n";
        }
        {
            // The gadget wheel 0.45 m ahead of the left eye, facing it: the web
            // shooter at the top and seven gadgets round it, the impact web lit
            // and the spider-drone equipped, the concussion blast out of
            // charges. Printed, as the combat marks are: laid down in order
            // with the translucent vertices. Saved for visual inspection.
            const Pose camera{{-.032f, 19.7f, 19}, {}};
            const auto vp = multiply(projection(-.8f, .8f, -.65f, .65f), viewMatrix(camera));
            GadgetWheelView wheel;
            wheel.open = true;
            wheel.age = 1;
            wheel.frame.centre = camera.position + Vec3{0, -.05f, -.45f};
            const Gadget all[] = {Gadget::webShooter,  Gadget::impactWeb,       Gadget::webBomb,
                                  Gadget::electricWeb, Gadget::tripMine,        Gadget::concussionBlast,
                                  Gadget::spiderDrone, Gadget::suspensionMatrix};
            for (int p = 0; p < gadgetPlaces; ++p) {
                wheel.places[static_cast<size_t>(p)] = all[p];
                wheel.most[static_cast<size_t>(p)] = p ? 4 : 0;
                wheel.ammo[static_cast<size_t>(p)] = static_cast<uint8_t>(p == 5 ? 0 : 3);
            }
            wheel.lit = 1;
            wheel.litAge = 1;
            wheel.equipped = 6;
            std::vector<Vertex> drawnWheel;
            appendGadgetWheel(drawnWheel, wheel, camera.position, 1.6f / static_cast<float>(width));
            const auto before = overlay.readback(copied[0].Get());
            overlay.render(copied[0].Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, vp, {}, true,
                           drawnWheel);
            const auto image = overlay.readback(copied[0].Get());
            size_t drawn{};
            for (size_t i = 0; i < image.size(); i += 4)
                drawn += !std::equal(image.begin() + i, image.begin() + i + 4, before.begin() + i);
            if (drawn < 2000)
                throw std::runtime_error("Gadget wheel missing");
            if (argc >= 2)
                saveBmp(std::filesystem::path(argv[1]) / "gadget-wheel.bmp", image, width, height);
            std::cout << "PASS gadget wheel overlay: " << drawn << " pixels, " << drawnWheel.size()
                      << " vertices.\n";
        }
        {
            // Aim markers over the left eye, translucent and farthest first as
            // the headset draws them, some on the dark scene and some on a
            // bright sky and a lit wall drawn far behind: each shows its hand's
            // colour (the left's blue, the right's orange; a miss red), and on
            // the bright panels a soft shadow darkens the panel around it. Both
            // hands' rings on one target stay apart. Saved for visual inspection.
            const Pose camera{{-.032f, 19.7f, 19}, {}};
            const auto vp = multiply(projection(-.8f, .8f, -.65f, .65f), viewMatrix(camera));
            const float pixelAngle = 2 * std::tan(.8f) / width;
            // A panel 169 m ahead over the image's share u0..u1 across, v0..v1 down.
            std::vector<Vertex> panels;
            const auto panel = [&](float u0, float u1, float v0, float v1, Vec3 colour) {
                const float d = 169;
                const auto at = [&](float u, float v) {
                    return Vertex{camera.position + Vec3{(2 * u - 1) * std::tan(.8f) * d, (1 - 2 * v) * std::tan(.65f) * d, -d},
                                  colour};
                };
                panels.insert(panels.end(), {at(u0, v0), at(u1, v0), at(u1, v1), at(u0, v0), at(u1, v1), at(u0, v1)});
            };
            panel(0, 1, 0, .456f, {.5f, .68f, .92f});        // sky above
            panel(.586f, 1, .521f, 1, {.75f, .68f, .55f});   // a lit wall at the lower right
            overlay.render(copied[0].Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, vp, panels, true);
            using Colour = bool (*)(const unsigned char*);
            const Colour blue = [](const unsigned char* p) { return p[0] < 150 && p[1] > 160 && p[1] < 230 && p[2] > 230; };
            const Colour orange = [](const unsigned char* p) { return p[0] > 230 && p[1] > 140 && p[1] < 200 && p[2] < 110; };
            const Colour faintBlue = [](const unsigned char* p) { return p[2] > 170 && p[2] > p[0] + 60; };
            const Colour faintOrange = [](const unsigned char* p) { return p[0] > 170 && p[0] > p[2] + 60; };
            const Colour red = [](const unsigned char* p) { return p[0] > 200 && p[1] < 110 && p[2] < 110; };
            struct Expected {
                AimMarker marker;
                Colour colour;
                const char* name;
                bool onPanel{};
            };
            const auto marker = [](AimMark kind, Vec3 point, unsigned hand, float radius = 0, float squeeze = 0) {
                AimMarker m;
                m.kind = kind;
                m.point = point;
                m.hand = hand;
                m.radius = radius;
                m.squeeze = squeeze;
                return m;
            };
            const Expected expected[] = {
                {marker(AimMark::anchor, {-6, 22, 0}, 0), blue, "left anchor on the sky", true},
                {marker(AimMark::anchor, {-2, 18.5f, 8}, 1, 0, .5f), orange, "right squeezed anchor"},
                {marker(AimMark::air, {8, 40, -79}, 0), faintBlue, "left open air on the sky", true},
                {marker(AimMark::air, {-14, 34, -60}, 1), faintOrange, "right open air on the sky", true},
                {marker(AimMark::blocked, {4, 18, 4}, 1), red, "miss on the wall", true},
                {marker(AimMark::target, {.8f, 18.6f, 11}, 0, .45f), blue, "left catch"},
                {marker(AimMark::target, {.8f, 18.6f, 11}, 1, .45f), orange, "right catch, same target"},
            };
            std::vector<AimMarker> order;
            for (const auto& e : expected)
                order.push_back(e.marker);
            std::sort(order.begin(), order.end(), [&](const AimMarker& a, const AimMarker& b) {
                return length(a.point - camera.position) > length(b.point - camera.position);
            });
            std::vector<Vertex> marks;
            for (const auto& m : order)
                appendAimMarker(marks, m, camera.position, pixelAngle);
            const auto before = overlay.readback(copied[0].Get());
            overlay.render(copied[0].Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, vp, {}, true, marks);
            const auto image = overlay.readback(copied[0].Get());
            if (argc >= 2)
                saveBmp(std::filesystem::path(argv[1]) / "aim-markers.bmp", image, width, height);
            for (const auto& e : expected) {
                const auto& p = e.marker.point;
                const float clip[4] = {vp[0] * p.x + vp[1] * p.y + vp[2] * p.z + vp[3],
                                       vp[4] * p.x + vp[5] * p.y + vp[6] * p.z + vp[7], 0,
                                       vp[12] * p.x + vp[13] * p.y + vp[14] * p.z + vp[15]};
                const int cx = static_cast<int>((clip[0] / clip[3] * .5f + .5f) * width);
                const int cy = static_cast<int>((.5f - clip[1] / clip[3] * .5f) * height);
                size_t coloured{}, shaded{};
                // The catch target has a size in metres: the right hand's ring
                // lies about 55 pixels out per 1536 of width.
                const int reach = 60 * static_cast<int>(width) / 1536 + 30;
                for (int y = std::max(cy - reach, 0); y < std::min(cy + reach, static_cast<int>(height)); ++y)
                    for (int x = std::max(cx - reach, 0); x < std::min(cx + reach, static_cast<int>(width)); ++x) {
                        const size_t at = (static_cast<size_t>(y) * width + x) * 4;
                        coloured += e.colour(image.data() + at);
                        const int was = before[at] + before[at + 1] + before[at + 2];
                        const int now = image[at] + image[at + 1] + image[at + 2];
                        shaded += was > 60 && now < was * 85 / 100;
                    }
                if (coloured < 20 || (e.onPanel && shaded < 20))
                    throw std::runtime_error(std::string("Aim marker missing its colour or shadow: ") + e.name +
                                             " (" + std::to_string(coloured) + " coloured, " +
                                             std::to_string(shaded) + " shaded pixels)");
            }
            std::cout << "PASS aim markers: both hands' anchors, open air, a miss and two rings on one target, "
                         "each in its colour, shadowed on the bright sky and wall.\n";
        }
        {
            // The T-pose calibration's panel ahead of the left eye, the hold 60% full, and once measured: a
            // dark panel with white text, the hold's green bar and a ring at each controller. Saved for visual
            // inspection.
            const Pose camera{{-.032f, 19.7f, 19}, {}};
            const auto vp = multiply(projection(-.8f, .8f, -.65f, .65f), viewMatrix(camera));
            body_calibration::View view;
            view.phase = body_calibration::Phase::holding;
            view.progress = .6f;
            view.ready = {true, true};
            view.panel = body_calibration::panelPose(camera);
            view.handTracked = {true, true};
            view.grips[0] = {{-.42f, 19.38f, 18.45f}, {}};
            view.grips[1] = {{.38f, 19.38f, 18.45f}, {}};
            const auto pixelOf = [&](Vec3 p) {
                const float x = vp[0] * p.x + vp[1] * p.y + vp[2] * p.z + vp[3],
                            y = vp[4] * p.x + vp[5] * p.y + vp[6] * p.z + vp[7],
                            w = vp[12] * p.x + vp[13] * p.y + vp[14] * p.z + vp[15];
                return std::array<int, 2>{static_cast<int>((x / w * .5f + .5f) * width),
                                          static_cast<int>((.5f - y / w * .5f) * height)};
            };
            // The panel's inner part on the image (1.2 by 0.6 m, an edge left out).
            const auto low = pixelOf(view.panel.position + Vec3{-.55f, -.27f, 0}),
                       high = pixelOf(view.panel.position + Vec3{.55f, .27f, 0});
            for (const auto phase : {body_calibration::Phase::holding, body_calibration::Phase::done}) {
                view.phase = phase;
                view.result = {1.63f, .59f, {.59f, .585f}};
                std::vector<Vertex> panel;
                body_calibration::appendView(panel, view, camera.position);
                overlay.render(copied[0].Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, vp, panel, true);
                const auto image = overlay.readback(copied[0].Get());
                size_t dark{}, white{}, green{}, area{};
                for (int y = std::max(high[1], 0); y < std::min(low[1], static_cast<int>(height)); ++y)
                    for (int x = std::max(low[0], 0); x < std::min(high[0], static_cast<int>(width)); ++x) {
                        const auto* p = image.data() + (static_cast<size_t>(y) * width + x) * 4;
                        ++area;
                        dark += p[0] < 45 && p[1] < 45 && p[2] < 55;
                        white += p[0] > 200 && p[1] > 200 && p[2] > 200;
                        green += p[1] > 150 && p[0] < 120 && p[2] < 140;
                    }
                if (area < 1000 || dark < area / 2 || white < 300 || green < 200)
                    throw std::runtime_error("Calibration panel missing its background, text or green: " +
                                             std::to_string(dark) + " dark, " + std::to_string(white) + " white, " +
                                             std::to_string(green) + " green of " + std::to_string(area));
                if (argc >= 2)
                    saveBmp(std::filesystem::path(argv[1]) /
                                (phase == body_calibration::Phase::done ? "calibration-done.bmp"
                                                                        : "calibration-panel.bmp"),
                            image, width, height);
            }
            std::cout << "PASS calibration panel: dark panel, white text, green hold bar and rings, and the "
                         "result.\n";
        }
        {
            // Slow motion: both eyes recoloured under the overlay (the typed sRGB
            // eye and the typeless one), round about each lens; the ring crossing
            // the view after a start; the focus meter over the left wrist. A
            // uniform orange wall 50 m ahead fills both images first.
            const Vec3 orange{.9f, .3f, .08f};
            const auto corner = [&](float x, float y) { return Vertex{{x, y, -31}, orange}; };
            const std::vector<Vertex> wall{corner(-120, -100), corner(120, -100), corner(120, 140),
                                           corner(-120, -100), corner(120, 140), corner(-120, 140)};
            overlay.renderViews(pairedViews, wall, true);
            std::array<std::vector<unsigned char>, 2> flat;
            for (unsigned eye = 0; eye < 2; ++eye)
                flat[eye] = overlay.readback(copied[eye].Get());
            const auto at = [&](const std::vector<unsigned char>& image, float u, float v) {
                const size_t x = std::min<size_t>(static_cast<size_t>(u * width), width - 1);
                const size_t y = std::min<size_t>(static_cast<size_t>(v * height), height - 1);
                const auto* p = image.data() + (y * width + x) * 4;
                return std::array<int, 3>{p[0], p[1], p[2]};
            };
            D3D12Renderer::Grade grade;
            for (unsigned eye = 0; eye < 2; ++eye)
                grade.tangents[eye] = {std::tan(-.8f), std::tan(.8f), std::tan(.65f), std::tan(-.65f)};
            overlay.renderViews(pairedViews, {}, true, true, {}, &grade);
            for (unsigned eye = 0; eye < 2; ++eye)
                if (overlay.readback(copied[eye].Get()) != flat[eye])
                    throw std::runtime_error("Slow motion at rest changed the image");
            grade.amount = 1;
            overlay.renderViews(pairedViews, {}, true, true, {}, &grade);
            for (unsigned eye = 0; eye < 2; ++eye) {
                const auto image = overlay.readback(copied[eye].Get());
                const auto was = at(flat[eye], .5f, .5f), now = at(image, .5f, .5f);
                const auto rim = at(image, .02f, .03f);
                if (at(flat[eye], .02f, .03f) != was)
                    throw std::runtime_error("The orange wall did not fill the image");
                // Drained toward grey and cooler in the middle; darker at the rim.
                if (!(now[0] - now[2] < (was[0] - was[2]) * 3 / 4 && now[2] > was[2] + 20))
                    throw std::runtime_error("Slow motion did not drain or cool the image (eye " +
                                             std::to_string(eye) + ")");
                if (!(rim[0] + rim[1] + rim[2] < (now[0] + now[1] + now[2]) * 92 / 100))
                    throw std::runtime_error("Slow motion's darker rim is missing (eye " + std::to_string(eye) +
                                             ")");
            }
            // The ring a fifth of its way out: a lit band about 0.75 of a tangent
            // from the lens, the middle of the view left alone.
            grade.amount = 0;
            grade.ripple = .2f;
            grade.rippleStrength = 1;
            grade.entering = true;
            overlay.renderViews(pairedViews, wall, true);
            overlay.renderViews(pairedViews, {}, true, true, {}, &grade);
            {
                const auto image = overlay.readback(copied[0].Get());
                const float ringU = (.752f + std::tan(.8f)) / (2 * std::tan(.8f));
                const auto band = at(image, ringU, .5f), wasBand = at(flat[0], ringU, .5f);
                const auto middle = at(image, .5f, .5f), wasMiddle = at(flat[0], .5f, .5f);
                if (!(band[1] > wasBand[1] + 15 && band[2] > wasBand[2] + 25))
                    throw std::runtime_error("Slow motion's ring is missing");
                for (int c = 0; c < 3; ++c)
                    if (std::abs(middle[c] - wasMiddle[c]) > 2)
                        throw std::runtime_error("Slow motion's ring changed the middle of the view");
            }
            // The comfort vignette nearly closed: the edges and corners of both views dark, their middles
            // as they were, nothing recoloured. Open, it changes nothing.
            grade.amount = 0;
            grade.ripple = -1;
            grade.vignette = .9f;
            overlay.renderViews(pairedViews, wall, true);
            overlay.renderViews(pairedViews, {}, true, true, {}, &grade);
            for (unsigned eye = 0; eye < 2; ++eye) {
                const auto image = overlay.readback(copied[eye].Get());
                const auto sum = [](const std::array<int, 3>& c) { return c[0] + c[1] + c[2]; };
                const auto corner = at(image, .02f, .03f), edge = at(image, .03f, .5f), top = at(image, .5f, .02f);
                const auto middle = at(image, .5f, .5f), was = at(flat[eye], .5f, .5f);
                if (sum(corner) > 12 || sum(edge) > 12 || sum(top) > 12)
                    throw std::runtime_error("The comfort vignette left the edge of the view light (eye " +
                                             std::to_string(eye) + ")");
                for (int c = 0; c < 3; ++c)
                    if (std::abs(middle[c] - was[c]) > 2)
                        throw std::runtime_error("The comfort vignette changed the middle of the view");
            }
            if (argc >= 2)
                saveBmp(std::filesystem::path(argv[1]) / "comfort-vignette.bmp", overlay.readback(copied[0].Get()),
                        width, height);
            grade.vignette = 0;
            overlay.renderViews(pairedViews, wall, true);
            overlay.renderViews(pairedViews, {}, true, true, {}, &grade);
            for (unsigned eye = 0; eye < 2; ++eye)
                if (overlay.readback(copied[eye].Get()) != flat[eye])
                    throw std::runtime_error("The comfort vignette open changed the image");
            std::cout << "PASS comfort vignette: the edge dark, the middle as it was, nothing when open.\n";
            // The game's fade: the whole of both views darker by half of it, and black at the end.
            for (const float cover : {.5f, 1.f}) {
                grade.cover = cover;
                overlay.renderViews(pairedViews, wall, true);
                overlay.renderViews(pairedViews, {}, true, true, {}, &grade);
                for (unsigned eye = 0; eye < 2; ++eye) {
                    const auto image = overlay.readback(copied[eye].Get());
                    for (const auto& [u, v] : {std::pair{.5f, .5f}, {.03f, .5f}, {.02f, .03f}, {.97f, .96f}}) {
                        const auto is = at(image, u, v), was = at(flat[eye], u, v);
                        for (int c = 0; c < 3; ++c)
                            if (cover == 1 ? is[c] > 1 : was[c] > 20 && !(is[c] < was[c] - 4 && is[c] > 2))
                                throw std::runtime_error("The game's fade is not even over the view");
                    }
                }
            }
            grade.cover = 0;
            std::cout << "PASS the game's fade: the whole view darker by as much, black at the end.\n";
            // Little health left: red at the edge, the middle as it was. Through lenses that see further out than
            // in, a direction is as red in one eye as in the other, and the dark lies over it.
            {
                const auto tangents = grade.tangents;
                const float out = .942f, in = .698f, up = .768f, down = .96f;
                grade.tangents = {{{-out, in, up, -down}, {-in, out, up, -down}}};
                grade.danger = 1;
                overlay.renderViews(pairedViews, wall, true);
                overlay.renderViews(pairedViews, {}, true, true, {}, &grade);
                const std::vector<unsigned char> images[2] = {overlay.readback(copied[0].Get()),
                                                              overlay.readback(copied[1].Get())};
                // The share of a view the red took, `x` and `y` tangents right and up of straight ahead: by its
                // green, of which the red has none.
                const auto reddened = [&](unsigned eye, float x, float y) {
                    const float left = eye ? in : out;
                    const float u = (x + left) / (in + out), v = (up - y) / (up + down);
                    const auto light = [](int c) { return std::pow(static_cast<float>(c) / 255, 2.2f); };
                    const auto is = at(images[eye], u, v), was = at(flat[eye], u, v);
                    if (was[1] < 40)
                        throw std::runtime_error("The wall is too dark to see the red on");
                    return 1 - light(is[1]) / light(was[1]);
                };
                for (unsigned eye = 0; eye < 2; ++eye) {
                    const float side = eye ? .9f : -.9f;
                    if (reddened(eye, side, 0) < .4f || reddened(eye, 0, -.9f) < .4f || reddened(eye, 0, .72f) < .4f)
                        throw std::runtime_error("Little health left shows no red at the edge");
                    if (std::abs(reddened(eye, 0, 0)) > .02f || std::abs(reddened(eye, .2f, .1f)) > .02f)
                        throw std::runtime_error("The red reaches the middle of the view");
                }
                for (const auto& [x, y] :
                     {std::pair{.66f, 0.f}, {-.66f, 0.f}, {.6f, .5f}, {-.6f, -.7f}, {0.f, -.85f}})
                    if (std::abs(reddened(0, x, y) - reddened(1, x, y)) > .04f || reddened(0, x, y) < .05f)
                        throw std::runtime_error("The two eyes have the red in different places (" +
                                                 std::to_string(reddened(0, x, y)) + ", " +
                                                 std::to_string(reddened(1, x, y)) + ")");
                if (argc >= 2)
                    saveBmp(std::filesystem::path(argv[1]) / "danger-rim.bmp", images[0], width, height);
                grade.cover = 1;
                overlay.renderViews(pairedViews, wall, true);
                overlay.renderViews(pairedViews, {}, true, true, {}, &grade);
                const auto dark = overlay.readback(copied[0].Get());
                if (const auto c = at(dark, .03f, .5f); c[0] > 1 || c[1] > 1 || c[2] > 1)
                    throw std::runtime_error("The red shines through the game's fade to black");
                grade.cover = grade.danger = 0;
                grade.tangents = tangents;
                std::cout << "PASS little health left: red at the edge, by direction in both eyes, under the dark.\n";
            }
            // The meter over the left wrist, 62% full, in slow motion, drawn over
            // the recoloured image as the headset draws it. Saved for inspection.
            SlowMotionView view;
            view.meter = 1;
            view.focus = .62f;
            view.blend = .8f;
            view.active = view.entering = true;
            const Pose camera{{-.032f, 19.7f, 19}, {}};
            const Vec3 centre = camera.position + Vec3{-.09f, -.16f, -.42f};
            const Pose hand{centre - Vec3{0, .045f, .065f}, {}};
            std::vector<Vertex> meter;
            appendSlowMotionMeter(meter, view, hand, camera.position, 2 * std::tan(.8f) / width, 0);
            grade.amount = .8f;
            grade.ripple = .25f;
            overlay.renderViews(pairedViews, wall, true);
            overlay.renderViews(pairedViews, {}, true, true, meter, &grade);
            const auto image = overlay.readback(copied[0].Get());
            if (argc >= 2)
                saveBmp(std::filesystem::path(argv[1]) / "slow-motion.bmp", image, width, height);
            const auto& vp = pairedViews[0].viewProjection;
            const float x = vp[0] * centre.x + vp[1] * centre.y + vp[2] * centre.z + vp[3],
                        y = vp[4] * centre.x + vp[5] * centre.y + vp[6] * centre.z + vp[7],
                        w = vp[12] * centre.x + vp[13] * centre.y + vp[14] * centre.z + vp[15];
            const int cx = static_cast<int>((x / w * .5f + .5f) * width),
                      cy = static_cast<int>((.5f - y / w * .5f) * height);
            const int reach = 80 * static_cast<int>(width) / 1536 + 10;
            size_t cyan{}, glass{};
            for (int py = std::max(cy - reach, 0); py < std::min(cy + reach, static_cast<int>(height)); ++py)
                for (int px = std::max(cx - reach, 0); px < std::min(cx + reach, static_cast<int>(width)); ++px) {
                    const auto* p = image.data() + (static_cast<size_t>(py) * width + px) * 4;
                    cyan += p[2] > 215 && p[1] > 190 && p[0] + 30 < p[2];
                    glass += p[0] > 200 && p[1] > 215 && p[2] > 225;
                }
            if (cyan < 40 || glass < 10)
                throw std::runtime_error("Slow motion's meter is missing its ring or hourglass (" +
                                         std::to_string(cyan) + " cyan, " + std::to_string(glass) +
                                         " glass pixels)");
            std::cout << "PASS slow motion: both eyes drained, cooled and darker at the rim, the ring, and the "
                         "focus meter (" << cyan << " cyan pixels).\n";
        }
        {
            // The game screen: the game's presented frame drawn into an eye
            // image. Display-encoded back buffers keep their stored values in
            // the sRGB (VDXR typeless) target; light values are encoded.
            const auto scene = multiply(projection(-.8f, .8f, -.65f, .65f), viewMatrix({{0, 19.7f, 19}, {}}));
            auto make = [&](DXGI_FORMAT format) {
                auto d = td;
                d.Format = format;
                ComPtr<ID3D12Resource> texture;
                require(renderer.device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                                                                   D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                                                   IID_PPV_ARGS(&texture)));
                return texture;
            };
            auto drawn = [&](DXGI_FORMAT format, DXGI_FORMAT view) {
                auto texture = make(format);
                renderer.render(texture.Get(), view, width, height, scene, vertices);
                return texture;
            };
            auto toShaderResource = [&](ID3D12Resource* texture) {
                require(allocator->Reset());
                require(list->Reset(allocator.Get(), nullptr));
                D3D12_RESOURCE_BARRIER b{};
                b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                b.Transition = {texture, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, D3D12_RESOURCE_STATE_RENDER_TARGET,
                                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE};
                list->ResourceBarrier(1, &b);
                require(list->Close());
                ID3D12CommandList* lists[] = {list.Get()};
                renderer.queue()->ExecuteCommandLists(1, lists);
                renderer.waitIdle();
            };
            auto worst = [](const std::vector<unsigned char>& a, const std::vector<unsigned char>& b) {
                int largest = a.size() == b.size() ? 0 : 255;
                for (size_t i = 0; largest < 255 && i < a.size(); ++i)
                    if (i % 4 != 3)
                        largest = std::max(largest, std::abs(int(a[i]) - int(b[i])));
                return largest;
            };
            const auto encoded8 = drawn(DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM);
            const auto encoded10 = drawn(DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM);
            const auto light = drawn(DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT);
            const auto stored = renderer.readback(encoded8.Get());
            const auto srgbScene = drawn(DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB);
            const auto encodedLight = renderer.readback(srgbScene.Get());
            const auto eye = make(DXGI_FORMAT_R8G8B8A8_TYPELESS);
            const D3D12Renderer::ViewTarget target{eye.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, {}};
            int errors[3]{};
            for (int source = 0; source < 3; ++source) {
                const auto& texture = source == 0 ? encoded8 : source == 1 ? encoded10 : light;
                toShaderResource(texture.Get());
                renderer.blit(texture.Get(),
                              source == 0   ? DXGI_FORMAT_R8G8B8A8_UNORM
                              : source == 1 ? DXGI_FORMAT_R10G10B10A2_UNORM
                                            : DXGI_FORMAT_R16G16B16A16_FLOAT,
                              source == 2, target);
                errors[source] = worst(renderer.readback(eye.Get()), source == 2 ? encodedLight : stored);
            }
            if (errors[0] > 1 || errors[1] > 1 || errors[2] > 1)
                throw std::runtime_error("Game screen changed the presented frame's values (" +
                                         std::to_string(errors[0]) + ", " + std::to_string(errors[1]) + ", " +
                                         std::to_string(errors[2]) + " levels)");
            std::cout << "PASS game screen blit into the sRGB eye image: 8-bit, 10-bit and float frames within "
                      << std::max({errors[0], errors[1], errors[2]}) << " level.\n";
        }
        {
            // The phone's screen as a picture (D3D12Renderer::Picture) on a quad ahead: each quarter where the
            // picture has it and of its very colour, the overlay's own nearer geometry over it, nothing of it off the
            // quad, another picture with another serial only, and from afar its finest detail as one even tone.
            auto d = td;
            d.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
            ComPtr<ID3D12Resource> eye;
            require(renderer.device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                                                               D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                                               IID_PPV_ARGS(&eye)));
            constexpr unsigned across = 128, down = 256;
            // Its quarters' colours, as alpha, blue, green and red.
            constexpr uint32_t topLeft = 0xff1420e6, topRight = 0xff28c81e, lowLeft = 0xfff03c0a, lowRight = 0xfffafafa;
            std::vector<uint32_t> quarters(across * down), fine(across * down);
            for (unsigned y = 0; y < down; ++y)
                for (unsigned x = 0; x < across; ++x) {
                    const bool right = x >= across / 2;
                    quarters[y * across + x] = y < down / 2 ? (right ? topRight : topLeft)
                                                            : (right ? lowRight : lowLeft);
                    fine[y * across + x] = (x + y) % 2 ? 0xffffffff : 0xff000000;
                }
            constexpr float qx = .1f, qy = .2f, tangent = .3f;
            std::vector<Vertex> nearer;
            addBox(nearer, {-.2f, .14f, -.9f}, {.2f, .3f, -.85f}, {.4f, .4f, .4f});
            const float half = std::atan(tangent);
            const auto vp = multiply(projection(-half, half, -half, half), viewMatrix({{0, 0, 0}, {}}));
            const D3D12Renderer::ViewTarget view{eye.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height, vp};
            const auto draw = [&](const std::vector<uint32_t>& pixels, uint64_t serial, float off, float round = 0) {
                const D3D12Renderer::Picture shown{
                    pixels, across, down, serial,
                    {Vec3{-qx, -qy, -off}, Vec3{qx, -qy, -off}, Vec3{qx, qy, -off}, Vec3{-qx, qy, -off}}, round};
                for (int frame = 0; frame < 3; ++frame)
                    overlay.renderViews(std::span(&view, 1), nearer, false, true, {}, nullptr, &shown);
                return overlay.readback(eye.Get());
            };
            // A point's pixel, from the camera at the origin looking down -z, and how far off a colour it is.
            const auto at = [&](const std::vector<unsigned char>& image, float x, float y, float z) {
                const auto px = static_cast<size_t>((x / -z / tangent * .5f + .5f) * static_cast<float>(width));
                const auto py = static_cast<size_t>((.5f - y / -z / tangent * .5f) * static_cast<float>(height));
                return &image[(py * width + px) * 4];
            };
            const auto off = [](const unsigned char* c, uint32_t colour) {
                int most{};
                for (int i = 0; i < 3; ++i)
                    most = std::max(most, std::abs(int(c[i]) - int(colour >> 8 * i & 255)));
                return most;
            };
            const auto image = draw(quarters, 1, 1);
            if (off(at(image, -.05f, .05f, -1), topLeft) > 2 || off(at(image, .05f, .05f, -1), topRight) > 2 ||
                off(at(image, -.05f, -.1f, -1), lowLeft) > 2 || off(at(image, .05f, -.1f, -1), lowRight) > 2)
                throw std::runtime_error("Picture's quarters are not where, or not of the colours, they are in it");
            const unsigned char* covered = at(image, .05f, .17f, -1);
            if (covered[0] < 110 || covered[0] > 210 || std::abs(int(covered[0]) - int(covered[1])) > 8)
                throw std::runtime_error("Overlay geometry nearer than the picture did not cover it");
            if (const auto* beside = at(image, .15f, -.1f, -1); beside[0] > 60 || beside[1] > 60)
                throw std::runtime_error("Picture drawn off its quad");
            if (off(at(draw(fine, 1, 1), -.05f, .05f, -1), topLeft) > 2)
                throw std::runtime_error("A picture with the last one's serial was taken for another");
            // Its corners rounded by a fifth of its width: what is behind it shows there, not at its sides, and the
            // pixels along the round are some of both.
            if (off(at(image, -qx + .004f, -qy + .004f, -1), lowLeft) > 2)
                throw std::runtime_error("A square picture's corner is not drawn");
            const auto rounded = draw(quarters, 1, 1, .2f);
            const unsigned char* ground = at(rounded, .15f, -.1f, -1);
            const uint32_t behind = uint32_t(ground[2]) << 16 | uint32_t(ground[1]) << 8 | ground[0];
            if (off(at(rounded, -qx + .004f, -qy + .004f, -1), behind) > 2 ||
                off(at(rounded, qx - .004f, -qy + .004f, -1), behind) > 2)
                throw std::runtime_error("The corner of a rounded picture covers what is behind it");
            if (off(at(rounded, -qx + .004f, -.1f, -1), lowLeft) > 2 ||
                off(at(rounded, qx - .004f, -.1f, -1), lowRight) > 2 ||
                off(at(rounded, -.05f, -qy + .004f, -1), lowLeft) > 2 || off(at(rounded, -.05f, .05f, -1), topLeft) > 2)
                throw std::runtime_error("A rounded picture is cut at more than its corners");
            unsigned both = 0;
            for (int step = 0; step < 90; ++step) {
                // Across the round, there: a point of neither the one colour nor the other.
                const float turn = static_cast<float>(step) * 3.14159265f / 180;
                for (int out = -8; out <= 8; ++out) {
                    const float r = .04f + .0003f * static_cast<float>(out);
                    const auto* c = at(rounded, -qx + .04f - r * std::cos(turn), -qy + .04f - r * std::sin(turn), -1);
                    if (c[2] > ground[2] + 20 && c[2] < 220) {
                        ++both;
                        break;
                    }
                }
            }
            if (both < 45)
                throw std::runtime_error("The round of a picture's corner is jagged (" + std::to_string(both) +
                                         " of 90 degrees of it smooth)");
            const auto afar = draw(fine, 2, 8);
            int darkest = 255, brightest = 0;
            for (int i = -8; i <= 8; ++i)
                for (int j = -8; j <= 8; ++j) {
                    const auto* c = at(afar, qx * .09f * static_cast<float>(i), qy * .09f * static_cast<float>(j), -8);
                    darkest = std::min(darkest, int(c[1]));
                    brightest = std::max(brightest, int(c[1]));
                }
            // Half the light of white is 188 as a display has it.
            if (darkest < 176 || brightest > 200)
                throw std::runtime_error("The picture's fine detail flickers from afar (" + std::to_string(darkest) +
                                         " to " + std::to_string(brightest) + ")");
            std::cout << "PASS phone screen picture: its colours and quarters on a quad, under nearer geometry, by its "
                         "serial, its corners round (" << both << " of 90 degrees smooth), and its finest detail even "
                         "from afar (" << darkest << " to " << brightest << ").\n";
        }
        {
            // The phone far out in the city, where the game has it: its body
            // (appendPhone) with a screen of one green on its glass, 35 cm before
            // an eye at (1158, 9, -360) that looks off the world's axes (so all
            // three of its coordinates reach the depth), the phone turned 25
            // degrees. In the world's own coordinates single floats round the
            // screen and the glass under it each their own way, and the glass
            // shows through; about the eye, as game_xr.cpp draws the overlay, it
            // never does.
            auto d = td;
            d.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
            ComPtr<ID3D12Resource> eye;
            require(renderer.device()->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &d,
                                                               D3D12_RESOURCE_STATE_RENDER_TARGET, nullptr,
                                                               IID_PPV_ARGS(&eye)));
            const Vec3 city{1158.37f, 9.21f, -360.53f}, ahead{.02f, -.03f, -.35f};
            constexpr float tangent = .3f, turn = .44f;
            const float half = std::atan(tangent);
            const Quat look = Quat::yaw(.65f) * Quat::around({1, 0, 0}, -.35f);
            const Vec3 across = look.rotate({std::cos(turn), 0, -std::sin(turn)}), upward = look.rotate({0, 1, 0}),
                       facing = look.rotate({std::sin(turn), 0, std::cos(turn)});
            const std::vector<uint32_t> screen(64 * 128, 0xff3fdb27); // alpha, blue, green, red
            // How many points of the screen's inner nine tenths show anything but
            // its green, the phone and the eye drawn about `origin`.
            const auto glassShown = [&](Vec3 origin, unsigned& points) {
                PhoneView phone;
                phone.open = true;
                phone.age = 1;
                phone.frame = {city - origin + look.rotate(ahead), across, upward, facing};
                std::vector<Vertex> body;
                appendPhone(body, phone, city - origin);
                const D3D12Renderer::Picture shown{screen, 64, 128, 3, phoneScreenCorners(phone), phoneScreenRounding};
                const auto vp = multiply(projection(-half, half, -half, half), viewMatrix({city - origin, look}));
                const D3D12Renderer::ViewTarget seen{eye.Get(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, width, height,
                                                     vp};
                overlay.renderViews(std::span(&seen, 1), body, false, true, {}, nullptr, &shown);
                const auto image = overlay.readback(eye.Get());
                unsigned shows = 0;
                points = 0;
                // Its corners: lower left, lower right, upper right, upper left.
                const auto corners = phoneScreenCorners(phone);
                for (int i = -45; i <= 45; ++i)
                    for (int j = -45; j <= 45; ++j) {
                        // The point on the screen, from the eye, in the eye's axes.
                        const Vec3 p = look.conjugate().rotate(
                            (corners[0] + corners[2]) * .5f + (corners[1] - corners[0]) * (.01f * i) +
                            (corners[2] - corners[1]) * (.01f * j) - (city - origin));
                        const float fx = (p.x / -p.z / tangent * .5f + .5f) * static_cast<float>(width),
                                    fy = (.5f - p.y / -p.z / tangent * .5f) * static_cast<float>(height);
                        if (!(fx >= 0 && fy >= 0 && fx < static_cast<float>(width) &&
                              fy < static_cast<float>(height)))
                            continue;
                        const unsigned char* c =
                            &image[(static_cast<size_t>(fy) * width + static_cast<size_t>(fx)) * 4];
                        ++points;
                        shows += c[1] < 150 || c[0] > 80;
                    }
                return shows;
            };
            unsigned inWorld{}, aboutEye{};
            const unsigned worldShows = glassShown({}, inWorld);
            const unsigned eyeShows = glassShown(city, aboutEye);
            if (aboutEye < 4000)
                throw std::runtime_error("Phone far out: its screen was not in view");
            if (eyeShows)
                throw std::runtime_error("Phone far out, drawn about the eye: its glass showed through its "
                                         "screen at " +
                                         std::to_string(eyeShows) + " of " + std::to_string(aboutEye) + " points");
            std::cout << "PASS phone 1158 m out, drawn about the eye: its screen over its glass at all "
                      << aboutEye << " points (in the world's coordinates the glass showed at " << worldShows
                      << " of " << inWorld << ").\n";
        }
        if (argc >= 2) {
            std::filesystem::path folder = argv[1];
            std::filesystem::create_directories(folder);
            for (int eye = 0; eye < 2; ++eye)
                saveBmp(folder / (eye ? "right-eye.bmp" : "left-eye.bmp"), pixels[eye], width, height);
        }
        costume(renderer, argc >= 2 ? argv[1] : nullptr);
        phoneInScene(renderer, argc >= 2 ? argv[1] : nullptr);
        windowPicture(renderer, argc >= 2 ? argv[1] : nullptr);
        std::cout << "PASS real D3D12 stereo render: " << changed << " pixels differ; near-object disparity "
                  << disparity << " px at 64 mm IPD.\n";
        std::cout
            << "PASS RGBA8 copies to sRGB and VDXR typeless targets: exact pixels, sources preserved.\n";
        std::cout
            << "PASS tracked hand overlay on shared device/queue: native scene and sources preserved.\n";
        std::cout << "PASS asynchronous paired overlay reuse at " << width << 'x' << height << ".\n";
        std::cout << "PASS six staged stereo generations with repeated presentation: exact pixels.\n";
        if (diagnostics) {
            for (UINT64 i = 0; i < diagnostics->GetNumStoredMessagesAllowedByRetrievalFilter(); ++i) {
                SIZE_T size{};
                require(diagnostics->GetMessage(i, nullptr, &size));
                std::vector<unsigned char> buffer(size);
                auto* message = reinterpret_cast<D3D12_MESSAGE*>(buffer.data());
                require(diagnostics->GetMessage(i, message, &size));
                if (message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR)
                    throw std::runtime_error(message->pDescription);
            }
            std::cout << "PASS D3D12 debug layer: no errors.\n";
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
