# bf4-vr: notes for agents

VR mod for the Battlefield 4 single-player campaign (Quest 3 via Steam Link). Plans and open work
live in **GitHub issues** (DanInDev/bf4-vr); verified facts live in `docs/` and `re/notes/`.
Read those instead of reconstructing history.

## Start here

- `README.md` status and controls; `docs/architecture/` the technical notes: `overview.md` modules, start-up and the frame flow;
  `engine.md` how the mod handles the engine (start there for any engine question);
  `docs/TOOLING.md` all tools.
- Battlefield 3 and multiplayer (Venice Unleashed) live in the sibling folder `..\bf3-vr`: active BF3 work is the
  Great Destroyer fork `..\bf3-vr\bf3-vr-gd` (since 2026-12-01; `bf3-vr\bf3-vr` and `bf3-vr\bf3-vr-vu` are outdated). BF4's own
  multiplayer research ended in `re/notes/server.md` (its code branch `re/local-server` was deleted 2026-12-04, tip 6634653).
- `re/notes/camera.md` camera hook (BF4 build 179547 addresses), `stereo.md`, `gamepad.md`.
- `re/notes/typeinfo.md` engine type registry: `tools/typeinfo_dump.py` names classes, fields and
  vtables; `tools/object_probe.py` / `global_scan.py` name live objects (run the dumper once first).
- `re/MAPPING.md` what is left to reverse-engineer, by area, with method and session order;
  `re/symbols/bf4-179547.md` the registry of verified addresses/offsets (add every new finding there).
- `docs/tasks/` holds self-contained task briefs (e.g. `smooth-stereo.md`: a smoother 3D view;
  `optics-architecture.md`: every scope, magnifier and red dot through one optic catalog and model, O1-O6);
  start from the brief when the user names one. `attachments.md`: every attachment slot through one kit reading and one
  record per part, the multiplayer foundation (A1-A7). `all-weapons.md`: the 51 crate guns, their real mechanics and
  the work order for making each one handle like the real gun.
- **Overlord** ([github.com/Aeka0/Overlord](https://github.com/Aeka0/Overlord)) is the quality reference: its
  skeleton, weapon handling and utility interactions (#21). GPLv3: study the design, never copy its code.
  What was learned from it: `docs/architecture/overview.md` (loader/infrastructure split, verified hooks) and
  `docs/tasks/per-eye-rendering.md` ("How Overlord does it": both eyes from one game frame).
- **BF3 VR: The Great Destroyer** ([github.com/criminalvictory/Battlefield-3-VR-The-Great-Destroyer](https://github.com/criminalvictory/Battlefield-3-VR-The-Great-Destroyer)):
  a BF3 campaign VR mod on the same Frostbite generation (OpenXR on the game's D3D11 device, free hands,
  per-joint finger poses in `src/handpose.cpp`, hand reloads incl. bolt and charging handle in `src/reload.cpp`,
  scopes, stereo via `SplitScreenTestViewCount`). **Before starting anything new, check whether it already
  solved it** and note what was learned. No licence file, but its maintainer allows copying its code and setup
  (owner, 2026-11-16; the hope is that the projects merge or serve as the reference for future Frostbite mods):
  reuse is fine, credit it in the code comment and the note (file and function it came from).
- **Reverse engineering.** The decrypted image comes from `pipe dump re\dumps\bf4-179547-mem.exe` (git-ignored,
  never committed). Quick and enough for single functions: `python -E tools\disasm.py <dump> <address> --full`
  (capstone + `.pdata`), `tools\callers.py`, plus the pipe's `watch <address> 4 <ms>` (hardware write watch with
  backtraces) and `peek`. For cross-references and whole subsystems: **REA** (MCP tools `mcp__rea__*`, skill
  `reverse-engineer-anything`) driving Ghidra on the dump; setup in `docs/SETUP.md`. The full analysis takes about 10 min
  and runs again at every `open_binary`, so open once per session (`docs/TOOLING.md`, #20). Same rules as all tools: never while
  Battlefield 6 / EasyAntiCheat games run.
- `docs/SAFETY.md` is binding: campaign only, no tools while Battlefield 6 / EasyAntiCheat games run,
  never commit dumps, screenshots, game files or profile data (sole exception: the owner-chosen README pictures
  in `docs/img/showcase/`); DRM-protected code is analysed in memory only.

## Loop

```powershell
tools\dev-run.ps1 -Resume          # build bf4-debug, deploy dinput8.dll, start BF4, resume campaign
tools\pipe.ps1 status              # fps, XR session, pad, camera, stereo counters
tools\pipe.ps1 shot <path.png>     # back-buffer screenshot (no focus needed)
python -E -P tools\camera_probe.py # live camera chain
```

Config: `E:\EA\Battlefield 4\bfvr.ini` (template `tools/bfvr.ini.example`). Input tools refuse to send
keys unless BF4 is the foreground window. A headset test needs the user; batch those requests.

## Done means verified

- Nothing is "done" without `tools\gate.ps1` green (both presets warning-free, all unit tests, no forbidden
  files) and, for behaviour in the game, the live check with its raw output. State what was not checked.
- Write the check before the change where possible: a unit test, or the pipe command and expected value.
- What only the headset can judge ends at "ready for your check", with a row in `docs/HEADSET-TESTS.md`.
- A dead end, a misleading tool or a new address is written down when it happens (`re/notes/`,
  "Tool pitfalls" below, `re/symbols/`), so the next session does not repeat it.

## Branches (owner, 2026-11-21: the repository is public)

- **`dev`** is the working branch: every task branches from `dev` and merges back into `dev`; headset tests run on
  a build of `dev`. GitHub pull requests target `dev` (`CONTRIBUTING.md`).
- **`main`** holds releases only. It changes only at a release: the version bumped on `dev`
  (`project(bfvr VERSION x.y.z)` in `CMakeLists.txt`), then `git switch main`, `git merge --ff-only dev`, tag
  `vx.y.z` on `main`, push `main` and the tag (the `release` workflow builds the zip and refuses a tag not on `main`).
  Release when the headset checks of what changed since the last release are done or named as open.
- Never commit, cherry-pick or rebase on `main`; `tools/agent/pre-command.ps1` refuses it always, and any merge into
  `main` other than `--ff-only dev`.

## Unattended runs

`docs/UNATTENDED.md` is the method; `/work-queue` runs it over the issues labelled `agent-ready`.
Between `tools\agent\run.ps1 start` and `stop` the hooks in `.claude/settings.json` refuse pushes, work on
`main` and `dev`, closing issues and saving live settings, and a turn cannot end with the gate red. One issue per
branch; green branches are collected on `night/<date>`; three failed attempts park an issue as
`agent-blocked` with what was tried. State lives in issues and files, never only in the conversation.

## Conventions

- C++20, MSVC, tabs, `bfvr::` namespaces, comments only where the code cannot say it.
- Every engine address must be verified (bytes/prologue check) before hooking; record evidence in `re/notes/`.
- Build both presets (`bf4`, `bf3`) warning-free.

## Working with the user

- **Claude is the main maintainer** (owner, 2026-11-20): it decides the architecture and how things are set up, and
  works through the open issues on its own. **Life-like over easy:** never settle for a shortcut that costs VR
  immersion (as the first scope picture did: a flat image instead of the view inside the optic's own glass). Each gun
  works as the real one does (where the game's own animation differs, as the game's gun does), and every gun that has a
  feature in reality gets it, built to the same quality bar (gate, monitor check, verifier, headset row).
- One branch per task, from `dev`. **Claude is the main worker on this repository** (owner, 2026-11-16): it
  decides when to merge into `dev` and push, and when to release to `main`, as it sees fit: the gate green, the
  monitor check done, and what only the headset can judge named in `docs/HEADSET-TESTS.md`. After a merge, delete
  the branch locally and on GitHub, and tell the owner what was merged in the report. Unattended runs keep their
  own rules (`docs/UNATTENDED.md`: no pushes or merges into `dev` or `main` during a run; the report lists what to
  merge).
- **No unnecessary settings** (owner, 2026-12-13). A fix that makes something right (a hand that closes on the
  magazine, an off hand kept on the gun) is simply on: no setting, no panel row, no ini line. A setting is only for a
  real player choice (comfort, handedness, a playstyle the owner wants switchable) or a value someone needs to tune;
  when unsure, no setting. Such a setting gets a row on the in-VR panel (`src/common/setting_catalog.cpp`) and a line in
  `tools/bfvr.ini.example`. Compare with and without a fix on the monitor through a pipe command, not a setting.
- New engine-free logic gets a unit test under `tests/` (ctest runs them for both presets).
- Each feature that needs the headset gets a row in `docs/HEADSET-TESTS.md`; post monitor results on its issue.
- Report in plain language: what changed, what was verified on the monitor, what still needs the headset.
- The user's main checkout is `C:\Users\dnlni\Desktop\hobby\bf4-vr` (named `bf-vr` until 2026-12-01). After a merge, rebuild there so its
  `bfvr_launcher.exe` and the `dinput8.dll` beside it match `dev` (its **Update mod** installs that DLL), in Debug
  and Release (`cmake --build build\bf4 --config Release --target bfvr_loader bfvr_launcher`).

## Testing without a headset

- Set a simulated head first (`pipe fakehead 0.064`), then `fakehand <yaw> <pitch> [left xyz [right xyz]]`
  for controllers; without `fakehead` screenshots show a stale, tilted view. Clear both afterwards (`off`).
- `pipe pad <lx> <ly> <rx> <ry> <ms> [hex buttons] [lt rt]` drives the virtual pad. With `right_stick = turn`
  vertical stick flicks change stance (a look-down once left the soldier prone): switch to
  `setting set right_stick look` to pitch the view, then back.
- The user's own mouse and keyboard reach BF4 when they use the PC: check `GetLastInputInfo` or ask before
  sending input; stop if shots or weapon swaps happen that you did not cause.
- **2026-11-25: the resume checkpoint moved on** to Shanghai's "Reach the Hotel" (an alley after the car drive, the
  soldier unarmed, Esc at the start opens the pause menu: pad A resumes): during an hour of optic tests in the weapon
  cache room the mission went on by itself and BF4 saved there. Guns come from `givegun`. Getting the cache room back
  needs Restart mission (overwrites the checkpoint): ask the owner first.
- **2026-11-26: the resume checkpoint is on the roof above the alley's wall ladder** (still "Reach the Hotel"; BF4 saved
  there after a ladder test climbed off the top, #134). The ladder (`re/notes/ladders.md`) stands below the roof edge,
  foot (171.52, 63.115, -52.70), climbed facing +x from (170.6, -52.7). A fall off the roof sometimes lands unhurt in
  the alley, sometimes kills (the death watch logs it; he respawns on the roof). Getting on from the roof by hand: stand
  at the edge on the ladder's line (z -52.70), put a fake palm on the hooks (171.62, 73.60, -52.70) and squeeze; place
  fake hands by world point from the camera's axes and the `ladder` report, not by trial.
- From 2026-11-19 the resume checkpoint is **Shanghai, in front of a weapon cache** (level `SP_Shanghai`): the Baku notes
  below (crate beside you, gadget stash, red room) describe the old one. Crate guns for tests: `givegun` / the own crate
  (#80), e.g. `U_USAS-12_SP` (scope), `U_SteyrAug` (magnifier), `U_SRS` (sniper scope). Untested there yet: say so if
  `givegun` fails in Shanghai.
- Esc skips a cutscene during its loading screen (owner, 2026-11-15); the resume checkpoint starts with the
  Shanghai briefing cutscene, which at the headless ~3 fps otherwise takes minutes. The level no longer spawns
  you with the SCAR and AK: they are in the weapon crate beside you (owner, 2026-11-15).
- Checkpoint (campaign resume): the gadget stash (C4, M320) is the green crate stack at the start, opened
  with E when facing it; its menu takes `pipe pointer <u> <v> 0|1` clicks. Grenades: throw low along the
  corridor (`grenade throw 0 10 5` lands ~4 m away and wounds); a ceiling bounce has killed the player.
- With physical reload, test firing empties the magazine; `setting set reload button` plus pad B (`2000`)
  reloads, then switch back.
- BF4 only rumbles while its window has keyboard focus (re/notes/haptics.md); the mod reads rumble before
  that gate.
- Live `setting set` changes are not saved unless `setting save`: restore anything you changed.

## Tool pitfalls

- Do not write C++ through shell heredocs or Python string replacement: `\n` and `\0` escapes became real
  line breaks and NUL bytes. Use the file write/edit tools for source files.
- The command permission check sometimes returns no verdict; the same command usually passes on a retry.
- Unverified (2026-11-12, #49): on a headset-less debug run (level at 4-16 fps, Ghidra busy beside it) the
  hip holster's switch never happened (`holster`: `failed=1..6`, log `holsters: secondary: no switch`).
  Cause not established; do not judge weapon switches from such a run.
- 2026-11-13: `dev-run.ps1 -Resume` stopped at the main menu twice in a row (2160x2160 window, also with
  `-MenuWaitSeconds 90`), though `menu:`/`level:` lines were printed. Clicking by hand works: pipe `pointer`
  at (0.254, 0.2556) Campaign tab, (0.306, 0.402) the BF4 Campaign tile, then `pad 0 0 0 0 200 1000` on Resume.
  2026-11-15 and -16: the cause was the launcher's **Normal** play mode (flat 1920x1080 profile live, mod removed):
  deployed anyway, the mod draws 1920x1080 under a 2160x2160 window and every click misses. `dev-run` now refuses while
  `PROFSAVE_profile.bfvr-mode` says `normal` and ends with `loaded: <level>` (exit 2 when still in the menu).
  Check `safety: level` in `bfvr.log` (not FrontEnd) before trusting a dev-run. One cause seen: a
  "connection with EA Online was lost" dialog over the menu eats the first click (its OK: pointer 0.5 0.583).
- 2026-11-13: weapon switches (holsters, captures, `holster <name>`) only happen while BF4 is the foreground
  window; with it behind other windows the game ignores the keys ("no switch"). Ask before taking focus.
  Right after a level start the knife's weapon name is still empty when slot 7 comes up.
- In pair rendering the first `shot` after a pipe command often shows black arm/gun silhouettes (the other
  eye's draws): judge from the second and third shot, or `eyeshot`.
- 2026-11-13 (#57): on the ~10 fps headless debug run a grip at the sling zone took the slung rifle once
  ("taken from its holster"), then not again in three tries with `zone=primary` reported. A held pad
  grip is `pad 0 0 0 0 <ms> 0200` (returns at once, the mod holds it); without it free hands lets the
  gun go to the sling and the reload zones switch off (`dropped=1`).
- 2026-11-15: pipe `scan` returns at most 64 matches per memory region, so a vtable census misses objects in busy
  regions (found 114 of 259 weapon unlock assets). Walk the regions fully for a census (`re/notes/weapon.md` crate section).
- 2026-11-15: the weapon crate opens with `game.ps1 keys -Keys E` (focus), not `pipe key 69`; in its menu
  keyboard Down scrolls the rows. With BF4 in front, `pipe pad` stick turns stopped turning the soldier and
  `fakeyaw` turns only the camera: face the crate before taking focus (`re/notes/weapon.md` "Fist rack").
- 2026-11-16: `fakehand <yaw> <pitch> ...` turns only the right controller; the left one points straight ahead
  unless its own yaw, pitch, roll follow as arguments 9-11 (`fakehand '0 0 lx ly lz rx ry rz -60 0 0'`). A C4
  "along the off hand" test without them aims along the body.
- 2026-11-16: the gadget stash ignores the game's pad (stick, D-pad, RB) and the arrow keys, also with BF4 in front;
  only mouse clicks work (pipe `pointer`, also behind other windows). Open it with the use reach (off hand ~45 cm
  ahead and low toward it, `pad 0 0 0 0 800 0100`) with the body facing it; E alone did not open it.
- 2026-11-16 (#41): positions in palette space (`extramesh` `at`, copy matrices) are relative to the root bone, which
  sits on a whole-metre grid point, not at the feet: y ~1.8 is chest height there. Compare with `arms` `palette camera`.
  An item's Wep_Root can be far from its mesh (the knife: 0.3-0.6 m, `extramesh` `from_root`).
- 2026-11-16: a headset row added on a branch needs an ID that is free on `dev` (`git show dev:docs/HEADSET-TESTS.md`):
  a GUN-29 written on a branch overwrote #64's GUN-29 row.
- 2026-11-16: during a run the stop hook reported "Sources changed since the last gate run" after turns where
  `gate.ps1 -Status` matched in every worktree (one of its git calls exits 128). It objects once per stop.
- 2026-11-17: after a `dev-run -Resume` load the mod's arm rig can come up empty (`arms` skeleton=-, `reload`
  points_valid=0, fakehand changes nothing); check `arms` before any hand or zone test and load again if so
  (re/notes/weapon.md "Charging handles, every crate gun"). For `pipe.ps1`, quote a command with arguments as one
  string (`tools\pipe.ps1 'givegun U_M416 1'`): bare extra arguments are refused.
- 2026-11-17: to find what a gun's animation moves, compare every rig bone's local rotation, not positions: the REX's
  frame turns in place (Wep_Slide, 85 degrees, zero travel) and was first reported "not in the rig".
- 2026-11-17: pipe `reload setammo 0` only starts the game's empty reload on a freshly given gun (`givegun` first),
  and only with BF4 in front (`tools\game.ps1 focus`, ask first). `handle_probe` gives into the slot in hand; giving
  into another slot recorded the gun in hand for every gun.
- 2026-11-19 (driving): `[0x14230F260]` is the **controlled entity**, a `ClientVehicleEntity` while driving: read the
  soldier through `common/controlled` `game::local_soldier()`, never the raw global. Pad X is Start under `x_menu`
  (a test pressing X pauses); the pause menu ignores `pipe pointer` clicks, pad A on the highlighted RESUME closes it.
  The campaign menu's objective text can lag (it showed "Help Dunn" but resumed in the car). `re/notes/vehicle.md`.
- 2026-11-19 (sights probe, #137): `givegun` gives a gun **without attachments** unless you name them
  (`givegun U_CZ805 0 U_CZ805_EOTech U_CZ805_Magnifier`; `unlockfind <text>` lists them, not every optic is loaded in
  every level). For fake-hand sight tests set `free_hands 0` and `use_reach 0` live: else the gun drops to the sling
  when a grip hold ends (a re-give does not bring it back, `holster` says `dropped=1`) and the off hand ahead and low
  presses "use". `pad` holds at most 10 s. `zoommesh 1` forces the **hip** model, `0` the zoom model. Pipe `scan` is a
  full heap walk: 91 s, and the pipe answers nothing meanwhile; never put it in a polling loop.
- 2026-11-20 (#139): with the game aiming through a high-power scope (SRS) the dark shape with a round hole in the eye
  is BF4's **flat sniper overlay**, not the 3D scope; judge optics with the game's aim off. A copy of the eye's HDR
  image always holds the first-person gun (lit with the world); a lens quad's own shape is not the glass (it draws
  only where no first-person stencil bit is). The scope render keeps the eye's orientation, not the gun's: judge the
  scope picture against the view's centre. Pipe `glassdebug 1` paints the lens draws and the sight line's point
  (magenta), `scopeshot` saves the scope render (`re/notes/weapon.md` "The picture in the optic's own glass").
  Matching a picture against an eye shot (`s3where`-style correlation) works on lit buildings; water and window
  rain give weak matches (correlation < 0.4). The game's own aim (LT with `ads_trigger 1`: `game_fov` 17.2 for an
  ACOG) does not zoom the VR eye image: compare optics against data, not against "the game's aim picture" (#140).
  `pad ... 0300 1 0` (grips held) does not aim; LT alone (`0000 1 0`) does. Measure a reticle in the glass with pipe
  `glassdebug 2` (the reticle alone, pure green): red pixels in an eye shot catch the scene's red lamps as the gun sways.
- 2026-11-20: `givegun <name>` answers "ok" even for a name the level does not have (`U_M9`: the old gun stayed in hand);
  check `reload` `weapon=` after a give. Pistols: U_P226, U_Glock18, U_MP443, U_M1911, U_M93R, U_FN57 (`unlockfind`).
- 2026-11-21 (#92): `fakehead 0.064` puts the head exactly at the game's camera, where anything the renderer re-bases from
  the game's camera into the drawn view looks right. Owner reports "off to the side I look": test with the head turned
  (`fakehead 0.064 -45`, fakehand turned with it). An entity's world matrix is not where it is drawn: first-person lights
  are re-based (`fplight`). Judge a picture against a fired bullet, not against an assumed eye projection.
- 2026-11-22 (#144): GPU timings (`status` gpu_ms per eye) mean nothing on a headless **Debug** build (35-75 ms an eye
  idle: the CPU feeds the GPU too slowly); measure frame cost with `dev-run -Resume -Preset bf4-release` (~3 ms an eye
  idle at 160 fps) and `tools/fire_cost_probe.py`. The game's writes to its particle vertex buffer do not pass the hooked
  `Map`: never key a cache on seen writes (re/notes/weapon.md "The cost").
- 2026-11-24 (#148): SP_Naval's start is a scripted no-weapons walk: `givegun` draws a gun but the game refuses switches
  (`holster` `failed=`) and never fires; judge no firing test there. The campaign menu's **Replay missions overwrites the
  campaign checkpoint** (the game warns): ask the owner first. Free hands' trigger block (gun dropped, slung or in the off
  hand) shows in `holster` (`dropped=`, `in_off_hand=`), which marks now include. `tools\pipe.ps1 "fakehand '0 0 ...'"`
  (single quotes inside double) passes the quotes along and the fake controllers silently stay off (`arms` `controllers
  left=0 right=0`): write `tools\pipe.ps1 'fakehand 0 0 ...'`.
- 2026-11-24: with the owner's launcher open (`build\bf4\Release\bfvr_launcher.exe` running), `dev-run` fails with LNK1104 as soon as a change relinks the launcher (settings): build only the DLL (`cmake --build --preset bf4-release --target bfvr_loader`) and run `dev-run -NoBuild`; rebuild the launcher once it is closed. A settings-panel unit test whose sample names leave the catalog **hangs** (ctest waits forever) instead of failing: kill `bfvr_settings_panel_test` and fix the sample. An indoor `grenade` test throw at full speed bounced back and killed the soldier.
- 2026-11-25: never copy `dinput8.dll` into the game folder by hand. The launcher and `tools/deploy.ps1` know the mod's DLL
  by the sha256 in `bfvr.deployed.json`; a hand copy made the launcher show "another mod's dinput8.dll is present; bf-vr
  leaves it untouched" and refuse to update or remove it. Install with `tools\deploy.ps1 -Action deploy -Config Release`,
  `dev-run`, or the launcher's Update mod.
- Windows PowerShell 5.1: `[string](Get-Content <empty file> -Raw)` stays `$null`; use `"$(...)"` before `.Trim()`.
- 2026-11-26 (#134): the soldier's yaw copies `+0x34C`/`+0x4D8` read 0.000 off a ladder in headless runs, also through
  stick turns: steer a scripted walk by the rendered camera (`RenderView+0x40`, facing = minus its third row). At the
  headless ~4 fps a frame takes ~270 ms, longer than the weapon code's 250 ms freshness for `latest_weapon_points()`.
  Stick turns (`pad 0 0 ±1 0 350`, 30 degrees each) need `fakehead` set. `pipe.ps1 ladder` prints both palms in the
  world: place fake hands on rungs from those numbers, not by guess.
- 2026-11-21: after a level load the slot captures (knife, grenade) can leave slot 6 or 7 in hand ("the gun did not come
  back"); `givegun <gun> 0` then changes nothing in hand. Check `holster` slot= first; `game.ps1 keys -Keys 1` selects
  slot 0. `givegun` gives no attachments and a re-give of the same gun keeps the slot's kit (the crate's grips): Shanghai's
  grips exist only on the crate's guns (#91, `re/notes/weapon.md` foregrips). The weapon crate opens headless with the use
  reach (`fakehand 0 0 -0.15 -0.60 -0.45 ...`, `pad 0 0 0 0 800 0100`) but its menu never closed again (Done, Enter,
  Esc, E, pad A): only a level restart. A fake controller's palm (grab zones) sits 6 cm behind its position (+z).
  2026-11-24 (#95): not for the reload zones: `reload` measures them from its `palm=`, which is the controller's own
  position (`off_hand=` is the one 6 cm behind). Put the controller on the magazine zone's centre: 6 cm ahead of it the
  hand counts as on the handguard (> 3 cm ahead along the barrel) and the zone is skipped (`zone=handle`/`none`).
  A teleported fakehand right after a magazine grab can seat it again: pull in 2 cm steps.
  Esc right after `dev-run -Resume` returns skips the Shanghai briefing (ready in 20 s instead of 2-3 min).
- 2026-12-04 (O2): the mod's HLSL compiles at run time, so the gate never sees a shader error: `pass` as a variable name
  broke `ps_glass` and nothing composed for three runs that looked like a geometry bug. After a shader edit check
  `bfvr.log` for "shader failed"; pipe `optic` `exit=` names `draw_lens_picture`'s last early return.
- 2026-12-04 (eyepiece census): the HUD-time depth-stencil (`aim_depth`, the dot's) has **no first-person gun**; read the
  eye render's depth-stencil at a lens draw (`depthprobe optic <file> 4 eye`, stencil 0x20 = gun and arms). The rendered
  eye includes `physical_stance_lift()`, the gun's points do not. A bolt gun's fake-hand hold puts the glove before the eye.
- 2026-12-04 (O4): with fake grips held, moving the right fake hand back past the head enters the holster zones (the C4,
  the MP412 Rex come up); there is no holster-off setting: reload the level and give the gun again. `givegun` attachment
  names are case-sensitive (`U_M39EBR_Acog`, not `_ACOG`: "no attachment").
- 2026-12-04 (rifle scopes): pipe `holster zones off` stops the holster zones for press tests (until `zones on`). A
  scoped bolt gun's sight line is only right after the game's aim was seen once (`ads_trigger 1`, `pad 0 0 0 0 4000 0000 1 0`,
  `gunlook` `ads_sight=1`); before that it runs through the action. Fake hands moved 20 cm at once trigger the melee gesture
  (the knife comes up for 0.4 s).
- 2026-12-10: **the EA app updated BF4 to 1.8.2.48785** (linked 2026-12-04); the port (`docs/tasks/port-1.8.2.48785.md`) finds every
  address by byte signature, so the code keeps naming **179547 addresses** (`re/symbols/`, `game::at(0x14...)`) and both builds run.
  A new engine address goes into `tools/game_addresses.txt` and `tools/address_signatures.py --write`, else `game::at` returns 0 and
  logs it. Pipe `addresses` shows where each one was found; after another EA update run the tool's `--check` on a new dump first.
  The Shanghai briefing ignores a pipe `key 27`: it ends by itself ~80 s after the load.
- 2026-12-10: **the gate reports a compiler warning only on the run that compiles its file**: a rerun with nothing to
  rebuild prints PASS though the warning is still there (a bf3 C4305 from the port went green on the second run and red in
  CI, which builds with `BFVR_WARNINGS_AS_ERRORS=ON`). A FAIL followed by a PASS is a FAIL: read the first run's lines
  under FAIL. `gh run list --branch dev` shows CI after a push.
- 2026-12-11 (AIM-22): pipe `zoommesh 0`/`1` **stays forced** until `zoommesh off` (a plain `zoommesh` only reports): a
  forced model's sight sits elsewhere, and a line measured against it is wrong. Judge a reflex dot by a brightness-difference
  shot (`sight_lens_brightness` 0.5 vs 20, `sight_lens_fov 70`): a true-size dot is 2-3 pixels and hides among the scene's
  red lamps. `glassdebug 3` paints the lens reticle quads magenta. `skeleton_probe.py`'s `SOLDIER_GLOBAL` is a 179547
  address: on 48785 it is 0x2000 lower (worked 2026-12-11).
- 2026-12-11 (flicker step 4): the headless **Debug** run renders the scope only every ~3rd frame (the scope request's 250 ms
  freshness at 3-7 fps), which hides every per-frame effect of the scope render: measure those on `-Preset bf4-release`. Pipe
  `exposure` shows the game's luminance chain per render and the view's exposure state (`clamped free`); Shanghai's night
  scenes sit at the exposure clamp, so judge exposure by the free value, not the picture (`re/notes/stereo-rendering.md`).
- 2026-12-14 (attachment survey): give `tools/attachment_survey.py` an **absolute** output folder. With a relative one the
  pipe's `shot` (the game's own working folder) wrote nothing and said nothing: a 4-hour run lost every picture. A tool that
  parses a pipe report breaks silently when a field is added to it: the `arms` support line's new `sprint=` (2026-12-13) left
  187 grip checks empty. After changing a report line, grep `tools/` for its regexes.
- Repo Python tools run as `python -E -P tools\<tool>.py`; disassembly of the in-memory image:
  `python -E tools\disasm.py <dump.exe> <address> --full` (the dump stays outside git).
