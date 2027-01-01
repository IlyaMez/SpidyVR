#include "spidy/combat_lesson.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace spidy::combat_lesson {
namespace {
Hint hintFor(Refusal r) {
    switch (r) {
    case Refusal::weak:
        return Hint::faster;
    case Refusal::across:
    case Refusal::aside:
        return Hint::aim;
    case Refusal::webHand:
        return Hint::webHand;
    case Refusal::unmarked:
        return Hint::look;
    case Refusal::range:
        return Hint::range;
    case Refusal::sight:
        return Hint::blocked;
    case Refusal::other:
        return Hint::other;
    default:
        return Hint::none;
    }
}
} // namespace

Lesson::Lesson(Config c) : config_(c) {
    for (const float v : {c.appear, c.linger, c.praise, c.hint, c.dodgeSafe, c.skipSeconds, c.farewell, c.longest})
        if (!std::isfinite(v) || v <= 0)
            throw std::invalid_argument("Invalid combat lesson configuration");
}
void Lesson::start() {
    const Config config = config_;
    *this = Lesson(config);
    active_ = true;
}
void Lesson::stop() {
    active_ = shown_ = false;
}
bool Lesson::update(const Sample& s) {
    if (!active_)
        return false;
    const float dt = std::isfinite(s.seconds) ? std::clamp(s.seconds, 0.f, .1f) : 0.f;
    // What happened since the last frame; the first only sets the marks.
    const Counts was = last_;
    last_ = s.counts;
    const auto more = [&](std::uint64_t Counts::*n) { return seen_ && s.counts.*n > was.*n; };
    const bool struck = more(&Counts::strikes), yanked = more(&Counts::yanks), letGo = more(&Counts::letGo),
               dodged = more(&Counts::dodges), countered = more(&Counts::counters), hit = more(&Counts::hits),
               refused = more(&Counts::refused), blocked = more(&Counts::blocked);
    seen_ = true;
    // The skip: held where the panel shows, let go in between.
    if (!s.skip)
        skipSpent_ = false;
    skipFor_ = s.skip && shown_ && !skipSpent_ ? skipFor_ + dt : 0.f;
    if (skipFor_ >= config_.skipSeconds) {
        skipFor_ = 0;
        skipSpent_ = true;
        // On the last panel there is nothing left to skip.
        skipped_ = step_ != Step::done;
        stop();
        return true;
    }
    if (!s.playing) {
        // A menu or a scene: nothing shows, and a dodge under way is no sign.
        shown_ = false;
        dodged_ = -1;
        return false;
    }
    if (step_ == Step::done) {
        shown_ = true;
        if ((farewell_ += dt) >= config_.farewell) {
            stop();
            return true;
        }
        return false;
    }
    // Whatever he does counts, asked for yet or not.
    const auto learn = [&](Step step) {
        auto& known = learned_[static_cast<size_t>(step)];
        if (known)
            return;
        known = true;
        if (step == step_) {
            hint_ = Hint::none;
            // Seen on the panel, it stays up ticked for a moment.
            praiseLeft_ = shown_ ? config_.praise : 0.f;
        }
    };
    if (struck)
        learn(Step::strike);
    if (yanked)
        learn(Step::yank);
    if (countered)
        learn(Step::counter);
    // A dodge that got him out of the way: no blow in the moment after it.
    if (dodged)
        dodged_ = 0;
    else if (dodged_ >= 0)
        dodged_ += dt;
    const auto say = [&](Step step, Hint hint) {
        if (step != step_ || hint == Hint::none || praiseLeft_ > 0)
            return;
        hint_ = hint;
        hintLeft_ = config_.hint;
    };
    if (dodged_ >= 0 && hit) {
        dodged_ = -1;
        say(Step::dodge, Hint::late);
    } else if (dodged_ >= config_.dodgeSafe) {
        dodged_ = -1;
        learn(Step::dodge);
    }
    if (blocked)
        say(Step::strike, Hint::guard);
    else if (refused)
        say(Step::strike, hintFor(s.refusal));
    if (letGo && !yanked && !struck)
        say(Step::yank, Hint::sharper);
    if ((hintLeft_ -= dt) <= 0)
        hint_ = Hint::none;
    // On to the first step he has not done.
    if (praiseLeft_ > 0)
        praiseLeft_ -= dt;
    if (praiseLeft_ <= 0) {
        const auto next = std::find(learned_.begin(), learned_.end(), false);
        const Step to = static_cast<Step>(next - learned_.begin());
        if (to != step_) {
            step_ = to;
            hint_ = Hint::none;
        }
    }
    // Up while there is a fight.
    fightFor_ = s.fight ? fightFor_ + dt : 0.f;
    since_ = s.fight ? 0.f : since_ + dt;
    const bool up = shown_ ? since_ < config_.linger : fightFor_ >= config_.appear;
    shown_ = up || praiseLeft_ > 0 || step_ == Step::done;
    if (shown_ && (shownFor_ += dt) >= config_.longest) {
        stop();
        return true;
    }
    return false;
}
View Lesson::view() const {
    View v;
    v.shown = active_ && shown_;
    v.step = step_;
    v.passed = praiseLeft_ > 0 && step_ != Step::done;
    v.hint = hint_;
    v.skip = std::clamp(skipFor_ / config_.skipSeconds, 0.f, 1.f);
    return v;
}
Words words(const View& v) {
    Words w{"", "", "", "", "HOLD THE RIGHT STICK IN TO SKIP"};
    switch (v.step) {
    case Step::strike:
        w.title = "PUNCH FROM ACROSS THE ROOM";
        w.first = v.combatVisuals ? "LOOK AT AN ENEMY: FOUR DARTS MARK THEM" : "LOOK AT AN ENEMY";
        w.second = v.combatVisuals ? "PUNCH TOWARD THE MARK TO FLY THERE" : "PUNCH TOWARD THEM TO FLY THERE";
        break;
    case Step::yank:
        w.title = "PULL AN ENEMY TO YOU";
        w.first = v.triggerWebs ? "AIM AT ONE AND HOLD THE TRIGGER" : "AIM AT ONE AND SQUEEZE THE GRIP";
        w.second = "THEN PULL THAT HAND BACK SHARPLY";
        break;
    case Step::dodge:
        w.title = "DODGE A BLOW";
        w.first = "DODGE! OVER AN ENEMY WARNS OF ONE";
        w.second = v.seated ? "PRESS B AS THE RING CLOSES" : "PRESS B OR STEP ASIDE";
        break;
    case Step::counter:
        w.title = "COUNTER A BLOW";
        w.first = "WHEN IT SAYS PUNCH! OVER AN ENEMY";
        w.second = "PUNCH THAT ENEMY FIRST";
        break;
    default:
        // Where the choices are that a first fight makes a player want.
        w.title = "YOU ARE READY";
        w.first = v.combatVisuals ? "FEWER MARKS: VR DISPLAY, COMBAT VISUALS" : "ALL MARKS: VR DISPLAY, COMBAT VISUALS";
        w.second = v.flips  ? "NO SPINS IN FIGHTS: VR FLIPS, FLIPS IN COMBAT"
                   : v.tech ? "COMIC MARKS: VR DISPLAY, UI STYLE"
                            : "CLEANER MARKS: VR DISPLAY, UI STYLE";
        w.foot = "AGAIN: VR SETUP, COMBAT LESSON";
        return w;
    }
    if (v.passed)
        return w;
    constexpr const char* hints[] = {
        "",
        "FASTER: A REAL PUNCH",
        "STRAIGHT AT THEM, NOT ACROSS",
        "LOOK AT AN ENEMY FIRST",
        "YOUR MARK IS ON ANOTHER ENEMY",
        "GET WITHIN 10 METERS",
        "SOMETHING IS IN THE WAY",
        "LET GO OF YOUR WEB, THEN PUNCH",
        "THIS ONE BLOCKS: WEB THEM FIRST",
        "PULL HARDER BEFORE YOU LET GO",
        "TOO LATE: DODGE AS THE RING CLOSES",
    };
    static_assert(std::size(hints) == static_cast<size_t>(Hint::count));
    w.hint = v.hint < Hint::count ? hints[static_cast<size_t>(v.hint)] : "";
    return w;
}
Pose Place::update(Pose head, float seconds) {
    const Quat facing = follow_.update(head.orientation, seconds);
    // 24 degrees under the way it faces, turned up to meet the eyes.
    const Quat down = facing * Quat::around({1, 0, 0}, -24 * 3.14159265f / 180);
    return {head.position + down.rotate({0, 0, -distance}), down};
}
} // namespace spidy::combat_lesson
