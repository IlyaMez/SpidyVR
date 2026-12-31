#pragma once
#include "phone.hpp"
#include <cstdint>
#include <memory>
#include <vector>

// The phone's screen (phone_screen.hpp) kept painted: on a thread of its own, whenever it is to show something else.
// Whoever draws the phone takes the newest picture: the game's world (native_phone.hpp), or the drawing over the eyes
// (D3D12Renderer::Picture). Its letters are the launcher's fonts, in the module (apps/phone_fonts.rc), and for the
// languages those have not, Windows' own.
namespace spidy {
struct PhonePicture {
    std::vector<uint32_t> pixels; // PhonePainter's width by height; black beyond the screen's round corners
    uint64_t serial{};            // another for every picture, from 1
    uint32_t micros{};            // what painting it took
};
class PhonePainting {
  public:
    PhonePainting();
    ~PhonePainting();
    PhonePainting(const PhonePainting&) = delete;
    PhonePainting& operator=(const PhonePainting&) = delete;
    // What the screen is to show. Returns at once.
    void show(const PhoneView& view);
    // The newest picture, null before there is one.
    std::shared_ptr<const PhonePicture> newest() const;

  private:
    struct Painter;
    std::unique_ptr<Painter> painter_;
};
} // namespace spidy
