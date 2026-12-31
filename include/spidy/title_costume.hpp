#pragma once
// What the Spider-Man of the game's main menu wears (native_costume.hpp): a VR headset, always, and a Santa hat
// over Christmas (season.hpp). Pure geometry: the pieces as meshes about his head, how much light reaches each
// spot of them and of his mask beside them, and the hat's tip, which hangs from its fold and swings as he turns
// his head. costume_renderer.hpp draws them; spidy_costume_preview (apps/costume_preview.cpp) does so over a
// picture of the menu, without the game.
//
// Head space, metres: his head joint at the origin, x to his left, y up out of his crown, z the way he faces.
#include "math.hpp"
#include <cstdint>
#include <optional>
#include <vector>

namespace spidy::title_costume {

struct Head {
    Vec3 at{}, left{1, 0, 0}, up{0, 1, 0}, forward{0, 0, 1}; // world space
    Vec3 out(Vec3 p) const { // a direction of head space in the world's
        return left * p.x + up * p.y + forward * p.z;
    }
    Vec3 in(Vec3 p) const { // and the other way
        return {dot(p, left), dot(p, up), dot(p, forward)};
    }
};
// His head from its joint in the model's space and the actor's own transform, both as the game keeps them: four
// rows of four, the axes and then the place. Nothing for what is no head to dress: numbers that are none, or
// axes that are not of length 1 (a head the game or Spidy has shrunk away).
std::optional<Head> headOf(const float joint[16], const float world[16]);

// His mask, as two balls: measured on his outline in eight pictures of the menu, within 2 pixels at 1080 lines
// (December 30). They hide what is behind his head and take the shadows of what he wears.
struct Ball {
    Vec3 middle, radii;
};
constexpr Ball skull[2] = {{{0, .0759f, .0159f}, {.0855f, .0863f, .0857f}},
                           {{0, .0166f, .0293f}, {.0723f, .1105f, .0896f}}};

// What a piece is made of, as costume_renderer's shader paints it.
enum class Part : uint32_t { mask, shell, foam, arm, strap, cloth, fur };
struct Point {
    Vec3 at{}, normal{0, 1, 0};
    Vec3 grain{};  // the place on the material itself, metres: the fur's hairs and the cloth's weave stay on it
    float open = 1; // how much of the light round it reaches it, 0 to 1
    Part part = Part::mask;
};
struct Mesh {
    std::vector<Point> points;
    std::vector<uint32_t> corners; // triangles
};
// The headset with its strap, and his mask with the shadows on it; `hat`: under the hat, or bareheaded.
Mesh headset(bool hat);
Mesh mask(bool hat);
// The hat: the white fur of its brim, and for a place of its tip, head space, the red cloth with the bobble. Those
// keep their points' order and number, so a frame's hat goes into the last one's memory.
Mesh brim();
struct Hat {
    Mesh cloth, bobble;
};
constexpr float bobble = .0255f; // its radius
void hat(Vec3 tip, Hat& out);
// All of it, wherever the tip swings, and the fur's hairs with it lie within `reach` of `about`.
constexpr Vec3 about{.045f, .085f, .045f};
constexpr float reach = .235f;

// The hat's tip: hangs from the fold of the cloth, held out a little by its stiffness, in the light wind up
// there, and is late when he turns his head.
class Tip {
  public:
    // Once per frame, `seconds` on any steady clock; its place in head space. A gap of more than half a second
    // or another head (a jump) starts it at rest.
    Vec3 update(const Head& head, double seconds);
    void reset() {
        set_ = false;
    }

  private:
    Vec3 at_{}, speed_{}, anchor_{}; // world space
    double last_{};
    bool set_{};
};

} // namespace spidy::title_costume
