# Toward 1.0: where this stands

December 31, 2026. Branch `v1-first-session`, from 0.8.8 (`cf0b279`). It
builds the parts of the plan "Spidy v1.0 · Discord research and release plan"
(in Notion) that need no player. It was begun on a PC without the game; since
then it has been **played in the game on the simulated headset**, from a new
game's first swing to MJ's part of "Don't Touch the Art". **Nobody has worn a
real headset with it.** Nothing is merged or released.

What changed is at the top of [CHANGELOG.md](CHANGELOG.md); what ran, with its
numbers, and what is left to check, at the top of
[VALIDATION.md](VALIDATION.md).

## Go on from another PC

```powershell
git clone https://github.com/IlyaMez/SpidyVR.git   # or: git fetch, in a clone you have
git switch v1-first-session
.\tools\bootstrap.ps1 -Observer     # the pinned SDKs, MinHook with them
.\tools\build.ps1 -Observer         # builds, and runs the C++ suites
```

Then the Python suites: each `tests\*_protocol_tests.py`, run on its own. All of
them pass, with 889 of 889 core tests. A clone in a very deep folder can hit
Windows' path limit: `subst X: <folder>` and build from `X:\`.

## What is in it

| Plan | In the branch | Default | In the game, simulated headset |
|---|---|---|---|
| 0.9.0 | The menu button is the game's Back while a prompt asks for it | on | the prompt was never reached |
| 0.9.0 | A second controller that holds a button for 3 s is set aside | on | not tried |
| 0.9.0 | Tutorial wordings for WEB BUTTON: TRIGGER | on | seen in the opening |
| 0.9.0 | `view_switches` in the session report | on | in every report |
| 0.9.1 | COMBAT LESSON | on after the first-time setup, off otherwise | done twice, in two fights |
| 0.9.1 | Why a strike did not open: `refused`, `blocked`, `came_to_nothing` | on | counted in a crowd |
| 0.9.1 | VIEW ON WALLS: STAY UPRIGHT | off (the wall is the floor) | not tried |
| 0.9.2 | SWING LEGS | off | not tried |
| 0.9.2 | PUMP TO SPRINT | off | not tried |
| Parallel | Blocked starts named (`problem` in the report), one Epic wording | on | nothing blocked here |
| Added | Christmas: the launcher's snow and lights, the main menu's Spider-Man in a VR headset and a Santa hat | by the date; the headset always | seen, with and without |
| Added | The phone is a thing of the game's world in the hero's hand, with new screens; the other hand's finger taps it and stops on its glass; back into the pocket puts it away | on (`phone_in_game=0` in `spidy_vr.ini`: over the eyes, as before) | seen, both hands, every app |
| Added | The headset frame lost every second in play (0.8.1, 0.8.5 to 0.8.8) | fixed | 450 of 450 in 5 s |
| Tools | The simulated headset (`tools/sim_headset.py`) | tests only | 26 sessions |

## What playing it found

All fixed, each seen in the game with the fix. The ones that stop a player
come first; the changelog has every one with its reason.

- **The first swing.** The game stops its world at "Squeeze a grip to shoot a
  web" and waits for its RT, and on the headset's screen a grip was a bumper.
- **"Turn your head to the object to aim at it."** The lesson in "Don't Touch
  the Art" could not be passed in VR, in 0.8.8 either: the game asks its own
  camera's picture what the player sees, and in VR play that camera draws
  nothing. The statue photo of GitHub #88 has the same cause (shown with the fix
  switched off and on at one spot), and by the code the rescue prompts of #13.
- **Scenes that end on a shot that waits for a stick** kept the headset on the
  screen until the player happened to push one. Nothing says so.
- **The game's shot needs a tap,** and its aim followed the head to 4 degrees.
- **The T-pose came in the fall of the first swing** and hid the line that asks
  for a web.
- **The game's full-screen effects bend and redden each eye its own way.** The
  eyes go without them, but for two that carry a meaning.

## Findings still open

- **Gadget Page.** Not reached. The game's prompt for it ("Press [BTN_SELECT] to
  open the Gadget Page") lies between 7 and 11 percent of the story, most likely
  in "Landmarking", the mission after the first hideout. The fix is from the code.
- **SWING LEGS.** Through one simulated swing, let go, fall and landing, every
  joint that does not hang from a hip is the same bit for bit with it on and off.
  A hard landing cannot sink the body, which hangs from the player's head.
- **MJ's look for clues** greys the world and smears its rim, a little
  differently in each eye. One shader does both, so it stays or goes as one.

## Next, in this order

1. In a real headset, what only a person can judge (VALIDATION.md): the phone
   first, since every player has it, and its finger. SWING LEGS goes if the view
   seems to move; PUMP TO SPRINT goes first if it gets in the way of a fight; the
   red edge at little health may be too much or too little.
2. The Gadget Page, played or scripted from a save at about 7 percent.
3. A session with a second pad connected, then the rest of VALIDATION.md's list:
   a rescue (#13), Fisk's turrets, Shocker, a chase, Miles, a robbery's interior,
   and strikes against a guard, a ranged attack and a boss.
4. The plan's release checklist, which needs players and headsets.

Not started: comparing single-frame stereo with normal stereo. The plan's phone
shortcut for the menu and the camera is one tap each on the phone's home screen
now.

## How to test in the game without a headset

Back up the saves folder and `%APPDATA%\Spidy` first, and play an empty
profile: the game saves over the one it plays. Steam in offline mode keeps the
test saves out of its cloud. Then, with nothing else using the PC:

```powershell
python tools\run_game_vr.py --auto-launch --xr-runtime build\windows-ninja\spidy_sim_headset.json --stop-after 120
```

`tools\sim_headset.py` moves the head and the hands, presses the buttons and
takes pictures of both eyes. The game reads controllers only while its window is
in front. A copy of the profile's `slotN-s.save`, taken right after a
checkpoint, brings a later session back to that spot. Afterwards close the game
and run `python tools\vr_display.py --restore`.
