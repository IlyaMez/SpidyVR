#pragma once
#include "math.hpp"
#include <cstdint>

namespace spidy {
// How long the last eye image stays on show while the game delivers no newer
// one. A frame submitted without an image is a black flash in the headset;
// with 150 ms, stretches where the game rendered the eyes a quarter as often
// flashed black up to 19 times a second (October 5). The runtime reprojects a
// held image by head rotation, as it does for any late frame.
constexpr uint64_t imageHoldMs = 1000;
// Movement requires a recent new image. A session that once displayed an
// image must not keep driving controls after the game stops delivering them,
// but a stutter must not drop the webs either.
constexpr uint64_t controlHoldMs = 500;
inline bool recentPresentation(uint64_t lastNewImageMs, uint64_t nowMs) {
    return lastNewImageMs && nowMs >= lastNewImageMs && nowMs - lastNewImageMs <= controlHoldMs;
}
// What a submitted headset frame showed.
// stereoScreen: the game screen with a scene's own two eye images on it.
enum class Presentation : uint32_t { none = 0, immersive = 1, flat = 2, gameScreen = 3, stereoScreen = 4 };
// Pause menus and hint cards, cutscenes, finishers, death and loading give the
// tracked rig no gameplay camera. The headset then shows the game's presented
// frame on a virtual screen; before the sixth build of October 5 it showed
// nothing, which is black. The last immersive image stays up for
// screenDelayMs first, so a late camera sample does not flash the screen.
constexpr uint64_t screenDelayMs = 250;
// The player's body goes back to the game's pose this long after play's last
// camera, so the screen finds Spider-Man whole. Left to the body command's own
// end and a quarter of a second's blend, as until December 30, he had no head
// for the first third of a second of every scene.
constexpr uint64_t bodyHoldMs = 150;
class GameScreen {
  public:
    // Once per headset frame: true while the game's camera belongs on the screen.
    bool update(bool gameplay, uint64_t nowMs) {
        entered_ = false;
        if (gameplay) {
            closed_ = showing_ = false;
            return false;
        }
        if (!closed_) {
            closed_ = true;
            closedMs_ = nowMs;
        }
        if (!showing_ && nowMs >= closedMs_ && nowMs - closedMs_ >= screenDelayMs)
            showing_ = entered_ = true;
        return showing_;
    }
    // The update that put the screen up: place it in front of the viewer.
    bool entered() const {
        return entered_;
    }
    // Since when there has been no gameplay, milliseconds; 0 while there is.
    uint64_t closedFor(uint64_t nowMs) const {
        return closed_ && nowMs > closedMs_ ? nowMs - closedMs_ : 0;
    }
    // Gameplay ended and the screen is not up yet: keep the last image.
    bool holding() const {
        return closed_ && !showing_;
    }
    void reset() {
        *this = {};
    }

  private:
    uint64_t closedMs_{};
    bool closed_{}, showing_{}, entered_{};
};
// Whether the player's own camera is at work. In play it takes its place every
// frame. As the last shot of a scene ends it does so once, ready to go on from
// there: VR play opened for a tenth of a second on that and the game's screen
// came back (December 30).
class PlayerCamera {
  public:
    static constexpr double gapSeconds = .1, aloneSeconds = .05;
    // Once per headset frame. count: the times it has taken its place so far;
    // at: when a camera last did, his or a scene's, seconds; now: the same
    // clock. True in play.
    bool update(uint64_t count, double at, double now) {
        if (!seen_ || count < count_) {
            run_ = 0;
        } else if (count > count_) {
            const uint64_t more = count - count_;
            run_ = at - at_ > gapSeconds ? more : run_ + more;
            at_ = at;
        }
        seen_ = true;
        count_ = count;
        return run_ >= 2 && now >= at_ && now - at_ < gapSeconds;
    }
    // It took its place, a frame or three, and stopped.
    bool alone(double now) const {
        return run_ && run_ <= 3 && now - at_ >= aloneSeconds;
    }

  private:
    uint64_t count_{}, run_{};
    double at_{};
    bool seen_{};
};
// The hero looks something over: a picture on a wall, papers on a desk, each
// of them in his hands. All of it is one state of his (game_player::examines),
// but as he lays a thing back the player's own camera is at work for a second
// before the desk's is there again, and the headset went from the screen into
// the world and back (MJ in an office, December 30). The screen stays as long
// as he is in that state, for mostMs of the player's camera at a time: more of
// it than that is play.
class Examining {
  public:
    static constexpr uint64_t mostMs = 3000;
    // Whether the hero's state matters now: the player's camera is at work
    // right after a scene's, and he has been examining since.
    bool asks(bool playersCamera) const {
        return playersCamera && since_;
    }
    // Once per headset frame. True while the player's camera is no play yet.
    bool update(bool playersCamera, bool examines, uint64_t nowMs) {
        if (!playersCamera) {
            since_ = true;
            sceneMs_ = nowMs;
            return false;
        }
        since_ = since_ && examines && nowMs - sceneMs_ <= mostMs;
        return since_;
    }

  private:
    uint64_t sceneMs_{};
    bool since_{};
};
// A scene's last shot can stay up until the player gives the game's controls
// something to do: chapters with Peter, MJ and Miles open like that. On a
// monitor the character stands there to be walked on; in the headset it was a
// picture on a screen that nothing ended (December 30, F.E.A.S.T.). A push of
// the game's camera stick lets it go, half of the stick's way for 0.1 s being
// enough, and moves nobody. Two signs of it:
// - the player's camera took its place and stopped (PlayerCamera::alone):
//   pushed once the shot has come to rest, so it is seen to its end, or
//   longestMs after it did;
// - a shot out of play (the drop from a vent into a hall, December 30) leaves
//   his camera out altogether: the hero just waits for the player, as he
//   does in play and in no scene (game_player::waits), while the picture
//   rests. Pushed after waitMs of that: a shot of play that only shows him
//   something ends by itself.
class HeldShot {
  public:
    static constexpr uint64_t restMs = 150, longestMs = 2500, waitMs = 1000, pushMs = 120, againMs = 1000;
    static constexpr unsigned most = 3;
    static constexpr float still = .01f, push = .7f;
    // Once per headset frame. alone, waits: the two signs, in a scene whose
    // time runs. eye, ahead: the picture's camera. True while the camera
    // stick is to be pushed.
    bool update(bool alone, bool waits, Vec3 eye, Vec3 ahead, uint64_t nowMs) {
        if (!alone && !waits) {
            holds_ = alone_ = false;
            pushed_ = 0;
            return false;
        }
        const bool rests = holds_ && length(eye - eye_) <= still && length(ahead - ahead_) <= still;
        if (alone && !alone_)
            aloneMs_ = nowMs;
        if (!rests) {
            restsMs_ = nowMs;
            eye_ = eye;
            ahead_ = ahead;
        }
        holds_ = true;
        alone_ = alone;
        if (pushed_ && nowMs - pushMs_ < pushMs)
            return true;
        const uint64_t rested = nowMs - restsMs_;
        const bool ended = alone ? rested >= restMs || nowMs - aloneMs_ >= longestMs : rested >= waitMs;
        if (!ended || pushed_ >= most || (pushed_ && nowMs - pushMs_ < againMs))
            return false;
        pushMs_ = nowMs;
        shots_ += !pushed_++;
        return true;
    }
    // Shots pushed on so far.
    uint64_t shots() const {
        return shots_;
    }

  private:
    uint64_t aloneMs_{}, restsMs_{}, pushMs_{}, shots_{};
    Vec3 eye_{}, ahead_{};
    unsigned pushed_{};
    bool holds_{}, alone_{};
};
// A scene the game plays on the game screen (a cutscene, a finisher, a death)
// is shown there in stereo: the game renders it once for each eye. Its time
// runs. In a pause menu and on a hint card the game's frames take no game
// time, and the menu is drawn only into the game's own frame: those keep it.
constexpr uint64_t sceneHoldMs = 200;
// A scene shown in stereo needs the HUD's panel on its screen, which carries
// the subtitles there. One that has gone this long without it stays flat.
constexpr uint64_t scenePanelMs = 1000;
class SceneClock {
  public:
    // Once per headset frame, with whether the game's last frame took game
    // time: true while such a frame is no older than sceneHoldMs.
    bool running(bool advancing, uint64_t nowMs) {
        if (advancing) {
            tickMs_ = nowMs;
            ticked_ = true;
        }
        return ticked_ && nowMs >= tickMs_ && nowMs - tickMs_ <= sceneHoldMs;
    }

  private:
    uint64_t tickMs_{};
    bool ticked_{};
};
// The game's world standing still on its screen: stopped by the game itself,
// until it gets the button one of its lines asks for (a new game's first
// swing) or a hint card is dismissed, or by a menu the player opened. The
// clock stops alike for both, and what the game asked for before a menu still
// stands in it. A menu is told by what opens one: the pause menu's first page
// built, or the game's Back sent (its map, and what is beside it), within
// menuMs before the stop. A page built in a stop is a menu as well; a Back
// sent in one is not, since the first swing's stop takes no such press.
class WorldStop {
  public:
    static constexpr uint64_t menuMs = 1500;
    // Once per headset frame. `running`: the world goes on (SceneClock).
    // `pages`: the pause menu's first pages built so far. `back`: the game's
    // Back goes out now. True while the game itself has stopped its world.
    bool update(bool running, uint64_t pages, bool back, uint64_t nowMs) {
        const bool page = seen_ && pages != pages_;
        pages_ = pages;
        seen_ = true;
        if (running) {
            // A menu left: what opened it says nothing about the next stop.
            if (menu_)
                opened_ = false;
            stopped_ = menu_ = false;
        }
        if (page || (running && back)) {
            openedMs_ = nowMs;
            opened_ = true;
        }
        if (running)
            return false;
        if (!stopped_) {
            stopped_ = true;
            menu_ = opened_ && nowMs - openedMs_ <= menuMs;
        }
        menu_ = menu_ || page;
        return !menu_;
    }

  private:
    uint64_t pages_{}, openedMs_{};
    bool seen_{}, opened_{}, stopped_{}, menu_{};
};
// One stretch of a scene's stereo eyes on the screen: whether to go on asking
// the game for them.
class ScenePanel {
  public:
    // Once per headset frame. `scene`: a scene plays on the screen. `panel`:
    // the HUD's panel was on the stereo screen just now. False once a stretch
    // has had none for scenePanelMs, until the scene or the screen has gone.
    bool wanted(bool scene, bool panel, uint64_t nowMs) {
        if (!scene) {
            started_ = flat_ = false;
            return false;
        }
        if (!started_ || panel || nowMs < sinceMs_) {
            started_ = true;
            sinceMs_ = nowMs;
        } else if (nowMs - sinceMs_ > scenePanelMs) {
            flat_ = true;
        }
        return !flat_;
    }

  private:
    uint64_t sinceMs_{};
    bool started_{}, flat_{};
};
// The viewer's eye distance, metres, from the two tracked eyes; the usual
// 64 mm when they say none a person has.
inline float eyeDistance(Vec3 left, Vec3 right) {
    const float d = length(right - left);
    return std::isfinite(d) && d >= .05f && d <= .08f ? d : .064f;
}
// A level virtual screen `distance` ahead of the head, facing it. Only the
// head's heading counts, so a tilted head does not tilt the screen.
inline Pose screenAhead(const Pose& head, float distance = 2.5f) {
    const Vec3 forward = head.orientation.rotate({0, 0, -1}), up = head.orientation.rotate({0, 1, 0});
    Vec3 heading{forward.x, 0, forward.z};
    // Looking straight up or down, the top of the head points along the heading.
    if (length(heading) < .1f)
        heading = forward.y < 0 ? Vec3{up.x, 0, up.z} : Vec3{-up.x, 0, -up.z};
    heading = normalized(heading);
    if (length(heading) < .5f)
        heading = {0, 0, -1};
    return {head.position + heading * distance, Quat::yaw(std::atan2(-heading.x, -heading.z))};
}
} // namespace spidy
