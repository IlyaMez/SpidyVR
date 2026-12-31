#pragma once
#include "math.hpp"
#include <cstdint>
#include <vector>

// The phone itself (phone.hpp) as a model: a body of real materials for the game's own light to fall on
// (native_phone.hpp), and where its lit picture lies. In its own frame, metres: x to the right and y up as its
// screen is read, z out of the screen, the middle of the body at the origin. Black glass on its face, a graphite
// frame with its buttons and port round it, and Spidy's red case on its back: a web in it, a black spider, the
// camera in its corner.
namespace spidy::phone_model {
constexpr float halfWidth = .0395f, halfHeight = .0816f, halfDepth = .0043f;
// The picture, on the glass: half its size, and its corners' radius.
constexpr float screenHalfWidth = .0372f, screenHalfHeight = .07936f, screenCorner = .0108f;
struct Material {
    // Linear: the light it scatters, and what it mirrors of the light head on. gloss: 0 rough to 1 a mirror.
    Vec3 diffuse{}, mirror{.04f, .04f, .04f};
    float gloss = .5f;
};
struct Point {
    Vec3 at{}, normal{0, 0, 1};
    Material material{};
};
struct Mesh {
    std::vector<Point> points;
    std::vector<uint32_t> corners; // triangles, anticlockwise from outside
};
// The body, made once.
const Mesh& mesh();
// A spider, one unit tall about the origin, as flat convex pieces (three corners or more each, anticlockwise):
// the mark on the case and in the screen's pictures.
const std::vector<std::vector<Vec3>>& spider();
} // namespace spidy::phone_model
