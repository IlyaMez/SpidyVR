#include "spidy/game_tracking.hpp"
#include "spidy/presentation_gate.hpp"

namespace spidy {
void appendTrackingRays(native_rays::Command& command, const std::array<HeadClearance::Ray, 5>& head,
                        const std::array<native_rays::Ray, 2>& hands, native_rays::Ray roof,
                        unsigned phase, bool crawls) {
    // They stand in for the player's body - the head, the hands' contact, the
    // roof over the feet - and pass what it passes (Command::bodyRays). Only
    // the roof over a crawl is any roof there is.
    const auto append = [&](native_rays::Ray ray, bool body = true) {
        if (command.count < native_rays::capacity && ray.distance >= .01f &&
            std::isfinite(ray.distance) && finite(ray.origin) && finite(ray.direction) &&
            std::abs(length(ray.direction) - 1) < .001f) {
            command.bodyRays |= (body ? 1u : 0u) << command.count;
            command.rays[command.count++] = ray;
        }
    };
    const auto validHandRay = [](const auto& ray) {
        return ray.distance >= .01f && finite(ray.direction) &&
               std::abs(length(ray.direction) - 1) < .001f;
    };
    const bool contact = validHandRay(hands[0]) || validHandRay(hands[1]);
    for (unsigned i = 0; i < head.size(); ++i)
        if (!contact || i < 2 || i == 2 + phase % 3)
            append({head[i].origin, std::min(head[i].distance, 150.f), head[i].direction, 2u + i});
    for (const auto& ray : hands) append(ray);
    append(roof, !crawls);
    if (command.count) command.leaseMs = 100;
}
native_rays::Command controllerAimRays(const Input& input, uint64_t serial) {
    native_rays::Command out;
    out.serial = serial;
    out.leaseMs = 100;
    if (input.focused) {
        for (unsigned i = 0; i < 2; ++i) {
            const auto& hand = input.hands[i];
            if (!hand.tracked || !finite(hand.aim.position))
                continue;
            const auto direction = hand.aim.orientation.rotate({0, 0, -1});
            if (!finite(direction) || std::abs(length(direction) - 1) > .001f)
                continue;
            out.rays[out.count++] = {hand.aim.position, 100, direction, i};
        }
    }
    if (!out.count)
        out.leaseMs = 0;
    return out;
}
namespace {
Vec3 horizontal(Vec3 v) {
    v.y = 0;
    return normalized(v);
}
bool lens(EyeFov f) {
    return std::isfinite(f.left) && std::isfinite(f.right) && std::isfinite(f.down) && std::isfinite(f.up) &&
           f.left < 0 && f.right > 0 && f.down < 0 && f.up > 0 && f.left > -1.55f && f.right < 1.55f &&
           f.down > -1.55f && f.up < 1.55f;
}
bool handValid(const TrackedHand& h) {
    return h.valid && validTrackedPose(h.aim) && validTrackedPose(h.grip) && std::isfinite(h.trigger) &&
           std::isfinite(h.squeeze) && std::isfinite(h.stickX) && std::isfinite(h.stickY);
}
// A controller's stick counts whether or not the headset sees the controller:
// an arm at the side or behind the head loses its pose, not its stick (issue
// #81). Only what needs where the hand is waits for handValid.
bool stickValid(const TrackedHand& h) {
    return std::isfinite(h.stickX) && std::isfinite(h.stickY);
}
Mat4 worldPose(Pose pose) {
    const Vec3 x = pose.orientation.rotate({1, 0, 0}), y = pose.orientation.rotate({0, -1, 0}),
               z = pose.orientation.rotate({0, 0, -1}), p = pose.position;
    return {x.x, x.y, x.z, 0, y.x, y.y, y.z, 0, z.x, z.y, z.z, 0, p.x, p.y, p.z, 1};
}
Quat unit(Quat q) {
    const float n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return n > 1e-6f && std::isfinite(n) ? Quat{q.x / n, q.y / n, q.z / n, q.w / n} : Quat{};
}
constexpr float pi = 3.14159265f;
float wallRunHeadYaw(Quat head, float previous) {
    const Vec3 forward = head.rotate({0, 0, -1});
    // At vertical there is no reliable horizontal look direction. Keep the
    // last heading; as pitch passes vertical, choose the continuous yaw
    // rather than mistaking the flipped projection for a half turn.
    if (std::hypot(forward.x, forward.z) < .15f)
        return previous;
    float change = std::remainder(std::atan2(-forward.x, -forward.z) - previous, 2 * pi);
    if (change > pi / 2)
        change -= pi;
    else if (change < -pi / 2)
        change += pi;
    return previous + change;
}
// The selected stick as a flip's turn in the tracking space: the head goes the
// way the stick points (from where the headset looks) and down. Its length is
// how far the stick is tilted: 0 within the dead zone, 1 from stickFull.
Vec3 stickTurn(const FlipMotion::Sample& s) {
    const float x = std::isfinite(s.stickX) ? s.stickX : 0, y = std::isfinite(s.stickY) ? s.stickY : 0;
    const float amount = std::clamp((std::hypot(x, y) - FlipMotion::stickDeadZone) /
                                        (FlipMotion::stickFull - FlipMotion::stickDeadZone),
                                    0.f, 1.f);
    if (amount <= 0)
        return {};
    // Looking straight down the crown points ahead, straight up behind.
    const Vec3 look = s.head.rotate({0, 0, -1});
    Vec3 forward = horizontal(look);
    if (length(forward) < .5f)
        forward = horizontal(s.head.rotate({0, look.y < 0 ? 1.f : -1.f, 0}));
    if (length(forward) < .5f)
        forward = {0, 0, -1};
    const Vec3 right{-forward.z, 0, forward.x};
    return normalized(cross({0, 1, 0}, right * x + forward * y)) * amount;
}
} // namespace
void FlipMotion::speed(float radiansPerSecond) {
    const float scale = radiansPerSecond * holdTurnSeconds / (2 * pi);
    scale_ = std::isfinite(scale) ? std::clamp(scale, .25f, 4.f) : 1.f;
}
void FlipMotion::reset() {
    const bool held = held_;
    const float scale = scale_;
    *this = {};
    held_ = held;
    scale_ = scale;
}
void FlipMotion::toLevel() {
    Quat back = tilt_.conjugate();
    if (back.w < 0)
        back = {-back.x, -back.y, -back.z, -back.w};
    const Vec3 vector{back.x, back.y, back.z};
    const float sine = length(vector);
    axis_ = sine > 1e-7f ? vector / sine : Vec3{-1, 0, 0};
    total_ = left_ = 2 * std::atan2(sine, back.w);
    from_ = tilt_;
    spin_ = {};
    phase_ = Phase::settling;
    if (left_ <= 1e-5f) {
        phase_ = Phase::level;
        tilt_ = {};
    }
}
Quat FlipMotion::update(const Sample& sample) {
    const float dt = std::isfinite(sample.seconds) ? std::clamp(sample.seconds, 0.f, .1f) : 0.f;
    if (dt <= 0)
        return tilt_;
    const bool air = sample.airborne && !sample.surface;
    const bool press = sample.jump && !held_;
    held_ = sample.jump;
    resetHeld_ = !sample.controlled && air && sample.jump && (resetHeld_ || press);
    if (!air || !sample.controlled)
        active_ = false;
    if (sample.controlled && press && air) {
        active_ = !active_;
        stickReady_ = false;
        spin_ = {};
        if (!active_) {
            toLevel();
            returnRate_ = 2 * pi / returnTurnSeconds * scale_;
        } else if (phase_ == Phase::settling) {
            phase_ = Phase::held;
        }
    }
    const bool canSteer = !sample.controlled || active_;
    landed_ = air ? 0.f : landed_ + dt;
    const bool landed = landed_ >= landingSeconds;
    const float returnRate = 2 * pi / returnTurnSeconds * scale_;
    const Vec3 want = sample.stickTracked ? stickTurn(sample) : Vec3{};
    const bool pushed = finite(want) && length(want) > 0;
    if (!air || !sample.stickTracked || !pushed || resetHeld_ || !canSteer) {
        // No inertia after release: preserve the exact accumulated orientation.
        spin_ = {};
        if (phase_ == Phase::rotating)
            phase_ = Phase::held;
    }
    if (!air || !sample.stickTracked || resetHeld_ || !canSteer)
        stickReady_ = false;
    else if (!pushed)
        stickReady_ = true;

    if (press && air && !sample.controlled) {
        toLevel();
        returnRate_ = returnRate;
    } else if (landed) {
        if (phase_ != Phase::level && phase_ != Phase::settling)
            toLevel();
        returnRate_ = 2 * returnRate;
    } else if (air && canSteer && stickReady_ && pushed && !resetHeld_) {
        if (phase_ == Phase::level)
            turned_ = 0;
        phase_ = Phase::rotating;
        spin_ += (want * steeringRate() - spin_) * (1 - std::exp(-dt / spinUpSeconds));
        const float speed = length(spin_);
        if (speed > 1e-6f) {
            tilt_ = unit(tilt_ * Quat::around(spin_ / speed, speed * dt));
            turned_ += speed * dt;
        }
    }
    if (phase_ == Phase::settling) {
        const float rate = returnRate_ * std::clamp(left_ / easeAngle, slowest, 1.f);
        const float step = std::min(left_, rate * dt);
        left_ -= step;
        turned_ += step;
        if (left_ <= 1e-5f) {
            phase_ = Phase::level;
            tilt_ = {};
        } else {
            tilt_ = unit(from_ * Quat::around(axis_, total_ - left_));
        }
    }
    return tilt_;
}
Input trackedSwingInput(const XrFrame& f, const Rig& rig, bool triggerWebs) {
    Input input;
    input.focused = f.focused && f.valid && validTrackedPose(f.head);
    if (!input.focused)
        return input;
    input.jump = f.jump;
    input.trackingYaw = rig.yaw;
    input.tilt = rig.tilt;
    for (unsigned i = 0; i < 2; ++i) {
        const auto& hand = f.hands[i];
        // The web button and the reel: the grip and the trigger, or swapped.
        const float web = triggerWebs ? hand.trigger : hand.squeeze;
        const float reel = triggerWebs ? hand.squeeze : hand.trigger;
        // The hand aims from its web shooter where it points (webShooter),
        // not along the controller's aim pose.
        if (handValid(hand)) {
            input.hands[i] = {rig.toWorld(webShooter(hand.grip, i)), hand.grip.position - f.head.position,
                              true, std::clamp(reel, 0.f, 1.f), std::clamp(web, 0.f, 1.f)};
        } else if (std::isfinite(web) && std::isfinite(reel)) {
            // The headset lost the hand, not its buttons (HandInput::lost).
            input.hands[i].lost = true;
            input.hands[i].trigger = std::clamp(reel, 0.f, 1.f);
            input.hands[i].grip = std::clamp(web, 0.f, 1.f);
        }
    }
    const auto& move = f.hands[0];
    if (stickValid(move) && std::hypot(move.stickX, move.stickY) > .2f) {
        // Ahead of the player as they stand, a flip's tilt aside.
        const auto forward = horizontal(Quat::yaw(rig.yaw).rotate(f.head.orientation.rotate({0, 0, -1})));
        input.move = limited(cross(forward, {0, 1, 0}) * move.stickX + forward * move.stickY, 1);
    }
    return input;
}
void GameTrackingRig::reset() {
    const float snap = snap_, smooth = smooth_, wallDistance = wallDistance_;
    const float runDistance = runCameraDistance_;
    const auto momentumView = momentumView_;
    const bool flips = flips_, controlledFlips = controlledFlips_;
    const bool triggerWebs = triggerWebs_, standOnWalls = standOnWalls_;
    const bool handClimb = handClimb_, runViewEnabled = runViewEnabled_, cameraTilt = runCameraTilt_;
    const bool joystickCamera = joystickRunCamera_;
    const FlipMotion flip = flip_;
    const auto autoSettings = autoSettings_;
    *this = {};
    autoSettings_ = autoSettings;
    snap_ = snap;
    smooth_ = smooth;
    flips_ = flips;
    controlledFlips_ = controlledFlips;
    triggerWebs_ = triggerWebs;
    standOnWalls_ = standOnWalls;
    handClimb_ = handClimb;
    joystickRunCamera_ = joystickCamera;
    runViewEnabled_ = runViewEnabled;
    runCameraTilt_ = cameraTilt;
    wallDistance_ = wallDistance;
    runCameraDistance_ = runDistance;
    momentumView_ = momentumView;
    flip_ = flip;
    flip_.reset();
}
GameMotionFrame GameTrackingRig::update(const XrFrame& f, Vec3 feet, Vec3 gameForward, bool gameplay,
                                        Vec3 surfaceUp, bool airborne, const SurfaceHold& surface,
                                        Vec3 gameUp) {
    GameMotionFrame out;
    out.swing.focused = false;
    pendingRecenter_ |= f.recentered;
    // The game camera as it looks, for the crawl's stick (below); level for
    // the rest. Looking straight up or down a shaft it has no level look, and
    // the last one stands: it only aligned the tracking space at the start
    // and lays the stick along the ground.
    const Vec3 cameraForward = gameForward, cameraUp = gameUp;
    gameForward = horizontal(gameForward);
    const bool cameraLevel = length(gameForward) > .9f;
    if (cameraLevel)
        lastGameForward_ = gameForward;
    else
        gameForward = lastGameForward_;
    out.inactive = (gameplay ? 0u : notPlaying) | (f.focused && f.valid ? 0u : unfocused) |
                   (validTrackedPose(f.head) ? 0u : noHead) | (finite(feet) ? 0u : noFeet) |
                   (cameraLevel || initialized_ ? 0u : noCamera) |
                   (std::isfinite(f.seconds) && f.seconds > 0 && f.seconds <= .1f ? 0u : badFrameTime) |
                   (f.predictedDisplayTime > lastTime_ ? 0u : staleDisplay);
    if (!validTrackedPose(f.eyes[0].pose) || !validTrackedPose(f.eyes[1].pose) || !lens(f.eyes[0].fov) ||
        !lens(f.eyes[1].fov))
        out.inactive |= noEyes;
    if (out.inactive) {
        wallRoll_.suspend();
        handCollision_.reset();
        recoil_.reset();
        wasActive_ = false;
        // A scene (play does not run, the game's time does, or a first-person scene was shown): when play
        // comes back the view faces where the scene left it (below). Whether the last frame without play had
        // the game's time running, or a scene's view, tells a scene from a menu.
        activeFor_ = 0;
        if (!gameplay)
            faceGame_ = sceneRuns_ || facingValid_;
        // Menus and scenes find the player level, and so does a break as
        // long as blipSeconds. A frame or a few that play could not place -
        // a stutter, a display time the headset repeated, the game's camera
        // as the crawl turns the hero onto a shaft's wall - keep the view
        // standing where it stood: levelled there and turned back onto the
        // wall a moment later, it swung a quarter turn and back within a
        // fifth of a second, twice in one vent (October 14, 19:57).
        const auto since = f.predictedDisplayTime - lastTime_;
        const bool brief =
            gameplay && lastTime_ && since < static_cast<std::int64_t>(blipSeconds * 1'000'000'000.f);
        if (!brief) {
            flip_.reset(f.jump);
            automatic_.reset();
            automaticHands_.reset();
            rig_.tilt = {};
            surfaceTurn_ = {};
            surfaceShift_ = {};
            standing_ = false;
            runCameraBank_ = 0;
            // Where the surfaces were is another place after a load or a scene.
            clearance_.reset();
            climbNormal_ = {};
            wallRunning_ = false;
            runViewActive_ = false;
            runViewOffset_ = {};
            ventTurn_ = {};
            ventViewActive_ = false;
        }
        return out;
    }
    const bool resumed = !wasActive_;
    // A break longer than a blip puts the head back over the feet, as at the
    // start: a walk in the room meanwhile - out of the headset's play area and
    // back, its picture held - is no lean of the body's. Kept, it left the eyes
    // as far from the body as he had walked, through whatever stood there ("i
    // left my playspace and came back in ... then desyncs", October 15).
    const bool rested =
        resumed && lastTime_ &&
        f.predictedDisplayTime - lastTime_ > static_cast<std::int64_t>(blipSeconds * 1'000'000'000.f);
    // A stutter (a game frame over 100 ms closes the gameplay gate) keeps the
    // webs; after a longer break each hand squeezes again.
    const bool longBreak =
        resumed && (!lastTime_ || f.predictedDisplayTime - lastTime_ >
                                      static_cast<std::int64_t>(controlHoldMs) * 1'000'000);
    if (!initialized_) {
        const auto headForward = horizontal(f.head.orientation.rotate({0, 0, -1}));
        const float trackedYaw = length(headForward) > .9f ? std::atan2(-headForward.x, -headForward.z) : 0;
        rig_.yaw = std::atan2(-gameForward.x, -gameForward.z) - trackedYaw;
        // Stage Y remains physical standing height above the player's feet.
        rig_.origin = feet - Quat::yaw(rig_.yaw).rotate({f.head.position.x, 0, f.head.position.z});
        initialized_ = true;
    } else {
        const Vec3 travel = feet - lastFeet_;
        rig_.origin += travel;
        lastHead_.position += travel;
        // (A scene's own heading is used after any break; the camera's only after one longer than a blip: a
        // stutter of play must not turn the view.)
        const bool facing = resumed && faceGame_ && (rested || facingValid_);
        if (rested || facing) {
            // After a break: over the feet again. After a scene the player faces where the scene left the
            // view (the heading the first-person scene last showed, sceneFacing) or, for a scene shown
            // otherwise, where the game's camera faces now, behind the character as the scene left him: not
            // the way the view faced before the scene, which was often the opposite (the player, October 31).
            // Any other break (a menu): facing as before.
            if (facing) {
                const auto headForward = horizontal(f.head.orientation.rotate({0, 0, -1}));
                float target{};
                bool known = false;
                if (facingValid_) {
                    target = facing_;
                    known = true;
                } else if (cameraLevel) {
                    target = std::atan2(-gameForward.x, -gameForward.z);
                    known = true;
                }
                // Looking straight up or down the head has no heading: the old one stands.
                if (known && length(headForward) > .9f)
                    rig_.yaw = target - std::atan2(-headForward.x, -headForward.z);
            }
            rig_.origin = feet - Quat::yaw(rig_.yaw).rotate({f.head.position.x, 0, f.head.position.z});
            flip_.reset(f.jump);
            automatic_.reset();
            automaticHands_.reset();
            rig_.tilt = {};
        } else if (pendingRecenter_) {
            wallRoll_.reset();
            climbNormal_ = {};
            wallRunning_ = false;
            // A recenter ends a flip: level, the head kept where it was.
            flip_.reset(f.jump);
            automatic_.reset();
            automaticHands_.reset();
            rig_.tilt = {};
            surfaceTurn_ = {};
            surfaceShift_ = {};
            rig_.preserveHead(lastHead_, f.head);
        }
    }
    // The scene's facing is used by the play that follows it, which may start and stop a few times (a camera
    // that comes back and goes again): a second of play without a break ends it.
    activeFor_ += f.seconds;
    if (activeFor_ > 1.f)
        faceGame_ = false;
    // On a wall the head stands off it level, under a ceiling straight down.
    // On a wall the game's actor rocks up to 14 degrees about the wall's
    // normal and snaps back, several times a second (in the game, October 8);
    // a stand-off along its up bobbed the head with it.
    const Vec3 held = normalized(surface.normal);
    const bool holds = finite(held) && length(held) > .5f && finite(surface.anchor);
    // Fast ground direction changes also lean/roll the animated actor while
    // native floor support is still present. A hold alone is not proof of a
    // wall: physical climbing uses its support plane, never the actor's pose.
    const Vec3 normal = handClimb_ ? (holds ? held : Vec3{0, 1, 0}) : normalized(surfaceUp);
    const bool onSurface = finite(normal) && length(normal) > .5f &&
                           normal.y < (onSurface_ ? surfaceLeaveCos : surfaceEnterCos);
    const Vec3 away = normal.y < -surfaceEnterCos ? Vec3{0, -1, 0} : normalized(Vec3{normal.x, 0, normal.z});
    const bool controlledFlipAir = controlledFlips_ && !autoSettings_.enabled &&
                                   airborne && !holds && !onSurface;
    const bool basicFlipAir = flips_ && !controlledFlips_ && !autoSettings_.enabled &&
                              airborne && !holds && !onSurface;
    out.basicFlipControls = basicFlipAir;
    const float turn = stickValid(f.hands[1]) ? f.hands[1].stickX : 0;
    // A stick held into play turns nothing until it is let go: out of a menu,
    // or through a stutter after a snap it already made. A smooth turn goes
    // on through a stutter.
    if (resumed)
        turnHeld_ = std::abs(turn) > .3f && (smooth_ <= 0 || longBreak);
    if (basicFlipAir) {
        // A side push consumed by a flip must not become a snap on landing.
        turnHeld_ = true;
    } else if (smooth_ > 0) {
        // Past the dead zone, as fast as the stick is tilted; full speed
        // from 0.9.
        const float tilt = std::clamp((std::abs(turn) - .2f) / .7f, 0.f, 1.f);
        if (tilt > 0 && !turnHeld_)
            rig_.turn(std::copysign(smooth_ * tilt * f.seconds, -turn), f.head.position);
    } else if (std::abs(turn) > .7f && !turnHeld_ && snap_ > 0) {
        rig_.turn(turn > 0 ? -snap_ : snap_, f.head.position);
        turnHeld_ = true;
    }
    if (!basicFlipAir && std::abs(turn) < .3f)
        turnHeld_ = false;
    // The wall or ceiling that holds the player: no flips there, and A is a
    // jump off it.
    const bool ventCrawl = handClimb_ && holds && surface.crawl && surface.vent;
    out.ventCrawl = ventCrawl;
    if (!ventViewActive_ && ventCrawl) {
        const Vec3 forward = horizontal(f.head.orientation.rotate({0, 0, -1}));
        if (length(forward) > .5f)
            ventForward_ = forward;
    }
    if (ventViewActive_ && !ventCrawl) {
        // Keep the heading acquired around vent bends as the prone view
        // returns upright. Facing a floor, its crown supplies the heading.
        const Vec3 look = ventTurn_.rotate(ventForward_);
        const Vec3 top = ventTurn_.rotate({0, 1, 0});
        const Vec3 heading = horizontal(std::hypot(look.x, look.z) > .3f ? look : top);
        if (length(heading) > .5f) {
            const float yaw = std::atan2(-heading.x, -heading.z) -
                              std::atan2(-ventForward_.x, -ventForward_.z);
            rig_.turn(yaw, f.head.position);
            ventTurn_ = unit(Quat::yaw(-yaw) * ventTurn_);
        }
    }
    ventViewActive_ = ventCrawl;
    // A flip tilts the tracking space about the head where it began.
    FlipMotion::Sample flip;
    flip.jump = f.jump;
    flip.airborne = airborne && !holds;
    flip.surface = onSurface || holds;
    flip.controlled = controlledFlips_ && !autoSettings_.enabled;
    const auto& flipHand = f.hands[autoSettings_.enabled || controlledFlips_ ? 0 : 1];
    flip.stickTracked = stickValid(flipHand);
    if (flip.stickTracked) {
        flip.stickX = flipHand.stickX;
        flip.stickY = flipHand.stickY;
    }
    flip.head = f.head.orientation;
    flip.seconds = f.seconds;
    if (autoSettings_.enabled ? automatic_.level() : flip_.level())
        rig_.pivot = f.head.position;
    // REALISTIC FLIPS: the swing's flight and the arms turn the player
    // (RealisticFlip). A pressed in the air rights them; with FLIPS on, the
    // left stick, let go once in the air, steers the turn.
    bool automaticSteering = false;
    if (autoSettings_.enabled) {
        flip_.reset(f.jump);
        auto flight = flight_;
        RealisticControls controls;
        const bool air = flip.airborne && !flip.surface;
        if (f.jump && !automaticBrakeHeld_)
            automaticBrakeFromAir_ = air;
        if (!f.jump || !air)
            automaticBrakeFromAir_ = false;
        automaticBrakeHeld_ = f.jump;
        controls.brake = autoSettings_.airBrake && air && f.jump && automaticBrakeFromAir_;
        const Vec3 want = stickTurn(flip);
        // FLIPS IN COMBAT off and a fight on: RealisticFlip turns nothing,
        // the stick is the game's again, and arm swings count from nothing
        // once it ends.
        const bool calm = flight.fighting && !autoSettings_.inCombat;
        if (!air)
            automaticStickReady_ = false;
        else if (length(want) == 0)
            automaticStickReady_ = true;
        automaticSteering = flips_ && air && automaticStickReady_ && length(want) > 0 && !controls.brake && !calm;
        controls.manualActive = automaticSteering;
        controls.manualAngular = want * flip_.steeringRate();
        if (controls.brake || automatic_.recovering() || calm)
            automaticHands_.reset();
        flight.handMomentum = automaticHands_.update(f, autoSettings_.handThreshold);
        rig_.tilt = automatic_.update(flight, flip.airborne, flip.surface, rig_.yaw, f.seconds, autoSettings_,
                                      controls);
        // Where the spin leaves the player facing is the heading: the yaw
        // takes its turn about the vertical, about the tilt's pivot, so that
        // nothing in view moves, and the tilt keeps the lean alone, level
        // again once landed. Kept in the tilt, the turn was none of the
        // stick's (trackedSwingInput) or of the game's walk, which the
        // camera turned with the view: after a landing every walk went off
        // to the side of the look, a quarter turn to the left all one
        // session ("moving forward would cause me to walk left", October 20).
        if (const float heading = automatic_.takeHeading(); heading != 0) {
            const Vec3 pivot = rig_.pivot;
            rig_.origin += Quat::yaw(rig_.yaw).rotate(pivot) - Quat::yaw(rig_.yaw + heading).rotate(pivot);
            rig_.yaw += heading;
            rig_.tilt = automatic_.orientation();
        }
    } else if (flips_ || controlledFlips_) {
        automatic_.reset();
        automaticHands_.reset();
        rig_.tilt = flip_.update(flip);
        out.controlledFlipControls = controlledFlipAir && flip_.active();
    } else {
        automatic_.reset();
        automaticHands_.reset();
        flip_.reset(f.jump);
        rig_.tilt = {};
    }
    // Standing on the surface: the tracking space turns onto it about the
    // eyes, each frame the short way from where its up is, so a corner's
    // next face turns it on from the wall it is on; back level, what is left
    // is a turn about the vertical, which the tracking space keeps.
    const bool walks = stickValid(f.hands[0]) && std::hypot(f.hands[0].stickX, f.hands[0].stickY) > .2f;
    // Crossing the stick's centre to reverse must not restart the camera
    // transition. A sustained release still returns to the close climb view.
    runIdleSeconds_ = walks ? 0.f : std::min(.1f, runIdleSeconds_ + f.seconds);
    // A hold may also describe ground or a walkable slope. Only wall/ceiling
    // contact may align the camera when the left stick starts moving.
    const bool runSurface = holds && held.y < surfaceEnterCos;
    const bool wallRun = handClimb_ && !ventCrawl && runSurface && stickValid(f.hands[0]) && !f.jump &&
                         (walks || (wallRunning_ && runIdleSeconds_ < .1f));
    if (wallRun && !wallRunning_) {
        // Capture the direction visible BEFORE the wall-floor transition
        // resets the roll. Holding up from upside down must keep going down.
        const Quat runView = length(climbNormal_) > .5f ? climbView_ : rig_.toWorld(f.head).orientation;
        runNormal_ = held;
        // Set only the entry heading. The existing up-to-wall turn below
        // keeps its original axis, speed and placement path after this.
        const Vec3 look = runView.rotate({0, 0, -1}), top = runView.rotate({0, 1, 0});
        const Vec3 along = look - held * dot(look, held);
        const Vec3 ahead = normalized(length(along) > .4f ? along : top - held * dot(top, held));
        runAhead_ = ahead;
        runHeadYaw_ = wallRunHeadYaw(f.head.orientation, 0);
        const Vec3 side = normalized(cross(ahead, held));
        // Backing away keeps the forward-facing view, including on re-entry.
        // Only forward/sideways starts align the view with the stick.
        const Vec3 travel = f.hands[0].stickY < 0 ? ahead :
            normalized(ahead * f.hands[0].stickY + side * f.hands[0].stickX);
        const Quat floor = arc(surfaceTurn_.rotate({0, 1, 0}), held) * surfaceTurn_;
        const Vec3 level = horizontal(floor.conjugate().rotate(travel));
        const Vec3 tracked = horizontal(f.head.orientation.rotate({0, 0, -1}));
        if (joystickRunCamera_ && length(level) > .5f && length(tracked) > .5f) {
            const float yaw = std::atan2(-level.x, -level.z) - std::atan2(-tracked.x, -tracked.z);
            rig_.turn(std::remainder(yaw - rig_.yaw, 2 * pi), f.head.position);
        }
        runYaw_ = rig_.yaw;
    }
    if (wallRun) {
        // Head yaw steers the held stick along the wall; pitch cannot switch
        // its forward direction. Keep corner transport and explicit turns.
        const float headYaw = wallRunHeadYaw(f.head.orientation, runHeadYaw_);
        runAhead_ = arc(runNormal_, held).rotate(runAhead_);
        runAhead_ = Quat::around(held, rig_.yaw - runYaw_ + headYaw - runHeadYaw_).rotate(runAhead_);
        runAhead_ = normalized(runAhead_ - held * dot(runAhead_, held));
        runHeadYaw_ = headYaw;
        runNormal_ = held;
        runYaw_ = rig_.yaw;
        if (joystickRunCamera_)
            wallRoll_.reset();
    }
    wallRunning_ = wallRun;
    if (handClimb_ && !ventCrawl && holds && std::abs(held.y) < .5f) {
        const Vec3 face = normalized(Vec3{held.x, 0, held.z});
        if ((!wallRun || !joystickRunCamera_) && length(climbNormal_) > .5f) {
            // Carry the climbing view around a building's side without an
            // instantaneous quarter-turn or the wall-floor standing view.
            const float remaining = std::atan2(cross(climbNormal_, face).y, dot(climbNormal_, face));
            const float step = std::clamp(remaining, -4.f * f.seconds, 4.f * f.seconds);
            rig_.turn(step, f.head.position);
            climbNormal_ = Quat::yaw(step).rotate(climbNormal_);
        } else {
            climbNormal_ = face;
        }
    } else {
        climbNormal_ = {};
    }
    if (!holds || !standOnWalls_ || (handClimb_ && (!wallRun || !joystickRunCamera_)))
        standing_ = false;
    else if (handClimb_ || surface.crawl ||
             (std::isfinite(surface.speed) && surface.speed < (walks ? wallStrideSpeed : wallStandSpeed)))
        standing_ = true;
    {
        const Quat rest = arc(surfaceTurn_.rotate({0, 1, 0}), standing_ ? held : Vec3{0, 1, 0});
        const float left = 2 * std::atan2(length({rest.x, rest.y, rest.z}), rest.w);
        const Vec3 shift = standing_ ? surface.anchor - feet : Vec3{};
        if (left > 1e-4f) {
            // About the eyes, not the feet: the world turns round the player
            // where he looks from, and his eyes go straight to where they
            // stand on the new floor, as much of the way as the turn goes
            // each frame, so the two end together. Turned about the feet,
            // the eyes swung round an arc as high as they stand - two and a
            // half metres in a sixth of a second, over the player's head.
            const float take = std::min(left, wallTurnRate * f.seconds);
            const Vec3 eyes = rig_.toWorld(f.head).position + standOff_ + headDrop_ - feet;
            const Vec3 from = surfaceShift_ + surfaceTurn_.rotate(eyes);
            const Vec3 to = shift + (rest * surfaceTurn_).rotate(eyes);
            surfaceTurn_ = unit(Quat::around({rest.x, rest.y, rest.z}, take) * surfaceTurn_);
            surfaceShift_ = from + (to - from) * (take / left) - surfaceTurn_.rotate(eyes);
        } else {
            surfaceShift_ += (shift - surfaceShift_) * (1 - std::exp(-f.seconds / surfaceGlideSeconds));
            if (!standing_ && (surfaceTurn_.x != 0 || surfaceTurn_.y != 0 || surfaceTurn_.z != 0)) {
                const float heading = 2 * std::atan2(surfaceTurn_.y, surfaceTurn_.w);
                rig_.origin = feet + Quat::yaw(heading).rotate(rig_.origin - feet);
                rig_.yaw += heading;
                surfaceTurn_ = {};
            }
            if (!standing_ && length(surfaceShift_) < 1e-3f)
                surfaceShift_ = {};
        }
    }
    // Require stable native support so transient combat/dodge poses cannot
    // acquire a crouched camera. Entry never depends on seeing a zip command.
    const Vec3 unplacedHead = rig_.toWorld(f.head).position;
    Vec3 target{};
    if (!(handClimb_ && !standing_ && holds && !ventCrawl && std::abs(held.y) < .5f))
        outwardOffset_ = 0;
    if (ventCrawl && !standing_) {
        // The same close climbing view on a duct floor, wall or ceiling.
        // Height is measured from native support, not the standing headset.
        const float distance = std::clamp(wallDistance_, .25f, .7f);
        const Vec3 alongUp = normalized(Vec3{0, 1, 0} - held * held.y);
        target = held * (distance - dot(unplacedHead - surface.anchor, held));
        if (length(alongUp) > .5f)
            target -= alongUp * std::clamp(f.head.position.y - .65f, 0.f, 1.f);
        surfaceDepth_ = 0;
    } else if (handClimb_ && !standing_ && holds && std::abs(held.y) < .5f) {
        // Keep the horizon upright and crouch beside the facade, hands within
        // touching distance. This shifts the tracking space, never the collider.
        const Vec3 alongUp = normalized(Vec3{0, 1, 0} - held * held.y);
        const float lower = std::clamp(f.head.position.y - .9f, 0.f, .7f);
        outwardOffset_ += std::clamp(.15f * outwardCrawl_ - outwardOffset_,
                                    -.45f * f.seconds, .45f * f.seconds);
        const float distance = wallDistance_ + outwardOffset_;
        target = held * (distance - dot(unplacedHead - surface.anchor, held)) - alongUp * lower;
        surfaceDepth_ = 0;
    } else if (onSurface && !standing_) {
        const float height = dot(unplacedHead - feet, away);
        surfaceSeconds_ = onSurface_ ? surfaceSeconds_ + f.seconds : 0.f;
        const float wanted =
            (surfaceSeconds_ < surfaceSettleSeconds ? wallClearance : minWallClearance) - height;
        surfaceDepth_ = std::max(onSurface_ ? surfaceDepth_ : 0.f, wanted);
        target = away * surfaceDepth_;
        out.surfaceHeight = height;
    } else {
        surfaceDepth_ = 0;
    }
    onSurface_ = onSurface;
    standOff_ += (target - standOff_) * (1 - std::exp(-f.seconds / standOffSeconds));
    out.onSurface = onSurface;
    out.standOff = standOff_;
    if (onSurface)
        out.surfaceClearance = dot(unplacedHead + standOff_ - feet, away);
    // The head never goes through what is over the player: inside a vent or a
    // duct one placed at his own eye height over the floor is out through the
    // roof. Worked out here in the level frame, where up is the world's; the
    // surface turn below carries it onto a wall's own normal, so a player
    // standing on a wall is held off its roof by the same rule.
    Vec3 drop{};
    if (headroom_ > 0) {
        const float height = dot(unplacedHead + standOff_ - feet, {0, 1, 0});
        const float room = std::max(headroom_ - headClearance, leastHeadroom);
        if (height > room)
            drop.y = room - height;
    }
    headDrop_ += (drop - headDrop_) * (1 - std::exp(-f.seconds / standOffSeconds));
    // Back to the player's own head once there is nothing left of it: an
    // exponential never quite arrives, and two millimetres is not a drop.
    if (drop.y == 0 && std::abs(headDrop_.y) < .002f)
        headDrop_ = {};
    out.headDrop = -headDrop_.y;
    Rig placed{rig_.origin + standOff_ + headDrop_, rig_.yaw, rig_.tilt, rig_.pivot};
    const bool turned = surfaceTurn_.x != 0 || surfaceTurn_.y != 0 || surfaceTurn_.z != 0;
    if (turned || length(surfaceShift_) > 0) {
        // The level placement, turned about the feet and moved onto the
        // surface, as one tracking space (its tilt about its origin).
        const Quat yaw = Quat::yaw(rig_.yaw);
        const Vec3 pivot = rig_.pivot - rig_.tilt.rotate(rig_.pivot);
        placed.origin = feet + surfaceShift_ + surfaceTurn_.rotate(placed.origin - feet + yaw.rotate(pivot));
        placed.tilt = unit(yaw.conjugate() * surfaceTurn_ * yaw * rig_.tilt);
        placed.pivot = {};
    }
    {
        // The facade camera's 4 rad/s corner turn, extended to every surface
        // orientation. Transport the whole neutral frame by the shortest arc;
        // a floor-to-shaft edge must pitch the view as well as yaw it.
        const Vec3 toward = Quat::yaw(rig_.yaw).conjugate().rotate(-held);
        Quat rest = ventCrawl ? arc(ventTurn_.rotate(ventForward_), toward) : ventTurn_.conjugate();
        if (rest.w < 0) rest = {-rest.x, -rest.y, -rest.z, -rest.w};
        const float angle = 2 * std::atan2(length({rest.x, rest.y, rest.z}), rest.w);
        if (angle > 1e-5f)
            ventTurn_ = unit(Quat::around({rest.x, rest.y, rest.z}, std::min(angle, 4.f * f.seconds)) *
                             ventTurn_);
        else if (!ventCrawl)
            ventTurn_ = {};
        const Pose before = placed.toWorld(f.head);
        placed.tilt = unit(ventTurn_ * placed.tilt);
        placed.origin += before.position - placed.toWorld(f.head).position;
    }
    if (!holds || f.jump)
        wallRoll_.reset();
    const bool rollView = handClimb_ && holds && !standing_ && !f.jump &&
                          (std::abs(held.y) < .5f || ventCrawl);
    // Keep an existing wall orientation, but do not interpret two gripping
    // wrists as a new roll while the body turns or rests with its back out.
    // Suspending the gesture captures a fresh neutral on the wall-facing return.
    const bool rollAllowed =
        rollView && !walks && (ventCrawl || ((wallHands_ & 3u) == 3u && outwardCrawl_ <= .001f));
    const float rollAngle = wallRoll_.update(rollAllowed, f);
    if (rollView) {
        const Pose before = placed.toWorld(f.head);
        const Vec3 rollAxis = ventCrawl ? placed.orientation().rotate(ventForward_) :
                             length(climbNormal_) > .5f ? -climbNormal_ : -held;
        const Quat roll = Quat::around(rollAxis, rollAngle);
        const Quat yaw = Quat::yaw(placed.yaw);
        placed.tilt = unit(yaw.conjugate() * roll * yaw * placed.tilt);
        placed.origin += before.position - placed.toWorld(f.head).position;
        out.wallRoll = rollAngle;
        out.wallRotate = wallRoll_.engaged();
    }
    // Solid hands push the tracking placement away from a building. Grip
    // locomotion still reads physical motion relative to the headset.
    // Place the whole tracked space, including hands, before solid palms and
    // head collision. Neutral-stick momentum runs must not keep the 25 cm
    // crawling view while a leaning running body is being drawn there.
    const Vec3 runVelocity = runViewVelocity_ - held * dot(runViewVelocity_, held);
    const float runSpeed = finite(runVelocity) ? length(runVelocity) : 0.f;
    const bool runView = runViewEnabled_ && handClimb_ && holds && std::abs(held.y) < .5f &&
        !ventCrawl && !f.jump && !runViewSupports_ && runSpeed > .25f &&
        ((wallRun && joystickRunCamera_) || runSpeed > (runViewActive_ ? wallStandSpeed : 3.f));
    Vec3 runOffset{};
    if (runView) {
        const float vertical = std::abs(dot(runVelocity / runSpeed,
            normalized(Vec3{0, 1, 0} - held * held.y)));
        // The wall-standing view brings the aligned pelvis closer to the facade.
        // Give joystick runs extra room without changing their viewing angle.
        const float room = wallRun && joystickRunCamera_
                               ? runCameraDistance_
                               : .75f + (momentumView_.distance - .75f) * (1 - vertical);
        runOffset = held * (room - dot(placed.toWorld(f.head).position - surface.anchor, held));
    }
    runViewOffset_ += (runOffset - runViewOffset_) * (1 - std::exp(-f.seconds / .18f));
    if (!runView && length(runViewOffset_) < .001f) runViewOffset_ = {};
    runViewActive_ = runView;
    placed.origin += runViewOffset_;
    // A cosmetic bank around the tracked eyes, only during momentum runs.
    // Keep it out of the stored climb heading and the joystick body-view turn.
    const Pose unbankedHead = placed.toWorld(f.head);
    const bool bankSurface = runView && !(wallRun && joystickRunCamera_) &&
                             (!walks || (wallRun && !joystickRunCamera_)) && !standing_;
    float wantedBank = 0;
    if (bankSurface && runCameraTilt_) {
        const Vec3 travel = runVelocity / runSpeed;
        const Vec3 worldUp = normalized(Vec3{0, 1, 0} - held * held.y);
        const float vertical = std::abs(dot(travel, worldUp));
        Vec3 above = worldUp - travel * dot(worldUp, travel);
        const Vec3 bodyUp = normalized(held + above * momentumView_.bank);
        const float lean = .34f - .04f * vertical;
        const Vec3 chest = Quat::around(cross(held, travel),
            momentumView_.lean * (1 - vertical) + .95f * vertical).rotate(
            bodyUp * std::cos(lean) + travel * std::sin(lean));
        const Vec3 look = unbankedHead.orientation.rotate({0, 0, -1});
        const Vec3 headUp = unbankedHead.orientation.rotate({0, 1, 0});
        const Vec3 a = normalized(headUp - look * dot(headUp, look));
        const Vec3 b = normalized(chest - look * dot(chest, look));
        if (length(a) > .5f && length(b) > .5f) {
            const float roll = std::atan2(dot(cross(a, b), look), dot(a, b));
            const float limit = std::abs(momentumView_.tilt);
            wantedBank = std::clamp(roll, -limit, limit) *
                         (momentumView_.tilt < 0 ? -1.f : 1.f) * (1 - vertical * vertical);
        }
    }
    if (!bankSurface) runCameraBank_ = 0;
    else runCameraBank_ += (wantedBank - runCameraBank_) * (1 - std::exp(-f.seconds / .25f));
    if (std::abs(runCameraBank_) < .00001f) runCameraBank_ = 0;
    if (runCameraBank_ != 0) {
        const Quat roll = Quat::around(unbankedHead.orientation.rotate({0, 0, -1}), runCameraBank_);
        const Quat yaw = Quat::yaw(placed.yaw);
        placed.tilt = unit(yaw.conjugate() * roll * yaw * placed.tilt);
        placed.origin += unbankedHead.position - placed.toWorld(f.head).position;
    }
    const bool pressing = handClimb_ && holds && !standing_ && !wallRun &&
                          (ventCrawl || std::abs(held.y) < .5f) && !f.jump &&
                          (surface.speed < 3.f || f.hands[0].squeeze > .35f || f.hands[1].squeeze > .35f);
    std::array<Pose, 2> rawGrips;
    std::array<bool, 2> tracked;
    for (unsigned i = 0; i < 2; ++i) {
        rawGrips[i] = placed.toWorld(f.hands[i].grip);
        tracked[i] = handValid(f.hands[i]);
    }
    out.handPush = handCollision_.update(f.seconds, pressing, placed.toWorld(f.head), rawGrips, tracked);
    placed.origin += out.handPush;
    // A blow the guard stopped knocks the view back a little, and it comes home (Recoil). The world's "back"
    // is not the way on a surface the view stands on or the player is held on, so there a kick in flight
    // stops pulling and the view eases home; the eyes' clearance below sees the placement as it is with it.
    out.recoil = recoil_.update(f.seconds, !holds && !standing_);
    placed.origin += out.recoil;
    // The eyes out of what the world is built of (HeadClearance), and the
    // hands, the webs and the body with them: they stay where the eyes see
    // them.
    if (finite(bodyCentre_)) {
        const bool closeClimb = handClimb_ && holds && !standing_ && (std::abs(held.y) < .5f || ventCrawl);
        out.headPush = clearance_.update(f.seconds, bodyCentre_, placed.toWorld(f.head).position, closeClimb);
        placed.origin += out.headPush;
    }
    out.standing = standing_;
    out.joystickWallRun = wallRun;
    out.viewTilt = std::acos(std::clamp(surfaceTurn_.rotate({0, 1, 0}).y, -1.f, 1.f));
    out.standUp = surfaceTurn_.rotate({0, 1, 0});
    out.floor = surfaceShift_;
    out.flipTilt = rig_.tilt;
    out.active = true;
    out.releaseWebs = longBreak || pendingRecenter_ || buttonsChanged_;
    pendingRecenter_ = buttonsChanged_ = false;
    out.predictedDisplayTime = f.predictedDisplayTime;
    out.anchor = feet;
    out.swing = trackedSwingInput(f, placed, triggerWebs_);
    const bool holdingGrip = (handValid(f.hands[0]) && f.hands[0].squeeze > .35f) ||
                             (handValid(f.hands[1]) && f.hands[1].squeeze > .35f);
    const bool physicalClimb = pressing && !walks && holdingGrip;
    if (out.releaseWebs) climbTrackingSet_ = false;
    if (physicalClimb && !climbTrackingSet_) {
        climbTrackingHead_ = f.head.position;
        climbTrackingSet_ = true;
    } else if (!physicalClimb && climbTrackingSet_) {
        // Both hands' grips are sent from this reference (wallClimbInput),
        // so it goes back to the head no faster than a slow reach: let go
        // at once, every hand jumped by the head's travel since the hold,
        // in one frame a hand speed that could zip a held web or land a blow.
        const Vec3 back = f.head.position - climbTrackingHead_;
        const float step = .5f * std::clamp(f.seconds, 0.f, .1f);
        if (!finite(back) || length(back) <= step)
            climbTrackingSet_ = false;
        else
            climbTrackingHead_ += back * (step / length(back));
    }
    if (climbTrackingSet_) {
        out.climbTracking = true;
        for (unsigned i = 0; i < 2; ++i) {
            out.climbGrips[i] = f.hands[i].grip.position - climbTrackingHead_;
            out.climbHold[i] = handValid(f.hands[i]) ? std::clamp(f.hands[i].squeeze, 0.f, 1.f) : 0.f;
        }
    }
    // Controlled mode reserves the left stick even while its angle is held.
    // Airborne A belongs to its toggle rather than the game's jump.
    if (automaticSteering || out.controlledFlipControls)
        out.swing.move = {};
    if (controlledFlipAir)
        out.swing.jump = false;
    // The game takes the stick as the player stands, level; the swing takes
    // it as they see it: on a wall they stand on, along that wall.
    const Vec3 levelMove = out.swing.move;
    if (turned)
        out.swing.move = surfaceTurn_.rotate(levelMove);
    if (wallRun) {
        const Vec3 side = normalized(cross(runAhead_, held));
        out.swing.move =
            walks ? limited(runAhead_ * f.hands[0].stickY + side * f.hands[0].stickX, 1) : Vec3{};
    }
    if (out.releaseWebs)
        for (auto& hand : out.swing.hands)
            hand.tracked = hand.lost = false;
    const auto head = placed.toWorld(f.head);
    out.head = worldPose(head);
    out.headPose = head;
    out.gazeValid = f.gazeValid && validTrackedPose(f.gaze);
    if (out.gazeValid)
        out.gazePose = placed.toWorld(f.gaze);
    if (handClimb_ && holds && (!wallRun || !joystickRunCamera_))
        climbView_ = unbankedHead.orientation;
    for (unsigned i = 0; i < 2; ++i) {
        // DODGE TUMBLE: the eyes alone turn about the head (viewTurn).
        const Pose eye = placed.toWorld(f.eyes[i].pose);
        const bool tumbling = viewTurn_.x != 0 || viewTurn_.y != 0 || viewTurn_.z != 0;
        out.eyes[i] =
            worldPose(tumbling ? Pose{head.position + viewTurn_.rotate(eye.position - head.position),
                                      viewTurn_ * eye.orientation}
                               : eye);
        out.fovs[i] = f.eyes[i].fov;
        if (handValid(f.hands[i])) {
            // The mesh's fingers point along -Z. A controller's grip pose is
            // angled along its handle; its aim pose supplies the pointing axis.
            Pose hand{f.hands[i].grip.position, f.hands[i].aim.orientation};
            out.hands[i] = placed.toWorld(hand);
            out.grips[i] = placed.toWorld(f.hands[i].grip);
            const Vec3 stop = handCollision_.correction(i, out.grips[i]);
            out.grips[i].position += stop;
            out.hands[i].position += stop;
            out.swing.hands[i].aim.position += stop;
        }
    }
    out.wallTouches = handCollision_.contacts(out.grips);
    // Existing native input bridge uses these bits for W/A/S/D/Space, the
    // virtual Xbox controller the stick itself. Rotate head-relative movement
    // into the stock camera's horizontal axes.
    //
    // Horizontal holds while the player stands on the ground: his intent is
    // level and so are the axes. On the game's own crawl neither is, and the
    // axes are the crawl's own: it takes its stick along its camera's look
    // laid onto the surface - or, where the camera faces the surface too
    // squarely for that (crawlLook), along the camera's up laid onto it - and
    // the surface's own right of that. Measured in the game on a building's
    // face with its camera turned seven ways (October 15): 24 degrees off on
    // average. The level axes this replaces (the camera's level look laid
    // onto the wall) were 42 off, and turned a push right round, 85 to 161
    // degrees, wherever the camera stood beside the player on the wall - as
    // it does in a vent's narrow shaft, where the player of October 14 pushed
    // up it and crawled sideways and down (half his pushes there under a
    // metre a second, against the crawl's 2.6). His intent goes onto the
    // surface as the view stands him on it, or as it would if it did.
    Vec3 ahead = gameForward, side = cross(gameForward, {0, 1, 0});
    Vec3 move = levelMove;
    if (surface.crawl && holds && finite(cameraForward) && finite(cameraUp)) {
        const Vec3 look = cameraForward - held * dot(cameraForward, held);
        const Vec3 top = cameraUp - held * dot(cameraUp, held);
        const Vec3 along = length(look) > crawlLook ? look : top;
        if (length(along) > 1e-3f) {
            ahead = normalized(along);
            side = cross(ahead, held);
            Vec3 meant;
            if (ventCrawl) {
                // Forward is toward the crown of the prone view, along its
                // floor, rather than straight into the surface it looks at.
                const Vec3 local = Quat::yaw(placed.yaw).conjugate().rotate(levelMove);
                const Vec3 right = cross(ventForward_, {0, 1, 0});
                const Quat crawlFrame = arc(placed.orientation().rotate(ventForward_), -held) *
                                        placed.orientation();
                meant = crawlFrame.rotate(right * dot(local, right) +
                                          Vec3{0, 1, 0} * dot(local, ventForward_));
                out.swing.move = meant;
            } else {
                meant = (standing_ ? surfaceTurn_ : arc({0, 1, 0}, held)).rotate(levelMove);
            }
            move = meant - held * dot(meant, held);
        }
    }
    const float forward = dot(move, ahead), right = dot(move, side);
    out.walkRight = right;
    out.walkForward = forward;
    out.walkForwardAxis = ahead;
    out.walkRightAxis = side;
    if (forward > .3f)
        out.nativeKeys |= 1u << 0;
    if (right < -.3f)
        out.nativeKeys |= 1u << 1;
    if (forward < -.3f)
        out.nativeKeys |= 1u << 2;
    if (right > .3f)
        out.nativeKeys |= 1u << 3;
    if (f.jump && !controlledFlipAir)
        out.nativeKeys |= 1u << 4;
    // Kept from the feet: a recenter keeps the head where it was, stand-off
    // apart, and its heading as it stands, a flip's tilt aside.
    lastHead_ = {unplacedHead, Quat::yaw(rig_.yaw) * f.head.orientation};
    lastFeet_ = feet;
    lastTime_ = f.predictedDisplayTime;
    wasActive_ = true;
    return out;
}
} // namespace spidy
