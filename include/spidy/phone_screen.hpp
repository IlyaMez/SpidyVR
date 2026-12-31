#pragma once
#include "phone.hpp"
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

// The phone's screen (phone.hpp), painted as a phone's is: real type, icons, a wallpaper of the city at dusk, a
// clock. By the processor, into plain pixels, with nothing of Windows' in it, so it looks the same in the game
// (native_phone.hpp), over it (game_xr.cpp's overlay), in the preview and on Proton. A picture takes some
// milliseconds and shows only what changes when a button is pressed or a second passes: whoever draws the phone
// has it painted off its own thread, and only when same() says the last one no longer does.
namespace spidy {
class PhonePainter {
  public:
    static constexpr int width = 900, height = 1920;
    using Bytes = std::span<const unsigned char>;
    // TrueType files, the caller's to keep: Barlow's Medium and SemiBold, Barlow Condensed's Bold and its Black
    // Italic (the launcher's own fonts), and any others for the letters those have not, first come first asked.
    struct Fonts {
        Bytes text, strong, label, big;
        std::vector<Bytes> others;
    };
    explicit PhonePainter(Fonts fonts);
    ~PhonePainter();
    PhonePainter(const PhonePainter&) = delete;
    PhonePainter& operator=(const PhonePainter&) = delete;
    // Whether the fonts are ones it can read.
    bool ready() const;
    // The screen as `view` has it: display-encoded (sRGB) red, green, blue and 255, a row after another from the
    // top left. Its corners are square: the glass rounds them (phone_model::screenCorner).
    const std::vector<uint32_t>& paint(const PhoneView& view);
    // Whether two views show the same picture.
    static bool same(const PhoneView& a, const PhoneView& b);

  private:
    struct Tools;
    std::unique_ptr<Tools> tools_;
};
} // namespace spidy
