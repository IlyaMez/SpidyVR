# Toward 1.0: where this stands

December 30, 2026. Branch `v1-first-session`, from 0.8.8 (`cf0b279`). It
builds the parts of the plan "Spidy v1.0 · Discord research and release plan"
(in Notion) that do not need the game. The game was not installed on the PC
this was written on, so **none of it has run in the game or in a headset**.
Nothing is merged or released.

What changed is at the top of [CHANGELOG.md](CHANGELOG.md); what was checked,
and what is left to check, at the top of [VALIDATION.md](VALIDATION.md).

## Go on from another PC

```powershell
git clone https://github.com/IlyaMez/SpidyVR.git   # or: git fetch, in a clone you have
git switch v1-first-session
.\tools\bootstrap.ps1 -Observer     # the pinned SDKs, MinHook with them
.\tools\build.ps1 -Observer         # builds, and runs the C++ suites
```

Then the Python suites: each `tests\*_protocol_tests.py`, run on its own. All of
them passed here, with 861 of 861 core tests. A clone in a very deep folder can
hit Windows' path limit: `subst X: <folder>` and build from `X:\`.

## Done, and only tested without the game

| Plan | In the branch | Default |
|---|---|---|
| 0.9.0 | The menu button is the game's Back while a prompt asks for it | on |
| 0.9.0 | A second controller that holds a button for 3 s is set aside | on |
| 0.9.0 | Tutorial wordings for WEB BUTTON: TRIGGER | on |
| 0.9.0 | `view_switches` in the session report | on |
| 0.9.1 | COMBAT LESSON | on after the first-time setup, off otherwise |
| 0.9.1 | Why a strike did not open: `refused`, `blocked`, `came_to_nothing` | on |
| 0.9.1 | VIEW ON WALLS: STAY UPRIGHT | off (the wall is the floor) |
| 0.9.2 | SWING LEGS | off |
| 0.9.2 | PUMP TO SPRINT | off |
| Parallel | Blocked starts named (`problem` in the report), one Epic wording | on |
| Tools | The simulated headset (`tools/sim_headset.py`) | tests only |

## Findings

- **Gadget Page.** In a shot the game plays on its own screen, none of the VR
  controls sent Back, which the prompt asks for. Found in the code and fixed
  there. The checkpoint itself has not been reproduced.
- **The first swing.** Whether it leaves VR, and why, is not known. Two faults
  beside it were found and fixed: trigger players were told to use the grip, and
  another controller holding a button kept the VR ones from pressing it.
- **Statue photo (GitHub #88).** The viewfinder in the report's screenshot says,
  in Russian, that the object is behind an obstruction. The statue is in the next
  room, seen through the gap between two half-open doors. The game's camera turns
  with the head in VR play, so aim is not the first suspect. To test: whether the
  game checks the line from its own camera, which stands somewhere else than the
  player's eyes, and hits a door. Compare the two positions there, and try the
  photo from inside the statue's room and on the game's screen.
- **SWING LEGS.** Through one simulated swing, let go, fall and landing, every
  joint that does not hang from a hip is the same bit for bit with it on and off.
  A hard landing cannot sink the body, which hangs from the player's head.

## Next, in this order

1. Back up the saves folder and `%APPDATA%\Spidy`. Test on an empty profile: the
   game saves over the one it plays.
2. `python tools\game_texts.py check`, against the installed game.
3. A session on the simulated headset, with nothing else using the PC:
   `python tools\run_game_vr.py --auto-launch --xr-runtime build\windows-ninja\spidy_sim_headset.json --stop-after 120`,
   driven by `tools\sim_headset.py`. Again with `--trigger-webs`, and again with a
   second pad connected. Afterwards `python tools\vr_display.py --restore`.
4. The opening's first swing and the Gadget Page first, then the rest of
   VALIDATION.md's list for the game.
5. In a real headset, what only a person can judge (VALIDATION.md, the same
   section). SWING LEGS goes if the view seems to move; PUMP TO SPRINT goes first
   if it gets in the way of a fight.

Not started: comparing single-frame stereo with normal stereo, a phone shortcut
for the menu and the camera, and the plan's release checklist, which needs
players and headsets.
