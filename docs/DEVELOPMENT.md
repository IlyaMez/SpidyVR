# Spidy development notes

The detailed reference behind the [README](../README.md): how the launcher and
the release zip work, every tool and module, building, running VR from a
checkout, memory and graphics in VR, the lab, and checks without a headset.
What each build changed is in [CHANGELOG.md](CHANGELOG.md).

## Share Spidy: the launcher and the release zip

`Spidy Launcher.exe` (source in `apps/launcher`, built as
`build\windows-ninja\spidy_launcher.exe`) lets other people play without the
development setup. It is credited to Ilya Mezerowsky in its header, its About
tab, its file properties and the zip's README, and carries Discord and Ko-fi
buttons. On start it checks the PC and shows what it finds:

- **The game:** in every Steam library (Steam's registry entries, then
  `libraryfolders.vdf` and the app manifest), else where you point it with
  *Change...*, or in the Epic Games Store's install manifests. It compares
  `Spider-Man.exe` with the supported build's SHA-256 (read from
  `tools/inspect_game.py`). Another file of `EXPECTED_VERSION` (an Epic Games
  Store copy) is tried, marked yellow: every module checks the game's code where
  it works with it and refuses where it differs, and a session starts such a
  copy through the Epic Games Launcher's link when Steam has none. For any
  other file it names the file's version against
  `EXPECTED_VERSION` and, from Steam's app manifest beside the game, the fix
  (a beta chosen in *Properties > Betas*, an update waiting, else *Verify
  integrity of game files*); only a newer version needs a Spidy update.
- **The VR runtime:** every registered OpenXR runtime, after *Automatic* (the
  default since October 7; `xr_runtime=auto` in `launcher.ini`, which replaced
  `runtime=`, so every earlier install starts on Automatic). Registered means
  Windows' active runtime, the Khronos registry's `AvailableRuntimes`, and
  SteamVR by the folder OpenVR's own file names
  (`%LOCALAPPDATA%\openvr\openvrpaths.vrpath`, its `runtime` list, with
  `steamxr_win64.json` in it): SteamVR is in the registry only while it is the
  active runtime, so beside an installed Virtual Desktop or Meta Quest Link
  app a Steam Link headset had no SteamVR to choose or to ask (0.2.9 and
  older). Automatic leaves
  the choice to each session: `xr_runtime.detect` asks Virtual Desktop (asking
  it starts nothing), then SteamVR if `vrserver.exe` runs and Meta Quest Link
  if `OVRServer_x64.exe` runs, then Windows' active runtime, and takes the first
  with a headset; a runtime that is not running and not active is named, never
  started (asking SteamVR starts it). A chosen runtime reaches both the headset
  check and the game's XR worker (`XrConfig` version 7 carries the manifest
  path); reports record the session's in `xr_runtime`.
- **The headset:** *Check* runs `spidy_headset_probe.exe` against the chosen
  runtime, or on Automatic `tools\xr_runtime.py --detect`, and shows the
  headset and the runtime that has it.
- **The Visual C++ runtime:** 14.40 or newer, which the modules need. *Install*
  downloads Microsoft's installer, runs it only if Microsoft signed it, and
  checks again. The launcher itself is linked statically and needs nothing.
- **Spidy's own files:** the modules, Python, and a writable folder.

START VR runs `tools/run_game_vr.py` with the chosen options and shows its
output live; STOP VR (or closing the window, after a question) stops the
session through a named event that `run_game_vr.py --stop-event` treats as
Ctrl+C, so the hooks come out and the report is written as before. Options
and the game's hash are remembered in `%APPDATA%\Spidy\launcher.ini`. A session
that ends with other VR settings than it began with (the SPIDY VR tab in the
game's Settings) prints them on its last line, "VR settings
from the headset: ...", and the launcher saves them as its options. The
first start offers desktop and Start menu shortcuts.

### Its look

The launcher wears Spidy's print, the style of its videos and README, toned
down for a window looked at a while (October 21): a dark ground and cards,
paper lettering, and the colours kept small. Red is the brand and the one thing
to do (START VR, the tab you are on); yellow the narrator and what needs a
look; cyan what is fine; violet what is switched on. The name SPIDY and white
headlines are misprinted (a cyan ghost left, a magenta one right), the release
shows as an issue (`No. 0.4.0`, `FREE`), and halftone dots stand where a
gradient would. `ui.cpp` draws it with ImGui's draw lists.

- **Type:** Barlow, Barlow Condensed (SemiBold, Bold, Black Italic) and, for
  the narrator, Comic Neue Bold Italic, compiled in from `apps/launcher/fonts`
  (`launcher.rc`; `main.cpp` loads them and merges Segoe UI for the glyphs
  Barlow lacks, and Segoe's icons). SIL Open Font License, in `docs/licenses`.
- **Tabs:** Play (a panel with the session's headline, the narrator's line,
  its three steps and START VR; This PC; the session log), Options (the
  Profile card, then the options in cards: webs, moving, walls, flips, body
  and haptics, picture, game screen and HUD, monitor, troubleshooting),
  Controls (the README's
  picture of the controls, then each in words) and About (credits, this PC's
  folders, updates, and the README's Ko-fi and Discord cards).
- **The session's steps** come from the log the panel already reads: Headset
  until "Starting Spider-Man", "Using the running game" or "Closing
  Spider-Man", Game until "Rendering " or "Render memory:", then Play. A
  session that fails marks the step it reached, and its error, offers (copy
  the log, ask on the Discord, restart as administrator, close the game) and
  the narrator's red line take the steps' place when the panel is short.
- **Christmas:** from December 1 to January 6 by the PC's date
  (`include/spidy/season.hpp`), `christmas.cpp` adds snow, a string of lights
  on a strand of web, a Santa hat on the disc and a greeting. It holds still
  where Windows' animation effects are off. A click on the disc turns it off
  and on (`christmas=` in `launcher.ini`), and the hat of the main menu's
  Spider-Man with it. A day in the environment's `SPIDY_TODAY` (`2026-12-24`)
  stands in for the date, in the launcher only.
- **The controls pictures** are the README's four, compiled in:
  `docs/images/readme/controls-quest3.jpg` (the buttons), `controls-moves.jpg`
  (what the body does, by where you are), `controls-phone.jpg` (the phone: its
  draw, its apps, the finger) and `controls-others.jpg` (the buttons on a Steam Frame, an
  Index and PS VR2 controllers), drawn one under another in that order. `main.cpp`
  decodes each with WIC and scales it to the pixels it is drawn at, since
  ImGui's DX11 sampler reads one mip level only. When a control changes, the
  picture that shows it is re-rendered for both.

### Settings profiles

The Options tab's Profile card keeps named sets of settings and shares them
(October 20). The format and everything without Windows calls is
`include/spidy/launcher_profile.hpp`, checked by `tests/launcher_tests.cpp`;
the files, dialogs and the card are in `apps/launcher` (`system.cpp`,
`ui.cpp`'s `profileCard` and `profileModals`).

- **What a profile holds** (`profileSettings`, in the tab's order): every row
  of the SPIDY VR tab but VR VIEW, CALIBRATE BODY and RECORDING FOV (the
  monitor's, which suits one PC as the graphics options do), with the four
  rows only the launcher shows. And two settings no more (`retired`,
  October 25): `wall_run` and `wall_distance_cm`, written in their places at
  the one value Spidy plays with (1, 25) and read as that value whatever a
  profile says. Spidy 0.4.1 and the builds since have both, and count a
  profile that lacks one of their settings short ("It has 32 of the 34") and
  never take it for the settings in use; a test lists 0.4.1's 34 keys and
  holds a profile's text to them. The launcher's options among them come from `SessionOptions`; the
  tab's own (NEAR CLIP, UI STYLE, the four body haptics switches, HAND WALL
  CLIMBING, the realistic flips' ten) from
  `%APPDATA%\Spidy\spidy_vr.ini`, which the launcher now reads and, when a
  profile changes one, writes as the stereo module does
  (`vr_settings::withTabOnly`/`tabOnlyText`; whole, then renamed into place,
  so `recording_fov` stays as it was). No graphics option and no body
  calibration. A test holds the table to the tab's rows and to
  `spidy_vr.ini`'s keys: a new row needs a line there, or a place among the
  three it leaves out, with its key for good (shared profiles carry it).
- **Text:** a `#` line, `name=`, `spidy=<version>`, then `key=value` per
  setting, numbers (switches 0/1); the keys are launcher.ini's and
  spidy_vr.ini's, the weight `weight`. *Copy to share* wraps it in an ```` ```ini ````
  block for Discord. `readProfile` takes such a message back with whatever is
  around it, quoted lines, several pairs a line (a session's "VR settings from
  the headset" line) and launcher.ini's `gravity_percent`; switches take
  on/off, true/false, yes/no; values are clamped. A setting a profile lacks is
  left as it is, so an older Spidy's profile or a hand-written one only
  changes what it names.
- **Files:** `%APPDATA%\Spidy\profiles\<name>.spidy`, the name without what
  Windows refuses (`profileFileName`); the list shows file names. Import (the
  clipboard, a file, or one dropped on the window: `WM_DROPFILES`, let through
  to an administrator's launcher with `ChangeWindowMessageFilterEx`) shows
  `profileChanges` in the tab's words before *Save and use* or *Save only*.
  Using a profile when no saved one holds the current settings first saves
  them as `Previous settings`; using that one swaps the two. launcher.ini's
  `profile=` is the profile last used or saved, for *Save changes*. Delete
  goes to the Recycle Bin. All of it is off while VR runs.
- **Builds:** the launcher and its tests compile `src/vr_settings.cpp`
  themselves (the launcher's static runtime cannot link `spidy_core`), and
  `vr_settings::steps` is public for the change list.

### Updates

A player's copy updates itself from the newest release on GitHub
(`apps/launcher/update.cpp`; the parts without Windows calls, tested in
`tests/launcher_tests.cpp`, are in `include/spidy/launcher_update.hpp`):

- **Check:** at start, unless `update_check=0` in `launcher.ini` (About >
  UPDATES), a worker asks `api.github.com/repos/IlyaMez/SpidyVR/releases/latest`
  over WinHTTP (Windows' proxy settings) and offers the release when its tag
  is a newer `vX.Y.Z` than the launcher's. Unauthenticated, GitHub allows 60
  such questions an hour from one address.
- **What a release needs:** the asset `Spidy-<version>-win64.zip` and its
  SHA-256: the asset's `digest` (GitHub's own), else the notes' line "SHA-256 of
  Spidy-<version>-win64.zip: `...`" that `release.yml` writes. Keep both names
  if the workflow changes: a release without them is not offered.
- **Install** (only on *Update now*): the zip goes to the hidden
  `.spidy-update\` in the Spidy folder, its size and SHA-256 are checked, and
  Windows' `tar.exe` unpacks it (the folder's Python's `zipfile` where tar is
  missing). Each package file then replaces the folder's by renames, which
  Windows allows for the running launcher and loaded modules too: the old file
  to `.spidy-update\previous\`, the new one into place. A file the package
  lacks goes the same way when its folder holds package files (`tools\`,
  `python\`, `build\windows-ninja\`, `docs\licenses\`), so a removed tool or an
  older Python's files do not linger; files beside the launcher, `reports\` and
  other folders stay (`updatePlan`). A rename that fails after 3 s of retries
  (antivirus) undoes every rename so far.
- **Refusals:** it waits for a stopped VR session and finished checks, and
  before the download and again before the renames refuses while a process
  runs from the folder or `Spider-Man.exe` has the folder's modules loaded.
- **Restart:** the old launcher closes its window, releases its one-at-a-time
  lock, then starts the new `Spidy Launcher.exe --updated-from <old> --wait-for
  <pid>`. The new one waits for the old process to exit, deletes
  `.spidy-update\`, and says what it replaced.
- **Where:** only where `Spidy Launcher.exe` sits beside `tools\run_game_vr.py`
  with no `.git` or `CMakeLists.txt` there. The launcher in a checkout's
  `build\windows-ninja` neither checks at start nor installs; git updates it.

Make the zip with:

```powershell
.\tools\bootstrap.ps1 -Observer   # also fetches Dear ImGui for the launcher
.\tools\build.ps1 -Observer
.\tools\package.ps1               # dist\Spidy-<version>-win64.zip
```

It holds the launcher, the seven game modules, bHaptics' library and the
haptics test ([Body haptics](#body-haptics-bhaptics)), the Python tools a session
imports, the Windows embeddable Python 3.12.10 (hash-pinned), the notices and
[docs/PLAYERS.md](PLAYERS.md) as `README.txt`. Players extract it anywhere
they can write and start `Spidy Launcher.exe`. The version comes from
`project(Spidy VERSION ...)` in `CMakeLists.txt`. The supported game build is
one Steam build: a game update needs new addresses in Spidy before the
launcher accepts it. Other runtimes than Virtual Desktop and other controllers
than Quest Touch are untested: Index and Steam Frame layouts are suggested
too (`controller_layout.hpp`), neither tried on the controller.

### Publish a release

GitHub Actions builds releases on a clean machine and puts them under the
repository's **Releases**, zip attached. Publish from GitHub: **Actions >
Release > Run workflow** on `main`, choose the part of the version to raise
(patch 0.1.1 -> 0.1.2, minor 0.2.0, major 1.0.0), and run it. From a terminal:

```powershell
gh workflow run release.yml -f bump=patch                    # or minor, major
gh workflow run release.yml -f bump=patch -f publish=false   # a test run that changes nothing
```

[.github/workflows/release.yml](../.github/workflows/release.yml) runs on GitHub's
Windows Server 2022 image (Visual Studio 2022). It raises `project(Spidy VERSION
...)` in `CMakeLists.txt`, runs `bootstrap.ps1 -Observer`, `build.ps1 -Observer`
with the C++ tests, the Python protocol tests and `package.ps1`, checks that the
launcher carries the new version, and only then commits the version ("Release
Spidy 0.1.2", by github-actions), tags it `v0.1.2`, pushes both to `main` and
publishes "Spidy 0.1.2" with the zip, its SHA-256 and the commits since the
previous release. A new release is then announced in #spidy-updates on Discord
(`tools/announce_release.ps1`, through the webhook in the repository secret
`DISCORD_SPIDY_RELEASES_WEBHOOK`): it pings the opt-in role "Spidy releases"
and lists the same commits. A failed announcement does not fail the release,
and a tag published again is not announced twice. Only the repository's owner
can release: a run anyone else
starts is skipped. Only what is on GitHub's `main` is released, so push first;
afterwards `git pull` brings the version commit here. A failed build changes
nothing. If `main` moved during the build, the push is refused: run it again.
Without *publish* the run does all of this but only checks the push, and keeps
the zip with the run for 14 days; on another branch it test-builds that branch
as it is. Given an existing tag, it builds and publishes that tag again (the way
out when publishing failed after the tag was pushed).

`tools/release.ps1` makes the version commit and tag on this PC instead; the
pushed tag starts the same workflow:

```powershell
.\tools\release.ps1 -DryRun   # the next version, and what the push takes along
.\tools\release.ps1 -Wait     # 0.1.1 -> 0.1.2 (-Bump minor, -Bump major, -Version 0.3.0), then follows the build
```

It stops when the checkout is not on `main`, lacks commits from `origin/main` or
has uncommitted edits in `CMakeLists.txt`, and undoes its commit and tag when
the push fails. Given the current version, `-Version` tags the current commit
without a commit of its own.

### Antivirus false positives

Spidy does, for a good reason, what antivirus heuristics are built to flag: an
unsigned program attaches a DLL to the running game (`observe_game.py` /
`bridge_game.py`), reads its memory, and updates itself by downloading and
replacing its own files. Engines that score behaviour and reputation can't tell
that from malware, so some flag the launcher or a module. To reduce it, in order
of impact:

- **Sign the binaries.** Reputation then carries across releases instead of
  resetting to zero on every new unsigned build. `build.ps1` signs the launcher
  and the shipped modules with `signtool` when a certificate is configured, and
  is a no-op otherwise (unsigned dev builds still work). Set, locally or as
  repository secrets of the same name (release.yml passes them through):
  - `SPIDY_SIGN_THUMBPRINT` — SHA-1 thumbprint of a code-signing certificate in
    the Windows store (a hardware token, or an imported PFX), or
  - `SPIDY_SIGN_PFX` (+ `SPIDY_SIGN_PASSWORD`) — a PFX file, or
  - `SPIDY_SIGN_ARGS` — raw `signtool sign` arguments for anything else, e.g.
    Azure Trusted Signing's `/dlib`.

  `SPIDY_SIGN_TIMESTAMP_URL` overrides the timestamp server. Certificate options
  for an individual: Azure Trusted Signing (cheapest, identity-history gated),
  Certum open-source code signing (token), or a standard OV certificate (token
  or HSM). A hardware token can't be used on a hosted CI runner; Azure Trusted
  Signing and a PFX can.
- **Report the false positive** to each vendor that flags it (Microsoft's
  Defender submission portal, and the others by name); for an open-source
  project this is usually resolved in days. Every shipped binary now carries
  version metadata (`apps/spidy_module.rc`) so a vendor can identify it.
- **Upload each release to VirusTotal** and keep the link in the release notes:
  it shows which engines flag it (generic/ML names like `Wacatac` or
  `ML.Attribute.HighConfidence` mean a heuristic false positive, not a real
  signature) and lets players verify the zip against its published SHA-256.
- Don't ever pack or obfuscate the binaries — that raises detections.

## What's runnable

- `spidy_xr_lab.exe`: an original block city in OpenXR/D3D12 with tracked hands,
  separate eye renders, two webs, gravity, reeling, physical zips, point launches,
  and crates, barrels and thugs to web, yank, carry and throw.
- `spidy_tests.exe`: deterministic physics, input, and camera checks.
- `spidy_guard_tests.exe`: the enemy guards (Enemy types): which enemies guard, what
  opens a guard, the counter, the block pose, the view recoil and guard.txt. No game needed.
- `spidy_graphics_test.exe`: actual D3D12 stereo rendering and pixel readback,
  usable without a headset.
- `spidy_phone_tests.exe`: the phone's screens as they are painted: letters inside
  their boxes, a new picture for every change the player can see and for no other.
- `spidy_phone_preview.exe`: the phone and its screens as pictures, without the game.
- `spidy_headset_probe.exe`: checks for a connected OpenXR headset without
  creating a session. The game VR tool runs this before any game injection.
- `spidy_sim.exe`: a reproducible pendulum/release simulation written as CSV to stdout.
- `tools/inspect_game.py`: read-only executable identity, signature, and RTTI checks.
- `tools/capture_game_state.py`: bounded live camera/player discovery in a
  free-roam session. It reads the supported game process and saves candidate
  transforms; it does not install anything or write game memory.
- `tools/game_driver.mjs`: launch, window recovery, screenshots, and observed
  mouse/keyboard actions through the Computer Use runtime. See
  [automation and its verified controls](AUTOMATION.md).
- Optional `spidy_observer.dll` and `tools/observe_game.py`: camera-update timing
  and transform diagnostics in the supported game process, with automatic hook
  disable/restore after capture. This is a diagnostic, not the VR game adapter.
- Experimental `spidy_bridge.dll` and `spidy_view.dll`: bounded native input,
  final camera pose, and lens tests. Commands expire without renewal.
- `Launch Spidy VR.cmd`: checks the headset, starts Steam Spider-Man with its
  launcher skipped, and attaches VR when your save has loaded. It stays running
  until game exit or Ctrl+C in its console. Eye resolution follows the active
  runtime recommendation, times `-RenderScale`. SWITCH TO GAME SCREEN in the
  pause menu switches between VR and a flat game screen inside the headset
  (a click of both thumbsticks did until October 12).
- `spidy_render_memory.dll`: replaces the game's 128 MB per-frame render memory
  with a 512 MB ring where the game creates it, and reports how much of it
  frames use. The VR launcher loads it while the game starts.
- `tools/vr_launcher.py`: run as a script, starts the game as the VR launcher
  does (small window, larger render memory) for checks without a headset.
- `Launch Spidy Game VR.cmd`: the same launcher with a console that remains
  open after exit. `Test Spidy Game VR.cmd` preserves the 20-second, 1536-square
  diagnostic. Add `-CaptureImages` to save eye images with readback overhead.
- `tools/run_game_vr.py`: the same integration test with command-line settings.
- `tools/probe_collision.py`: six native city raycasts during a verified collision
  worker callback, with hit telemetry and automatic hook restoration.
- `tools/probe_native_motion.py`: a five-second native jump/velocity test with a
  single 200 ms command, measured movement feedback, and automatic hook restoration.
- `tools/probe_native_rays.py`: repeated world queries, fixed-body classification,
  command expiry, and hook restoration checks.
- `tools/probe_game_swing.py`: a six-second native web attachment/release/landing
  test with automatic hook restoration. No headset is required.
- `tools/preview-marks.ps1` (and `spidy_mark_preview`, `apps/mark_preview.cpp`):
  draws the combat marks and the aim markers over two eye captures of a VR
  session, or over a plain backdrop, as PNG sheets of their states and
  poses, and the gadget wheel, slow motion's meter and the calibration
  panel over the near one (`near-wheel.png`: as it lands, at rest, as a
  gadget lights; `near-meter.png`, `near-panel.png`). The overlay's own
  vertices, one sample a pixel, at about the headset's pixel density. No
  game and no headset. `-Style Tech` draws the tech style's
  (`reports\mark-preview-tech`); `-BuildDir` takes a build folder of its own.
- `tools/probe_game_grab.py`: webs the nearest throwable prop in sight from where
  the player stands, reels (or with `--yank` yanks) it in, carries it and throws
  it, in a freshly started game; `--watch SECONDS` watches it land and come to
  rest after the throw (3 s by default), `--bots` does the same with a bot, and
  `--fling-test` checks the game's flung reaction on the nearest bot.
- `tools/probe_game_body.py`: the player's body and fists in a freshly started
  game, no headset: lists the hero's rig (joint names, parents, rest pose),
  turns the body toward a scripted headset and controllers and measures how
  far the wrists and head land from them, saves the eyes' image looking down
  at the body (`eyes`), drives a scripted fist through the nearest thug as a
  controller would (`fist`), and sends one blow straight to the game's damage
  system (`punch`; `--punch-hero` also staggers the hero).
- `tools/probe_aim.py`: what a grip press would do with a scripted hand aimed
  at the sky, around the horizon, at the floor and at the nearest prop, read
  from the swing module's aim previews (what the headset's aim markers show),
  in a freshly started game; checks that nothing faulted and every hook entry
  is restored.
- `tools/probe_shooter.py`: the web shooter in a freshly started game, no
  headset: a scripted hand pulls its trigger aimed level, down, at the sky and
  to either side, holds it, and pulls three times quickly, through the swing's
  input commands; follows each ShotWebShooter the game spawns (where it
  starts, its direction and speed, where it ends), shoots the nearest bot
  within 40 m if there is one, stops and starts the shooter during play, and
  checks that nothing faulted and every hook entry is restored.
- `tools/probe_sense.py`: Spider-Sense in a freshly started game: whether
  the hero's dodge manager is found and the game's clock read, every warning
  the game gives (attacker, answer, flags, how long) and the census of them;
  `--provoke` punches the nearest enemy first so a fight starts, `--counter`
  throws a scripted fist at each warning asking for a counter and reads the
  counter, the break, the attacker's states and the player's health across
  the blow. Writes `reports/sense-probe.json`.
- `tools/probe_sound.py`: the game's own melee impact sound for Spidy's
  blows (`game_sound.hpp`) in a freshly started game, no enemy needed: the
  hero punches the air with the virtual controller's X while his
  AnimImpactEventManager's impact entries are read (which hit sound, location
  and intensity the game's own punches give), then blows are sounded on the
  player as on one struck - the Melee Impact Event's switches set on his sound
  sources, the hit sound played - each of the three hit sounds `--repeats`
  times, 0.6 s apart and each followed by nothing, with the game's
  Spider-Sense sound as many times for comparison. Every row has the
  wall-clock time it was asked, to line up with a recording of the PC's
  output. Writes `reports/sound-probe.json`.
- `tools/probe_combat.py`: Spidy's web balls, fists and web pulls on the
  game's enemies, flying ones included. `--list` reads the game only: every
  bot as Spidy's scan sees it (the same RTTI rules: mover manager, traits,
  states, health, webbing), plus any actor with a `Bot` component the scan
  would miss. Without `--list`, in a freshly started game, it compares the
  web grab's own scan with that list, then tries web balls, a scripted fist
  and a pull on the nearest enemies (`--target flyer|walker|0x...`).
- `tools/probe_air_handoff.py`: whether the swing keeps the player it flies,
  in a freshly started game loaded with the virtual controller: jumps, swings
  up on a web, and in the air turns the input unfocused for 0.3 s (web held),
  suspends the game 0.25 s, turns the input unfocused for 2 s, and suspends
  the game 3 s like a pause; reads every step of the player's mover and fails
  on an airborne step without Spidy's command or a jump in vertical speed.
  `--modules DIR` runs it with another build's movement and ray modules.
- `tools/probe_wall_run.py`: the swing's own walls in a freshly started game
  loaded with the virtual controller: finds the nearest wall with world rays,
  jumps, webs it and reels in until the swing has the player on it, then
  walks along it and up it with the swing input's stick, stops, and jumps off
  with its jump; reads every step of the player's mover and fails if one of
  the game's own wall states appeared, a step on the wall was not the swing's
  in the air mode, the centre was not about 0.9 m from the wall (world rays),
  or the walk, the stop or the jump were off. `--walls off` runs the same
  approach with the game's wall crawl, for comparison.
- `tools/probe_wall_mount.py`: walking up onto a wall, in a freshly started
  game loaded with the virtual controller: onto the wall as above, down it to
  the ground with the swing input's stick, then the swing's stick at the wall
  (the mount: the probe presses the controller's A while the swing asks for
  the game's jump, as the VR worker does), a climb, down again, and into the
  wall with the controller's stick alone until the game's crawl begins (the
  hand-over). Fails if the wall did not take the player within 1.5 s of the
  stick, the game's crawl began during the mount, the climb was not the
  swing's at the walk's speed and clearance, or, the game's crawl once
  begun, the swing's wall did not have the player within 2 s and keep him.
- `tools/probe_wall_crawl.py`: how the game holds the player on a wall, with
  the swing's walls switched off, in a
  freshly started game loaded with the virtual controller: finds the nearest
  wall with world rays, jumps, webs it and reels in until the game sticks the
  player to it, reads the player's actor (feet, up) and mover every few
  milliseconds, measures with rays how far the feet and the eyes (placed as
  before, and stood off as `GameTrackingRig` does) are from the wall, jumps
  off, and saves the game window on the wall and after the jump.
- `tools/probe_prompt_watch.py`: what the game asks a player for, in the
  running game with no headset. The prompt reading rides game_menu's hooks, so
  a VR session is not needed: `SpidyMenuStart` puts the same hooks in and
  `SpidyPromptsWatch` (0 off, 1 read, 2 read and rewrite) turns the reading on,
  `SpidyPromptsWatched` copies out the counters, the millisecond timeline and
  the census of every name the UI called with one example of its arguments,
  and `SpidyPromptsNote` puts the probe's own presses in that timeline beside
  the game's calls. `--press y` sends the game's interact every couple of
  seconds.
- `tools/probe_prompt_load.py`: the same reading through a save's load, which
  is where it used to end the game (October 13 to 20: keepLine's overflow).
  It launches the game itself, turns the reading on at the title, presses A
  through CONTINUE and watches free roam (`--seconds`), writing
  `reports/prompt-load.json` every second, so a death leaves what came
  before it, and listing every second the game named something. `--dll`
  loads another build's stereo module for a before and after. Close the game
  with `tools/close_game.py` and end Steam afterwards.
- `tools/game_texts.py`: the game's own texts read from its archives, no game
  running. `dump` writes the English table (57,403 texts with tag and hash)
  and the tutorial, help and prompt texts as a TSV to `reports/game-texts/`;
  `table` turns `src/vr_texts.tsv` (a tag and its VR wording a line, `*word*`
  for the game's emphasis) into `src/vr_texts_table.inc` with each tag's
  hash and English text; `check` says whether the installed game still has
  every English text the table replaces (run it after a game update).
- `tools/probe_vr_texts.py`: the VR wording in the running game. At the title
  `SpidyVrTextsCheck` runs every entry through the game's lookup by hash and
  by tag, with the wording off and on; then the wording goes on
  (`SpidyVrTextsSet`), A loads the save, the last checkpoint is restarted
  (`--restarts`) for more loading tips, and the reading's `VR text TAG` and
  `ShowText` lines go to `reports/vr-texts.json`, a screenshot a second
  through each load to `reports/vr-texts/<time>/`. `--attach` works on a
  game already running with the modules in it; `--watch SECONDS` presses
  nothing and records while `probe_menu_pad.py pad ...` drives the game
  (a new game's first mission: its help lines are the tutorials). A pad
  press holds 2 s at most (`SpidyPadSubmit` refuses longer with 8502).
- `tools/probe_vent.py`: the same reading, plus driving the game there from one
  attach, with a little script of steps - `a*6@2` (a press, repeated, seconds
  apart), `walk:4` and `look:2,-1,0` (the sticks, held), `watch`, `watched`,
  `press:y` (a press with a note), `shot:name`, `wait:2` and `release`. One
  process for a whole run instead of one per press. `release` calls
  `SpidyPadRelease`, which hands the player his own controller back: the
  virtual pad holds input slot 0, and the game stops reading the keyboard once
  it has seen a pad press, so without it a probe's press leaves whoever is at
  the keyboard unable to move until the game is closed. A probe that never
  submits a pad state never takes the pad at all, so a read-only watch can run
  while someone plays.
- `tools/probe_vr_load.py`: renders the VR views at the headset's resolution
  where the player stands and reports, per phase, the game's frame rate, its
  render commands per frame, GPU use, memory and clock, the GPU time of each
  view (the game's own, then each eye), and the CPU time of each game thread;
  `--upscale`, `--no-eye-antialiasing` and `--views` choose what a session
  would (`--views 29 --no-eye-antialiasing` is the eyes before October 10's
  eighth build);
  `--profile-threads` samples where chosen threads spend their time, and
  `--gpu capture` with the `shots` phase saves eye images with the eyes'
  occlusion culling on and off. No headset is required.
- `tools/probe_render_commands.py`: counts the render commands the game
  queues in a frame, by command and by view (the game's own, each eye, and
  the lists no view owns), with the engine's names for them.
- `tools/close_game.py`: closes the game after a probe (its window first,
  the process if that does not do it) and restores the settings a session
  changed; `--keep-settings` leaves those alone.
- `spidy_stereo_probe.dll`, `spidy_eye_capture.dll`, and `spidy_scene_trace.dll`:
  offscreen-view lifetime, synchronized GPU readback, and render scheduling
  diagnostics. A texture allocation alone is not evidence of a rendered eye.

## Build on Windows

Requires Visual Studio 2022 C++ Build Tools, its CMake/Ninja tools, and a Windows
SDK. The detected installation on this PC already has these components.

```powershell
.\tools\bootstrap.ps1
.\tools\build.ps1
```

Executables are in `build\windows-ninja`. Build the dependency-free core with
`tools\build.ps1 -CoreOnly`; its output is in `build\core-ninja`.

For other C++20 environments, configure CMake with `-DSPIDY_BUILD_XR=OFF`.
No game files or reference-mod assets are needed for the lab.

## Start Spider-Man in VR

1. Connect Quest 3 to this PC in Virtual Desktop.
2. With the game closed, double-click **Launch Spidy VR.cmd**. It starts the
   game itself, which is what lets it enlarge the game's render memory; see
   [Memory for a VR session](#memory-for-a-vr-session).
3. VR starts with the game, about ten seconds after launch: its intro and menus
   appear on a screen in the headset. Select your save and Continue with the
   VR controllers. Immersive VR starts with gameplay and follows every load,
   respawn and character switch; there is no second attach command.

The game pauses while another window is in front of it on the desktop, so the
launcher brings the game window to the front. If the headset shows a still
game screen, click the game window once (in Virtual Desktop's desktop view).

Squeeze a **grip** to shoot that hand's web where the controller points, and
keep squeezing to swing; release it to let go. Pull the **trigger** while a web
is attached to reel in; if it was already held when the web attached, release it
first. Pull a hand sharply away from its anchor to zip. A web that breaks
mid-swing stays released until you squeeze that grip again. A web that meets
nothing within 100 m holds in open air there; switch **Webs hold in open air**
off (VR settings, the launcher's options) or start with
`Launch Spidy VR.cmd -NoAirWebs`, and it misses instead.

**WEB BUTTON** in the VR settings (*Web button* in the launcher's options,
`Launch Spidy VR.cmd -TriggerWebs`) swaps the two buttons: the trigger shoots
and holds a web, and the grip reels it in and shoots web balls. The swap is
made where the controllers' input becomes the swing's (`trackedSwingInput`),
so the swing, the grab, the web shooter and the aim markers all follow it;
fists, the T-pose calibration and the game's menus keep the controllers' own
buttons. A change lets go of both webs, so a button held across it does
nothing until it is let go.

**Aim.** Each hand aims from its web shooter (`webShooter`, tracking.hpp,
made in `trackedSwingInput`): the palm side of the wrist the body draws, 8 cm
back from the controller's grip point, pointing along the hand (the grip's
-y, from the wrist out past the knuckles; up is the thumb's side). The swing,
the grab, the web shooter, gadgets, pointing at the game's interactions and
the aim markers all take it, and the webs the game and the overlay draw
start there. The controller's aim pose is not used: Meta's runtime, and
Virtual Desktop's copy of its poses, turn it 30 degrees from the hand toward
the thumb. Punches put the fist 13 cm on along the hand (game_punch).

**Webs in the air.** game_swing's `physicsConfig` turns on
`SwingConfig::taut` - a web in the air is no slacker than its hand made it by
reaching toward its end (`HandState::slack`, `handSlack` 0.8 m at most),
checked after the winch and allowing for the hand's own pull in the step, or
those pulls are taken in twice - and `groundClearance` 1.4 m: a body a web
holds from above has its fall turned along the ground below it at
`groundTurn` (15 m/s^2), its speed kept, so it skims with the feet 0.4 m up.
No web is wound in for the ground: an October 15 build that did pulled the
player toward the web's end half the time he swung. A bare `SwingConfig` has
both off, as it has walls and physical webs.

**Arcade webs** (WEB STYLE: ARCADE, `SwingConfig::arcade`, `Swing::allowArcade`,
the swing's settings version 7). Every ray a web's shot, its clear line, its
held line, its bends and its unbending cast goes through `Swing::solid`: past a
hit that is not fixed, or that `Swing::thin` calls thin, and out of it - the
far face the ray then meets from inside, turned along the ray, is skipped -
six things at most. Thin: a ray from `thinDepth` (1.5 m) behind the face,
back out to it, meets a face turned against it (the thing's far side, so the
ray started in the open). Started inside a building, it meets the same face
from within, turned the same way, or nothing: the game's rays meet faces from
either side. A web then neither sticks to a lamp post, a sign or a car, nor
bends round one, nor is cut off by one; the shot's anchor is what comes after.
`skimGround` uses `arcadeClearance` (6 m) for `groundClearance`. Each shot
through something and each held line coming onto something is an
`EventKind::Pass`, counted in the rope data's `passed`.

**The player's body passes what the game lets it pass** (October 24). The
rays that stand in for his body - the walls he walks at and onto (`Swing`'s
`wallAlong`, the facade's lip, a hand on the wall), the ground below his
flight, the game's crawl surfaces in `game_swing`, the climbing hands
(`crawl_hands.hpp`), the web strike's line (`web_strike.cpp`'s `inSight`),
and the XR worker's head, hand-contact and roof rays (`Command::bodyRays`,
set by `appendTrackingRays`) - take the nearest hit his body meets
(`WorldQueries::bodyRaycast`; a world without such surfaces answers as
`raycast`). `native_rays::meets` is the game's own test (`18060a0`) of his
mover's query against a hit's filter word: a category in common (or either
none) and the hit's type among the query's. The categories and types come
from his MoverManager's collision profile (+0xd9c into the game's profiles
at `[7813120]`), which `native_rays::setPlayer` finds once per actor record
(a registry walk, again at most every 2 s while missing) and reads every
quarter second; `game_swing`'s visit names the record each sample. Profile 3,
0x004 and 0xe7, in free roam. Unread, every hit counts, as before. The webs,
the grab, the shooter and the hands' aim keep `raycast` (categories 0x410):
a broken glass pane (0x10) the body walks through still holds a web.
`tools/probe_body_rays.py` reads the profile through `SpidyRayBody`.

**Webs round corners.** A web bent round edges (physical webs) is drawn by
the game's rope from the web shooter round each edge to where it sticks: the
ray module hands the edges on (`SpidySwingBends`, `game_swing::Bends`,
nearest the hand first), and native_webs lays them as the rope's first points
in the game's hand-points step (95f9c0, `native_webs::ropePoints`), as it lays
a web held in both hands.

**Hand wall climbing** (HAND WALL CLIMBING, experimental and off by default;
Adrian's pull request 24). `Swing::allowHandClimb` (the swing's settings
version 8, `handClimb`). On the swing's own wall, with the stick at rest, a
hand squeezed within 18 cm of the wall and pointed at it - its aim meets the
wall within `SwingConfig::gripAim` (0.5 m) of the palm (`pointsAtWall`) -
holds it where a ray from 35 cm out, back along the wall's normal, finds
fixed geometry (`Swing::wallContact`); a squeeze pointed away from the wall
or along it shoots its web, from at least `shotOutOfWall` (15 cm) out of the
wall (`Swing::shot`), since the web shooter on the forearm is inside the
wall when the palm is at it;
the body then moves by that hand's motion relative to the head, turned into
the world and flattened onto the wall, two hands averaged, at most 3 m/s
(`climbInputs`, `wallMotion`). A held hand shoots no web and grabs nothing
(`Swing::wallHand`, `game_swing.cpp`'s `wallHands`), and while a hand holds
the wall the other starts no web, grab or web ball either (`Swing::inputs`'
`climbingHands()`, `noNewWebs`); its web already out stays. The swing command's
version 5 carries each grip's place and the controller's own squeeze
(`wallPositions`, `wallGrips`), whichever button WEB BUTTON gave the webs, and
`wallRotate` while both grips turn the view. `SpidyClimbSample`
(`game_swing::ClimbData`) counts each hand's new holds, for a buzz, and says
which hands hold, for open palms (`HandPoseInput::wallContact`). The view:
`GameTrackingRig::handClimb` keeps it upright beside the wall, the head
lowered up to 0.7 m and `wallDistance` (25 cm since pull request 27, below)
out from it; both grips, while both hands hold the
wall (`GameTrackingRig::wallHands`, from `ClimbData::hands`), roll it about
the view's axis (`WallRollGesture`: 10 degrees of play, full speed, 90
degrees a second, from 45); the stick runs along the wall with the heading taken once and then
steered by the head's yaw only (`wallRunHeadYaw`); round an outside corner
the view turns onto the next face at 4 radians a second and the swing carries
the body 0.85 m on along it. Head clearance casts 0.75 m further and takes up
to 32 passes between opposing walls while climbing close.

**Wall crawling and vents** (with HAND WALL CLIMBING; Adrian's pull request
27). The body crawls on the wall in a pose of its own, never the game's
crawl: `WallCrawlBody` (`wall_crawl_body.hpp`, in game_xr) turns the hold and
the hands' pulls into the body Command's crawl frame (versions 5 to 10:
`crawlNormal`, `crawlAhead`, `crawlStep`, `crawlPhase`, `crawlMotion`,
`crawlOrigin`, `crawlStrokes`, `crawlDistance`; flags `crawl`, `crawlPlanted`,
`crawlHandSync`, the held and touching hands, `crawlTurnAway`, `ventHands`),
and `body_ik` plants the feet on the facade (`CrawlFeet`, `crawl_feet.hpp`),
steps them in turn with the opposite hand's strokes (`CrawlHandSteps`), and
turns the body's back to the wall when a hand leaves it, the head turns and
the hand touches again (`CrawlTurn`); none of it moves the game's collision
body. The dive's kick is the Command's version 11, after them. Palms stop at
ray-confirmed building faces (`HandCollision`, `hand_collision.hpp`: the
`appendTrackingRays` hand rays, tags 8 and 9), and pressing further pushes the
tracking placement off the face, at most 45 cm, easing back off the wall.
While a hold lasts the grips go out from the head where it began
(`GameMotionFrame::climbGrips`, `wallClimbInput`), so head motion moves no
one; after it that reference goes back to the head at 0.5 m/s. The eyes keep
`vr_settings::fixedWallDistance` (25 cm) from the wall, 15 cm more as the body
turns its back to it (`GameTrackingRig::outwardCrawl`, from
`native_body::crawlOutwardWeight`); an older spidy_vr.ini's `wall_distance_cm`
line is passed over, and a profile's reads as 25 (the row went October 24,
the setting October 25). Its vents are off for now (`ventHandCrawl`; the
user, October 24: the legs keep the game's pose on a vent's walls and roof,
the view tips by itself, and the vent test passes in narrow rooms). On, in a
vent (`VentCrawlMode`, `crawl_hands.hpp`: the
game's floor-crawl flags plus `crawlEnclosed`, a fixed face within 2 m along
the surface's normal or two within 1 m to either side) the swing leaves the
wall to the game, `CrawlHands` turns the hands' pulls into the game's crawl
stick (`ClimbData` version 2: `crawl`, `crawlMove`), and the rig lays the
view along the duct (`ventTurn_`, 4 radians a second); `CrawlCameraGate`
keeps unconfirmed floor crawls and dodges out of that view, not out of the
crawl's head cap. On a vent's walls and ceiling the legs keep the game's
pose (`ventHands`); on its floor they kneel. The head cap itself
(`crawlRoom`, 1.2 m, and the body kneeling under it) waits for a roof:
`FloorCrawlRoof` (`game_tracking.hpp`) holds it once the game's floor crawl
has gone on `crawlSettleSeconds` and the headroom ray has seen a roof within
`ductRoof` (1.5 m) of the feet, and keeps it to the crawl's end, so a duct
whose roof the ray loses in places stays capped. Since December 30 the ray
takes any fixed surface over a crawl, not only what the body meets: the roof
of the auction house's attic (filter `0x43b`) lets the body through, and the
head stood out of it. A crawl unseen for less than `crawlGapSeconds` is still
that crawl, and where a strut crosses the way the head goes under it at once
and comes up `duckSeconds` after the last. The game's floor-crawl flag
(the mover's bit 0x1, as in the first mission's duct) is also where it
crouches its hero under anything low: the user's October 24 session took 958
frames on the street and under a rooftop's beams for a duct (the cap in 670),
and the nearest roof its rays found was 1.7 m up.

**Realistic flips** (REALISTIC FLIPS and the ten rows under it,
experimental and off by default; pull request 23, iplusdvr, after the
interaction of Blaze's Spider-Man for Blade & Sorcery, with none of its code).
`RealisticFlip` (`realistic_flip.hpp`) keeps an angular velocity and turns the
tracking space's tilt by it, about the head, as `FlipMotion` does; no turn has
a set size. On a web, above a travel speed, the body's up is eased toward the
webs' pull (their directions weighted by tension, from `game_xr.cpp`'s flight
sample); a web let go leaves the spin of the swing's orbit; arm swings faster
than a threshold, read from the hands relative to the head before any of
Spidy's motion (`AutomaticHandMotion`), add spin; drag takes it away; landing
or A in the air (`RealisticControls::brake`) brings the body upright with the
heading kept. The rig's yaw keeps that heading: while the player's up is
within a quarter turn of the world's, `RealisticFlip::takeHeading` hands the
tilt's turn about the vertical to `GameTrackingRig` every frame, which adds it
to the yaw about the tilt's pivot (nothing placed moves), so the tilt holds
only the lean and is the identity again once level. Until October 20 the turn
stayed in the tilt, which the stick's walk leaves aside: after a landing every
walk went off to the side of the look, and the body, taking the turn for a
lean, kept its legs in the air pose. With FLIPS on too, the left stick, once
let go in the air, steers it. FLIPS IN COMBAT off (`RealisticFlipSettings::inCombat`) keeps
them out of fights: `game_xr.cpp` marks the flight sample `fighting` from the
last frame enemies were in a strike's or a fist's reach (`game_punch`'s
`Strikes::enemies`, `Data::bots`) until 3 s after, and `RealisticFlip` then
takes the flight as landed (nothing turns, the body comes upright), the rig
gives the stick back to the game, and `NamedPress`'s slams come back.
`GameTrackingRig::automaticFlips` switches between the two;
`tests/realistic_flip_tests.cpp` is its own test program (ctest
`realistic_flips`).

The SPIDY VR tab's settings that no launcher.ini key or XrConfig field
carries (NEAR CLIP, RECORDING FOV, UI STYLE, HAND WALL CLIMBING, the
realistic flips' rows, the body haptics' groups) are kept by the stereo
module itself:
`vr_settings::tabOnlyText` lines in `%APPDATA%\Spidy\spidy_vr.ini`, read as VR
starts and written when the tab changes one (`game_xr.cpp`, `tabOnlyPath`). A
file beside the module would not do: it runs from a copy staged per build
(`reports/stereo-modules/<sha256>/`). The launcher's options show and change
them in the same file while VR is stopped (`App::options`'s `tabCombo` and
`tabToggle`, with the tab's own choices from `vr_settings::rows()`, so a new
step there shows in both); it reads the file again when a session ends.
Four of the realistic flips' rows only the launcher shows since October 25
(the user: "cleanup the redundant"): MINIMUM FLIGHT SPEED, ROTATION RESPONSE,
ANGULAR DRAG and MINIMUM HAND SPEED, thresholds and the build and decay of a
spin. Their `Row::place` is `Place::launcher` (VR VIEW's is `Place::page`):
`game_menu` builds their items but leaves them out of the tab, and the tab's
RESET ALL leaves them as they are. They keep their setting numbers (0x200
plus the row), so no other row's number moved; the tab has 43 rows.

Webs are drawn by the game's own web-line system. If they look wrong in the
eyes, start with `Launch Spidy VR.cmd -OverlayWebs` for Spidy's overlay strands.

Aim the web at a throwable prop (one the game's combat lets you web and
throw) or a thug, and it catches it instead. Pull the trigger to reel it in, or
pull the hand back sharply to yank it to you; it then hangs below your hand on
a short web and swings as you move. Swing your arm and let go of the grip to
throw it: it flies with what the swing gave it, a heavy one slower, and a
throw close to a thug is aimed to hit them. The controller hums with the web's
pull.
`Launch Spidy VR.cmd -NoWebGrab` keeps webs for swinging only. See
[docs/WEB-GRAB.md](WEB-GRAB.md).

Each hand without a web shows an aim marker where its grip would send the
web now, in its hand's colour (the left's sky blue, the right's orange): a
ring around a dot where the web would hold, a faint dashed ring where it
would hold in open air (no marker there with webs in open air switched off),
a red cross where it would miss, three turning claws about a prop, a weapon or
an enemy it would catch, as large on the eye across the street as across the
room. They close in as you squeeze. A civilian or a policeman gets none, and a
press there does nothing ([WEB-GRAB.md](WEB-GRAB.md#who-is-offered)). AIM
MARKERS in the VR settings hides them; `Launch Spidy VR.cmd -NoAimMarkers`
starts with them hidden.

Pull the **trigger** of a hand whose web is not attached to shoot a web ball
from that wrist where the controller points: the game's own web-shooter shot.
Aimed within about 7 degrees of a thug, with nothing in between, it goes to
him; otherwise it splats on the first thing in its way, or ends in open air
about 60 m out. One ball per pull; the hand ticks as it leaves. A trigger held
from a reel or a menu shoots only after a release. Start with
`Launch Spidy VR.cmd -NoWebShooter` to keep the trigger for reeling only;
since October 8 neither the VR settings nor the launcher's options have that
switch.

**VR settings** are tabs of the game's own Settings: pause (the menu
button), choose Settings, then one of **VR SETUP** to **VR DISPLAY**, after
KEY MAPPING (Up from GAME reaches them; the list wraps). Until 0.8.4 they were
one tab, SPIDY VR, and that is what they are called together here. The game
builds and draws them with its own option
code, so they handle like its other tabs: choose the WEB BUTTON (GRIP or
TRIGGER; `GameTrackingRig::triggerWebs`, XrConfig options bit 12, XrData
settings bit 64), switch the aim markers and webs in
open air, or step the swing speed limit, weight, snap turn, smooth turn,
controller vibration, the game screen's size and the HUD (OFF, SMALL, MEDIUM,
LARGE; XrConfig and XrData `hud`, see [The HUD in VR](#the-hud-in-vr)) with
left and right, switch the experimental FLIPS (off by default;
`GameTrackingRig::flips`, XrConfig options bit 11, XrData settings bit 32)
and step their FLIP SPEED (90 to 480 degrees a second at full tilt of the
left stick, 180 by default; `GameTrackingRig::flipSpeed`, XrConfig and XrData
`flipSpeed`), and step GAME SCREEN 3D
(OFF, LOW, MEDIUM, HIGH: the depth cutscenes have on the game screen;
`vr_settings::screenDepths`, XrConfig and XrData `screenDepth`); XrConfig is
version 23 (664 bytes: `screenDepth`; `upscale`, `monitorRate`; options bit 15
for no eye anti-aliasing, bit 16 for the game's own monitor view, bit 17 for
each eye's own shadow set) and XrData version 24 (832 bytes: `lookError`,
`lookTurns`; `heals`, `zips`; `screenDepth`, `stereoSubmitted`;
`interactSteps`).
X resets a setting, Y the
whole tab (to Spidy's defaults). Web grabbing, the web
shooter, your body and punching are not in it or in the launcher's options
(since October 8): they are always on unless a launch option below turns
them off, and the game draws the webs unless `-OverlayWebs`. So are the view
on walls (`GameTrackingRig::standOnWalls`: walking a wall or stopped on it,
the view turns so the wall is the floor; XrConfig options bit 13 for off,
XrData settings bit 128), with no row since October 15, and the swing's own
walls, whose launcher switch "Wall running" (off: the game's crawl takes every
wall) went October 25: `run_game_vr.py --no-stand-on-walls` and
`--no-wall-run` still turn them off. Changes apply at once; Spidy Launcher starts your next
session with them. Weight is the swing's gravity in percent of real gravity
(40-300%, 60% by default: Spidy's 6 m/s² since October 5), while webs fly the
player and after letting go until landing (`Swing::setGravity`, game_swing
`Settings` version 3). Smooth turn (off by default) replaces snap turning while it
is on: the right stick turns you about your head at up to the chosen degrees a
second, in proportion to its tilt past a 0.2 dead zone (full from 0.9)
(`GameTrackingRig::smoothTurn`).
`src/game_menu.cpp` adds the tab when the pause menu's Settings hand their tabs
to Flash and answers the game's questions about its rows (setting numbers from
0x200, past the game's 123), so the game's own settings and its settings file
never see them. The title screen's Options build their own lists and have no
such tab. `tools/probe_menu.py` checks it in the running game
([docs/AUTOMATION.md](AUTOMATION.md)).

You are Spider-Man's body: look down to see it, your arms and hands follow the
controllers, and the body turns with you once you look far enough to the side.
A squeezed grip, or a hand moving fast, closes into a fist. Punch a thug with a
fist moving 2.2 m/s or more and he takes the game's melee damage and reacts as
hard as you hit him; the controller kicks, time stops for a moment, a burst
shows where the blow landed and it sounds. A fist thrown at a thug up to 10 m
away flies you to him and lands as you arrive (the web strike), blows in a row
count up to a finisher, an uppercut lifts him and you can follow him up
(`include/spidy/web_strike.hpp`). He fights one enemy at a time (`Lock`): a
look marks the enemy the next punch goes to, one at arm's length before those
behind, a blow locks the mark on him until he is down, and a strike goes to the
marked enemy alone (`StrikeWish`); with nobody marked it goes to the one the
fist is thrown at, within 5 m. A knockout of his is lettered and eases time for
an instant. What a blow does in the game is under [A blow](#a-blow).
The marks of a fight (the four darts at the heart of the enemy the next punch
goes to, red once locked; the called blow's sign, an arrow through his chest
with a fist running along it and its name, `blow_sign.hpp`; the bursts, the
count) and of an attack about to land (PUNCH!, DODGE! or JUMP! in a closing
ring, `sense_badge.hpp`) lie in front of the body, since the overlay knows no
depth, and
are printed as the graphics of Spidy's videos are: the style system's colours
(ink `#0b0a14` for every keyline, paper `#f7f5ee`, red `#e3262f`, yellow
`#ffe14d`, cyan `#12d6ff` and magenta `#ff2e93` for the misprint's two
ghosts), a keyline round every shape, a hard drop instead of a shadow, and
motion on twos: a pose held a twelfth of a second, then the next
(`Print` in `src/web_visual.cpp`). UI STYLE TECH in the SPIDY VR tab
(`UiStyle`, `include/spidy/ui_style.hpp`) draws every mark of Spidy's (the
aim markers, the fight's, Spider-Sense, the gadget wheel, slow motion's meter
and the calibration panel) as the game's own HUD and menus draw theirs
instead: thin lines in its line white, cyan, amber and red, translucent blue
panels, its corner brackets, upright lettering, each shape over a soft dark
halo, easing and fading where the print holds poses (`src/tech_marks.cpp`,
its `Hud` drawing a mark's halo, glow and shapes; the public append
functions take the style, and the frame carries it, `NativeEyeFrame::uiStyle`).
To see a change to them without a headset, run `tools/preview-marks.ps1`. `-NoBody` hides the hero, with no hands
of any kind (Spidy's own gloves went on October 15); `-NoPunch` lets fists pass
through and switches the strike off with them. See [docs/BODY.md](BODY.md).

The intro, menus, loading, the map, hint cards, cutscenes, finishers and death
appear on a screen in front of you, as the game shows them on the monitor; VR
resumes when play does. Scenes the game plays there (cutscenes, finishers,
deaths: a player exists and the game's frames take game time) are in stereo:
the game renders its own camera once for each eye, set apart for your eyes
and that screen (eye command mode 3, `native_eyes::Stereo`), and the headset
shows each eye its own image on the screen. The far background lies as far
behind the screen as a horizon, what is `GAME SCREEN 3D` of the screen's
2.5 m from the camera (LOW 0.5, MEDIUM 0.7, HIGH 1) lies on it, and nearer
things come out of it; the HUD's panel with the subtitles is moved to that
distance, so it lies on the screen. Menus, hint cards and loading keep the
game's flat frame, and so does a scene whose eyes get no HUD panel
(`ScenePanel`). `-ScreenDepth Off` is the flat frame everywhere. On that screen the VR controllers are the game's Xbox
controller: the left thumbstick moves through menus, A selects, B goes back,
X and Y are the game's X and Y, the grips are the bumpers (menu tabs), the
triggers are the triggers, the right thumbstick and the stick clicks are the
same on both, and the menu button is Start. The game shows Xbox prompts, which
sit where the Touch controller buttons are. In immersive VR the menu button
pauses the game, the phone's MENU opens the game menu (map, suits, skills;
`Walk::menu`, the game's Back; a tap of X until October 23), and B and Y are
the game's own: B its dodge, the way the left stick points, and Y its interact
button (backpacks, doors, consoles, prompts; web strike in a fight), both
except while a web carries you (`game_pad::Walk`; XrData `dodges` and
`interacts` count the presses that reached the game). While a web carries
the player since October 24, the web dodges instead: a warning the game
holds within 0.3 s of its blow, the player carried at 3 m/s or more (a
web's swing, zip or pull, a web strike's flight, the game's zip to a point
out of the swing, and a second of the flight after a web lets go), starts
the game's own dodge of the traversal dodge's kind (5) on the hero's
HeroDodgeManager for 0.6 s, longer while a blow it may have dodged is still
on its way (1.5 s at most): `spider_sense.hpp`'s `WebDodge` decides, and
`game_dodge.cpp` hooks the manager's update (`0x92d640`, the main thread
once a frame) and calls the game's dodge start (`0x92a040`, a perfect one
not slowing time) and end (`0x929ef0`) there. `game_swing` sends it each
input sample whether a web carries the player (`game_dodge::carry`); the
headset reads `SpidyDodgeData` in place for the whoosh, the session report
as `dodge`, and `tools/probe_web_dodge.py` starts and ends one in the game.
The game takes its Y
only within about a metre of the thing (a door's "Open Door" prompt showed
1.1 m from its middle and not 1.2 m), so Y held past 0.3 s walks the player
on where they look, at half stick, until the game's scene ends play, Y is let
go, the walk meets a wall, or 2 s have passed; not in a fight, in the air or
on a wall (`game_pad::InteractStep`, XrData `interactSteps`). The game also
takes its Y only for a thing its own follow camera has in view (about 30
degrees to either side at a door) and its hero faces, and VR shows neither:
the virtual controller's right stick turns that camera to the head's level
direction all through VR play (`game_pad::CameraLook`, `Walk::look`, XrData
`lookError` and `lookTurns`), and every press of Y out of a fight starts with
the left stick where the player looks for 0.15 s, which turns the hero, the
game's Y staying down 0.6 s at least. The targets of fists, webs and web
balls are chosen by what the game says of them, not by their classes
(`game_targets`): a bot in play (a state in its state machine) that is up
(hit points left, none of the game's states for one who is down), and for
web balls any other actor with the game's webbing tracker, a `Kind::device`
(a gun turret). X is the game's LB + RB
together where the game shows the two (a prop to throw, a door, a grate to
tear off): `NamedPress` sends both for a held X while the prompt's demand
names them, and the wheel stays shut for it. The grips shoot webs in VR and
are no bumpers there. The game's text for those prompts says X: the HUD's
context prompts take their text from the text lookup (`0x1749970`, game_menu's
`textHook`) as the prompt is made, and once made they keep it, so
`game_prompts::observeText` hands back a copy with `[ACTION_WEB_YANK]` or
`[BTN_LB] + [BTN_RB]` written as `[BTN_X]` (`prompt_buttons::pairOnX`). The
prompt widget's show (`0x7793d0`: the widget, the prompt's kind 0 to 20, its
text) and hide (`0x77a1e0`) are hooked too: a shown kind's demand stays
live while it is up (`LiveDemands::prompt`), and the session's timeline
gets a `HUD prompt` line. The marker over a thing to throw says X too:
the HUD's `AddPOI(id, category, subtype)` (POIs.gfx's
`HUD.managers::POIManager`) of an interact point (9) with the throwable's
subtype (7) makes a `POIDefault`, which draws whatever icons the game hands
it for `[ACTION_WEB_YANK]` (LB . RB); `game_menu`'s hook makes that call
with the generic left face button's subtype (13) instead
(`game_prompts::rewriteCall`, `prompt_buttons::markerSubtype`), which the
same class draws as X. The throw itself goes where the hand X is not on
points (`throw_aim.hpp`, `game_throw` in the ray module): the hero's
HeroStateWebYankEnviro reads its target from the aim manager's results, slot
4, through three getters (an actor's handle, the aim point on him, a level
direction that is the camera's heading when left alone), and while X holds
the game's LB + RB `game_xr.cpp` sends that hand's aim every frame
(`SpidyThrowAim`, renewed within 250 ms, kept a second after X is let go):
the getters then give the enemy within 2 m of what its aim marker is on, or
the level way from the player to it. Until October 24 the right thumbstick's
click was the game's LB + RB (`game_pad::PullPress`), and players clicked it
by accident. The right stick pushed straight down is the game's D-pad down, its heal (the
controllers have no D-pad), in the air too; pushed straight up it is the
game's LT + RT together, its zip to a point and into a vent, while a web
carries you too since October 18 (`game_swing::AirYield`). A push counts
from the stick at rest, at 0.75 or more and no more than 0.45 aside, after
0.15 s; turning, a diagonal and a flick push nothing (`game_pad::StickPush`,
`Walk::heal` and `Walk::zip`; XrData `heals` and `zips`). Held on where the
game has no point, LT alone is its aim mode, which slows its own time after
about 0.6 s and snaps its aim to the points it can zip to: once its time
has slowed, LT stays down alone and letting go of the stick presses RT
again beside it for 0.2 s, the zip to the point the aim holds
(`game_pad::ZipPress`, `Walk::aim`; XrData `zip_releases`). Until October 12 neither had a control, and the first mission
stopped at its heal and its vent. Until
October 11 B was the interact, Y the game menu and X switched the aim
markers, which are a setting only now. Every other control stays with
VR, which walks and jumps through the same virtual controller. A held from the
screen (Resume, Continue) does not jump. B, X and Y stay what they were
pressed as until let go (`game_pad::PressOrigins`): held from the screen they
do nothing in play, and held from play nothing on the screen. A real
gamepad keeps working. The keyboard does not: once the virtual controller has
pressed a button, the game ignores the keyboard for the player. The screen has the size of the
game's desktop window, small when the launcher starts the game;
`-FullDesktopView` makes it sharper.

Which button is which comes from the layouts Spidy suggests to the runtime
(`controller_layout.hpp`, `XrRuntime::suggest`): Touch, Index and the Steam
Frame. A runtime that gets no layout for the controller in the player's hand
translates one of another's, and SteamVR's translation of the Touch layout
for the Frame makes its B, X and Y all Touch B (its
`frame_controller_remapping.json`): until October 12's eighth build a Frame
player's X and Y dodged. The Frame's layout needs Valve's extension
(`XR_VALVE_frame_controller_interaction`), so it is offered only where the
runtime lists that; its View button and D-pad are actions of their own, made
only there, and reach the game as its Back and its D-pad in play and on the
screen alike (`buttonView`, `buttonDpad...` in `XrFrame::buttons`). Its
bumpers are left unbound: Valve's page names them `/input/bumper`, Godot's
layout `/input/shoulder`, and one path the runtime does not know loses the
whole layout. A refused layout costs nothing else: VR starts and the runtime
translates as before. XrData version 26 (856 bytes) has `controllers`, the
layout the runtime uses for each hand now (`ControllerKind`: Touch, Index,
Steam Frame, or one of the runtime's own), and `controllerLayouts`, the ones
it took; the session log prints the first once the runtime says. A Frame on
`touch` with `steam_frame` among the layouts taken is a binding the player
chose in SteamVR; without it there, a SteamVR that lacks the extension.

SWITCH TO GAME SCREEN and SWITCH TO VR, a row of the pause menu's first page
(VR VIEW), switch between immersive VR
and the game as it is on the game screen inside the headset; until October 12
a click of both thumbsticks did, which a player hit by accident (each stick's
click had a use of its own: slow motion, and until October 24 the game's
LB + RB). Each session
starts in VR. GAME SCREEN plays like the game screen of menus and cutscenes
(`vrPlay` false in `game_xr.cpp`): the stock game camera, in 3D at GAME SCREEN
3D's depth when the HUD panel reaches it (eye mode 3, else the presented frame,
flat), the controllers the game's Xbox controller (`Mapping::menus`) with Back
and the D-pad added by `game_pad::ScreenControls`; VR movement, the body and
web input are released. Until October 15 it was eye mode 2, flat, played with
a real gamepad. In immersive VR the monitor shows your
left eye, cut to the window's shape (the game does not render a view of its
own then: see [Graphics settings in VR](#graphics-settings-in-vr)); in flat
mode and on the game screen it shows the normal game view. `-GameMonitorView`
has the game render your head view for the monitor instead, horizontally
stretched, as before October 10's eighth build. Add `-StockMonitorView`
to keep the normal game view on the monitor in immersive VR too, at the cost of
culling and shading that follow the stock camera instead of your head.

When the launcher starts the game, the game opens in a small 1920 x 1080 window
(16:9, at most three quarters of the desktop's height), centred. The engine still runs culling and
shadow setup for that view, and renders it whenever you are not in immersive VR
(the game screen, the flat screen); a small window keeps that rendering small,
and the game sizes its HUD by the window. The launcher saves the game's window settings in
`reports\desktop-view-before-vr.json` and writes them back after the game
closes. If the launcher stops while the game is still running, they are written
back the next time it starts the game, or run `python tools\vr_display.py
--restore` after closing the game. A game that is already running keeps its
size. Add `-FullDesktopView` to start the game with your own settings.

Whatever the window, a game the launcher starts also runs without frame
generation (`Graphics\DLSSG` and `FrameGen` 0, where the game saved them),
without vertical sync (`Graphics\VSync` 0, since October 10's eighth build:
with it on the game waits for the monitor before each frame, so the eyes'
frame rate can only be the monitor's rate divided by a whole number; the
session of October 10, 19:34 started with it on at 120 Hz) and
without Windows.Gaming.Input (`Input\EnableWindowsGamingInput` 0, created if
missing and deleted again afterwards); the backup's `session` entry holds the
values to put back. Under SteamVR the game finds Steam's virtual gamepads
(Valve 28de:11ff) through Windows.Gaming.Input, then turns XInput off, and
`game_pad.cpp` serves the VR controllers through XInput: in the Steam Link
session of October 7 the game never read it (`pad_reads` 0) and its menus did
not move. At 0 the game skips Windows.Gaming.Input (`1d14bf0` reads the
setting, `1d14c89` jumps past its setup). A session whose game screen ignores
held buttons for 5 s says so (`pad_ignored`).

Since October 13 such a game also runs without ray-traced reflections
(`Graphics\RTReflections` 0, where the game saved it). The eyes cannot have
them, and the game's own view, the only one that did, rests in VR play
(`restGameView`). With them on, the first frame that view drew again hung the
graphics device: the game ended with its display driver error
(`DXGI_ERROR_DEVICE_HUNG`) as a menu, the map or a cutscene opened. In a
report that is a session whose last samples have `presentation` `immersive`
with `gate` `no_camera_commit`, the frame's render memory up by about half
(the view has a job again) and no frame after it; the game log has
`RT Reflections: On` and `Device removed detected`. Why the game's ray-traced
path does that after a rest was not looked into. A game that runs with the
setting on all the same (one the launcher did not start, or whose settings
Windows kept from it) keeps its own view rendering, as with
`--game-monitor-view` (`ray_traced_view` in `tools/run_game_vr.py`; the
report's `eyes.ray_traced`). Turning the setting on in the game during a
session is not covered.

Since October 13's third build such a game also runs with its Aspect Ratio at
Auto (`Graphics\ForcedAspectRatio` 0, where the game saved it). The value is
the choice in the game's Display settings counted from Auto: the option's
reader (`1cc1e70`) and writer (`1cca6d0`) touch offset `0x28` of the
settings alone, which the settings table (`1cf7bc0`) names
`ForcedAspectRatio`; `AspectRatio` beside it (`0x24`) is a number in
thousandths. With a fixed shape two players' games ended as VR started
(October 11; both had VR at Auto), and one report of it (16:9, a 1920 x 1080 window) ends with
the device removed after 30 eye pictures: `gpu.completed` is
18446744073709551615 and `gpu.pairs` 0. What the game does to an eye's view
with a fixed shape was not looked into.

Since October 18 it also runs with NVIDIA Reflex off (`Graphics\ReflexMode`
0, the choice counted from Off, where the game saved it). An RTX 4070 SUPER
player's game (Reflex On + Boost, windowed on his third monitor at 165 Hz,
Windows build 26300) lost its graphics device by the 19th eye picture in
every session, on Virtual Desktop and SteamVR, on every preset, with the
reason 0x887A002B (DXGI_ERROR_ACCESS_DENIED) in its log and the same
`gpu.completed` all ones; its log lists the one card as two adapters, which
no other game log kept here does. Reflex paces the game by its presents,
and in VR play the stereo module holds back the presents beyond the
monitor's rate (`native_gpu::holdPresent`, since October 11): the one session
run here with Reflex on (October 10, Low Latency) predates that. Whether
Reflex is the cause is not known. A session that ends with the game's log
saying `Device removed detected` prints the code and what to try
(`device_removed`, `device_lost_advice` in `tools/run_game_vr.py`; the
report's `device_removed`), and every report lists the adapters the game
listed (`game_adapters`). "Normal camera on the monitor" (`--stock-monitor-view`;
the launcher's Troubleshooting card since October 25, apart from the Monitor
card's options) is the launcher's way around everything VR play starts doing to the game's
own view: it keeps that view rendering, so nothing rests it, draws the left
eye over its window or holds back its presents.

A game that already holds Spidy - VR ran in it, or another build's module is
in it: it was open while Spidy was updated, or another Spidy folder started
VR in it - is named before the headset is looked for (`restart_reason`,
`other_build` in `tools/run_game_vr.py`, over `SESSION_MODULES`; `OtherBuild`
from `bridge_game.prepare` if one appears later). The session ends with exit
code 6 (`CLOSE_GAME_EXIT`, `GameNeedsRestart`), and the launcher offers to
close the game and start VR again: the next session gets `--close-game`,
posts `WM_CLOSE` to the game's windows (`vr_launcher.close_game`: its close
button, never a kill, so it saves as it quits), waits for its process to end
and 3 s for Steam, restores the other folder's saved game settings if
another folder's build was in it, and starts the game as usual. Until
October 18 the render memory module's warning said only "Different bridge
build is resident", and the queue search went on for three minutes.

Once the game's process is there, the session looks in its folder for
another program's way into the game (`other_mods` in `tools/run_game_vr.py`):
a file named as one of Windows' libraries (`WRAPPERS`), which the game loads
from its own folder before Windows'. The game's folder holds none. With the
R.E.A.L. VR mod's files beside one (`REAL_VR`) the session ends at the stage
"checking the game's folder" with the files in the report's `other_mods`:
that mod's `dxgi.dll` left a player's headset black in six sessions (no
frame submitted, `slow_motion.status` 9702, once `gpu.error` 3502). Any other
such file is named in a warning and the session goes on.

Each session writes its console to `reports\game-vr-<time>-console.log`, and a
session that ends before VR starts writes `game-vr-<time>.json` with the
`stage` it reached, the `error`, `xr_runtime`, `queue_search` (why each look
for the game's queue failed), the game's log copy and `game_modules` (overlays
and capture tools loaded into the game). The October 7 Steam Frame player's
folder had neither: the launcher had stopped looking for the queue.

A game that runs as administrator (Steam started as administrator, or
`Spider-Man.exe` set to) is closed to a session that does not: Windows
refuses opening its process (error 5, "Access is denied"), for reading too.
`vr_launcher.wait_for_game` asks Windows whether Steam, then the game, runs
as administrator (`elevated`: the process token's elevation, which Windows
answers for a process it otherwise keeps closed) and ends the launch with
`NeedsAdministrator`, for Steam before anything is changed or started. The
session then exits with code 5 (`NEEDS_ADMINISTRATOR_EXIT`,
`kNeedsAdministratorExit` in the launcher), at which the launcher's window
asks to start again as administrator (`restartAsAdministrator`: the `runas`
verb with `--wait-for <pid>`, as after an update). A game that refuses for
5 s (`REFUSAL_PATIENCE`) without that explanation ends the launch naming a
security program, or administrator rights as the first thing to try where
Windows does not say how the game runs. The startup report's `administrator`
says whether the session itself ran as administrator.

The session has no 20-second cutoff. Close the game normally, or press Ctrl+C
in the launcher console to stop VR and restore the hooks. Keep that console
running during play. A second launcher is rejected instead of attaching twice.

Every session leaves `reports\game-vr-<date>-<time>.json`, however it ends: the
game closing, Ctrl+C, or the console window being closed. Beside it are
`...-game.log`, a copy of the game's own log with its once-a-minute memory and
frame rate lines (the game overwrites that log at its next start), and
`...-eyes\`, the left eye as it was sent to the headset. One reduced image is
saved every 5 seconds, or every 1.5 seconds while a web is held above 15 m/s,
with a full-resolution crop around the hand holding it; the newest 72 are kept.
If something looked wrong in the headset, these show whether the game's image
was wrong too.

Resolution defaults to the runtime's recommended width and height for each eye,
which can change with your Virtual Desktop quality preset. These are the
[OpenXR recommended render dimensions](https://registry.khronos.org/OpenXR/specs/1.1/man/html/XrViewConfigurationView.html),
not a fixed 1536-square image. The render scale multiplies each side by 50% to
200% (the launcher's "Render resolution", `-RenderScale`, `--render-scale`):
above 100% the image is supersampled, sharper and less jagged, for frame rate
and memory. Scaled sizes are multiples of 8, at most the runtime's
`maxImageRect` and 8192 a side, keeping the recommendation's shape
(`spidy::scaledEyeSize`). The launcher prints the selected dimensions and what
they are of. For an explicit square size instead, use
`tools/launch-game-vr.ps1 -Size 2048`.

That is the size of the image each eye sends to the headset. The scene inside
it is rendered smaller and brought to that size by the game's temporal
anti-aliasing (the launcher's "Upscaling", `-Upscale`, `--upscale`): 50% to
100% of the eye's size per side, 67% by default (2064 x 2192 for a
3072 x 3264 eye), in multiples of 8 (`spidy::eyeRenderSize`). 100% is
anti-aliasing alone. The HUD, subtitles and markers are drawn at the eye's
full size. See [Graphics settings in VR](#graphics-settings-in-vr).

On this PC (RTX 5090, the user's save, without a headset, October 8) 150% of
3072 x 3264 rendered 66 frames a second looking ahead and 71 turning, against
90 and 103 at 100%, with the GPU 92% busy; it took 2.5 GB more video memory
and as much more commit, about 108 bytes per extra eye pixel. Aim markers are
drawn at their 100% size whatever the scale.

The new launcher, automatic dimensions, and thumbstick toggle are built. Their
combined headset check was deferred at the user's request. Returning to VR
after stopping the launcher is not yet seamless. Restart the game before
reattaching after a stopped session or a rebuilt DLL.

### Play, or the game's screen

The headset shows the two eyes while the player's own camera is at work, and
the game's screen otherwise. The rules are in `presentation_gate.hpp`, pure and
covered by the core tests; `game_xr.cpp` asks them once a headset frame. Playing
a new game on the simulated headset added these (December 30):

- `PlayerCamera`: in play the camera that follows the player takes its place
  frame after frame. As the last shot of a scene ends it does so once, and VR
  opened for a tenth of a second on that.
- `HeldShot`: a scene can end on a shot that stays until the player gives the
  controls something to do. Two signs of it: the player's camera took its place
  once and stopped, or the hero is in one of play's resting states
  (`game_player::waits`) while the picture has rested for a second. The game's
  camera stick is pushed for 0.12 s then, which lets the shot go and moves
  nobody.
- `Examining`: over a desk or a picture on a wall, the player's camera is back at
  work for 1.1 s as a thing is laid back. While the hero is in
  `HeroStateObserve` (`game_player::examines`) that is no play yet, for 3 s at
  most.
- `WorldStop`: the game stops its own world until it gets the button one of its
  lines asks for, and a menu stops it as well. What opens a menu tells them
  apart: the pause menu's first page built, or the game's Back sent, within the
  1.5 s before the stop.
- `bodyHoldMs`: Spider-Man goes back to the game's pose 150 ms after play's last
  camera, so a scene finds him with his head on.

The report's `view_switches` has each stay on the screen with its reasons:
`no_camera_commit`, `other_camera`, `no_player`, `tracking`, `stopped_for_line`,
`menu`, `examining`.

On that screen the VR controllers are an Xbox controller, and a line in VR words
("Squeeze a grip to shoot a web") names a VR control. The control it names sends
what the line asks for there as well (`game_pad::WordedPress`). The game's shot
(its web shooter's, a gadget's, the camera's shutter) fires as RB comes up within
a quarter of a second and not from one held longer, so a control that stands for
RB sends a tap of 0.1 s (`shoots`, `shotSeconds`). While the game aims, its LT
down without its RT (`gameAims`), its camera follows the head to half a degree
instead of four (`CameraLook::shot`): what it shoots, photographs or zips to is
in the middle of that camera's picture, which nobody sees in VR.

The T-pose is asked for by `Standstill` (`body_calibration.hpp`): VR play, out of
a fight and off any web, with the feet within 15 cm for 1.5 s. It leaves when the
game takes the player on.

**The hint lines and the hands.** While a prompt or a line of the game's names a
button, VR's control of that name sends it. Two kinds are left out
(`prompt_buttons::Demand::gesture`). A line in VR words that names a move ("Push
the right stick straight up and hold it", for LT and RT) or X alone ("Hold X to
bring up the Gadget Select", for LB) asks nothing of the triggers, which go on
shooting web balls, and X opens the wheel; on the game's own screen the stick
and X send what it asks. `LiveDemands::Of` keeps three sums apart: all that is
asked, what is asked by name, and what VR words ask of a hand. `SpidyPromptData`'s
packed demand has whose words they are in bits 30 and 31.

**A fist and the game's X** (`game_pad::NamedPress`). Punches used to stand in
for X wherever a prompt named it. "Press X then A near an enemy to perform a
Leap Off move" stood for fifteen seconds of a fight on December 31, and about
twenty punches went to the game. In a fight, told by the game's own combat
camera (the camera mover's class), a thrown fist is always Spidy's blow. Out of
one it is X when it is a punch: at least 0.4 m out from a point under the chin,
moving away from it at 2.2 m/s or more; one that goes steeply down counts only
if it goes ahead as well. Arms let fall and a guard going up are none. Where the
game has stopped its world for the line, any of them answers.

### On foot

QUICK WALK (`ground_walk.hpp`, in the movement module; on by default) answers one
thing of the game's walk: how far across the ground a step of its mover goes, in
the hero's states of plain walking alone (`Stance`: idle, run, landing). His
states, animations, footing, height and the kerbs he steps up stay the game's,
and so do the speeds, 5.6 m/s for a jog and 9.9 for a sprint; where the game has
him slower (a place to walk in, another hero) `learn` follows it. The game's own
walk took 0.73 s to 63% of a run and 0.75 s from a run to a stand, and went on
for half a second in the old way before it stood still to turn round.
`SpidyMotionWalkData` (112 bytes) has what it did; the session report's `walk`.

His states are still the stick's, and the game has a dead zone of its own: he
leaves his stand only past 0.36 of the stick's way, 0.40 across a corner, and
just past that he turns round on the spot first. So while his steps are answered
here the game gets more of the stick than the player gives (`GameStick`, for
game_xr's pad): 0.44 at least, from 0.2 on, and all of it until he is off, for
0.25 s at most. How fast he goes is the player's own tilt (`Ask::pace`), a slow
walk from 0.2 on.

The stick at rest, a step is answered only to end a speed he brought along: a
landing, a web let go of (`carried`). He then stands within 3 m (`room`), however
fast he came. Anything else that moves him is the game's: on a car's roof the
mover adds the car's own way to the step, and he keeps his place on it. With
SPIDY RUN on, a landing faster than 10 m/s is the swing's own run first
(`game_swing.cpp`), which slows by 10 m/s each second with the stick let go of.

The view's height is the other half (`native_steps.hpp`). The game's collision
steps up a kerb in one frame, and its feet springs (`1d57ff0`) shift the hero
after his pose is made. On foot in VR that shift is taken out, and the eyes, the
body's hands and the webs' starts take one lift a frame, which lets the ground's
jumps through over about 0.1 s and never more than 0.3 m (`StepSmoother`). The
report's `view_steps` says how far the four were ever apart.

Something narrower than 0.35 m is walked round and not mounted
(`SwingConfig::mountWidth`): lamp posts took players up.

**In a vent or a duct** the head stays a crouch's height over the floor. Three
things say it is one, in this order: the game's own flag for a place it keeps the
hero crawling in (`HeroTransitionManager` +0x18c, from the level's `MaintainCrawl`
volumes; `WalkData::keptCrawling`), a roof seen within 1.55 m
(`FloorCrawlRoof`), and the swing's `ventMode`, which lasts round a shaft's edge
(`game_swing::Data` version 5: `duct`, `kept`). The flag is why a save loaded in a
duct is right from its first frame, and it covers the duct whose roof no ray
meets, from either side.

### A blow

What the fist did is decided in `game_punch.cpp`'s `land()`: the guard first, then
the flow's count and the called blow, then how it is delivered (`deliver`), a
counter's extra, the hero's strength, and whether it knocks out. Then the damage
request, the game's sound, and the launch.

- **Two kinds of damage.** A plain blow is the game's melee damage (type 1). One
  that throws is kinetic (type 7), the only kind an enemy answers with a flight
  (`BotStateFlung`); Spidy writes the flight's velocity 11 to 13 ms later. The
  game adds the hero's strength to the first kind alone. On a save some way in, a
  plain blow took 3.09 points for each one asked and a kinetic one 1.50, so
  uppercuts and finishers were the weak blows. `DamageScale` measures both per
  enemy and asks for the difference.
- **A knockout flies.** An enemy a blow kills goes into `BotStateDeathAnimGame`,
  which no flight reaches. So the last blow leaves one point (`knocksOut`), sends
  the enemy flying whatever it was, and counts as the knockout; the landing, or a
  second blow, takes the point. Not for a smash that floors one on its feet, and
  not for bosses.
- **The strike's end.** It stops 0.95 m from the enemy's axis (within 0.08) and
  holds the player at rest for 0.12 s on the ground. It used to arrive where the
  enemy stood.
- **The glove and the burst** are at the chest joint, 0.14 m toward the eyes
  (`blow_hand.hpp`), and the drawn hand stays there through the hit stop, however
  far the player's own has gone on.
- **Hit stop** (`HitStopTuning`): time stops 0.07 s after the blow, 0.03 s after
  one that sends the enemy flying, so that the reaction has begun.

`Strikes` (version 5, 440 bytes) counts it all, `sent_off` and `finished` the
knockouts; `refused` and `blocked` say why a punch was none.

### Launch options

`Launch Spidy VR.cmd` passes its arguments to `tools\launch-game-vr.ps1`:

| Option | Effect |
|---|---|
| `-SwingSpeed 32` | Swing speed limit in m/s (1-65) |
| `-Weight 100` | How heavy you are while webs fly you, in percent of real gravity (40-300; 80 by default) |
| `-SnapTurn 30` | Snap turn angle in degrees; 0 turns it off |
| `-SmoothTurn 120` | Smooth turning in degrees a second at full tilt, instead of snap turning (0-360; 0, the default, snap turns) |
| `-Haptics 100` | Controller vibration in percent; 0 turns it off |
| `-ScreenSize Medium` | Size of the game screen in the headset: Small, Medium or Large |
| `-ScreenDepth Medium` | Depth of cutscenes on the game screen (stereo): Off (flat), Low, Medium or High |
| `-RenderScale 125` | Eye resolution in percent of the runtime's recommendation, per side (50-200; 100 by default) |
| `-Size 2048` | Square eye resolution instead of the runtime's recommendation (not with `-RenderScale`) |
| `-Upscale 67` | The size the scene inside each eye is rendered at, in percent of the eye's size per side; the game's temporal anti-aliasing brings it to the eye's size (50-100; 67 by default, 100 is anti-aliasing alone) |
| `-NoEyeAntialiasing` | The eyes as they were before October 10's eighth build: no anti-aliasing, no upscaling, for comparison |
| `-NoPromptHelp` | Leave the game's own button prompts alone: Spidy neither reads which button they ask for nor names the VR control in them, the game's tutorials, tips and Moves List keep its own wording (`vr_texts`), and the interact button is the game's Y as before (the pad layer still gives the whole controller) |
| `-NoWebGrab` | Webs swing only; they do not catch props or thugs |
| `-NoAirWebs` | A web that meets nothing within 100 m misses instead of holding in open air |
| `-NoWebShooter` | The trigger only reels |
| `-NoAimMarkers` | Start with the aim markers hidden (AIM MARKERS in Settings > VR WEBS shows them) |
| `-Flips` | Experimental flips on (off by default): in the air the left stick turns you over, and a tap of A flips you |
| `-FlipSpeed 240` | How fast a flip turns you at full tilt of the left stick, degrees a second (90-480, default 180) |
| `-TriggerWebs` | The trigger shoots and holds webs, and the grip reels them in and shoots web balls (WEB BUTTON: TRIGGER) |
| `-ArcadeWebs` | Arcade webs (WEB STYLE: ARCADE): webs go through lamp posts, signs, cars and other thin or loose things, and swings stay 6 m above the street |
| `-EyeHeight 1630 -ArmLength 590` | Your T-pose calibration in millimetres (the console's last "VR settings from the headset" line has it): Spider-Man's body takes your eye height and arm length, and the first gameplay asks for none |
| `-NoCalibrationPrompt` | Without a calibration, do not ask for the T-pose at the first gameplay (Settings > VR SETUP > CALIBRATE BODY still does it) |
| `-NoBody` | Hide the hero (no hands are drawn) |
| `-NoPunch` | Fists pass through thugs |
| `-OverlayWebs` | Spidy's overlay strands instead of the game's web lines |
| `-FullDesktopView` | Start the game with your own window settings, not the small VR window |
| `-StockMonitorView` | Keep the stock camera on the monitor (culling and shading follow it, not your head) |
| `-GameMonitorView` | The game renders its own head view for the monitor while you are in VR, as before October 10's eighth build (a third scene view; the monitor otherwise shows your left eye) |
| `-MonitorRate 30` | How often the monitor gets your left eye in VR, pictures a second (1-240; 30 by default; 0 is every frame, as before October 11). The launcher's "Monitor frame rate" |
| `-OwnShadows` | Each eye renders its own sun shadow maps, as before October 11; without it both use one set fitted to a lens covering both |
| `-NoEyeReflections` | The eyes without the game's screen-space reflections, whatever its Screen Space Reflections setting (they follow it otherwise) |
| `-EyeLensDistances` | The eyes judge detail, draw and texture distances by their own wide lenses, as before October 19: about half the flat game's distances (see [Graphics settings in VR](#graphics-settings-in-vr)) |
| `-NoEyePacing` | The game draws eye pairs as fast as it can, as before November 1; without it one pair a headset frame, each begun at the same point of the frame (`native_pace.hpp`) |
| `-NoEyeOcclusion` | Turn off the eyes' occlusion culling, for comparison |
| `-XrRuntime <manifest>` | Use this OpenXR runtime manifest instead of the one the headset is connected to |
| `-AttachOnly` | Attach to a game that is already running instead of starting it |
| `-Seconds 20` | A timed test that stops after 2-25 seconds |
| `-CaptureImages` | Save eye images (costs readback time) |

## Memory for a VR session

Two memory limits matter, and neither of them is RAM running out.

**Render memory.** The game keeps two frames of draw lists and render commands
in a 128 MB ring. Three scene views need more, so the launcher gives the game a
512 MB ring while the game starts (see the [changelog](CHANGELOG.md), October 5, fifth build). A few seconds
into VR the launcher prints either `Render memory: 512 MB for two frames (the
game's own: 128 MB).` or a warning that the game is on its own ring. After the
warning, close the game and start it with `Launch Spidy VR.cmd`. When the
session ends the launcher prints the most two frames used and how many frames
did not fit; the report has the same under `render_memory`. Since October
10's eighth build the game's own view is not rendered while you are immersive,
and a frame's commands fell from 7.6 to 5.6 MB at one measured spot (11.6 to
8.4 MB turning); the ring stays at 512 MB.

**Windows commit.** Windows promises each program the memory it asks for, out
of RAM plus page file, whether or not the program then uses it. The game's GPU
allocations count as well. In VR at 3072 x 3264 per eye the game takes about
17 GB of promises (measured before the eyes' scene was upscaled; on October
10 a laptop with an RTX 4080 Laptop GPU, 12 GB, measured 13.8 GB committed
and 6.4 GB of video memory on a rooftop with 0.2.11, 13.2 and 5.8 GB with
the eighth build's default upscaling, 14.2 and 6.7 GB with upscaling off).
On October 5 this PC had 61.6 GB of RAM with half of it
free, but other programs held about 50 GB of promises and the page file was
4 GB, which left 14-15 GB. The game went past that. Windows enlarges a system-managed page file when this happens, and while
it does, requests for memory can stall or fail. The report records
`free_commit_mb` at the start and at its lowest. Until October 10 the launcher
had a Memory row and asked before a start with less than about 19 GB left, and
the session printed a warning; all three are gone (the row was rarely green,
on a PC with 32 GB of RAM too, and players asked how to make it so). Either of
these makes room:

- Close large programs before a session: browsers, chat apps, game launchers.
- Give Windows a larger page file. System Properties > Advanced > Performance
  Settings > Advanced > Virtual memory > Change: clear "Automatically manage",
  select the system drive, choose Custom size with initial 32768 MB and maximum
  49152 MB, press Set, and restart Windows. While RAM is free the larger file is
  not read or written; it only raises what Windows can promise.

## Graphics settings in VR

Spidy does not change in-game graphics options at runtime. One persistent change
was made on October 4 for a performance comparison: the game's `VSync` registry
value went from 1 to 0 (backup in `reports/vsync-before-performance-test.json`).
When the VR launcher starts the game, it changes only the window settings
(windowed, size, position), frame generation, vertical sync, ray-traced
reflections, the aspect ratio, depth of field, sharpening and Windows.Gaming.Input for that
session and writes them back after the game closes; see
[Start Spider-Man in VR](#start-spider-man-in-vr).

The two eyes are extra native scene views. They inherit the game's own quality
settings, including textures, shadows, the Level of Detail setting, crowds
and ambient occlusion; not its ray-traced reflections, its motion blur (an
eye's buffers have no motion blur targets, so MotionBlurApply returns at
once), its speed blur (the radial blur its visual effects ask of every view,
which Spidy leaves out of the eyes since November 1: `radialBlur` in
`src/stereo_probe.cpp`), its full-screen effects that rework the picture (see
[What the eyes go without](#what-the-eyes-go-without)), its anti-aliasing and
upscaling, nor the distances
it judges detail by, which Spidy sets for them. For each eye, Spidy sets
only:

- the runtime-recommended resolution (3072 x 3264 in the latest session) times
  the render scale for the eye's image, and private scene buffers at the
  upscale's share of that (67% per side by default);
- the tracked eye pose and asymmetric headset lens, with the sub-pixel jitter
  the game's own camera has: a Halton (2, 3) point each frame (`eyeJitter` in
  `src/stereo_probe.cpp`; 8 phases at 100%, 18 at 67%, 32 at 50%);
- temporal anti-aliasing with upsampling, the game's own (since October 10's
  eighth build). An offscreen view gets none from the game with an upscaler
  chosen in its settings: the views' anti-aliasing mode (render context
  `+40c`) is then 0, and the upscaler (DLSS, FSR or XeSS: one instance, sized
  for the game's view) copies every offscreen view as it is. The eyes also
  had no jitter and no targets for it: the game makes a buffer set's
  `kTaaTarget0/1` and `kTaaDepth0/1` only for its own kinds of set, and sizes
  them by the game's display. Spidy sets the mode to 1 for an eye's job
  (`copyJob`), has the eye's set made with those targets (`initBuffers`) at
  the eye's size (`sizeBuffers`), and jitters the lens. The game's
  TemporalAa command then resolves the scene, rendered at the upscale's
  share, to the eye's full size from the last frames' samples.
  `SpidyEyeTemporal` chooses the parts and the share; the addresses are in
  [VALIDATION.md](VALIDATION.md). DLSS itself is not used for the eyes;
- the targets screen-space reflections need (since October 11's second
  build): the game makes `kSsrHistory` and the rest of that kind only for its
  own views' buffer sets, and its ScreenSpaceReflection command, queued for
  every view, returns at once without them. An eye's set is made with them
  (`initBuffers`: the six `kSsr` targets and the four shared half-size ones of
  the same kind; without those four the pass runs and adds nothing, as
  October 11's third build showed), unless Screen Space Reflections is off, or
  Ray-Traced Reflections on, in the game's settings when VR starts
  (`eye_reflections` in `tools/run_game_vr.py`) or `-NoEyeReflections` is
  given: then the eyes are as before that build. The buffers are made once,
  so a change of the setting reaches the eyes at the next VR start; the pass
  itself stops at once when the setting goes off;
- the active post-processing profile and the main camera's display path;
- the main camera's exposure, so both eyes are drawn equally bright. The game
  adapts exposure on the GPU, per view: a view's luminance pass (`18449f0`)
  averages the view's own image and moves the view's "Adapted Lum" buffer
  (view `+16f0`) towards it, later draws read that buffer (`t67`), and the
  tone mapper multiplies the image by it (`189c710`, `t11`). Each eye's render
  job reads the main view's buffer instead of its own (`shareExposure` in
  `src/stereo_probe.cpp`, since October 10's sixth build; until then each eye
  was exposed for what it alone saw). The numbers the game reads back to the
  processor (`+1708`, `+170c`) are copied from the main view as well. While
  the game's own view is not rendered (below) it measures nothing: the left
  eye then keeps its own exposure and the right eye takes the left's;
- the HUD's sRGB overlay setup pass, which the game skips for secondary views;
- avatar visibility while immersive VR is active (this also hides the avatar
  and its shadow on the monitor);
- the distances the game judges models by (since October 19). The engine
  scales every such distance by a number each view's scene submit takes from
  the view's lens (`189e4b0` puts it on view `+1cc4`: 0.6745 over the tangent
  of half the lens's width, or 0.3794 over that of half its height for a lens
  wider than 16:9), times view `+1cc8`, which only cutscenes set. It decides
  which detail level a model draws (`17930b0`), how far away a model is drawn
  at all (`1792b90`, `1796c40`, which also apply the Level of Detail setting)
  and up to where its textures are asked for (16 times its size times the
  scale, `17993e7`); many other systems read the same product. The game's
  65-degree camera has 1.06, an eye's 98-degree lens 0.59: in VR, windows came
  onto buildings, people onto the street and textures into focus at about half
  the distance the flat game has them. Each eye's `+1cc8` now brings its
  number to 1, the engine's own 68-degree lens (`matchDistances` in
  `src/stereo_probe.cpp`, `native_view::eyeDetail`: 1.71 for that eye, never
  below 1, at most 3). An eye's model jobs also ask for textures as strongly
  as for its image, not for the smaller scene the upscale renders
  (`setupModels` on the job setup `1796d20`: job `+2fc` is half the pixels per
  unit of lens tangent, from the view's rendered size, `+448` and `+44c`; 1.49
  times at 67%), as upscalers are meant to have it; what a job leaves out as
  too small to see (`+300`) stays at the rendered size. The session report's
  `appearance` has `eye_detail` and `texture_request_raise`;
  `-EyeLensDistances` (views option 64) is the old way, and
  `tools/probe_streaming.py` reads the texture streamer's requests (the
  `TextureStream` at `621b4e0`) and the game's own texture memory lines to
  compare the two.

While immersive, Spidy also moves the game's own camera view, the one on the
monitor, to your tracked head with a lens covering both eyes. The game does some
per-frame work only for that view: occlusion, "drawn in any view" checks, and the
shading inputs shared by every view of a frame, which carry the key-light shadow
setup and a camera position available to every shader. Moving the view lines
that work up with the headset. That view now covers a wider field of view than
the stock camera, which may cost some frame rate; compare with `-StockMonitorView`.

That view on the head, and the eyes, take NEAR CLIP's near plane (2 cm unless
the player chose another, 1 to 10 cm; `near_clip.hpp`, set by `game_xr.cpp` as
the settings apply) instead of the stock camera's 10 cm, which cut off hands
held up before the face. The engine's depth is reversed, so the nearer plane
costs no precision far away. Pull request 22 (iplusdvr), tried by its author in
a headset.

Since October 10's eighth build the game does that work for its view but does
not render it while you are immersive, both eyes are live and no game screen
is wanted (`restGameView` in `src/stereo_probe.cpp`: the view's `+1208` is
cleared, at which the game's SubmitScene, `19206a0`, leaves at once; views
option 32). Rendered, it took 5.1 ms of the GPU in each 28 ms frame on an
RTX 4080 Laptop GPU, as much as an eye at 67%, and a third of the frame's
shadow-caster commands. The window then shows the newest left eye instead,
cut to the window's shape about its middle (`mirrorEye` in
`src/native_eye_gpu.cpp`, drawn over the back buffer in the Present hook).
The view renders again the moment a game screen is wanted, in flat mode, and
when the session stops; `-GameMonitorView` keeps it rendering throughout.

RECORDING FOV (the tab's, last under DISPLAY, off by default; pull request 21,
iplusdvr) keeps it rendering too, for recording: with an angle picked
(`recording_fov::set`, from `game_xr.cpp` as the settings apply) `placeEyes`
leaves the view awake, so the window shows it instead of the left eye, with
none of Spidy's drawings, and every present reaches DXGI (`holdPresent` holds
them only while the window mirrors). Its lens is then not the head's lens but
`recording_fov::covering`'s: centred, of the window's shape (`flatAspect`, the
stock camera's), at least the angle across, and never covering less than the
head's lens, since the eyes rely on this view's culling, occlusion and far
buildings' full models. Unlike `-GameMonitorView`'s head lens it is not
stretched in the window. A Quest 3 (54 degrees out, 44 in, 48 up and down,
with `headView`'s 5%) in a 16:9 window needs 128.5 degrees, so the choices are
130, 140 and 150. Both of the frame's submits of the view take that lens
(`viewLens`: `activeView`, which sets up the frame's culling, and
`placeEyes`), and the eyes' shared shadow cascades stay fitted to the head's
lens (`shadowLens`): rendering, the view fits cascades of its own. The left eye
stands in for nothing then (`isActiveView` and `impostorQueries` act only
while the view rests), so far buildings draw their full models within the
game's own 145 m. The author measured it in a Quest 3 at 3032 x 3248 an eye,
standing in one place 30 s each: 117.1 newly rendered frames a second off,
84.5 at 130 degrees, 112.3 off again, about 3 ms a frame more. With
`-StockMonitorView` (the launcher's "Normal camera on the monitor") the view
stays the stock camera and the angle does nothing. The launcher shows the
setting in its Monitor card (`tabCombo`, the same `spidy_vr.ini` line).

Some of what a resting view no longer does was done for everyone. Far
buildings are impostors, cards standing in for the model, and which of them
draw their full model, with the lit windows and the rooms behind them, the
game decides for its active view alone (`189daa0`: the view at
ViewContextManager `+f8`): `ImpostorHQModelRegJob` (`16fb630`, `16fb750`)
applies that view's wanted state per impostor from its visibility queries
(`16faf10`, in each view's scene submit), and the impostor submit job marks
it (`16f8afa`). Resting, the game's view submits nothing, so until October
19's second build every building beyond the nearest stayed a dark card in VR
and lit up only while a menu rendered that view. Since then, while it rests,
the left eye stands in for it at those five checks (`isActiveView`: a hook on
`189daa0` that answers yes for the left eye from those five return addresses
only), and the session report's `appearance.impostor_frames` counts the
frames it did. Only one view may: the registration applies a view's wanted
states over the previous ones. How far away a building draws its full model
is what the view's queries carry in their result (`+88`): 145 m in the game
(`7a89170`, which region changes rewrite), more for a lens narrower than 65
degrees. While the left eye stands in, both eyes' results get 200% of it,
290 m (150%, 218 m, before November 1; `impostorQueries`, a hook on
`16faf10`; `SpidyImpostorReach`, and `--building-reach` for a session, set
50-400%); on October 19 150% cost nothing measurable at 3072 x 3264 eyes, and
200% about 1%; on November 1 neither moved the frame rate at 2688 x 2880.

The full models take their slots from the scene's slot pool, which the props
and details near the head (hibernate zones) share; a full pool refuses either
until slots free up (`190cb80`, counted by who asked: `building_refusals`,
`zone_refusals` in the report's `streaming`). The game's pool has 409,600
slots, the first of its Scene settings (`7a89780`), which only the scene
registry's setup reads (`19116c0`, once, as the world is made), to size the
pool's free-slot bitset (`+1b0`) and its share of the Scene Gpu Registry
buffer (`+140`, 0x80 bytes a slot). In a swing the far buildings filled it to
95% and it refused some. With the city loaded from farther out (below) the
lights were full at 275 m and the models at 300, and a parked car without a
place crashed the game. So the render memory module, loaded as the game starts,
raises four of these settings as the setup begins (`SpidyScenePools`): slots
409,600 to 655,360, models 204,800 to 327,680, lights 10,240 to 20,480 and
effects 8,192 to 16,384. That is 39 MB of the PC's memory and 20 MB of the
card's. The main thread's two scratch memories get 4 MB more each: each frame the
game lists every thing in one of them, and the larger list ended in a null
pointer. The report's `scene_pools` says whether it came in time.

**The city ahead** (`native_city.hpp`, `tools/probe_city.py`). The city loads by
tiles, 729 of 128 m a side, each once the player is within 150 m of its middle;
it takes a quarter to half a second. A building that comes within
ImpostorDrawDistance then fades in over its card in 24 steps. In VR nothing hid
the change, for two reasons. A fade begins only where a building that is already
loaded comes within the distance (`16f900f`), and with Spidy's at twice the
game's nearly every tile finished loading inside it. And a step is a run of the
job that draws the cards (`16f8ae0`), which runs once a view: 0.8 s at 30 frames
a second, 0.13 s for two eyes at 90. Now a building that has just loaded fades in
too, a fade takes 0.7 s at any frame rate (`FadeClock`; nearer than 12 m the
change is at once), and the tiles load from farther out: `Ahead` goes up in steps
of 25 m to 300 (`--city-ahead`, 150 to 500; 0 the game's), and comes down when
frames are late for four seconds, a pool is nearly full or memory is short, for
frames alone no lower than 225. The pools are watched while the eyes rest too (a
scene, a menu), since the tiles go on loading then. `--game-fades` keeps the
game's. The report's `city` has the distances, the tiles and why it last came
down. The game lists its tiles anew now and then and leaves them the distances
they had from here; taken for its own, those would have stayed for the rest of
the level (`Blocks`, `gameOwn`).

Which impostors are asked about is the deciding view's frustum, and nothing
outside it keeps its full model: each frame's wanted states start at none
(`16fadbe` clears the result's `+48`), the occlusion job (`16f8ae0`) sets one
for each impostor the view's frustum query returned (`191ecd0`,
"ImpostorSubmitQueries in frustum") within the reach, by which of its sides
face the view, and the registration (`16f8940` -> `16f7f30`) takes away the
full model of every other one that frame. With the left eye deciding, the
right eye's outer edge never counted, and a building lost its model as soon
as it left that eye's picture: swinging with the head ahead, the buildings
beside you were cards, and a look at one swapped it back, fading in and then
streaming its textures. Since October 27's sixth build the left eye's query
takes a cone about the head (`native_stream.hpp`): the lens over both eyes,
widened by 30 degrees each way to at most 80 from straight ahead
(`SpidyBuildingCone`, 0-60, 0 the eye's own lens), placed with the eyes
(`placeEyes`) and made into the 0x100-byte cull the game makes for an eye
(`187de80`, as `189fea0` does; `191ecd0` copies it before its job reads it).
The full models' slots come from a pool of the scene registry's (`7a42f80`:
size `+1c8`, in use `+1cc`, from the game's Scene settings) that the
hibernate zones, the props and details registered near the head
(`UpdateHibernateRegistration`, `1a22530`), take theirs from too, each
checking for room first (`190cb80`). So the margin eases off from 60% full to
none at 85% (`native_stream::poolMargin`), a degree a frame, and the report's
`streaming` has the pool's size, use and most.

Those hibernate zones follow the head already: the registration job
(`1a21720` -> `1a21d20`) gives it the active view (`7a34ec8`, the same view
`189daa0` tests), which Spidy moves to the head with the lens over both eyes,
and it registers the zones in that view's frustum within the on-screen
distance and the rest within the shorter off-screen one (`7a89184` to
`7a89190`). The world's units stream around the player (the hex streaming
source is the player's position unless a script sets another).

The texture streamer evicts by an account, not memory set aside: its room is
the budget (`7a793c0`, the Texture Quality's `TextureAlloc` size: 3,874 MB at
Very High, stored by `1891174`) less what it holds and loads and a 16 MB
reserve (`19b2d90`), and its heap is made with no size (`19b2e50`). In VR it
was full in every minute (3,858 to 3,872 MB on October 26, a 32 GB card with
22 GB unused). While both eyes render, `keepTextureBudget` raises it to at
most twice the game's, leaving an eighth of the card's DXGI budget for the
game, at least 2 GB, free (`native_stream::textureBudget`, from
`native_gpu::videoMemory`), looks again every two seconds, gives the game's
back for the session when less than 1 GB of that budget is left, and at stop.
A Texture Quality change writes the game's new budget, which is raised in its
turn. `SpidyTextureBudget(0)` keeps the game's.

What the player sees is the eyes' since October 20's second build. Each
view's scene submit clears its list of drawn instances (`+1b80`, a byte per
instance, `+1b88` of them; `1920e54`) and its model jobs mark what they draw
(`1799a7d`, through job `+2b0`). Gameplay reads the lists: the
ViewportUpdateSystem's enter and leave events from the active view's
(`214f150`), and "drawn in any view" from the game's pool views' (`18a1890`,
7 direct call sites, and 55 more through `159e940`, which passes it the
index at `+64` of the instance it is given). The callers named so far: the
pedestrian groups and bots (`d9aa90`, `dbb220`), `PedestrianSystem`,
`PedestrianInteractBotManager`, the joint matching of attached models
(`20cc568` and its neighbours), `ClosestOnScreenTargeting` (`5a3020`), the
target scoring (`211c950`, named by projects-87), `TrackingSenseFocus`
(`8e4800`) and `AmbientFlyerStraight` (`1d40a00`); the traffic phases
(`d67740` to `d6b8b6`) reach none of them within three direct calls.
Offscreen views get no list (`189ce20` skips kind 2), and a resting view's
list kept its last rendered frame, so from 0.2.12 on nothing in VR counted
as on screen. While the game's view rests, `placeEyes` clears its list each
frame and `setupModels` points each eye's model job at it;
`SpidyDrawnFrames` counts those frames. The clear is in the hook of
`1920240`, which `175a060` calls just before the views' scene submits
(`19206a0`), so gameplay reads the list at the same point of its frame as
in the flat game (a read between the clear and the jobs' marks finds it
empty there too). Other active-view-only work still
stops while the view rests: animated models get part of their joint update
only from the game's view (model job `+342`), and `189daa0` has about 15
other callers (shadows, post-processing, decals).

Since October 13 that left eye is the one the headset showed. The XR worker
draws Spidy's own things (gloves and webs, the aim markers, the combat marks,
the focus meter, slow motion's colour, the calibration panel) onto the
headset's images, after the game's eye was copied into them, so the game's
own image of the eye has none of them, and until then the window had none
either. After that pass the worker hands the left image to
`native_gpu::keepShownEye`, which copies it to a texture of the bridge's own
on the game's queue, and only when the window has drawn since the last copy:
one eye-sized copy for each picture the window gets, none for the headset
frames in between. `mirrorEye` draws that copy while it is fresh
(`shownEyeFresh` in `include/spidy/monitor_rate.hpp`: half a second) and the
game's image of the eye otherwise, which is the first picture after a menu
and the window of a headset that takes no frames. The window's picture is
later than it was by up to one of its own pictures. `SpidyPresentCount(3)`
counts the presents that drew a copy, `(1)` every mirrored one.

With STEADY HUD on the eyes have no HUD, which is a layer of the headset's own
then, and the window showed a game without one. `WindowMirror`
(`window_mirror.hpp`) draws the eye, cut to the window's shape about its middle,
and the HUD's panel on it where that eye sees the layer (`steady_hud::onEye`),
blended as the headset blends it. `SpidyPresentCount(4)` counts those presents.

The game presents its window once a frame whether or not it rendered a view
for it, and a present is not free: on a laptop whose screen hangs on the
other graphics adapter, each one of a 3840 x 2400 window took 8 ms of a 23 ms
frame (October 11: 43 frames a second with every present, 66 with none).
While the window mirrors the left eye, only the presents the monitor's rate
asks for reach DXGI (`holdPresent` in `src/native_eye_gpu.cpp`,
`include/spidy/monitor_rate.hpp`; 30 a second by default, the launcher's
"Monitor frame rate", `-MonitorRate`). The game goes on without the others;
the newest eye pair's pose was fresher for it.

The sun's shadow cascades are made once for both eyes since October 11. The
game's scene submit (`19206a0`) lets a view take another view's shadow sets
as a parent's, which it never does for offscreen views; the second eye's
submit now gets the first one's (`submitScene` in `src/stereo_probe.cpp`). A
view's cascades are fitted to its own lens, and the eyes' mirrored lenses put
their boxes most of a half size apart, so the first eye fits its set to the
head's lens covering both (`fitCascades`, `shadowLens`). That lens is wider:
the boxes are 15% larger a side over shadow maps of the same size, and shadow
edges that much coarser. A frame's render commands fall by a quarter; frames
a second by 1-3% where the graphics card is the limit and 4-10% where the
processor is. `-OwnShadows` is the old way. The light set (local lights'
shadows) is each eye's own still.

When it renders, the desktop view does so at the game window's size. Before the small VR window,
it rendered the full 3440 x 1440 desktop, about a fifth of the frame's pixels;
at 1290 x 540 it was about 3%, at 1720 x 720 about 6%, and at 1920 x 1080
(since October 9's seventh build, for the HUD: see
[The HUD in VR](#the-hud-in-vr)) it is about 7% of 3840 x 4080 eyes, 10% of
3072 x 3264 ones. The October 5
morning session averaged 44 new
stereo pairs per second at
3072 x 3264 per eye with the headset at 120 Hz; about 40% of the frames sent to
the headset repeated an earlier pair, which doubles fast-moving scenery. The
largest cost is the number of pixels rendered: choose a lower Upscaling
setting first (the eye's image keeps its size), then lower Virtual Desktop's
quality preset or the render scale below 100%. On an RTX 4080 Laptop GPU
(12 GB, drawing 74-80 W) on October 10, 3072 x 3264 per eye, without a
headset: 36 frames a second with 0.2.11, 39 with upscaling off, 61 at 67%
and 77 at 50% ([VALIDATION.md](VALIDATION.md)). Each view still renders its
own shadow maps. Ray-traced
reflections are computed for each eye. On this PC, motion blur, film grain, and
sharpening are at their lowest stored value (1), and depth of field, vignette,
chromatic aberration, and lens flares are off. Neither the game's motion blur
(its swing bonus included) nor its speed blur reaches the eyes, whatever the
setting (see above); the game's own view keeps both. When frames arrive slower
than the refresh rate, Virtual
Desktop repeats or synthesizes frames (Synchronous Spacewarp), which can double
fast-moving edges. A refresh rate the frame rate divides evenly, such as 72 or
90 Hz, gives a steadier cadence than 120 Hz. With SSW on, Virtual Desktop renders
the game at half the refresh rate and synthesizes the frames in between; at 90 Hz
that is 45 frames per second, close to the rate measured above, so most frames it
receives are new rather than repeats.

### What the eyes go without

Some of the game's effects stand on the screen instead of in the world
(`screen_effects.hpp`). Those that bend, smear or drain the finished picture are
made for one flat picture. In VR each eye got one of its own about the middle of
its own picture, some 12 degrees off straight ahead, and the two never met.
`drawPart` in `src/stereo_probe.cpp` (a hook at `19f0e40`, which draws one part of
an effect for one view) leaves such a part out of the eyes: one that follows the
screen (flags `300` at +18 of its record) and whose shader reads the picture,
asked as the game asks it for every draw (`174c8e0`). The aim's ripple, the
streaks of a dive and of a burst of speed, water on the lens and the red of low
health go that way. What only lies on the picture stays (a flash, smoke), and so
does everything in the world.

Two are kept, by their asset's id (`askedFor`), because the player asked for what
they show: the grey of MJ's look for clues, and High Contrast Background in the
game's accessibility settings. An effect a player turns out to need belongs in
that list. The report's `speed_blur.screen_effects` names every effect the eyes
went without, and how often. `SpidyEyeSpeedBlur` changes it in a running game: 0
the rule, 1 keeps the speed blur, 2 the screen effects, 3 both.

Two of the game's pictures Spidy draws itself, over each eye's finished picture
(`D3D12Renderer::Grade`), by direction instead of by pixel, so that both eyes have
them in the same places. The red edge at little health (`danger_rim.hpp`) starts
where the game's own does, just under a quarter of the most hit points the hero
can have (`HeroHealth` +88 over +80). The game's fade to black (`screen_fade.hpp`)
is read off its HUD movie's FadeOut and FadeIn, whose black box lay on the HUD's
panel in the middle of the world.

### What the player sees while the game's view rests

The game asks its own view whether a thing is in sight: `1890880` takes the
question, that view's render job draws the thing against the scene's depth and
counts, and `188e4e0` has the count of one of the last three frames. In VR that
view rests, so every answer was "not seen": a lesson that waits for a look never
went on, and a photo had something in its way (GitHub #88). Every view has
questions of its own (view `+1df0`), so the left eye answers while the game's view
rests (`native_sight.hpp`, the hooks in `src/stereo_probe.cpp`). A script that asks
whether the player looks at something (`1e35630`, `1e359a0`, `1e6c870`, `1e35230`)
draws a line instead, from the game's camera, two metres behind the head; that
line starts at the eyes. The report's `sight` counts questions, answers and looks.
`SpidySight` switches the two in a running game, to see a fault come back: 0
neither, 1 the questions, 2 the looks, 3 both.

### The phone in the hero's hand

The phone (`phone.hpp`) is a body among the game's own surfaces
(`native_phone.hpp`), not a picture over the finished eye. The game keeps, for
every pixel, the surface its light is to fall on: normal, colour, gloss,
distance and motion (docs/REFERENCE.md). Spidy draws the phone into those images
behind the last of the game's surfaces, with the depth the game has there. All
that comes after is the game's: the sun, lamps, shadows, reflections and the
anti-aliasing. The fingers in front of it stay in front. Its lit screen goes onto
the finished pair of eyes at the headset's full resolution
(`PhoneRenderer::screen`), wherever nothing is nearer than the glass.

- **Order.** A frame's steps have two of Spidy's (`native_phone::queue`): one
  between the surfaces and the depth the rest of the frame reads, one behind the
  HUD, whose image is emptied where the phone is in front. The GPU gets the
  drawing in the game's own order (`native_order.hpp`). Handed to the D3D12 queue
  directly it overtakes lists the game has still waiting.
- **Place.** The hand's joints are read once the frame's preparation is over
  (`makeHook`), when no pose changes any more; `phone_grip.hpp` lays the phone in
  them, and `body_ik.cpp` bends the fingers round it (`Hand::hold`), both fitted
  to the suit's glove.
- **Screen.** `phone_screen.cpp` paints it with the processor from the launcher's
  fonts, on a thread of its own (`PhonePainting`), about 30 ms a picture and only
  when it is to show something else.
- **The finger.** Where the other hand's index fingertip is in the phone's own
  frame, `native_phone::finger` takes from the same poses the picture is made
  from, so what is seen to touch it does. `PhoneTouch` makes presses of it,
  `PhoneUi::touch` what they do. That hand points as it comes near
  (`Hand::point`).
- **The glass.** Nothing stops the player's own hand there, so the solver does it
  for the hero's: `stopAtGlass` (`body_ik.cpp`) moves the wrist out of the screen
  by as much as the fingertip is too deep, turned as it is, once both arms are
  posed. Only a finger that came through the screen from the front; slid off an
  edge, the hand is the player's again over 0.1 s. `finger` still says where the
  player's own hand has the tip (`Result::heldBack` off again), so presses, slides
  and lifts are read from that.
- **When it cannot be.** Anything not as known, for longer than a moment, or no
  body to hold it (BODY off): `here()` says so, and `appendPhone` draws it over
  the eyes, as `phone_in_game=0` in `spidy_vr.ini` does always.

It costs the game about a frame a second in the open street (56 with it, 57
without). The report has it as `phone` (how many eyes it was to be in and was, why the
last one went without, what a step took) and under `pocket` (draws, misses,
`touches`).

## The HUD in VR

The game's HUD has two parts (`include/spidy/native_hud.hpp`,
`src/native_hud.cpp`, and the placement in `src/stereo_probe.cpp`):

- **The panel**: health, gadgets, minimap, prompts. `ui/export/ModelHudFull.gfx`
  is drawn into a texture (a `ScaleformRTTStream`: base 1920 x 1080, its width
  times the window's aspect over 16:9) that a 16:9 model ("modelHudFull", 2.25
  units tall) carries. `PlayerModelHudFollower` places that model every frame
  (`0x73ab80`, main thread) 20 m in front of the camera manager's camera
  (`0x60444d0`, read through `0x1642040`), scaled so the texture covers what
  that camera's view shows (at the October 9 save the view is 0.8125 half wide
  as a tangent, the model's 56% middle). It is drawn in each view's GUI pass,
  so the eyes draw it, but in VR that camera is still the third-person one.
- **The second movie**: world markers (POIs), subtitles, QTE and other
  prompts, pause menus. One Scaleform movie (global `0x7be3e00`) laid out in
  the window's pixels. The "Scaleform" render command (`0xa8`, handler
  `0x1d2b6c0`) draws a list of movies each frame (two lists at `0x7be3f40`,
  128 items of 24 bytes: movie, render target or 0 for the game's view, frame
  stamp, clear flag). The list holds the panel's movie (into the panel's render
  target, cleared) and this one (into the game's view), which the eyes never
  get. Its markers are placed through `0x1f10b60` / `0x1f10ad0` (to `0x1f10c20`:
  the active view's view-projection at view +0x100, returning 0 to 1 across
  the screen); the POI code calls them on the main thread.

What Spidy does:

- **Placement.** While immersive, after the follower's own placement, Spidy
  moves the panel in front of the head with the game's transform setter
  (`0x191c0e0`): 2 m ahead, the part the game's view showed spanning the HUD
  setting's width (`native_hud::halfWidth`: 50, 60 or 70 degrees across), all
  three scales changed alike. A transform set any later (at `0x1920240`, where
  the eyes are placed) did not reach the frame's render. The frame's head is
  latched once (`latchHead`, at the first camera submit, after the game has
  moved the player): the active view, the panel and the eyes all use that
  command and that travel, so the panel never trails the eyes
  (`offsetMismatch` stays 0). The game projects the markers before it moves
  the player, so they take `earlyHead`: the newest command's head, moved to
  where the frame will draw the player (`native_eyes::HeroTravel`: where the
  last frame drew him plus that frame's travel); `markerMismatch` is the
  furthest that head was from the frame's. From October 9's fifth build to
  October 10's third (0.2.8, 0.2.9) the markers latched the frame's head
  themselves, with the last frame's player: the active view, which the
  monitor shows, and the panel trailed the eyes by a frame of travel (up to
  1.35 m in a swing; `active_view_lag_frames` in the session reports).
- **Lazy follow.** The panel faces where `native_hud::Follow` turned it, not
  the head's exact way. The XR worker updates it every headset frame from the
  head's orientation in the tracking space (the room): it holds still while
  the head looks within 2 degrees of it, then glides back in front of the head
  (63% of the way every 0.15 s) until within 0.25 degrees, upright. It is
  reset to the head when play, the immersive view or a recentred room begins.
  The worker hands its orientation seen from the head to `native_hud::follow`
  under the eye command's serial; `latchHead` takes the one for its command
  and turns the head pose by it (`native_hud::turned`), and the panel and its
  markers use that turned pose, so the panel stays fixed in the room between
  glides. A head-locked panel shook on the headset: a quarter of the images
  shown in the October 9 session were earlier ones, turned by the runtime to
  the newer head, and the panel turned with them.
- **HUD setting.** `vr_settings::Values::hud` (0 off, 1-3 small to large) goes
  to `native_hud::setSize` whenever the settings apply. Off, the panel's render
  instance is left out of the eye views in `renderActor` (`0x17991a0`, per eye
  and draw), the second movie stays in the game's view and markers keep the
  game's projection; the game screen, which copies the game's view, keeps it
  all.
- **Texture.** For the session the panel's stream makes its texture at the
  second movie's size (the window's: `textureBase` picks the base width the
  stream's `int(base * factor)` turns into it; `+0x78`, `+0x7c`, and `-1` at
  `+0x9c` re-create it). The stream's update (`0x2104400`) runs on the main
  thread before the follower's update; clearing the follower's `+0xc0` makes
  that update bind the new texture in the same frame. `stop()` puts the game's
  size back and binds it. The panel's height follows the texture's shape
  (`panelHeight`, `textureAspect`): on December 31 Windows had snapped the
  window to 1276 x 1321, and the game's 16:9 model stretched what that window's
  texture held. `vr_display.HeldWindow` puts such a window back.
- **The headset's own layer** (STEADY HUD, on by default since January 1). The
  panel's texture is copied with each eye pair and shown as an OpenXR quad where
  the panel would hang, and the eyes leave the panel out. So its text keeps its
  own pixels. The sign that there is something to copy is the later of the
  texture's last barrier and its last draw (`hudDrawn`, `SpidyHudCapture` version
  4): once the eyes stop drawing the panel its barriers stop too, and until
  January 1 the layer then went stale after two seconds and the HUD blinked. Once
  a second 90 of the panel's rows are read back (`lookRows`) to see whether
  anything is on it; an empty one (the game hides most of its HUD in free roam)
  is no gap: skip reason 8, `skipBlank`. Every 30 s 540 rows are read, for the
  report's picture. An image of the layer is taken from the headset only when
  there is a command list to fill it with (`hudLayerReady`).
- **Second movie on the panel.** While the headset shows the eye views
  (immersive or flat; `eyesShown()` from `placeEyes` every frame), the render
  command draws the second movie into the panel's render target (stream
  `+0x20`, size at `+0x1cc`) after the panel's own movie, instead of into the
  game's view. Within 100 ms of the eye views stopping (menus, cutscenes,
  loads: the game screen), it goes back to the game's view.
- **Markers.** While immersive, the HUD's own callers of the two projections
  (return addresses in `0x72a000`-`0x7c0000` and `0x1f00000`-`0x1f10980`; the
  `0x81xxxx` callers are targeting code and keep the game's view) get the
  point projected from the head onto the panel (`native_hud::project` through
  the turned pose: where the line from the head to the point crosses the
  panel), with the game's margins for "on screen". On the flat screen the
  panel is where the game put it, so the game's own projection fits.

The VR window is 1920 x 1080 (`tools/vr_display.py`; 16:9 whatever the
desktop's shape, at most three quarters of its height). The game sizes its HUD
by the window's height: at 1080 rows the panel's texture (1920 x 1080) has
about the detail of a Quest 3's eye images at 125% across its 60 degrees
(1660 against 1640 pixels per unit of tangent; 1720 x 720 had 1490), and its
16:9 layout shows everything a third larger on a panel as wide as the 21:9
one of the fifth build. `SpidyHudData` (version 3) counts the
game's placements, panels placed and rejected, the texture's size and changes,
frames with the second movie on the panel, markers projected, the HUD setting,
frames and eye draws that left the panel out, placements the follow turned,
and the follow's angle from the head; session reports carry it as `hud`.
`tools/probe_hud.py` checks all of it in the game without a headset: it drives
VR-like eyes through head poses, the game screen and the flat screen, sets the
HUD's size and a turned panel through `SpidyHudSet` (the XR worker's follow
needs a headset), and saves both eyes and the window.

## Body haptics (bHaptics)

A bHaptics TactSuit (the vest, 32 motors), a TactSleeve on each forearm (3
each) and a TactVisor on the headset (4) feel what happens to Spider-Man. Three
parts:

- **The patterns** (`include/spidy/body_haptics.hpp`, `src/body_haptics.cpp`,
  in `spidy_core`, pure and covered by the core tests). The XR worker posts what
  happened (`Event`: a web shot, a web taking hold, a zip, a landing, a blow
  given or taken, Spider-Sense, slow motion, ...) and every frame what goes on
  (`State`: the body's velocity, each web's tension, a grab's pull, a charged
  leap, slow motion, the health). `Mixer::render` makes every motor's strength
  for one moment: the patterns are code, nothing is designed or deployed in
  bHaptics' portal. The vest's motors carry bHaptics' TactSuit Pro index (front
  0-15, back 16-31, rows from the shoulders, column 0 the wearer's left, from
  the diagram at docs.bhaptics.com/sdk/further/motor); `frontMirrored`,
  `backMirrored` and `visorMirrored` flip a side if the devices say otherwise.
  Directions are taken around the body from the torso's facing (`Facing`: the
  vest is not tracked, so it follows the head once the head turns past 34
  degrees, and turns with the room at once - snap and smooth turns, a wall
  stood on, a flip): a blow, a zip, a wall or Spider-Sense plays on a spot of a
  few motors toward where it comes from, the nearest at full strength
  (`Paint::toward`); the wind meets the motors that face the flight, in free
  flight only (in the air, off any wall, no web holding the player), from 15
  m/s. Strengths are a share of a motor's full strength at 100%: what goes on
  all the time stays under a third and grows from nothing (a web's pull 2% when
  hanging, 23% at the bottom of a fast swing; the wind 0-16%), events play at
  10-45%, the heaviest blows up to 75%. Every kind belongs to a `Group` (webs,
  combat, movement; the wind is its own), which the tab's switches silence.
- **The output** (`include/spidy/bhaptics_output.hpp`,
  `src/bhaptics_output.cpp`, the `spidy_bhaptics` library). bHaptics' C/C++ SDK
  2.7.1 (tact-cpp2, fetched by `tools/bootstrap.ps1`, the library's SHA-256
  pinned): its header names the functions, its `bhaptics_library.dll` is loaded
  at run time from beside the module, by a thread of its own, only once BODY
  HAPTICS is on. Every SDK call waits for the SDK's own worker, so the headset's
  frame loop never calls one. The thread renders the mixer every 40 ms and sends
  each connected device its frame (`playDot`, 100 ms long, a request id for each
  device), stopping the device's last frame first, so one plays at a time:
  whether the Player replaces a playing frame under the same id or plays both
  (and how it would mix them) is not to be seen from outside. Until the second
  build of October 20, 70 ms frames every 40 ms overlapped. A motor under 3% goes
  as off (`minimumLevel`); a device that falls quiet (a menu) is stopped at
  once. It connects with `registryAndInit`, which keeps reconnecting by itself:
  a Player started after VR is found; the Player lists its devices a second or
  so after it connects, so "no device" waits three seconds. Without a Player
  installed it shuts the SDK down and does nothing more; the library stays
  loaded until the game ends (one VR session a process; a library unloaded
  under its own threads is a crash).
- **The game** (`src/game_xr.cpp`): each controller pulse has its body pattern
  beside it; the state goes out once a frame, live only in VR play. Blows the
  player takes come from his health: `game_player`'s watch finds the hero's
  `HeroHealth` (vtable `38a6df0`, a `SegmentedHealth`, a `Health`; hit points a
  float at +0x88, 110 to 105 under a probe's blow of 5,
  `reports/body-probe.json`), the frame loop reads it, and a fall in it is a
  blow from the attack the game warned of last (Spider-Sense's threats, within
  a second), else on the chest and the back at once. Zips play toward the
  zipped webs' ends, walls on the side the swing's wall normal puts them, hand
  climbing's grips in their arm. Landings come from the swing's samples
  (`LandingWatch`: the speed it came down at in the flight's last fifth of a
  second).

**The first session on the devkit** (October 20, a TactSuit Pro and both
TactSleeves; the visor was not paired): 5,483 frames, none refused, but "way
too agressive, directionality didnt really feel like anything, felt like 0 to
100 always with sometimes still going when im standing". The report and the
Player's log showed why: the wind blew 94% of the time in the air (the swing's
speed was 31 m/s at the middle, and it blew from 12 m/s) and along walls too,
most events played at 50-100% on half the vest, frames overlapped, and the vest
faced wherever the head looked. The pause menu itself was quiet: nothing went to
the Player in its 4 s. Reading the Player: its log
(`%LOCALAPPDATA%\com.bhaptics.player\logs`, about a megabyte every 10-30 s while
a game streams) has every `SdkPlayDotMode`, `SdkStopByRequestId` and its active
request ids (each listed twice, a single frame's too), a second's resolution;
its legacy socket (`ws://127.0.0.1:15881/v2/feedbacks`) reports connected
devices but not the SDK's dots, and `isPlayingByRequestId` stuck on after some
streams, so none of them tells what a motor does.

**bHaptics' notes** (October 22, their haptics team, after playing it; they
singled out the web traversal, the wind, Spider-Sense and the hard landings as
working). Six changes, each in the core tests: a landing under 0.4 (a jump: the
game's comes down at about 9.4 m/s, 0.34) plays the vest's bottom row alone,
the rows above and the arms coming in up to 0.6; a charged leap's charging 30%
gentler; the heart a row higher; the player's attacks (heavy blows, finishers,
a web strike's rush, knockouts, counters) on the shoulders' two rows; a dodge
20% lighter (a perfect dodge as it was); a grab's pull also in its shoulder, at
40% of the arm's.

**The bHaptics app.** The Player knows an app by the workspace ID and API key
of an app on the [bHaptics Developer Portal](https://developer.bhaptics.com):
create one, add one event with any pattern (Spidy never plays it, but an app
needs one to deploy), deploy it, and make an API key (its API Key tab). The ID
is the workspace's: on October 20 the app's own record ID got "No workspace"
from bHaptics' server, and the workspace ID worked (the server returned the
deployed app, and the Player sent its event list within a fifth of a second of
connecting). A Player that connects but sends no event list within 5 s did not
take the app: the status says `rejected`. A build takes them from
`SPIDY_BHAPTICS_APP_ID` (the workspace ID) and `SPIDY_BHAPTICS_API_KEY` in the
environment, else from `bhaptics-app.local` beside `CMakeLists.txt`
(git-ignored):

```
app_id=...
api_key=...
```

The release workflow passes the two repository secrets of those names. A build
without them plays no body haptics and says so in the headset; `cmake` prints
which it has. bHaptics calls them no secret (every build carries them), but the
repository is public, so they stay out of it.

**The settings.** The SPIDY VR tab's HAPTICS section: CONTROLLER VIBRATION,
BODY HAPTICS (OFF, 25-100%) and four switches, WEB, WIND, COMBAT and MOVEMENT
HAPTICS (the player, October 20: "one switch per effect group"). BODY HAPTICS
is "Body haptics" in the launcher (`body_haptics` in `launcher.ini`),
`--body-haptics` for `tools/run_game_vr.py`, and rides XrConfig version 24 in
version 23's spare word; the switches are the tab's alone, kept in
`%APPDATA%\Spidy\spidy_vr.ini` (`body_haptics_webs`, `_wind`, `_combat`,
`_movement`) with the other tab-only rows. A session puts a copy of
`bhaptics_library.dll` beside the stereo module it stages
(`reports\stereo-modules\<sha256>\`). The session report's `haptics` (and each
sample's; `SpidyHapticsData` version 2) says what the connection did
(`no_player` on a PC without the Player), the devices on now and at any time,
frames sent, blows felt (and how many by an attacker's direction), landings,
the seconds of VR play with the Player connected and each device's share of
them with something playing and its strongest motor's mean then (`played`), the
switches on (`groups`) and the events by kind (posted, played or not); the
headset says once which devices are on, or why there are none. The library is
unsigned, like Spidy's modules: one more file an antivirus heuristic may look
at.

**Without the game**, `build\windows-ninja\spidy_haptics_test.exe` plays every
pattern through the same mixer and output: `check` (the Player and the devices),
`map` (each part of each device in turn, to say where it is felt; `--step`
waits for Enter), `effects` (each pattern with what it should feel like;
`--only NAME`), `stream` (a steady frame and a ramp: one buzz, or a pulse?).
`--dry` needs no Player and prints the frames as the devices would get them, a
digit a motor in tenths rounded up (1: 3-10%, 9: over 80%), the vest's front
and back row by row from the wearer's left; `--app-id` and `--api-key` try an
app before a build has it.

## Run the lab

Connect Quest 3 to Virtual Desktop on this PC, then double-click
`Launch Spidy Lab.cmd`, or run:

```powershell
.\tools\launch-lab.ps1
```

Use `-Probe` to check the runtime without starting a headset session; it
lists the controller layouts the runtime takes ("Controller layout Touch:
taken"). The default
launcher uses VDXR for its own process. `-SystemRuntime` uses the registered
OpenXR runtime instead. Neither option changes the system registration.

| Quest Touch control | Action |
|---|---|
| Aim hand, squeeze grip | Shoot that hand's web |
| Keep grip held | Keep swinging |
| Release grip | Release web and retain momentum |
| Hold trigger while attached | Reel the web in (release it first if it was held when the web attached) |
| Pull hand sharply away from the anchor | Zip once per attachment |
| Aim at a crate, barrel or thug (a yellow marker shows it), squeeze grip | Web it |
| Trigger on a webbed prop or thug | Reel it in until it hangs from your hand |
| Pull hand sharply back from it | Yank it to your hand |
| Swing your arm and release grip while it hangs from your hand | Throw it |
| Left stick | Move / steer |
| Right stick left/right | 30-degree snap turn |
| Right A | Jump; shortly after a zip landing, point launch |
| Left Y | Reset to the lab rooftop |
| Escape on PC | Exit |

Clear shots that reach no surface create a fixed anchor at maximum reach
(100 metres by default). Hold grip and pull the trigger to reel toward either a
real surface or an open-space anchor.

The lab starts on a rooftop. Controller markers and colored aim markers indicate
each hand. Tracking/focus loss releases webs and requires releasing grip before
reattaching. The lab has no desktop mirror or in-headset menu yet. Its collision
world uses static boxes and a swept sphere; room-scale head/body collision is
still pending. The user has confirmed the lab works on Quest 3 through Virtual
Desktop. Detailed haptic, recentering, comfort, and performance checks remain open.

## Verify without a headset

```powershell
.\build\windows-ninja\spidy_tests.exe
.\build\windows-ninja\spidy_graphics_test.exe reports\graphics
.\tools\launch-lab.ps1 -Probe
python tools\inspect_game.py "C:\Program Files (x86)\Steam\steamapps\common\Marvel's Spider-Man Remastered\Spider-Man.exe" --output reports\game-inspection.json
python tools\discover_render_types.py "C:\Program Files (x86)\Steam\steamapps\common\Marvel's Spider-Man Remastered\Spider-Man.exe" --output reports\render-types.json
```

The graphics check saves left/right BMP images and checks near-object parallax,
typed and typeless image copies, and tracked hand overlays on the same device/queue.
It does not verify an OpenXR headset session or game rendering. Spidy loads its
modules from this workspace; there is no game-folder installer in this build.

Two probes check eye rendering in the running game itself, with no headset.
Each needs a freshly started game, because a Spidy module starts only once per
game process. `tools\vr_launcher.py` starts the game the way the VR launcher
does, in the small window and with Spidy's render memory (`--ring 0` keeps the
game's own 128 MB ring, for comparison).

```powershell
python tools\vr_launcher.py                    # start the game, then load a save
python tools\probe_eye_frames.py               # at the main menu
python tools\probe_web_frames.py --views 13    # in free roam, with open space ahead
```

`probe_eye_frames.py` drives two eye views with a moving pose and counts, for
every eye render job, whether its pose was placed in that frame and whether its
previous camera differs from its current one. `probe_web_frames.py` swings and
reels at the VR launcher's settings with a game web held in front of a sideways
eye camera, and measures how far the web's first point is from where that
camera expects it. It runs the first half with the eyes placed a frame late, as
before October 5, for comparison, and saves left-eye images with a marker at
the expected start. Its report also lists every physics step of the swing.
`--views 13` moves the game's own view to the eyes as a VR session does, so the
frame carries three scene views; the report's `render_memory` shows what they
used, and the check fails if any frame's render memory did not fit.

A whole VR session runs on the simulated headset, `spidy_sim_headset.dll`, an
OpenXR runtime that shows its frames to nobody. It is used only where it is named,
never by the launcher:

```powershell
python tools\run_game_vr.py --auto-launch --xr-runtime build\windows-ninja\spidy_sim_headset.json --stop-after 120
python tools\sim_headset.py state              # what the session shows and what the hands do
python tools\sim_headset.py press a            # a button, as the player would press it
python tools\sim_headset.py picture opening    # both eyes, as reports\sim-headset\opening-0.png and -1.png
```

`sim_headset.Headset()` moves the head and hands and holds sticks, grips and
triggers from a script. `take()` has the next frame written without a stall and
`develop()` makes the pictures later, so a fight can be filmed (`shrink=4`: one
pixel for the mean of sixteen). An eye's picture is not symmetric: straight ahead
is at 62% of the left one's width and 40% of its height. The HUD layer is a file
of its own, since it is no part of the eyes' pictures. A test that casts rays
through the session's own batch ends that session ("Controller world rays").
Back up the saves first, and play on an empty profile: the
game saves over the one it has. Steam set to offline mode keeps the test saves out
of its cloud. The game reads controllers only while its window is in front, so
nothing else can use the PC meanwhile. In its menus a short tap of a stick is one
row; look at a picture before each A. A copy of the profile's `slotN-s.save`, taken
right after a checkpoint and put back before a start, brings a session to the same
spot again. To show that a change is what cures a fault, switch it off there and
see the fault come back (`SpidySight`, `SpidyEyeSpeedBlur`; `call_remote` in
`tools/observe_game.py` calls such an export from outside).

`spidy_costume_preview out.bmp hat` draws what the main menu's Spider-Man wears
without the game (in it, the report's `menu_costume` says how often he was found and
drawn, and what stood in the way). Its shaders stay at shader model 5.0: the game brings an old
compiler of its own, which knows no later one.

A session's report says what stood in the way: `view_switches` (each stay on the
game's screen with its reasons, asks, presses and what the game got), `strikes`
with `refused`, `blocked` and `came_to_nothing` (a fist is too slow only when it
went 0.3 m at the marked enemy at 1.7 m/s or more, and its hand shot no web within
0.3 s: an arm coming up into the guard or out to aim is no try), and in a session
that never started VR `problem`: `windows_policy`, `antivirus`, `administrator` or
`game_restart`.

For the next integration session, load free roam and run
`python tools\capture_game_state.py`. It checks the running executable's SHA-256,
scans up to 8 GiB of cacheable private writable memory within a 45-second budget, and samples
plausible player/camera objects for three seconds. `reports/live-camera.json`
records partial scans explicitly; absence of a candidate does not mean the
object does not exist. Reuse current-process candidates with `--seed-capture` to
avoid another heap scan. These observations do not verify a render or physics ABI.

The optional callback diagnostic is built with `tools/bootstrap.ps1 -Observer`
and `tools/build.ps1 -Observer`. Its launch/capture/stop workflow is documented
in [AUTOMATION.md](AUTOMATION.md). A 30-second free-roam run captured 3,362
valid camera/player observations; its hook was disabled and original entry
bytes restored afterward. Native eye rendering is now demonstrated in a bounded
diagnostic; the playable VR game adapter is still in development.

## Development map

See [validation results](VALIDATION.md) for what passed locally and what
still requires a running game or headset.

| Path | Role |
|---|---|
| `include/spidy`, `src/swing.cpp` | Engine-independent physics and control logic |
| `src/xr_session.cpp` | OpenXR timing, tracking, actions, stereo submission |
| `src/d3d12_renderer.cpp` | Lab renderer, tracked hand overlay, diagnostic readback |
| `src/native_webs.cpp` | The game's own web lines, started at the tracked wrists |
| `src/web_grab.cpp`, `src/lab_props.cpp` | Web grab: catching, yanking, carrying and throwing props and characters; the lab's props |
| `src/web_tie.cpp`, `include/spidy/web_tie.hpp` | The web tie (WEB TIE, off by default): a webbed-up enemy stuck to a surface until the fight is over (the gesture, the ties' law; `game_grab.cpp` holds them in the game) - [WEB-TIE.md](WEB-TIE.md) |
| `src/web_line.cpp`, `include/spidy/web_line.hpp`, `include/spidy/game_lines.hpp` | Web lines (WEB LINES, off by default): a taut web between two surfaces (the gesture, the lines, rays meeting them; `game_swing.cpp` keeps them, `native_webs.cpp` draws them) - [WEB-LINE.md](WEB-LINE.md) |
| `src/body_ik.cpp`, `src/native_body.cpp` | The player's body: the solver, and the hero's joints turned after the game's pose writer |
| `src/body_calibration.cpp`, `src/overlay_text.cpp` | The T-pose calibration (the player's eye height and arm length, and its panel in the headset); the overlay's stroke font |
| `include/spidy/seated.hpp` | Seated play and HEIGHT: the standing eye height (HEIGHT's, a standing calibration's, or a 1.76 m player's), the lift measured from where the player sits (first second of play, again after a recenter), and the frame raised for what the game's world places from it - never the poses the headset's layer is submitted with |
| `tools/game_freeze.py` | A game that stops answering during VR: the minidump of its threads `run_game_vr.py` writes once (no image, frame, camera commit or controller read for 8 s, its window not responding), and each thread's code addresses by module for the report's `freeze` |
| `include/spidy/guard.hpp`, `include/spidy/game_guard.hpp`, `src/game_guard.cpp`, `include/spidy/guard_pose.hpp`, `include/spidy/recoil.hpp`, `tests/guard_tests.cpp` | Enemy types (the launcher's ENEMY TYPES, off by default): the enemies that block in the base game block the base attacks until they are webbed or stunned. The rules and the book of who guards, the guard pose and the view recoil are pure (`spidy_guard_tests`); `game_guard.cpp` reads each enemy's classes in the game, keeps `guard.txt` and the log's `GUARD` lines |
| `include/spidy/block_sound.hpp`, `include/spidy/web_block_sound.hpp`, `include/spidy/voice_pool.hpp`, `src/voice_pool.cpp` | The block sounds of Enemy types (a baton, a sword, a slayer, a shield; the long web's refused pull), embedded in the build, and a pool of voices (a thread of its own, opened as a sound needs one) that plays a few at once, where PlaySound cuts each sound at the next |
| `src/punch.cpp`, `src/game_punch.cpp` | Punching: fists against characters, and the game's own melee damage for each punch |
| `src/web_strike.cpp` | Fighting across the room: the web strike that flies the player to the thug a fist is thrown at, and the dive (`WebStrike::dive`), the player's own flight on course for the marked one that takes him the rest of the way feet first with a blow as hard as he was fast; the flow's count and finisher, how each blow is delivered (melee, or the kinetic blow that sends him flying), and the hit stop; `game_punch.cpp` runs it (the player's velocity in `game_punch::Player`), `game_swing.cpp` flies the player, `game_xr.cpp` slows the dive's last moment (`Moment::dive`) and kicks the legs out (`body::Targets::kick`) |
| `include/spidy/blow_hand.hpp`, `include/spidy/blow_sign.hpp`, `include/spidy/sense_badge.hpp` | Where the drawn hand and the burst are as a blow lands; the called blow's sign; the badge of an attack about to land (pure; the two styles draw them in `web_visual.cpp` and `tech_marks.cpp`) |
| `include/spidy/bystander.hpp` | Civilians, police and the street's crowd: whether a hand points at one |
| `src/spider_sense.cpp`, `src/game_sense.cpp` | Spider-Sense: the game's own warnings of an attack about to land, read from the hero's `HeroDodgeManager` (`game_sense`), what each asks for, the counter a fist thrown at the attacker makes and the blow after it (`spider_sense`); `game_punch.cpp` runs it, `game_xr.cpp` tingles and draws the marks (`web_visual.cpp`'s `appendSense`, `appendSenseSight`) and dodges by moving (`MoveDodge`: the head's move in the tracking space out of a warned attack's way is the game's B, that way) and on a web (`WebDodge`: when a web carrying the player starts the game's own dodge, `game_dodge.cpp`) |
| `src/impact_sound.cpp` | The headset's own blow sounds (BLOW SOUNDS: SPIDY, and GAME while the game's are not there) and a strike's rush, synthesized as WAVs in memory |
| `src/game_sound.cpp`, `tools/probe_sound.py` | The game's own melee impact for Spidy's blows: the Melee Impact Event's five switches (where on him, how hard, the flow's count, in the air, a fist or a web strike) set on the one struck's sound sources (the player's when he has none) and its hit sound played on him, on the game's main thread; the BLOW SOUNDS row says whether (`SpidySoundMode`), `SpidySoundData` whether the game plays them (`live`) |
| `include/spidy/game_pad.hpp` (`TemplePress`, `SuitPowerPress`, `NamedPress`) | The VR gestures that press the virtual controller: a hand at the temple with its trigger (the game's R3, its scan), both hands at the chest with both triggers (its L3 + R3, the suit power), the controls of the names the game shows (its prompts) |
| `src/phone.cpp`, `src/phone_music.cpp`, `src/phone_pc_media.cpp`, `src/song_name.cpp` | What Spidy's phone does: its draw from a back pocket and the way back (`PocketDraw`), whose controls are whose (`PhoneHold`), the stick's steps and the finger's touches on its screens (`PhoneUi`, `PhoneTouch`, `phone_layout`), MUSIC (the songs in the Music folder, their names from their tags; or what the PC plays), MENU (the game's Back, its menu of the map, suits and skills; `Walk::menu`), GEAR (the gadgets) and CAMERA (its D-pad up, its camera) |
| `src/native_phone.cpp`, `src/phone_renderer.cpp`, `src/phone_model.cpp`, `include/spidy/phone_grip.hpp`, `src/native_order.cpp` | The phone as a thing of the game's world ([The phone in the hero's hand](#the-phone-in-the-heros-hand)): its steps in the game's frame, its drawing into the game's surfaces and of its lit screen, its shape and materials (pure), how it lies in a hand (pure), and work of Spidy's in the game's order on the GPU |
| `src/phone_screen.cpp`, `src/phone_painting.cpp`, `apps/phone_fonts.rc`, `apps/phone_preview.cpp`, `tests/phone_screen_tests.cpp` | Its screens, painted (pure), the thread that keeps them painted, their fonts, a preview and the tests |
| `src/safe_read.cpp` | The game's memory copied without a fault and without asking Windows about it first |
| `src/phone.cpp` (`appendPhone`), `src/d3d12_renderer.cpp` (`Picture`) | The phone drawn over the eyes where the game cannot have it: its body in triangles, its painted screen laid on the glass (6 mip levels, sampled anisotropically on a quad at `phoneScreenCorners`, its corners round). Until October 24 every layer of the screen was its own sheet in the scene, a fraction of a millimetre over the last, and they fought for depth at arm's length. `game_xr.cpp` draws the whole overlay about the eyes' middle (`about`), not the world's origin: 1-2 km out in the city, the eye's view-projection in single floats is off by a tenth of a millimetre per vertex, and the screen, 0.3 mm over the glass, lost to it at 293 of 8242 points in the GPU test's check (none about the eye) |
| `src/body_haptics.cpp`, `src/bhaptics_output.cpp`, `apps/haptics_test.cpp` | Body haptics on a bHaptics vest, sleeves and visor: the patterns (pure, in the core tests), the bHaptics SDK on a thread of its own, and the test tool without the game ([Body haptics](#body-haptics-bhaptics)) |
| `src/shooter.cpp`, `src/game_shooter.cpp` | The web shooter: trigger pulls and their aim, and the game's own web-shooter shot fired from the hand |
| `include/spidy/throw_aim.hpp`, `src/game_throw.cpp` | The game's throw of a prop aimed by the free hand: the hand's aim made a throw's (pure, in the core tests), and the hooks on the aim manager's getters that hand it to the game's throw (`SpidyThrowAim`, `SpidyThrowData`, `SpidyThrowStart` for a probe) |
| `include/spidy/game_dodge.hpp`, `src/game_dodge.cpp` | The game's own dodge for a player a web carries: the hook on the hero's HeroDodgeManager update that starts and ends the traversal dodge's kind when `spider_sense.hpp`'s `WebDodge` asks (`SpidyDodgeData`; `SpidyDodgeStart`, `SpidyDodgeStop`, `SpidyDodgeTest` for a probe) |
| `src/slow_motion.cpp`, `src/game_time.cpp` | Slow motion: the left stick's click, focus and the eased time scale; the game's own time system slowed to it (its look: `D3D12Renderer::Grade`, the meter in `web_visual.cpp`) |
| `src/game_grab.cpp`, `src/native_bodies.cpp`, `src/game_targets.cpp` | Web grab in the game: candidates, freed Havok props, flung bots |
| `src/native_render_memory.cpp`, `tools/vr_launcher.py` | A larger per-frame render memory ring, installed while the game starts |
| `src/web_visual.cpp` | Fallback game-style web strands for the headset overlay and lab; the printed marks |
| `src/tech_marks.cpp`, `include/spidy/soft_shapes.hpp` | The marks in UI STYLE TECH, the game's HUD look; the soft-edged shapes both styles draw with |
| `src/prompt_buttons.cpp`, `include/spidy/prompt_buttons.hpp` | The game's own button vocabulary: what each icon id of its nine device families asks of the pad, the letters its prompt texts spell out (its `[BTN_*]` tokens and the `[ACTION_*]` words its virtual pad's Generic icons draw: `[ACTION_WEB_YANK]` is LB + RB), which of them VR play can send, what the player does instead, and a prompt text rewritten in those terms (`pairOnX`: LB + RB as X). Pure and covered by the core tests; `game_pad.hpp` is built on it |
| `src/game_fp.cpp`, `include/spidy/game_fp.hpp` | First-person cutscenes (launcher: FIRST-PERSON CUTSCENES, CUTSCENE HEAD TRACKING, DISABLE THEATER SCREEN ENTIRELY; options bits 22, 23 and 24; `sceneCamera`: the scene's own camera, level, as the "head" where none is found or by choice): a worker thread finds the skeleton that plays the scene's character (the hero's entity, or the stand-in and its body twin while the hero is parked) through the entity pool (base pointer `0x7a44380`, count `0x7a4439c`, 0xc0 bytes an entry), the render thread samples its head joint (hash `0x37519912` through `0x1775a80`) once a game frame and keeps what sits at that joint hidden (DrawOff `0x191afb0`, DrawOn `0x191b880`); eye command `anchored 2` (`native_eyes::onHead`) puts the XR worker's relative eyes on that head in `stereo_probe.cpp`'s `resolveScene` |
| `src/vr_texts.tsv`, `src/vr_texts_table.inc`, `src/vr_texts.cpp`, `include/spidy/vr_texts.hpp`, `tools/game_texts.py` | The game's tutorials, help lines, prompts, hint cards, loading tips, Moves List and skills in VR wording, buttons in plain text: 668 texts by tag, each with the hash the game's lookup takes and the English it replaces (only those words, so another language or a changed line keeps the game's own), and what a VR wording asks for (`asked`: the game's own buttons, which NamedPress sends). Pure and covered by the core tests; the TSV is the source, `game_texts.py table` writes the `.inc` |
| `src/game_prompts.cpp`, `tools/probe_prompts.py` | What the game is asking for now: the prompt and QTE interface watched through `game_menu`'s hooks on the UI's call wrapper, its text lookup and its HUD prompt widget (show `0x7793d0`, hide `0x77a1e0`), the live demand the interact button sends, the rewritten copies of prompt texts the game is handed, the counters a session report carries; plus the October 11 research exports (for a game with no VR session running) |
| `src/game_offers.cpp`, `src/game_warp.cpp`, `include/spidy/offer_pointing.hpp`, `tools/research_warp.py` | The game's interactions on Spidy's wall: the hero's offer processor, each offer's check and a vent's own check answered as the game's crawl would where the swing holds the player, and the offers it gathered near him; a hand pointing at one (or the look, where neither hand does) and the interact's use of it - the game's own crawl entry under him (`game_warp`), its pick, then its Y; the in-game check (`research_warp.py --use`) |
| `src/game_xr.cpp`, `src/game_tracking.cpp` | Native eye presentation and Quest controls |
| `include/spidy/presentation_gate.hpp` | When the headset shows play and when the game's screen ([Play, or the game's screen](#play-or-the-games-screen)) |
| `include/spidy/native_sight.hpp`, `include/spidy/screen_effects.hpp` | What the player sees, answered by the left eye while the game's view rests; the game's full-screen effects the eyes go without (the hooks for both are in `src/stereo_probe.cpp`) |
| `include/spidy/danger_rim.hpp`, `include/spidy/screen_fade.hpp` | The red edge at little health and the game's fade to black, drawn over each eye by `D3D12Renderer::Grade` |
| `src/title_costume.cpp`, `src/costume_renderer.cpp`, `src/native_costume.cpp`, `apps/costume_preview.cpp` | The main menu's Spider-Man in a VR headset, and over Christmas a Santa hat: the shapes (pure), their drawing, finding him in the game and drawing onto its picture before its menu goes over it (`SpidyCostumeData`), and a preview without the game |
| `include/spidy/season.hpp`, `apps/launcher/christmas.cpp` | Christmas by the PC's date: the launcher's snow, lights, hat and greeting |
| `apps/sim_headset.cpp`, `tools/sim_headset.py` | The simulated headset: an OpenXR runtime for tests that shows its frames to nobody, and the script side that moves its head and hands and takes pictures ([Verify without a headset](#verify-without-a-headset)) |
| `include/spidy/wall_roll.hpp`, `src/swing.cpp` (`climbInputs`) | Hand wall climbing: palms that hold the wall and pull, the two-grip roll of the view |
| `include/spidy/flip_reprojection.hpp` | FLIP REPROJECTION: each eye pair's layer poses turned by the tracking space's turn in the world since it was rendered (`NativeEyeFrame::rigTurn` against this frame's), about the head, and the overlay's held things (hands, aims, phone, gadget wheel, calibration panel) turned back so they stay with it; `SpidyReprojectData` for the report's `flip_reprojection` |
| `include/spidy/steady_hud.hpp` | STEADY HUD: the HUD panel as an OpenXR quad layer of its own (`XrRuntime::fillHud`/`hudQuad`), placed in the tracking space where `native_hud::Follow` holds it, as wide as the panel showed; the panel's texture copied with each eye pair (`native_gpu::wantHudLayer`/`latestHud`/`fillHudLayer`) and left out of the eyes while the layer shows (`native_hud::layered`) |
| `include/spidy/hud_capture.hpp` | `SpidyHudCapture`, with STEADY HUD on (off, none of it runs): the panel texture's D3D12 resource as `native_hud` finds it, its state through the game's barriers, a look at 90 of its rows a second, a picture every 30 s (the report's `<report>-hud` pictures) and STEADY HUD's copies and layer frames |
| `include/spidy/window_mirror.hpp`, `src/window_mirror.cpp` | The game's window while the headset is on: the left eye as the headset shows it, and the HUD's panel where that eye sees STEADY HUD's layer |
| `include/spidy/realistic_flip.hpp`, `tests/realistic_flip_tests.cpp` | Realistic flips: spin from the webs' pull, a let-go swing and arm swings, drag, and the way back upright |
| `src/native_hud.cpp`, `include/spidy/native_hud.hpp`, `tools/probe_hud.py` | The game's HUD in VR: its panel in front of the head, the second movie (markers, subtitles, prompts) on it, and its check in the game |
| `src/native_rays.cpp`, `src/native_movement.cpp`, `src/game_swing.cpp` | Native world queries and collision-controlled swing requests; the rays that stand in for the player's body pass what it passes (`native_rays::meets`, his mover's collision profile) |
| `include/spidy/ground_walk.hpp`, `src/native_steps.cpp` | QUICK WALK: the speed across the ground of a step on foot (pure; `native_movement.cpp` applies it) and the stick as the game gets it (`GameStick`); the view over uneven ground ([On foot](#on-foot)) |
| `src/native_city.cpp`, `tools/probe_city.py` | The city ahead: fades for buildings that have just loaded, and how far out its tiles load |
| `src/lab_world.cpp`, `apps/xr_lab.cpp` | Synthetic collision world and VR lab |
| `tools/inspect_game.py`, `tools/discover_render_types.py` | Offline game research |
| `src/game_observer.cpp`, `tools/observe_game.py` | Opt-in native camera callback diagnostic |
| `tools/game_driver.mjs` | Observed game launch, screenshots, and input workflow |
| `tools/vr_display.py` | Small desktop window, no frame generation, no vertical sync, no ray-traced reflections, Aspect Ratio at Auto and no Windows.Gaming.Input for VR launches; restores the game's settings |
| `src/stereo_probe.cpp`, `src/native_eye_gpu.cpp`, `include/spidy/eye_resolution.hpp` | The eyes' scene views: their buffers, lenses, anti-aliasing and upscaling, exposure; the game's own view at the head and its rest; the staged eye pairs and the monitor's left eye |
| `tools/probe_vr_load.py`, `tools/probe_render_commands.py`, `tools/probe_exposure.py` | The eyes' cost and picture in the game without a headset: frame rate, GPU time by view, render commands by view, and both eyes' brightness |
| `tools/xr_runtime.py` | The OpenXR runtimes, and the one a headset is connected to (`--detect`) |
| `docs/MILESTONE-1.md` | In-game acceptance criteria and remaining integration work |
| `docs/REFERENCE.md` | Reference mechanics, executable evidence, source attribution |

The bounded adapter connects `spidy_openxr` to the game's D3D12 device and direct
queue, then copies matching native eyes after their submitted GPU markers.
See [milestone details](MILESTONE-1.md) for its remaining validation.
