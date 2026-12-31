#include "spidy/phone.hpp"
#include "spidy/phone_model.hpp"
#include <algorithm>
#include <cmath>

namespace spidy {
namespace {
constexpr float pi = 3.14159265358979f;
// PhoneHold's controls: the buttons by their own bits (A is the frame's jump
// too; never the menu button), and from bit 12 on each hand's trigger, grip,
// stick and stick click, four a hand.
constexpr uint32_t holdButtons = buttonA | buttonB | buttonX | buttonY | buttonView | buttonDpadUp |
                                 buttonDpadDown | buttonDpadLeft | buttonDpadRight;
enum HandControl : unsigned { triggerControl, gripControl, stickControl, clickControl };
constexpr uint32_t handControl(unsigned hand, HandControl c) {
    return 1u << (12 + 4 * hand + c);
}
constexpr uint32_t holdAll = holdButtons | 0xffu << 12;
void letGo(XrFrame& f, uint32_t controls) {
    f.buttons &= ~(controls & holdButtons);
    if (controls & buttonA)
        f.jump = false;
    for (unsigned i = 0; i < 2; ++i) {
        auto& h = f.hands[i];
        if (controls & handControl(i, triggerControl))
            h.trigger = 0;
        if (controls & handControl(i, gripControl))
            h.squeeze = 0;
        if (controls & handControl(i, stickControl))
            h.stickX = h.stickY = 0;
        if (controls & handControl(i, clickControl))
            h.stickClick = false;
    }
}
// In front of the head (tracking space), level with the chest, upright and
// facing it: the phone of a hand not to be had (phoneFrameAt).
WheelFrame phoneFrame(Pose head) {
    Vec3 ahead = head.orientation.rotate({0, 0, -1});
    ahead.y = 0;
    ahead = length(ahead) > .1f ? normalized(ahead) : Vec3{0, 0, -1};
    const Vec3 up{0, 1, 0}, out = ahead * -1.f;
    return {head.position + ahead * .4f + Vec3{0, -.22f, 0}, cross(up, out), up, out};
}
} // namespace

PhoneControls::Event PhoneControls::update(float stickX, float stickY, bool a, bool b, float leftTrigger,
                                           float rightTrigger) {
    Event e;
    // A trigger counts as it is pulled, once, until let go.
    const auto pull = [](float t, bool& held) {
        t = std::isfinite(t) ? t : 0.f;
        const bool was = held;
        held = t > (held ? released : pulled);
        return held && !was;
    };
    const bool down = pull(leftTrigger, leftHeld_), up = pull(rightTrigger, rightHeld_);
    e.volume = (up ? 1 : 0) - (down ? 1 : 0);
    if (!std::isfinite(stickX))
        stickX = 0;
    if (!std::isfinite(stickY))
        stickY = 0;
    // One step a push, along the way it is pushed most.
    if (std::max(std::abs(stickX), std::abs(stickY)) < centred)
        stickHeld_ = false;
    if (!stickHeld_ && std::max(std::abs(stickX), std::abs(stickY)) > pushed) {
        if (std::abs(stickX) >= std::abs(stickY))
            e.x = stickX > 0 ? 1 : -1;
        else
            e.y = stickY > 0 ? 1 : -1;
        stickHeld_ = true;
    }
    e.pressed = a && !aHeld_;
    e.closed = b && !bHeld_;
    aHeld_ = a;
    bHeld_ = b;
    return e;
}

namespace phone_layout {
namespace {
constexpr float margin = 5, inner = across - 2 * margin, gearStep = 20.1f;
}
PhoneArea app(int index) {
    constexpr float gap = 3, w = (inner - gap) / 2, h = 29.5f;
    const auto column = static_cast<float>(index % 2), row = static_cast<float>(index / 2);
    return {margin + column * (w + gap), 50.5f + row * (h + gap), w, h};
}
PhoneArea song() {
    return {margin, 116.5f, inner, 18};
}
PhoneArea music(PhoneButton button) {
    if (button == PhoneButton::autoplay)
        return {margin, 130.4f, inner, 11.5f};
    const float r = button == PhoneButton::play ? 9.6f : 7.2f;
    const float x = across / 2 + (button == PhoneButton::previous ? -21.f : button == PhoneButton::next ? 21.f : 0.f);
    return {x - r, 109.4f - r, 2 * r, 2 * r};
}
PhoneArea volume() {
    return {15.5f, 123, 41.5f, 2.4f};
}
PhoneArea gear(int row) {
    return {margin, 23.5f + gearStep * static_cast<float>(row), inner, 18.4f};
}
PhoneArea back() {
    return {3, 10.5f, 34, 10.5f};
}
} // namespace phone_layout

PhoneTouch::Event PhoneTouch::update(bool seen, Vec3 tip) {
    using namespace phone_model;
    Event e;
    if (!seen || !finite(tip)) {
        reset();
        return e;
    }
    if (!known_)
        after_ = tip;
    known_ = true;
    if (const Vec3 drawn = tip - after_; length(drawn) > leash)
        after_ = tip - normalized(drawn) * leash;
    const float above = tip.z - halfDepth;
    const auto on = [&](Vec3 p, float more) {
        e.x = (p.x + screenHalfWidth) * 1000;
        e.y = (screenHalfHeight - p.y) * 1000;
        return std::abs(p.x) <= screenHalfWidth + more && std::abs(p.y) <= screenHalfHeight + more;
    };
    if (held_) {
        held_ = above < lifts && above > through && on(tip, beside);
    } else if (front_ && above < touches) {
        // Where it went through.
        const float from = was_.z - halfDepth;
        held_ = waits_ =
            on(was_ + (tip - was_) * std::clamp((from - touches) / (from - above), 0.f, 1.f), 0);
        fromX_ = e.x;
        fromY_ = e.y;
    }
    e.held = held_;
    if (held_ && waits_) {
        const Vec3 way = tip - after_;
        e.down = -way.z >= steep * std::hypot(way.x, way.y);
        on(tip, 0);
        waits_ = !e.down && std::hypot(e.x - fromX_, e.y - fromY_) < stays * 1000;
    }
    if (e.down) { // where it came onto it, not where a quick one is by now
        e.x = x_ = fromX_;
        e.y = y_ = fromY_;
    } else {
        e.over = on(tip, 0) && above < nears && (held_ || above >= touches);
        if (held_ && above >= touches) {
            e.x = x_;
            e.y = y_;
        }
        x_ = e.x;
        y_ = e.y;
    }
    front_ = !held_ && above >= touches;
    was_ = tip;
    return e;
}

bool PhoneTouch::reaching(Vec3 tip, bool already) {
    using namespace phone_model;
    const float more = already ? .13f : .09f;
    return finite(tip) && std::abs(tip.x) < halfWidth + more && std::abs(tip.y) < halfHeight + more &&
           tip.z < halfDepth + more && tip.z > through;
}

PhoneAction PhoneUi::open() {
    if (app_ == phoneMenuApp)
        return PhoneAction::menu;
    if (app_ == phoneCameraApp)
        return PhoneAction::camera;
    // MUSIC and GEAR, the apps with screens.
    screen_ = app_ == 0 ? PhoneScreen::music : PhoneScreen::gear;
    return PhoneAction::none;
}
PhoneAction PhoneUi::press() const {
    switch (button_) {
    case PhoneButton::previous:
        return PhoneAction::previous;
    case PhoneButton::play:
        return PhoneAction::play;
    case PhoneButton::next:
        return PhoneAction::next;
    case PhoneButton::autoplay:
        return PhoneAction::autoplay;
    }
    return PhoneAction::none;
}

PhoneUi::Touched PhoneUi::touch(const PhoneTouch::Event& e, int gearRows) {
    namespace layout = phone_layout;
    Touched out;
    if (!e.held)
        sliding_ = drawing_ = false;
    if (!e.over && !e.down && !e.held)
        return out;
    // A finger is no pointer: a little beside a button is on it.
    const auto at = [&](const PhoneArea& a, float more = 1.4f) { return a.has(e.x, e.y, more); };
    if (screen_ != PhoneScreen::home && e.down && at(layout::back())) {
        screen_ = PhoneScreen::home;
        out.pressed = true;
        return out;
    }
    switch (screen_) {
    case PhoneScreen::home:
        for (int i = 0; i < phoneApps; ++i)
            if (at(layout::app(i))) {
                // Still on the glass from what it pressed before, it picks nothing.
                if (e.down || !e.held)
                    app_ = i;
                if (e.down) {
                    out.pressed = true;
                    out.action = open();
                }
                return out;
            }
        if (e.down && at(layout::song())) {
            app_ = 0;
            out.pressed = true;
            screen_ = PhoneScreen::music;
        }
        return out;
    case PhoneScreen::music:
        for (const auto button :
             {PhoneButton::previous, PhoneButton::play, PhoneButton::next, PhoneButton::autoplay})
            if (at(layout::music(button), 1)) {
                if (e.down || !e.held)
                    button_ = button;
                if (e.down) {
                    out.pressed = true;
                    out.action = press();
                }
                return out;
            }
        if (e.down && at(layout::volume(), 4))
            out.pressed = sliding_ = true;
        // By fives, for a hand in the air is no steadier; and not where it goes off the bar and away.
        if (const auto bar = layout::volume(); sliding_ && at(bar, 12))
            out.volume = 5 * static_cast<int>(std::lround(20 * std::clamp((e.x - bar.x) / bar.w, 0.f, 1.f)));
        return out;
    case PhoneScreen::gear:
        if (e.held && !drawing_) { // one drawn along it as it comes, too
            drawing_ = true;
            drawnFrom_ = e.y;
            topThen_ = gearTop_;
        }
        if (drawing_)
            gearTop_ = std::clamp(topThen_ + static_cast<int>(std::lround((drawnFrom_ - e.y) / layout::gearStep)),
                                  0, std::max(0, gearRows - gearShown));
        return out;
    }
    return out;
}

PhoneAction PhoneUi::update(const PhoneControls::Event& e, int gearRows) {
    switch (screen_) {
    case PhoneScreen::home:
        if (e.closed)
            return PhoneAction::close;
        // Two by two.
        app_ = std::clamp(app_ % 2 + e.x, 0, 1) + 2 * std::clamp(app_ / 2 - e.y, 0, 1);
        return e.pressed ? open() : PhoneAction::none;
    case PhoneScreen::music:
        if (e.closed) {
            screen_ = PhoneScreen::home;
            return PhoneAction::none;
        }
        // PREVIOUS, PLAY and NEXT in a row, AUTOPLAY under them all.
        if (e.x) {
            const int from = static_cast<int>(button_ == PhoneButton::autoplay ? PhoneButton::play : button_);
            button_ = static_cast<PhoneButton>(std::clamp(from + e.x, 0, static_cast<int>(PhoneButton::next)));
        } else if (e.y < 0) {
            button_ = PhoneButton::autoplay;
        } else if (e.y > 0 && button_ == PhoneButton::autoplay) {
            button_ = PhoneButton::play;
        }
        return e.pressed ? press() : PhoneAction::none;
    case PhoneScreen::gear:
        gearTop_ = std::clamp(gearTop_ - e.y, 0, std::max(0, gearRows - gearShown));
        if (e.closed)
            screen_ = PhoneScreen::home;
        return PhoneAction::none;
    }
    return PhoneAction::none;
}

WheelFrame phoneFrameAt(Pose head, Vec3 hand) {
    if (!finite(hand) || !finite(head.position))
        return phoneFrame(head);
    const Vec3 centre = hand + Vec3{0, .07f, 0};
    const Vec3 toEyes = head.position - centre;
    if (length(toEyes) < .1f)
        return phoneFrame(head);
    const Vec3 out = normalized(toEyes);
    // Its top as near world up as facing the eyes leaves it.
    Vec3 up = Vec3{0, 1, 0} - out * out.y;
    if (length(up) < .1f)
        return phoneFrame(head);
    up = normalized(up);
    return {centre, cross(up, out), up, out};
}

void PhoneHold::update(bool live, XrFrame& frame, XrFrame& phone) {
    const auto held = [](float v) { return std::isfinite(v) && v > released; };
    uint32_t down = (frame.buttons & holdButtons) | (frame.jump ? buttonA : 0u);
    for (unsigned i = 0; i < 2; ++i) {
        const auto& h = frame.hands[i];
        if (held(h.trigger))
            down |= handControl(i, triggerControl);
        if (held(h.squeeze))
            down |= handControl(i, gripControl);
        if (held(std::hypot(h.stickX, h.stickY)))
            down |= handControl(i, stickControl);
        if (h.stickClick)
            down |= handControl(i, clickControl);
    }
    // A control held stays with whoever has it; one let go of goes to whoever
    // wants the controllers now.
    mine_ = (mine_ & down) | (live ? holdAll & ~down : 0u);
    phone = frame;
    letGo(frame, mine_);
    letGo(phone, holdAll & ~mine_);
}

Phone::Use Phone::take(XrFrame& frame, int gearRows) {
    Use use;
    XrFrame mine;
    hold_.update(live_, frame, mine);
    if (!live_)
        return use;
    // Either stick: the one pushed further.
    const auto& h = mine.hands;
    use.stick = std::hypot(h[0].stickX, h[0].stickY) > std::hypot(h[1].stickX, h[1].stickY) ? 0u : 1u;
    const bool a = mine.jump || (mine.buttons & buttonA), b = (mine.buttons & buttonB) != 0;
    const auto& stick = h[use.stick];
    use.controls = controls_.update(stick.stickX, stick.stickY, a, b, h[0].trigger, h[1].trigger);
    use.action = ui_.update(use.controls, gearRows);
    if (use.action == PhoneAction::close || use.action == PhoneAction::menu || use.action == PhoneAction::camera)
        open_ = live_ = false;
    return use;
}

PhoneUi::Touched Phone::touch(bool seen, Vec3 tip, int gearRows) {
    const auto e = finger_.update(seen && live_, tip);
    if (!live_)
        return {};
    const auto out = ui_.touch(e, gearRows);
    if (out.action == PhoneAction::menu || out.action == PhoneAction::camera)
        open_ = live_ = false;
    return out;
}

bool Phone::update(float seconds, bool play, const Pose& head, const Pose grips[2], const bool tracked[2],
                   int drawHand, Vec3 drawnAt) {
    bool opened{};
    if ((drawHand == 0 || drawHand == 1) && play && !open_) {
        open_ = opened = true;
        age_ = 0;
        controls_.reset();
        finger_.reset();
        ui_.reset();
        hand_ = drawHand;
        place_ = phoneFrameAt(head, drawnAt);
    }
    if (open_) {
        age_ += std::isfinite(seconds) ? std::clamp(seconds, 0.f, .1f) : 0.f;
        // It stays in the hand holding it; a hand the headset loses leaves
        // it where it last was.
        if (hand_ >= 0 && tracked[hand_] && validTrackedPose(grips[hand_]) && validTrackedPose(head))
            place_ = phoneFrameAt(head, grips[hand_].position);
    }
    live_ = open_ && play;
    return opened;
}

void PhonePresence::update(float seconds, int hand, bool live, bool ingame) {
    const float dt = std::isfinite(seconds) ? std::clamp(seconds, 0.f, .1f) : 0.f;
    if (hand_ < 0 && (hand == 0 || hand == 1)) {
        hand_ = hand;
        ingame_ = true;
    }
    ingame_ = ingame_ && ingame;
    const bool held = hand_ >= 0 && hand == hand_;
    const auto toward = [dt](float& v, bool on, float up, float down) {
        v = std::clamp(v + (on ? dt / up : -dt / down), 0.f, 1.f);
    };
    toward(lit_, held && live && share_ >= 1, lights, darkens);
    const bool stays = held || lit_ > 0;
    toward(share_, stays, comes, goes);
    toward(hold_, stays, closes, lets);
    if (!held && share_ <= 0 && hold_ <= 0)
        hand_ = -1;
}

bool PocketDraw::update(float seconds, bool play, const Pose& head, const Pose grips[2], const bool tracked[2],
                        const float squeezes[2], int phoneIn) {
    const float dt = std::isfinite(seconds) ? std::clamp(seconds, 0.f, .1f) : 0.f;
    const bool headSeen = validTrackedPose(head);
    // The body's way: the head's level look, kept within yawDeadZone of it
    // and drifting toward it.
    Vec3 look = head.orientation.rotate({0, 0, -1});
    look.y = 0;
    float lookOff{};
    if (headSeen && length(look) > .1f) {
        const float headYaw = std::atan2(-look.x, -look.z);
        if (!yawSet_) {
            yaw_ = headYaw;
            yawSet_ = true;
        }
        float off = std::remainder(headYaw - yaw_, 2 * pi);
        if (const float excess = std::abs(off) - yawDeadZone; excess > 0)
            yaw_ = std::remainder(yaw_ + std::copysign(std::min(excess, yawSpeed * dt), off), 2 * pi);
        off = std::remainder(headYaw - yaw_, 2 * pi);
        yaw_ = std::remainder(yaw_ + off * std::min(1.f, yawDrift * dt), 2 * pi);
        lookOff = std::remainder(headYaw - yaw_, 2 * pi);
    }
    const Vec3 forward{-std::sin(yaw_), 0, -std::cos(yaw_)};
    const Vec3 right = cross(forward, {0, 1, 0});
    const Vec3 neck = head.position - head.orientation.rotate({0, neckUp, -neckAhead});
    bool out{};
    for (int i = 0; i < 2; ++i) {
        // The grip is the squeeze's alone, wherever the headset has the hand.
        const float squeeze = std::isfinite(squeezes[i]) ? squeezes[i] : 0.f;
        const bool down = squeeze > (down_[i] ? released : pressed);
        const bool press = down && !down_[i];
        down_[i] = down;
        if (tracked[i] && finite(grips[i].position)) {
            if (lost_[i] == 0 && dt > 0) {
                const Vec3 velocity = (grips[i].position - seen_[i]) * (1 / dt);
                going_[i] = going_[i] + (velocity - going_[i]) * std::min(1.f, dt / smoothing);
            } else {
                going_[i] = {};
            }
            seen_[i] = grips[i].position;
            lost_[i] = 0;
        } else {
            lost_[i] = std::min(lost_[i] + dt, lostSeconds + 1);
        }
        const unsigned bit = 1u << i;
        if (!down) {
            hands_ &= ~bit;
            if (drawing_ == i) {
                drawing_ = -1;
                stats_.letGo += !returned_;
            }
            continue;
        }
        if (drawing_ == i && (time_ += dt) > drawSeconds) {
            drawing_ = -1;
            stats_.tooSlow += !returned_;
            continue;
        }
        if (!play || !headSeen || (phoneIn >= 0 && phoneIn != i))
            continue;
        const bool lostLong = lost_[i] > lostSeconds;
        // The grip in the body's level axes from the neck: x right, y up, z
        // ahead; a lost one carried on its way (carrySeconds).
        const Vec3 at = lost_[i] > 0
                            ? seen_[i] + limited(going_[i], carrySpeed) * std::min(lost_[i], carrySeconds)
                            : seen_[i];
        const Vec3 n = at - neck;
        const float x = dot(n, right), y = n.y, z = dot(n, forward);
        if (press && drawing_ < 0) {
            const float above = seated_ ? pocketAboveSeated : pocketAbove;
            const Miss miss = lostLong                   ? lost
                              : -y < above               ? high
                              : -y > pocketBelow         ? low
                              : std::abs(x) < pocketSide ? central
                              : std::abs(x) > pocketOut  ? wide
                              : z > -behind              ? ahead
                                                         : misses;
            if (miss == misses) {
                drawing_ = i;
                time_ = 0;
                hands_ |= bit;
                returned_ = phoneIn >= 0;
                stats_.presses += !returned_;
                stats_.begun += !returned_;
            } else if (phoneIn < 0 &&
                       (lostLong || (-y >= (seated_ ? reachBelowSeated : reachBelow) && z <= reachAhead))) {
                ++stats_.presses;
                ++stats_.missed[miss];
                stats_.lastMiss = miss;
                stats_.lastHand = {x, y, z};
                stats_.lastLost = std::min(lost_[i], lostSeconds + 1);
                stats_.lastLook = lookOff;
            }
            continue;
        }
        if (lostLong)
            continue;
        // Out in front: from the eyes.
        const Vec3 d = at - head.position;
        if (drawing_ == i && lost_[i] == 0 && dot(d, forward) >= front && -d.y <= raised) {
            out = true;
            hand_ = seen_[i];
            drewWith_ = i;
            ++draws_;
            ++stats_.draws;
            stats_.presses += returned_;
            stats_.begun += returned_;
            drawing_ = -1; // the grip stays the draw's until let go
        }
    }
    return out;
}

namespace {
std::string lower(std::string s) {
    for (auto& c : s)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return s;
}
} // namespace

std::string phoneMediaSource(const std::string& appId) {
    std::string name = appId;
    // A Store app's ID is its package and then its app: Spotify's
    // "SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify".
    if (const auto bang = name.find_last_of('!'); bang != std::string::npos)
        name.erase(0, bang + 1);
    if (const auto slash = name.find_last_of("\\/"); slash != std::string::npos)
        name.erase(0, slash + 1);
    if (name.size() > 4 && lower(name.substr(name.size() - 4)) == ".exe")
        name.erase(name.size() - 4);
    const std::string id = lower(name);
    if (id == "msedge")
        return "EDGE";
    // A hash for a name (Firefox's, from its folder): no app to say.
    const bool hash = id.size() >= 12 && id.find_first_not_of("0123456789abcdef") == std::string::npos;
    if (hash || name.empty())
        return "PC";
    // "com.squirrel.TIDAL.TIDAL", as some installers name an app.
    if (id.starts_with("com."))
        name.erase(0, name.find_last_of('.') + 1);
    for (auto& c : name)
        if (c >= 'a' && c <= 'z')
            c = static_cast<char>(c - 'a' + 'A');
    return name;
}

bool phoneMediaAppMatches(const std::string& appId, const std::string& process) {
    std::string name = process;
    if (const auto slash = name.find_last_of("\\/"); slash != std::string::npos)
        name.erase(0, slash + 1);
    name = lower(name);
    if (name.size() > 4 && name.substr(name.size() - 4) == ".exe")
        name.erase(name.size() - 4);
    return name.size() >= 3 && lower(appId).find(name) != std::string::npos;
}

namespace {
// It grows out of its middle over an eighth of a second.
float growth(const PhoneView& view) {
    return std::clamp(std::isfinite(view.age) ? view.age / .12f : 1.f, .2f, 1.f);
}
} // namespace

void appendPhone(std::vector<Vertex>& out, const PhoneView& view, Vec3 viewer) {
    const WheelFrame& f = view.frame;
    if (!view.open || !finite(f.centre) || !finite(f.right) || !finite(f.up) || !finite(f.out))
        return;
    const Vec3 eye = finite(viewer) ? viewer : f.centre + f.out;
    // One light, from above and a little behind the player.
    const Vec3 light = normalized(Vec3{0, .8f, 0} + normalized(eye - f.centre) * .55f);
    const float s = growth(view);
    const auto& mesh = phone_model::mesh();
    std::vector<Vertex> lit;
    lit.reserve(mesh.points.size());
    for (const auto& p : mesh.points) {
        const auto& m = p.material;
        const Vec3 at = f.centre + (f.right * p.at.x + f.up * p.at.y + f.out * p.at.z) * s;
        const Vec3 n = f.right * p.normal.x + f.up * p.normal.y + f.out * p.normal.z, toEye = normalized(eye - at);
        const float seen = std::max(0.f, dot(n, toEye)), falls = std::max(0.f, dot(n, light));
        // What it mirrors: the light as a spot, the smoother the smaller and brighter, and a pale sky over a dark
        // street; more of them the more it is seen from the side.
        const float tight = std::exp2(2 + 7 * m.gloss);
        const float spot = std::pow(std::max(0.f, dot(n, normalized(light + toEye))), tight) * tight / 24;
        const float up = n.y * 2 * dot(n, toEye) - toEye.y, sky = .04f + .5f * std::clamp(up * .7f + .35f, 0.f, 1.f);
        const float side = std::pow(1 - seen, 5.f) * m.gloss;
        const auto one = [&](float scatters, float mirrors) {
            return scatters * (.3f + .8f * falls) + (mirrors + (1 - mirrors) * side) * (sky + spot);
        };
        lit.push_back({at, Vec3{one(m.diffuse.x, m.mirror.x), one(m.diffuse.y, m.mirror.y),
                                one(m.diffuse.z, m.mirror.z)}});
    }
    out.reserve(out.size() + mesh.corners.size());
    for (const uint32_t c : mesh.corners)
        out.push_back(lit[c]);
}

std::array<Vec3, 4> phoneScreenCorners(const PhoneView& view) {
    using namespace phone_model;
    const WheelFrame& f = view.frame;
    const float s = growth(view);
    const Vec3 x = f.right * (screenHalfWidth * s), y = f.up * (screenHalfHeight * s),
               c = f.centre + f.out * ((halfDepth + .0003f) * s);
    return {c - x - y, c + x - y, c + x + y, c - x + y};
}
} // namespace spidy
