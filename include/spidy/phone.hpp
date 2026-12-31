#pragma once
#include "gadget_wheel.hpp"
#include "math.hpp"
#include "phone_model.hpp"
#include "tracking.hpp"
#include "vertex.hpp"
#include <array>
#include <cstdint>
#include <string>
#include <vector>

// Spidy's phone (the player, October 17: "an overlay of something that looks
// like a flat phone screen ... I can start stop go back a track and auto play
// music"; December 31: "make it a real ingame object in my hand"). Drawn from
// a back pocket, it is in the hand that drew it (Phone): a body of the game's
// own world, the hero's fingers round it (native_phone.hpp), or without his
// body one drawn over the eyes (appendPhone); its screen is painted for both
// (phone_screen.hpp). The stick picks a button, A presses it, B puts the
// phone away. The music goes on with the phone away. Songs are the files in
// the Music folder beside the launcher (phone_music.hpp).
namespace spidy {
enum class PhoneButton : int { previous, play, next, autoplay };
constexpr int phoneButtons = 4;
// The phone's screens: its home and the apps that have one (the player,
// October 17: "a home screen with apps on it ... look more like the fnsm app
// from the 2nd game").
enum class PhoneScreen : int { home, music, gear };
// The apps on the home screen, two by two: music and the game's menu, gear
// and the camera under them. The menu and the camera have no screen of their own: each
// puts the phone away and opens the game's own. MENU is the game's Back, its
// menu of the map, suits and skills (the user, October 23: "lets move the
// menu we open with x to the phone"; a tap of X was it until then, and MENU
// took the place of MAP, a screen of hideouts that said COMING SOON). CAMERA
// is its D-pad up, its camera (hantop, October 22, for the research stations
// that ask for photos: "add a camera option to the in-game phone"). VR play
// has no Back or D-pad up of its own.
constexpr int phoneApps = 4, phoneMenuApp = 1, phoneCameraApp = 3;
// The controllers while the phone is out, as steps: the stick pushed one way
// (x: -1 left, 1 right; y: -1 down, 1 up), A, B, and the volume from the
// triggers, a pull of the left one a step down and of the right one a step up
// (the player, October 17: "left trigger for down and right trigger for up").
// Each counts once until let go. Each opening counts everything as held, so
// the press that opened the phone does nothing.
class PhoneControls {
  public:
    static constexpr float pulled = .6f, released = .3f, pushed = .6f, centred = .3f;
    struct Event {
        int x{}, y{};
        bool pressed{}; // A
        bool closed{};  // B
        int volume{};   // -1 a step down, 1 a step up
    };
    // stick: -1 to 1 each way. a, b: held now. triggers: 0 to 1.
    Event update(float stickX, float stickY, bool a, bool b, float leftTrigger = 0, float rightTrigger = 0);
    void reset() {
        aHeld_ = bHeld_ = stickHeld_ = leftHeld_ = rightHeld_ = true;
    }

  private:
    bool aHeld_ = true, bHeld_ = true, stickHeld_ = true, leftHeld_ = true, rightHeld_ = true;
};
// Where the phone's buttons are on its screens, for the painter
// (phone_screen.hpp) and for a finger that touches one (PhoneTouch):
// millimetres from the screen's top left, right and down.
struct PhoneArea {
    float x{}, y{}, w{}, h{};
    bool has(float px, float py, float more = 0) const {
        return px >= x - more && px <= x + w + more && py >= y - more && py <= y + h + more;
    }
};
namespace phone_layout {
constexpr float across = 2000 * phone_model::screenHalfWidth, down = 2000 * phone_model::screenHalfHeight;
PhoneArea app(int index);            // an app's tile on the home screen
PhoneArea song();                    // what plays, under them
PhoneArea music(PhoneButton button); // MUSIC's buttons
PhoneArea volume();                  // its volume's bar
PhoneArea gear(int row);             // GEAR's rows, 0 to PhoneUi::gearShown - 1
PhoneArea back();                    // an app's way home, top left
} // namespace phone_layout
// The other hand's index finger on the screen (December 31: "make it a real
// ingame object in my hand"; whoever holds a phone taps it). From its tip in
// the phone's own frame (phone_model.hpp), as the hero's hands are in the
// picture (native_phone::finger). It touches where it goes through the glass
// from the front, between two looks at it too: a quick poke takes one. One
// that comes from behind or past an edge does not, and one that touches is
// off the glass again before it touches anew. A press is a finger that comes
// down on the glass: a hand on its way past the phone goes along it, and
// presses nothing (December 31: one let down to the side took the game's
// camera out).
class PhoneTouch {
  public:
    // Metres over the glass. A finger that comes at a slant touches with its
    // pad, some millimetres before its tip does.
    static constexpr float touches = .005f, lifts = .012f, nears = .035f, through = -.06f, beside = .01f;
    // Its way is that of a point it draws after it, `leash` behind: into the
    // glass at least `steep` times what it goes along it is down on it. One
    // that touched along it, or lay just over it before, still is where it goes
    // on into it within `stays` of there.
    static constexpr float leash = .006f, steep = .5f, stays = .006f;
    struct Event {
        bool over{}; // the glass is under it, and near
        bool down{}; // it presses now
        bool held{}; // it is on the glass, pressing or not
        float x{}, y{}; // where, as phone_layout has it; lifted off again, where it was last on it
    };
    // seen: whether the tip is known now.
    Event update(bool seen, Vec3 tip);
    // Whether a hand with its tip there is about to touch it, and is to point: within a hand's breadth of the screen
    // and in front of it. already: it points, and does until a little further off.
    static bool reaching(Vec3 tip, bool already);
    void reset() {
        known_ = front_ = held_ = waits_ = false;
    }

  private:
    bool known_{}, front_{}, held_{}; // it was seen, in front of the glass, on it
    bool waits_{};                    // on it, and may yet press
    Vec3 was_{}, after_{};            // where it was, and the point it draws after it
    float x_{}, y_{};                 // where it was on the glass last
    float fromX_{}, fromY_{};         // where it came onto it
};
// What the phone's screens make of those steps. On the home screen the stick
// goes from app to app the way it is pushed and A opens one, B puts the phone
// away; in an app B goes home. In MUSIC the stick goes from button to button
// and A presses one; in GEAR up and down scroll the list. A on MENU or CAMERA
// puts the phone away, each its own action.
enum class PhoneAction : int { none, close, previous, play, next, autoplay, camera, menu };
class PhoneUi {
  public:
    // Rows GEAR shows at once.
    static constexpr int gearShown = 6;
    // gearRows: how many rows GEAR has now.
    PhoneAction update(const PhoneControls::Event& e, int gearRows);
    // The finger: near a button it picks it, down on one it presses it, as the
    // stick and A do; what plays opens MUSIC, an app's name goes home. Down on
    // the volume's bar and drawn along it, it sets the volume (`volume`,
    // percent; -1 where it does not); up and down GEAR's list it moves that.
    // pressed: it pressed something.
    struct Touched {
        PhoneAction action = PhoneAction::none;
        bool pressed{};
        int volume = -1;
    };
    Touched touch(const PhoneTouch::Event& e, int gearRows);
    PhoneScreen screen() const {
        return screen_;
    }
    int app() const {
        return app_;
    }
    PhoneButton button() const {
        return button_;
    }
    int gearTop() const {
        return gearTop_;
    }
    // Each opening starts on the home screen, MUSIC picked.
    void reset() {
        screen_ = PhoneScreen::home;
        app_ = 0;
        button_ = PhoneButton::play;
        gearTop_ = 0;
        sliding_ = drawing_ = false;
    }

  private:
    // The app picked opened, the button picked pressed.
    PhoneAction open();
    PhoneAction press() const;
    PhoneScreen screen_ = PhoneScreen::home;
    int app_{}, gearTop_{};
    PhoneButton button_ = PhoneButton::play;
    // A finger on the volume's bar; one on GEAR's list, from where it came down and what was at the top then.
    bool sliding_{}, drawing_{};
    float drawnFrom_{};
    int topThen_{};
};
// The volume's step, and where it starts until the player sets it, percent.
constexpr int phoneVolumeStep = 10, phoneVolume = 80;
// The phone as it is drawn: open, its frame in the world, and what its screen
// shows.
struct PhoneView {
    bool open{};
    WheelFrame frame{};
    float age{};
    PhoneScreen screen = PhoneScreen::home;
    int app{}; // the app picked on the home screen
    PhoneButton lit = PhoneButton::play;
    // GEAR: the player's gadgets in the gadget wheel's places (gadget_wheel.hpp),
    // from gearTop on.
    struct GearRow {
        char name[24]{};
        int ammo{}, most{}; // most 0: none to count
        bool equipped{};
        Gadget gadget = Gadget::none;
    };
    GearRow gear[gadgetPlaces]{};
    int gearCount{}, gearTop{};
    // failed: the song could not be played (no player for its kind of file).
    bool playing{}, autoplay = true, failed{};
    int track{}, tracks{}; // track counts from 0; tracks 0: no songs
    int volume = phoneVolume; // percent
    // The song and who sings it (song_name.hpp), where in it the music is and
    // how long it is (seconds; 0: not known).
    char title[96]{}, artist[96]{};
    float position{}, length{};
    // PC MEDIA (phone_pc_media.hpp): MUSIC is what the PC plays, `source` the
    // app it plays in; tracks 1 while it plays anything, 0 with nothing.
    // noVolume: no volume of the app's to show.
    bool pcMedia{}, noVolume{};
    char source[24]{};
    char clock[12]{}, date[24]{}; // the PC's
};
// The phone as an eye image has it (NativeEyeFrame): open as the game rendered
// it, and the image's own way from tracking space into its world. Where the
// phone is in tracking space and what its screen shows are the newest as the
// image goes out (Phone::place): a phone in the hand is placed from the
// newest hand pose, not where the hand was when the game rendered the image (a
// frame or more behind: "the phone is laggy kind of when its in my hand",
// October 17).
struct PhoneImage {
    bool open{};
    Pose toWorld{};
};
// The phone drawn over the eyes, held in a hand: just above it, facing the
// eyes, its top up (the player, October 17: "make the phone kinda stick to you
// hand until u press b"). In front of the head instead if the hand is not to
// be had.
WheelFrame phoneFrameAt(Pose head, Vec3 hand);
// Which of the controllers' controls the phone has (Phone). It takes a
// control, and gives one back, only while that control is let go of: one held
// as the phone comes out stays the game's until let go - a web held keeps
// holding the player (October 19: drawing the phone mid-swing let go of the
// web), a gadget wheel held open stays open -, and one held as the phone goes
// away stays the phone's until let go - the B that put it away, a grip
// squeezed meanwhile. So nothing sees a press or a release the player did not
// make, the phone included: a B held from the pause menu back into play is no
// press of the phone's. The menu button is always the game's.
class PhoneHold {
  public:
    // Let go of: a trigger or a grip under this, a stick nearer its centre.
    static constexpr float released = .2f;
    // live: the phone wants the controllers. `frame` keeps the game's controls
    // and has the phone's let go of; `phone` gets the phone's and has the
    // game's let go of.
    void update(bool live, XrFrame& frame, XrFrame& phone);
    // Whether the phone has any control now.
    bool any() const {
        return mine_ != 0;
    }

  private:
    uint32_t mine_{}; // a bit per control the phone has (phone.cpp)
};
// The phone in VR play (game_xr.cpp's XR worker): open from a back-pocket
// draw until B; live - its screen shown, the controllers its own (PhoneHold)
// - while VR shows play and no calibration has the controllers. It opens in
// the hand that drew it and stays in it until B (a hand the headset loses
// leaves it where it last was).
class Phone {
  public:
    // What the phone made of its controls this frame (take).
    struct Use {
        PhoneControls::Event controls;
        PhoneAction action = PhoneAction::none;
        unsigned stick{}; // the hand whose stick it read
    };
    // First thing each frame: the phone takes its controls out of `frame`
    // (PhoneHold) and, live, works its screens with them. gearRows: how many
    // rows GEAR has. B on the home screen puts the phone away at once, and so
    // does A on MENU or CAMERA (PhoneAction::menu, PhoneAction::camera: the
    // caller opens the game's menu, or takes its camera out).
    Use take(XrFrame& frame, int gearRows);
    // And the other hand's finger, once more is known of it: its tip in the
    // phone's own frame (native_phone::finger). MENU and CAMERA put the phone
    // away as with A.
    PhoneUi::Touched touch(bool seen, Vec3 tip, int gearRows);
    // Once the frame knows. play: VR shows play and no calibration has the
    // controllers. head, grips: tracking space; tracked: each grip's.
    // drawHand: the hand a back-pocket draw brought the phone out with this
    // frame (PocketDraw), at `drawnAt`; -1 none. True as the phone opens.
    bool update(float seconds, bool play, const Pose& head, const Pose grips[2], const bool tracked[2],
                int drawHand = -1, Vec3 drawnAt = {});
    bool open() const {
        return open_;
    }
    bool live() const {
        return live_;
    }
    // Seconds since it opened.
    float age() const {
        return age_;
    }
    // The hand that drew it: 0 the left, 1 the right; -1 before any draw.
    int hand() const {
        return hand_;
    }
    // Back into its pocket (PocketDraw): away at once, whatever its screen shows.
    void putAway() {
        open_ = live_ = false;
    }
    // Where it is now, in tracking space.
    const WheelFrame& place() const {
        return place_;
    }
    const PhoneUi& ui() const {
        return ui_;
    }
    // Whether the phone has any control (PhoneHold::any).
    bool holds() const {
        return hold_.any();
    }

  private:
    PhoneControls controls_;
    PhoneTouch finger_;
    PhoneUi ui_;
    PhoneHold hold_;
    bool open_{}, live_{};
    int hand_ = -1;
    float age_{};
    WheelFrame place_{};
};
// How much of the phone is in the hero's hand as it comes and goes
// (native_phone.hpp). It is there from the pocket on, the fingers closing
// round it on the way, and its screen lights up once it is out in front: "like
// im pulling it from my back pocket then the screen pops up" (the player,
// October 17). Put away, the screen goes dark first and then the phone goes;
// so does one let go of on the way.
class PhonePresence {
  public:
    // Seconds each takes, coming and going.
    static constexpr float comes = .12f, goes = .2f, closes = .15f, lets = .25f, lights = .25f, darkens = .08f;
    // hand: the one that has the phone or is drawing it, -1 none. live: it is
    // out (Phone::live). ingame: the game's world can have it. One that comes
    // without that is drawn over the eyes until it is put away, and so is one
    // that loses it.
    void update(float seconds, int hand, bool live, bool ingame);
    // The hand it is in, -1 with nothing of it there.
    int hand() const {
        return hand_;
    }
    bool ingame() const {
        return ingame_;
    }
    // 0 to 1: how much of it is there, of its screen's light, and of the
    // fingers' hold on it.
    float share() const {
        return share_;
    }
    float lit() const {
        return lit_;
    }
    float hold() const {
        return hold_;
    }

  private:
    int hand_ = -1;
    bool ingame_{};
    float share_{}, lit_{}, hold_{};
};
// The phone drawn from a back pocket (the player, October 17: "like im
// pulling it from my back pocket then the screen pops up"). A grip squeezed
// with its hand behind a hip, then that hand brought up in front within
// drawSeconds, still squeezed: the phone opens there. That grip is the
// draw's from its squeeze until it is let go (hands()), so it shoots no web.
// Let go or too slow, nothing opens. Nothing begins or comes out outside VR
// play; a moment out of it (a game hitch) does not end a draw.
//
// It goes back the way it came: the hand that has it squeezed at a pocket
// again. The caller puts the phone away as that begins (drawing()), and since
// it is a draw like any other, the hand brought up in front still squeezed has
// it out again.
//
// The pocket is the body's, not the head's: the body faces where the head
// has for a while - it turns with the head only past yawDeadZone, at up to
// yawSpeed, and drifts toward it at yawDrift a second meanwhile - so a look
// over a shoulder does not bring a hand hanging at the side into a pocket
// (October 19: 20 degrees of a turn did, and a hanging arm's grip shot no
// web), nor turn the pocket away from the hand reaching for it. Players look
// at the pocket they reach for, and with body_ik's 34 degrees and half the
// rest a second the pocket turned with that look (October 25, dasvors: "it's
// based on where your head is pointing"), so it has its own, wider ones. And
// the pocket is measured from the neck, which a turn or a nod of the head
// does not move, not from the eyes, which go round it. A hand the headset loses
// behind the back (the cameras of a headset do not see there) neither lets
// go of the grip nor ends the draw: the grip is the squeeze's alone, and a
// squeeze begins a draw where the hand was last seen, lostSeconds ago at most,
// carried on the way it was going for carrySeconds at most: a Quest loses a
// controller at the side of the hip on its way back, and where it was last
// seen is no pocket (October 25: "I'm going through TSA in my room"; players
// found theirs above the back of the knee, where the cameras still see it). A
// hand hanging still at the side goes nowhere.
class PocketDraw {
  public:
    // The neck: the eyes are neckUp over it and neckAhead in front of it, in
    // the head's own axes.
    static constexpr float neckUp = .1f, neckAhead = .09f;
    // In the body's level axes from the neck, metres: a pocket is
    // `pocketBelow` to `pocketAbove` under it, `pocketSide` to `pocketOut` to
    // either side, and at least `behind` back of it (a hand on a back pocket
    // is about 11 cm behind the neck, one hanging at the side about 1 cm: 20
    // and 8 behind the eyes, as measured until October 27). The hand is out
    // in front once it is `front` ahead of the eyes and no lower than `raised`
    // under them.
    // Seated (SEATED), the back pocket is in the chair: the pocket begins
    // `pocketAboveSeated` under the neck, beside or behind the hip on the
    // seat (GolexPrime, October 31: 17 of 18 squeezes seated missed it as too
    // high, the hand 35 cm under the neck and 16 cm behind it).
    static constexpr float pocketBelow = 1.f, pocketAbove = .45f, pocketAboveSeated = .25f, pocketSide = .05f,
                           pocketOut = .4f, behind = .06f, front = .15f, raised = .65f, drawSeconds = 1.5f,
                           pressed = .6f, released = .3f, yawDeadZone = 1.2f, yawSpeed = 6, yawDrift = .2f,
                           lostSeconds = .5f;
    // A lost hand's way: its last velocity, measured over about `smoothing`,
    // no faster than carrySpeed, for carrySeconds at most.
    static constexpr float carrySeconds = .3f, carrySpeed = 2.5f, smoothing = .05f;
    // Why a grip pressed for the phone began no draw, the first thing wrong:
    // the headset had lost the hand longer than lostSeconds, it was above the
    // pocket or below it, too near the middle or too far out, or not behind.
    enum Miss : uint32_t { lost, high, low, central, wide, ahead, misses };
    // What the session report says of the draws (the player's question, October
    // 27: why can so many not draw it?). A press counts where it may have been
    // one for the phone: in play, the hand lower than `reachBelow` under the
    // neck and no more than `reachAhead` in front of it, or lost.
    static constexpr float reachBelow = .3f, reachBelowSeated = .2f, reachAhead = .1f;
    struct Stats {
        // Such presses; draws begun at a pocket; phones out; draws that ended
        // without one, too slow or let go of on the way; presses that began
        // none, by Miss.
        uint32_t presses{}, begun{}, draws{}, tooSlow{}, letGo{}, missed[misses]{};
        // The latest miss: its Miss, the hand from the neck in the body's
        // level axes (metres: x right, y up, z ahead), how long the headset
        // had lost it (seconds, 0 seen), and how far the head looked from the
        // body's way (radians, toward the left positive).
        uint32_t lastMiss = misses;
        Vec3 lastHand{};
        float lastLost{}, lastLook{};
    };
    const Stats& stats() const {
        return stats_;
    }
    // seconds: since the previous update. play: the controllers play VR.
    // head, grips: in one space; tracked: each grip's pose; squeezes: each
    // hand's. phoneIn: the hand that has the phone, the only one whose squeeze
    // counts then; -1 it is away. True as the phone comes out: hand() says
    // where.
    bool update(float seconds, bool play, const Pose& head, const Pose grips[2], const bool tracked[2],
                const float squeezes[2], int phoneIn = -1);
    // SEATED on: the pocket is the seated one (pocketAboveSeated).
    void seated(bool on) {
        seated_ = on;
    }
    bool seated() const {
        return seated_;
    }
    // A bit per hand whose grip is the draw's.
    unsigned hands() const {
        return hands_;
    }
    // The hand with a draw under way, from the pocket until the phone is out
    // or the draw is off; -1 none.
    int drawing() const {
        return drawing_;
    }
    Vec3 hand() const {
        return hand_;
    }
    // The hand that drew the latest phone: 0 the left, 1 the right.
    int drewWith() const {
        return drewWith_;
    }
    unsigned draws() const {
        return draws_;
    }
    // The way the body faces: radians about the up from -z toward -x, as
    // Quat::yaw turns -z.
    float yaw() const {
        return yaw_;
    }

  private:
    bool down_[2]{}, yawSet_{}, seated_{};
    bool returned_{}; // the draw under way began by putting the phone back: no draw of the report's unless it comes out
    unsigned hands_{}, draws_{};
    int drawing_ = -1, drewWith_{};
    float time_{}, yaw_{}, lost_[2]{lostSeconds + 1, lostSeconds + 1};
    Vec3 hand_{}, seen_[2]{}, going_[2]{};
    Stats stats_;
};
// The phone drawn over the eyes, where the game's world has none: its body
// (phone_model.hpp) in triangles, lit as from above and behind the player, so
// its edges catch the light as it turns in the hand. viewer: the eyes' middle.
void appendPhone(std::vector<Vertex>& out, const PhoneView& view, Vec3 viewer);
// Where its screen's picture goes (D3D12Renderer::Picture): just over the
// glass, bottom left, bottom right, top right and top left, as the phone grows
// out of its middle. Its corners are round like the glass's, in its widths.
std::array<Vec3, 4> phoneScreenCorners(const PhoneView& view);
constexpr float phoneScreenRounding = phone_model::screenCorner / (2 * phone_model::screenHalfWidth);
// The app a song plays in, from the name Windows' media controls give it (its
// AppUserModelID): "Spotify.exe" and Spotify's Store package as SPOTIFY,
// "MSEdge" as EDGE, an unreadable one (Firefox names itself by a hash) as PC.
std::string phoneMediaSource(const std::string& appId);
// That app's audio session in Windows' mixer: a process (its file, with or
// without the folder) whose name, without .exe, is in the app's ID
// ("Spotify.exe" in "SpotifyAB.SpotifyMusic_zpdnekdrzrea0!Spotify",
// "msedge.exe" in "MSEdge"), ignoring case.
bool phoneMediaAppMatches(const std::string& appId, const std::string& process);
} // namespace spidy
