# Port to BF4 1.8.2.48785 (EA update of 2026-12-10)

**Done 2026-12-10** (branch `port/48785`). Every address the mod uses is found by a masked byte signature
(`tools/game_addresses.txt` → `tools/address_signatures.py` → `src/core/game_signatures.inc`, resolved at run time by
`src/core/game_addresses.*`; pipe `addresses` lists where each one is). 59 entries, all unique in both builds; on
48785 all 59 found, every hook `MH_OK`. Code moved -9 KB to +0.8 KB (one identical-code-folded leaf by -9 MB), every
global exactly -0x2000, vtables -6.7 to -9.2 KB. The type registry is identical apart from `VeniceOnlineSettings`
(+8 bytes, not used): no reflected field moved. Monitor (Shanghai "Reach the VIPs"): stereo pair rendering, arm rig
(59 bones solved), UMP-45 and a crate M416 in hand (`givegun`, server soldier from its static table), physical reload,
the game's reload sounds, HUD widget hiding, unlock_all, ladders' climbing state, frame memory, ray casts. Headset:
VIEW-22.

For the next EA update: dump the new image (pipe `dump`), run
`python -E -P tools\address_signatures.py re\dumps\bf4-179547-mem.exe --check <new dump>`; a signature that is no longer
unique or missing names the address to look at. A new address goes into `tools/game_addresses.txt` (179547 value), then
`--write`.

## What happened

The EA app updated BF4 on 2026-12-10 at 20:23: `bf4.exe` is now version **1.8.2.48785**, linked 2026-12-04
(the mod was built for build 179547, linked 2017-02-20). Every engine hook checks its bytes before hooking, so
nothing crashes, but on the new build all of them refuse (`bfvr.log`, 20:40): camera, arms, first-person lights,
shot origin, HUD layer, HUD widgets, soldier radius, rumble, unlock_all, frame memory. The game runs flat with the
DLL loaded; no VR camera, arms, scopes or reload.

## How far the code moved (measured 2026-12-10)

The decrypted image is `re/dumps/bf4-48785-mem.exe` (pipe `dump`, git-ignored). Of the 42 code addresses written in
`src/`, **40 are found uniquely** in the new image with their first ~40 bytes, RIP-relative displacements and branch
targets masked, within 2 MB of the old place. They moved by **-8.7 KB to +0.8 KB**: the same code recompiled with small
layout changes. The two not found are small leaf functions (`0x14064D992` frame memory request, `0x140E37ED0` its
emptying); find them through their callers. Examples: view-params copy `0x14083A710 -> 0x140839350`, per-view render
`0x140CE7EA0 -> 0x140CE8130`, pose conversion `0x140716050 -> 0x140714890`, shader frame start `0x140BB4D30 -> 0x140BB4690`.

Not measured yet: the 36 data-range addresses (globals such as `0x142672378`, vtables) and the struct offsets
(`+0xB8`, `ClientSoldierEntity` fields, RenderView layout). Globals follow from the RIP-relative operands of the
matched code; struct offsets need the live checks each module already has.

## Plan

1. **Signatures instead of fixed addresses** (`src/core/game_addresses.*`, engine-free matcher with a unit test):
   each engine address becomes a masked byte pattern plus an expected region, resolved once at start-up against the
   running image; a global is resolved from the RIP-relative operand of a matched instruction. The 179547 addresses stay
   as the expected place. One update from EA then costs a pattern check, not a port.
2. Move every module's literal addresses onto the resolver; keep each module's own byte check (now against the resolved
   place).
3. Typeinfo dump of the new build (`tools/typeinfo_dump.py`) and a diff against `typeinfo-58ab1cc0.json`: field offsets
   of the reflected classes the mod reads.
4. Live: `dev-run -Resume`; every hook line in `bfvr.log` says hooked; the monitor checks of the camera, arms, eye pass,
   scope and reload.
5. `re/symbols/bf4-179547.md` gets its 48785 column; `re/MAPPING.md` and CLAUDE.md name the new build.

Waiting on this: the flicker brief's steps 2-4 (`footage-flicker-optics.md`), the UMP-45 reflex sight, and the Rex
speedloader reload (owner, 2026-12-10).

## Side finding

The launcher's Normal play mode was live when the update came (owner played flat 20:20-20:33). `dev-run` refuses
in that mode; switching for a test: back up the profile files, put `PROFSAVE_profile.bfvr-vr` live and write `vr` to
`PROFSAVE_profile.bfvr-mode`, then the reverse afterwards and `tools\deploy.ps1 -Action remove` (what the launcher's
switch does, `src/launcher/play_mode.cpp`).
