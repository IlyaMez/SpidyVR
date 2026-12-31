#pragma once
#include "body_ik.hpp"
#include "seated.hpp"
#include "ui_style.hpp"
#include "vertex.hpp"
#include <array>
#include <cstdint>
#include <vector>

// The T-pose calibration. The player stands tall, looks ahead, holds both
// arms straight out to the sides and both triggers for a moment; Spidy
// measures how high their eyes are and how long their arms are, and the body
// takes Spider-Man's size from the one and his arms' length from the other
// (native_body). Engine independent: tracking-space samples in, measurements
// and what the headset shows out.
namespace spidy::body_calibration {
// Where the avatar's shoulders are at its own size, from its rest pose: the
// point between its eyes above its feet, each shoulder joint (the upper
// arm's) from that point along the body's forward, up and left, and each arm
// from the shoulder joint to the wrist joint, metres; 0 the left. The
// defaults are Spider-Man's (the game's rig, every suit tried, October 6).
struct Proportions {
    float eyeHeight = 1.6969f;
    std::array<Vec3, 2> shoulders{Vec3{-.1107f, -.2662f, .1704f}, Vec3{-.1107f, -.2662f, -.1704f}};
    std::array<float, 2> arms{.5586f, .5586f};
};
// A prepared rig's (body::prepare); the defaults while it is not ready.
Proportions proportions(const body::Rig&);

// A calibrated body's size is trusted over a wider range than the headset's
// running height (native_body: 0.85-1.2), and its arms within this.
constexpr float minBodyScale = .7f, maxBodyScale = 1.3f, minArmScale = .8f, maxArmScale = 1.25f;
// The body's scale for a player whose eyes are `eyeHeight` above the floor.
float bodyScale(float eyeHeight, const Proportions& = {});
// How much longer the avatar's arms get at body scale `body`, for a player
// whose arm (from the avatar's shoulder at their size to the wrist) is
// `armLength` metres; 1 for 0 (not calibrated).
float armScale(float armLength, float body, const Proportions& = {});

// What a session takes as a calibration, millimetres (XrConfig,
// run_game_vr.py, the launcher); a measurement is kept within them.
constexpr unsigned minEyeHeightMm = 1000, maxEyeHeightMm = 2500, minArmLengthMm = 250, maxArmLengthMm = 1200;
// The height, metres, of a player whose eyes stand `eyeHeight` above the
// floor (HEIGHT's share, seated.hpp): what the panel and the launcher show,
// since the eye height read as a wrong height (the user, October 27: "im
// around 1,88 m and it shows 1.7 something").
inline float height(float eyeHeight) {
    return eyeHeight / seated::eyeShare;
}

// What a calibration found.
struct Measurements {
    float eyeHeight{}; // metres above the floor, standing tall
    // Metres from the avatar's shoulder joint, at the player's size, to the
    // wrist: the arm the avatar needs to reach the player's controllers
    // (the longer of the two).
    float armLength{};
    std::array<float, 2> reach{}; // each arm's, 0 the left
};
// The headset and the controllers in the tracking space (OpenXR axes: +y up
// from the floor, -z ahead), one frame.
struct Sample {
    bool headTracked{};
    Pose head{}; // the point between the eyes
    std::array<bool, 2> handTracked{};
    std::array<Pose, 2> grips{}; // the controllers' grip poses, 0 the left
    std::array<float, 2> triggers{};
    float seconds{}; // since the previous sample
};
enum class Phase : std::uint8_t {
    idle,    // nothing shows
    waiting, // the instructions show; the pose does not count (yet)
    holding, // the pose counts: the hold is filling
    done,    // measured: the result shows
};
// Why the pose does not count, the first that applies (none: it counts).
enum class Hint : std::uint8_t {
    none,
    tracking,  // the headset or a controller is not tracked
    standUp,   // the eyes are lower than a standing player's
    armsOut,   // an arm is not out to its side
    straight,  // an arm is bent, or the two reach differently far
    lookAhead, // the head is turned away from the arms' line or tilted
    triggers,  // a trigger is not held
    still,     // the head or a hand moved
    // The eyes give a height (height()) outside HEIGHT's range: the headset's
    // floor is off, and the measurement would keep it (players on the
    // Discord, October 19 and 21: "2.50 meters tall", "I am 170cm but the
    // calibration measures me for 105cm"). Checked right after standUp, and
    // again once the arms are out and straight: controllers too far apart
    // for the eyes (widestSpan) put the floor too high within that range.
    // Last here so the reports' numbers for the others stay.
    floor,
};
struct Config {
    float holdSeconds = 1.5f;
    // A lapse this short pauses the hold; a longer one starts it over.
    float graceSeconds = .25f;
    // A trigger counts past `trigger`, then while past `triggerHeld`.
    float trigger = .6f, triggerHeld = .35f;
    // Eyes below this are a seated (or kneeling) player's, metres.
    float lowestEyes = 1;
    // A standing player's height within these, metres (HEIGHT's range).
    float shortest = seated::minHeightCm / 100.f, tallest = seated::maxHeightCm / 100.f;
    // An arm points from the avatar's shoulder at least this cosine near its
    // side (41 degrees), and reaches at least `bent` of the avatar's arm at
    // the player's size; the two reach within `mismatch` of the longer.
    float sideways = .75f, bent = .72f, mismatch = .12f;
    // The controllers, arms straight out, at most this many times the eyes'
    // height apart: the floor does not move the span, and arms reach no
    // further than straight. The user, 1.88 m tall, holds them 1.65 m apart:
    // 0.94 of eyes 1.76 m up, and 1.24 of the 1.33 m a Quest Pro gave after
    // its floor rose 0.42 m (October 26 and 27, "1.43 or something").
    float widestSpan = 1.15f;
    // The head within these of level and of square to the arms' line, radians.
    float headPitch = .45f, headYaw = .6f;
    // Moving faster is not holding still, m/s.
    float handSpeed = .35f, headSpeed = .3f;
};
// Where the avatar's wrist goes for a controller's grip pose (side 0 the
// left), as body::solve places it.
Vec3 wrist(Pose grip, int side, const body::Config& = {});

class Calibration {
  public:
    // Shows the instructions and waits for the pose.
    void start();
    // Hides them; a result stays.
    void stop();
    // One frame. True on the frame the pose has been held long enough:
    // result() then holds the player's measurements, and the phase stays done
    // until stop() or start().
    bool update(const Sample&, const Proportions& = {}, const body::Config& = {}, const Config& = {});
    Phase phase() const {
        return phase_;
    }
    Hint hint() const {
        return hint_;
    }
    // How far the hold is, 0 to 1.
    float progress() const {
        return progress_;
    }
    // Whether each arm (0 the left) is out to its side and straight.
    std::array<bool, 2> armsReady() const {
        return ready_;
    }
    const Measurements& result() const {
        return result_;
    }

  private:
    void restart();
    Phase phase_{};
    Hint hint_ = Hint::tracking;
    float held_{}, lapse_{}, progress_{};
    std::array<bool, 2> ready_{};
    bool triggersHeld_{};
    // Sums over the hold so far, for the result's means.
    int frames_{};
    double eyeSum_{};
    std::array<double, 2> reachSum_{};
    // The previous sample's head and wrists, for the stillness check.
    bool previous_{};
    Vec3 lastHead_{};
    std::array<Vec3, 2> lastWrists_{};
    Measurements result_{};
};

// Where Spider-Man stands, for when the instructions come up by themselves
// and when they go again: they have the grips, the triggers, A and B, so they
// wait until VR has shown him standing still for a moment, out of a fight and
// off any web, and leave the controllers to the game once it has taken him on
// (a checkpoint again, a push off an edge, a fight). Until December 30 they
// came 1.5 s into play wherever he was: in a new game that is the first
// swing, falling to the street, and they took the grips and hid the line
// that asks for a web.
class Standstill {
  public:
    static constexpr uint64_t stillMs = 1500;
    // As far as standing still reaches, and the place it was, metres.
    static constexpr float still = .15f, place = 1.f;
    // Once per headset frame. `play`: VR shows play. `busy`: on a web, or in a
    // fight just now. `feet`: Spider-Man's.
    void update(bool play, bool busy, Vec3 feet, uint64_t nowMs) {
        if (!seen_ || !play || busy || !(length(feet - stoodAt_) <= still)) {
            seen_ = true;
            stoodAt_ = feet;
            sinceMs_ = nowMs;
        }
        busy_ = busy;
        feet_ = feet;
        nowMs_ = nowMs;
    }
    bool ready() const {
        return seen_ && nowMs_ - sinceMs_ >= stillMs;
    }
    // The instructions come up here.
    void begin() {
        beganAt_ = feet_;
    }
    // He has left where they came up.
    bool left() const {
        return busy_ || !(length(feet_ - beganAt_) <= place);
    }

  private:
    Vec3 stoodAt_{}, beganAt_{}, feet_{};
    uint64_t sinceMs_{}, nowMs_{};
    bool seen_{}, busy_{};
};

// The panel's place for a head at the start, tracking space: ahead of it,
// a little below the eyes, facing it (+z toward the player, +x to their right).
Pose panelPose(Pose head);
// What the headset shows of a calibration, in world space.
struct View {
    Phase phase{};
    Hint hint{};
    float progress{};
    std::array<bool, 2> ready{};
    Measurements result{};
    Pose panel{};
    std::array<bool, 2> handTracked{};
    std::array<Pose, 2> grips{};
};
// The panel (instructions, what to change, the hold's bar; the result once
// measured) and a ring at each tracked controller that turns green while its
// arm is in place and fills with the hold. `viewer`: between the eyes.
// UiStyle::tech draws it as one of the game's menu panels (tech_marks.hpp),
// translucent: then draw it with what has no depth, after the rest.
void appendView(std::vector<Vertex>& out, const View&, Vec3 viewer, UiStyle style = UiStyle::comic);
// The panel's size, metres.
inline constexpr float panelWidth = 1.2f, panelHeight = .6f;
// The panel's line for a hint while the pose is not held.
const char* hintText(Hint);
} // namespace spidy::body_calibration
