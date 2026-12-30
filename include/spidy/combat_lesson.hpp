#pragma once
#include "math.hpp"
#include "native_hud.hpp"
#include "ui_style.hpp"
#include "vertex.hpp"
#include "web_strike.hpp"
#include <array>
#include <cstdint>
#include <vector>

// The combat lesson (COMBAT LESSON, vr_settings.hpp): in a new player's first
// fight a small panel under the view asks for one thing at a time - punch an
// enemy from across the room, pull one in with a web, dodge a blow, counter
// one - and moves on once he has done it. A try that comes to nothing says
// why (web_strike.hpp's Refusal) and the step stays; the fight over, it waits
// for the next. Done, skipped or shown for long enough, it is over for good.
// It changes no rule of the fight and takes no button the fight uses. Engine
// independent: what happened in the fight in, what the headset shows out.
namespace spidy::combat_lesson {
enum class Step : std::uint8_t { strike, yank, dodge, counter, done };
inline constexpr int steps = 4;
// What a try that came to nothing lacked.
enum class Hint : std::uint8_t {
    none,
    faster,  // the fist too slow
    aim,     // thrown past the marked enemy
    look,    // nobody marked
    other,   // at another enemy than the marked one
    range,   // too far off (or right in front)
    blocked, // something fixed in between
    webHand, // the hand was shooting a web
    guard,   // his guard stopped the blow
    sharper, // a web that held an enemy let go of him unpulled
    late,    // hit in spite of the dodge
    count,
};
// The fight so far: counts that only go up (one that falls has started over).
struct Counts {
    std::uint64_t strikes{};  // web strikes a fist opened
    std::uint64_t yanks{};    // enemies pulled off their feet by a web
    std::uint64_t letGo{};    // webs that let go of an enemy without a pull
    std::uint64_t dodges{};   // dodges while an attack was warned of
    std::uint64_t counters{}; // warned attacks broken by a punch
    std::uint64_t hits{};     // blows the player took
    std::uint64_t refused{};  // swings that opened no strike
    std::uint64_t blocked{};  // blows a guard stopped
};
struct Sample {
    float seconds{};
    // VR shows play and the player has his hands: no menu, no calibration.
    bool playing{};
    // Enemies fight within a web strike's reach.
    bool fight{};
    // The skip (the right stick's click, alone) is held.
    bool skip{};
    Counts counts{};
    Refusal refusal{}; // the latest swing's that opened nothing
};
struct Config {
    // The panel comes up this long after a fight began and stays this long
    // after its enemies are gone.
    float appear = .6f, linger = 2.5f;
    float praise = 1.4f;     // a step done stays up, ticked
    float hint = 4;          // a hint stays
    float dodgeSafe = .9f;   // a dodge counts once no blow landed for this long
    float skipSeconds = 1;   // the skip is held for this long
    float farewell = 9;      // the last panel stays
    float longest = 240;     // shown for this long in all, it is over
};
// What the headset shows, in world space.
struct View {
    bool shown{};
    Step step{};
    bool passed{};  // the step was just done
    Hint hint{};
    float skip{};   // how far the skip is, 0..1
    // The player's settings the words follow.
    bool triggerWebs{}, seated{}, combatVisuals = true, tech{}, flips{};
    Pose panel{};
};
class Lesson {
  public:
    explicit Lesson(Config config = {});
    void start();
    void stop();
    bool active() const {
        return active_;
    }
    // One frame; true on the frame the lesson is over (done, skipped or
    // shown long enough): the setting goes off then.
    bool update(const Sample&);
    bool skipped() const {
        return skipped_;
    }
    // Whether the step was done, by Step.
    const std::array<bool, steps>& learned() const {
        return learned_;
    }
    // shown, step, passed, hint and skip.
    View view() const;

  private:
    Config config_;
    bool active_{}, skipped_{}, seen_{}, skipSpent_{};
    std::array<bool, steps> learned_{};
    Counts last_{};
    Step step_{};
    Hint hint_{};
    float hintLeft_{}, praiseLeft_{}, fightFor_{}, since_ = 100, dodged_ = -1, skipFor_{}, shownFor_{}, farewell_{};
    bool shown_{};
};
// The panel's lines for a view (never null; empty: no such line).
struct Words {
    const char* title{};
    const char* first{};
    const char* second{};
    const char* hint{};
    const char* foot{};
};
Words words(const View&);
// Where the panel goes in the tracking space: under the middle of the view,
// facing the eyes, turning after the head only once it looks well away.
class Place {
  public:
    Place() {
        follow_.hold = 16;
        follow_.settle = 2;
        follow_.glide = .3f;
    }
    Pose update(Pose head, float seconds);
    void reset() {
        follow_.reset();
    }

  private:
    native_hud::Follow follow_;
};
// The panel's half width, metres, at the distance it hangs from the eyes.
inline constexpr float halfWidth = .43f, distance = 1.5f;
// Draws it (translucent: with what has no depth, after the rest). `viewer`:
// between the eyes; pixelAngle as for appendWeb.
void appendLesson(std::vector<Vertex>& out, const View&, Vec3 viewer, float pixelAngle,
                  UiStyle style = UiStyle::comic);
} // namespace spidy::combat_lesson
