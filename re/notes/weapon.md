# Weapons, ammo and physical reload — BF4 build 179547

Status: **ammo mapped and written (2026-10-26)**; physical reload (#14) built on it
(`src/weapon/`), monitor-tested, not headset-tested.

## Where the ammo lives

```
client  [0x14230F260] soldier +0x570 weapons component -> current slot (aim.md) -> ClientSoldierWeapon
          +0x4850 unlock asset, +0x20 -> "U_AK12"                      weapon name for the reload profile
          +0x30 SoldierWeaponData +0x90 WeaponFiringData +0x10 FiringFunctionData
                +0x220 Ammo.MagazineCapacity (31 for the 30-round AK-12: counts the chamber)
          +0x49C0 / +0x49C8 -> two ammo blocks, magazine +0x1A0, reserve +0x1A4   (copies)
server  player ServerSoldierEntity (weapon/server_soldier: no fixed global, see "The player's server soldier") +0x7C0 ServerSoldierWeaponsComponent
          +0x828 + 8 * slot -> ServerSoldierWeapon (same slot index as the client)
          +0x200 -> weapon firing object: +0x1A0 int32 rounds in the gun, +0x1A4 reserve   (authoritative)
```

- Found with `tools/ammo_probe.py` and a value search for the HUD's 31/124 across the client weapon
  and two levels of pointers: three pairs, one inside `ServerSoldierWeapon` (typed by its vtable),
  two in untyped blocks behind the client weapon.
- Correction (same day): the server pair is not a fixed weapon field. Both sides keep the ammo in a
  firing object at `+0x1A0` (server: weapon `+0x200`; client: weapon `+0x49C0`/`+0x49C8`). The
  AK-12's server firing object is embedded at weapon `+0x2A0`, which made `+0x440` look like a field;
  the SCAR-H's is allocated separately and `+0x440` reads garbage there.
- The single-player server runs in the game process (209 `ServerSoldierEntity` objects in the
  global scan, typeinfo.md), and it owns the ammo.

## Tests (campaign checkpoint "Get Grenade Launcher", AK-12 in hand, SCAR-H in slot 0)

| Test | Result |
| --- | --- |
| Write 5 into one client block | back to 31 within 1.5 s |
| Write 5 into the server weapon | both client blocks and the HUD show 5 within 1.5 s; persists |
| Write 0 into the server weapon | the game reloads by itself within ~4 s: 30/94 (no chambered round) |
| Write 1 | stays 1 (no reload); the HUD shows "RELOAD" |
| `bone 131 0 0.3 0` (research) | the magazine mesh moves 0.3 m off the gun on its own |

## The player's server soldier (2026-11-13, live, Baku)

The fixed global `0x142311DB8` used until now is one slot of a static table of spawned soldiers, and the
player is not always in it. Session 1: the player at `0x142311DB8`. Session 2 (a fresh load): `0x142311DB8`
null, the player at `0x142311E08`, also at `0x14237F3F0` and `0x1427248B0`. With the slot null the mod saw
"no magazine weapon in hand": physical reload and physical grenades were off and **the game reloaded by
itself** (the owner's report "after a respawn it automatically reloads itself").

- `ServerSoldierEntity` vtable `0x141E67BA0` (typeinfo map); four instances in the level (player and squad).
- `+0x720` (and `+0x730`) Vec3: the soldier's feet. Player 0.00 m from the client soldier's feet
  (`ClientSoldierEntity +0x1E8` rig, `+0x90 +0x30`); the nearest squadmate 1.53 m.
- `weapon/server_soldier` checks the last answer every call (vtable and position within 1 m of the client's
  feet), else the static tables (`0x142311D88 + 0x10 i`, i < 16; `0x14237F390 + 0x20 i`, i < 8; `0x1427248B0`),
  else a background heap scan for the vtable (at most every 3 s). Unit test `server_soldier`.
- Live (Release, `fix/server-soldier`): fresh load `server soldier: ...178980C50 (static table)`, reload
  active, grenades readable (3). A grenade at the feet killed the player; at the respawn the log has
  `server soldier: ...177C752D0 (static table)` and `reload: U_SCAR-H slot 0 AR`. 19 shots emptied the
  SCAR-H, the bolt locked, the game's magazine stayed at the 2 spare rounds and did not reload in 10 s.

## Weapons from the ground (#54, 2026-11-13, live, Baku after the fight)

- **Hold R takes it.** Standing 0.69 m from a dropped AK-12 the game showed "[R] HOLD TO PICKUP AK-12";
  `pipe key "52 1500"` (R through the game's Raw Input, BF4 not in front) put `U_AK12` in slot 1 and in hand.
  The SCAR-H stayed in slot 0. `ConceptPickUp` and `ConceptReload` are both R: R near no pickup is a reload.
- **The picked-up AK-12 came empty** (`reload: U_AK12 slot 1 AK, capacity 30, gun 0`): the game reloaded it
  by itself within 2 s of the take (2 -> 31, the mod took its rounds) before physical reload could hold it.
  Open: a picked-up gun with rounds keeps them; an empty one gets this one game reload.
- **Census:** `ClientPickupEntity` (vtable `0x141E5FD70`) found by a heap scan, 11 after the fight; each one's
  `PickupEntityData` at `+0x30` (InteractionRadius 2.5, AllowPickup 1) and position at `[+0x140] +0x30`.
- **In the mod (`weapon/weapon_pickup`, setting `weapon_pickup`, pipe `pickup`):** the census every 1.5 s in
  the background; each frame the pickups go to OpenXR LOCAL with the rig's own transform (`weapon_points`
  `world_origin` / `world_to_local`, the one every gun point uses). A fresh squeeze of a free hand within
  35 cm of a pickup, or of a hand at least 50 cm below the head over it (up to 1.2 m above, 50 cm around),
  holds R until the weapon in hand changes, the grip opens or 2 s pass, and only for a pickup within its
  radius of the head. These are the BF3 single-player mod's approved magnetic-take numbers (ideas only).
  The off hand's use reach (E) stays off meanwhile. Unit test `weapon_pickup`.
- **Monitor, bundle build (2026-11-13 21:10):** the checkpoint kept the fight's 11 drops (census 11, usable 11,
  scan 219 ms every 1.5 s). The LOCAL conversion matches the world: the mod's nearest pickup to the right palm
  1.32 m, the world distance from the right wrist 1.33 m. The fake off hand lowered over the AK-12 (0.62 m from it,
  0.9 m below the head) and squeezed: `pickup: take by the off hand (R held), 11 pickups near`, `pickup: taken`
  0.35 s later, R up, `U_AK12` in slot 1 and in hand, physical reload on it (29 + 1). A squeeze 1.24 m from any
  pickup: no R, the magazine untouched.
- Test pitfall: `fakehand`'s positions are in OpenXR LOCAL, turned against the game's camera by the body yaw.
  Find the axes first: place the hand at three points and read `arms` (`goal=` is the world position).
- The BF3 mod instead hooks the game's interaction update and calls its own take for the gripped gun; that
  would pick the exact gun when two lie together (here the game picks the one it offers). Later, if needed.

## Consequences for the physical reload

- Write only the server weapon; read shots back from it (the game counts down from what we wrote).
- Never let the game's magazine reach 0: it would start its own reload. The mod writes the rounds
  in the gun plus spare rounds and holds the trigger back while the chamber is empty, so the HUD
  ammo counter reads that many high in physical mode (`hud_show_ammo = 0`, or a wrist counter later):
  2 at headset frame rates, more only when frames are slow (#89, `spare_rounds_for`, below).
- The game's reload button (pad X) is taken: AR magazine release / bolt catch.
- `Wep_Mag` is drawn by the mod while the magazine is out (in the hand, falling, or 50 m below).

## Pad D-pad and accessories (2026-10-26, AK-12 with RX01 and flip-to-side magnifier)

| Pad input | Effect |
| --- | --- |
| D-pad up | toggle accessory: the magnifier flips behind the red dot and back (lights, lasers, variable zoom share it) |
| D-pad down / left | fire mode and similar (pressed twice: back to AUTO) |
| D-pad right | weapon / attachment switch |

Gun bones relative to `Wep_Root` (its axes, +z along the barrel, metres): `Wep_Trigger` (0, -0.007, 0.321),
`Wep_Mag` (0, -0.002, 0.404), `Wep_Slide` (-0.009, 0.037, 0.497), `Wep_Scope1` (0, 0.062, 0.286),
`Wep_Extra1` (-0.024, 0.015, 0.641), `IK_Joint_LeftHand` (0.057, -0.062, 0.506), `IK_Joint_RightHand`
(-0.021, -0.070, 0.203), `Wep_Grenade1` (0.002, -0.105, 0.552), muzzle-side `Wep_Belt*` from 0.67.
The accessory touch uses `Wep_Scope1` and `Wep_Extra1`; `IK_Joint_LeftHand` is the handguard spot for a
future two-hand grip.

## Grenades (2026-10-26, `U_M67_SP` in slot 6; tools/grenade_probe.py, docs/tasks/grenades.md)

- **Pad LB throws** (quick throw: the grenade is equipped, wind-up, release; HUD "1/2 SINGLE").
- Count: firing object `+0x1A0` = (1, 2) (one ready + two spare, HUD "3"); it did not drop after
  throws in this checkpoint (the campaign seems to refill).
- Data (`FiringFunctionData` of the grenade weapon, `+0x60` Shot): InitialPosition (-0.2, 0, 0),
  InitialDirection (0, 0, 1), InitialSpeed (0, 3, 18), SpawnDelay 0.39, ForceSpawnToCamera 1;
  `+0x168` HoldAndRelease: Delay 0.5; projectile data: TimeToLive 3.0 (fuse), Gravity -9.8.
- Live grenade: `ServerGrenadeEntity` (vtable `0x141E685B0`, pooled and reused), reachable as
  [[server grenade weapon +0x8] +0x348]; world position at `+0x3F0` (and `+0x430`).
- **Writes before the press steer the throw** (measured launch from the server grenade's track):

| Write | Spawn after the press | Effect |
| --- | --- | --- |
| none | 0.97 s | 17 m/s, 0.6 m in front of the camera |
| InitialSpeed (0, 3, 9) | 0.94 s | forward speed halved |
| SpawnDelay 0 | 0.58 s | |
| SpawnDelay 0 + HoldAndRelease.Delay 0 | **0.12 s** (pipe latency included) | instant throw |
| InitialDirection (1, 0, 0) | | turned 90 deg to the left |
| InitialPosition (any) with ForceSpawnToCamera 1 | | ignored |
| ForceSpawnToCamera 0 + InitialPosition (0.3, -0.3, 0.2) | | spawn moved 0.3 left, 0.3 down, 0.2 forward |

- **Frame**: origin at the first-person camera, axes x left, y up, z forward, **pitched with the aim**
  (16.7 deg aim pitch raised the launch by 17.5 deg). OpenXR-style camera axes (x right, -z forward)
  convert by flipping x and z.
- Sharing: none of the 4 server soldiers in this checkpoint carries the player's grenade data (the
  player has the `_SP` variant); still restore the data right after the spawn.
- Lesson: a grenade bouncing off the ceiling indoors killed the player (checkpoint reload).

### Slot copies ahead of the chest (#41, 2026-11-16, monitor, Baku "Get Grenade Launcher")

- `slot_models_ahead` moves the copies, not the grab zones, along the body's facing. Pipe `extramesh` `at`
  is in a world frame turned 180 deg from the rig (`holster` body_yaw 0 = rig -z): offsets 0 / 0.08 / 0.14
  gave grenade and knife z 0.236 / 0.316 / 0.376, x unchanged.
- Pictures need the plain `shot` (pair rendering): `eyeshot` never showed either copy. Without a capture
  (`extramesh` grenade `captured=0`) the pouch draws nothing; `pipe grenade capture` first.
- Grenade copy: fakehead `0.064 0 0 -70`, it sits under the view at 0, further ahead at 0.08, out of the
  frame at 0.3. Follows the offset as intended.
- **Knife copy (open):** captured and replayed (`knife_copy captured=1 draws=2..5`, `copies` climbing, `at` moving
  with the offset), yet in no frame on the monitor at 0 / 0.14 / 0.3, also with the left arm swung out of the way
  and the head turned to the holster (2026-11-16, three runs). The black knife-like grip seen beside the grenade in
  one run moved with neither `slot_models_ahead` nor `knife_pitch`: not the copy (likely part of the gun seen from
  above). Copies are replayed right after a magazine draw of the same pass; with the arms forward and the gun out of
  view even the captured grenade copy did not show. Next: log which pass (targets / format) each knife replay lands
  in; a depth-only pass (targets=1, format 34) would explain draws without a picture.
- **Second pass (2026-11-16, `extramesh` now lists each captured draw's pass and scale and the passes the magazine is
  drawn in):** ruled out the pass and the capture. The knife's draw is in the G-buffer pass (4 targets, format 28)
  that the magazine is drawn in, with a full-size palette (scale 1.000), and is replayed (`copies` climbing). Yet neither
  the knife nor the grenade copy shows looking down (pitch -70) or ahead, with the arms raised out of the way; `at`
  reads y 1.73-1.76 for both, and did not follow `slot_models_ahead 0.5` (capped). Next: work out the frame `at` and
  `frame_item_matrix` are in (the copies may sit at head height, inside the near plane), e.g. by placing an item at the
  drawn gun's own Wep_Root matrix and checking it lands on the gun.
- **Solved (2026-11-16, third pass; pipe `arms` now prints `palette camera/wep_root/reference`, `extramesh` each
  draw's `from_root` and a per-item `last <item> capture`, `extramesh forget <item>` recaptures):**
  - The frame was right. Palette space is relative to the root (`local[0]`), which sits on a whole-metre grid point
    (reference = -437, 397, -649), not at the feet: camera y 2.05, so `at` y 1.7-1.9 is chest height. The knife's `at`
    was 11 cm left, 17 cm below and 17 cm ahead of the eye, as asked; the grenade mirrored it on the right.
  - Cause 1: the knife's mesh hangs 0.3-0.6 m from its Wep_Root (`from_root` (-0.43 0.43 -0.18), (0.05 0.36 -0.12),
    (-0.23 0.39 -0.02) in different captures: it moves against Wep_Root with the knife animation). Placing Wep_Root at
    the holster put the knife up to 60 cm away. The grenade avoids this through `grenade_in_fist`.
  - Cause 2: a level that starts with the knife out lists the knife's own pre-pass and depth draws among the gun's
    meshes, so the knife capture dropped them ("seen with the gun") and kept the G-buffer draw alone.
  - Dead ends: the hand's fist at the capture (position, then the whole transform with a guessed fist frame) put the
    knife beside the holster or out of view; its bind origin is 12.5 cm from the fist centre, and the fist frame's
    axes against the blade are unknown.
  - Fix: extra_mesh keeps each capture's first palette entry (`item_anchor`: the knife's bone frame, bind included);
    the holster puts that frame at the holster point (`root = sheath * anchor^-1`), turned by `knife_holster_turn`
    about x (default 90: blade up, handle down, flat side out, on the monitor beside the grenade). Draws from the
    knife's own index buffer stay even when seen with the gun (`palette::keep_knife_draws`).
  - Not settled headless: -90 (blade down) left the knife out of every frame; the drawn left arm covers the area below
    the holster in these views, so it may simply be hidden. The headset decides (GRN-11).
- **Blade down, handle up, edge left (owner 2026-11-16), same day:**
  - Why -90 failed: the turn was about the knife's own origin, and the hand's grip sits 11-12 cm from it
    (`knife_grip_in_anchor` (-0.032 -0.015 0.107) and (-0.016 0.006 0.124); one odd capture gave y 0.157), so turns
    swung the knife into the body. The grip is now kept at the grab spot: measured from the fist at a capture with
    hands, otherwise the default (-0.016 0.006 0.124).
  - Orientation from the hand's hold: the knife's Wep_Root in the hand is `frame * aim * hold` (knife_pitch/yaw/roll),
    so the controller's axes in the knife's frame are `conj(anchor) * conj(hold)`. The ray points down, the hold
    half-turned about it, and a 35-degree tilt about the left-right axis makes the blade vertical: in the hand the blade
    lies about 45 degrees off the ray. Checked by floating the copy 0.5 m ahead at eye height
    (`extramesh knifeturn x y z dx dy dz`, pipe only) and shooting it from the front and the side.
  - Side view at turn 0: the bayonet's saw-tooth spine faces back, so the edge faces ahead; `knife_holster_turn` 90
    (default) turns it to the left. On the chest the knife then hangs handle up, ring guard below, blade down.
  - Flake: once in five runs the level-start knife capture took other meshes (no 6000/4380-index draws, two draws from
    another buffer kept). Drawing the knife once (`extramesh forget knife` first) recaptures it.

## Where a physical throw goes (#85, 2026-11-17, monitor)

- **Cause of the finicky throws:** the hand's velocity and position (OpenXR LOCAL) went into the grenade's shot frame
  (x left, y up, z forward along the game's aim) as if LOCAL were that frame. Every stick/snap turn and the aim's pitch
  turned the throw away, and the hand's height above the tracking origin went in as height above the eyes.
- **Now:** the game's aim is turned along the throw (weapon_swap's action aim, as the C4 in #70) for 700 ms, the speed
  is all forward in that frame and the start is the hand's offset from the eyes in that frame (`throw_along_aim`).
  Pipe `grenade throwhand <vx> <vy> <vz> [safe]` throws through this path. Monitor: LOCAL (8, 4, 0) -> game aim yaw
  +90.0, pitch +26.6 for ~800 ms.
- The grenade entity (`ServerGrenadeEntity`, vtable `0x141E685B0`) holds no position within its first 0x800 bytes
  (dead end for measuring landing points; it is behind a component).

## The quick throw selects the grenade for a moment (#83, 2026-11-17, monitor, Baku tunnel)

A physical throw fires the game's quick throw (an 80 ms LB pulse). The game then makes the hand grenade (slot 6) the
active weapon from ~50-100 ms to ~410-450 ms after the throw (game slot sampled every few ms), then goes back. Modules
that follow the active weapon took that as a weapon change: the gun hand's pose, the sling and holster copies and the
reload hands flickered (owner: "the rifle hand bugs out"). `hide_quick_throw_switch` (grenade_hands) keeps the previous
weapon for 1 s after a physical throw in weapon_swap (`holster` shows `in_hand=`) and physical_reload. At ~5 fps (headless
debug) one scripted throw in two never reached the game: the 80 ms pulse fell between frames.

## Weapon slots and switching (2026-10-26, tools/slot_probe.py, docs/tasks/weapon-swap.md)

Slots in this checkpoint: 0 `U_SCAR-H`, 1 `U_AK12`, 6 `U_M67_SP`, 7 `U_Knife`, 8 `U_SP_Visor`; 2-5 empty.

| Input | Slot after | Time |
| --- | --- | --- |
| pad Y | 0 <-> 1 (next gun) | 0.15-0.18 s |
| pad right stick click | 7 (knife) during the stab, then back | 0.02 s |
| pad A, B, X, left stick click, D-pad left/right/down | no change | |
| key 1 / 2 | 0 / 1 | < 0.25 s |
| key 3 / 4 | no change (no gadgets in this kit; gadget slots expected) | |
| key 5 | 6 (grenade in hand) | < 0.25 s |
| key 6 | 7 (knife, stays) | < 0.25 s |
| key F | 7 during the stab, then back | |
| keys 7, 8, E, Q, T, V | no change (the visor's input is still unknown) | |

2026-10-27, second probe for the visor (slot 8), each press watched 1.5 s after release, nothing but
pad Y (0 <-> 1) changed the slot: pad Back, D-pad up/left/right/down, RB, left stick click, Y (1.2 s
holds each), Back and D-pad up taps; keys 7 and 8 held 1.2 s, 9, 0, B, Z, X, C, F1, F2, Q and T held.
LB (quick grenade) left out. The visor is most likely granted only by mission scripts; this checkpoint
has no player-selectable gadget, so gadget hand poses (their Wep_Root frames, like the knife's in
skeleton.md) need a checkpoint whose kit has one.

## Gadgets from the stash (2026-10-27, same checkpoint)

- The gadget stash is the green crate stack with "[E] OPEN GADGET STASH" next to the start; the prompt
  shows when facing it, E opens its menu (pad: the interact button). The menu (Gadget One / Gadget
  Two, items, DONE) takes clicks through the mod's pointer (pipe `pointer u v 0|1`).
- Picked C4 + M320 HE: slots 2 `U_SP_C4`, 5 `U_SP_M320_HE`; holster keys 3 / 4 draw them.
- **C4**: the gun hand holds the detonator. The aim button (left trigger) makes the off hand throw a
  pack; fire (right trigger) sets them off (monitor: LT = pack in flight, RT = explosion 3 m ahead).
  With `ads_trigger` off the left trigger never reached the game, so the C4 could not be thrown:
  `c4_trigger` (default on) lets it through while `_C4` is held.
- Hand poses under a fake controller: the detonator's animated hold is already a natural
  remote-in-hand pose and turns with the hand (unlike the knife). The M320's Wep_Root is gun-like:
  (0,-1,0,0) ahead, follows pitch/yaw exactly (up 60 -> (0,-0.868,-0.496,0)). No per-item fix needed.

### The M320's own reload, bone by bone (2026-11-16, monitor, #64)

The standalone M320 (`U_SP_M320_HE`, slot 5) fired once down the Baku room (free hands off, RT only; the game reloads
it by itself right after the shot). Live local pose of the weapon bones every 120 ms (scratch tool `bone_series.py`),
translations in the parent in cm, the shot at ~0.9 s:

| Bone | At rest | During the game's reload | Is |
| --- | --- | --- | --- |
| 131 `Wep_Mag` | (-1.9, 3.9, 51.3) under Wep_Root | turns 15 deg about the gun's up axis 1.1 s -> 3.4 s, back by 3.5 s | **the barrel**, pivot at its front; the back end swings to the gun's left (+x), as the real one |
| 136 `Wep_Belt1`, 159 `Wep_Extra4` | | the same 15 deg with the barrel | parts of the barrel |
| 137 `Wep_Belt2` (child of Belt1) | (0, -1, 0) | 1.1-2.8 s: back and down to (15, -34, -55), tumbling up to 145 deg, then reset | **the spent case** falling out |
| 132 `Wep_Mag_Ammo` (child of Mag) | (3.5, 0.4, -5.0) | at the shot to z +11.4 (out of sight), 1.95-3.0 s in from below-left (-13, -12, -13) to its rest | **the new round** going in |
| 157 `Wep_Extra2` | (1.5, 4.3, 46.3) | to z 67.9 at 2.8-3.5 s | not identified (a hand target?) |

Ammo: server soldier (pipe `serversoldier`) weapons `+0x828 + 8*5` -> `+0x200` -> `+0x1A0`: 1 in the gun, 11-12 in
reserve (C4 slot 2: 1 and 5). The game reloads after every shot by itself, so a reload by hand must keep the game's
count from reaching 0, as `physical_reload` does for magazines. Test pitfalls: each `pad` command lets go of the held
grip for a moment and the fake gun hand, if in a holster or pouch zone, re-grips there (C4, M67 drawn instead); with
`free_hands 0` and no grip the trigger works alone. Weapon keys need BF4 in front (`game.ps1 keys -Keys 4`); it stays
on the M320 while BF4 stays in front.

### The M320 reloaded by hand (2026-11-16, monitor, #64)

`weapon/break_open` (state) and `physical_reload`'s launcher path (`profiles::is_break_open`: names starting
`U_SP_M320`); design after The Great Destroyer's `src/m320.h`. The game's count is kept at ours + 2, so its own reload
after each shot never starts; the trigger reaches the game only when shut and loaded. A pull while not ready opens the
barrel (drawn over 0.12 s: Wep_Mag, Wep_Belt1, Wep_Extra4 turned up to 15 deg about the parent's up axis); the spent
case slides out once the barrel points 30 deg up (falls 0.8 s from the mouth, then hidden) or is pulled out by an
off-hand grip within 8 cm of the barrel's back end (the round's bone, `weapon_points::barrel_mouth`); the off-hand grip
at the magazine pouch takes a round (drawn at the palm), which goes in within 5 cm of the back end; the open palm
within 5 cm of a point 5 cm to the barrel's left and 10 cm on (`barrel_side`), after being 12 cm away since it opened,
shuts it. `pipe reload` prints the launcher's state, points and recent events.

Monitor (fake hands, free hands off): fired (game 3 -> 2, no game reload), the next pull opened it, muzzle 50 deg
up dropped the case, a round from the pouch (reserve 11 -> 10), seated, shut, fired again. Standing at the gadget
stash the game raised the reserve again by itself (a resupply). Not judged: how the open barrel, the round in the hand
(placed at the palm with the gun's rotation) and the falling case look; sounds are the synthesised magazine cues.

- **The keyboard is Raw Input**: the image imports `GetRawInputData` / `RegisterRawInputDevices`; no
  DirectInput keyboard. Synthetic keys work without focus: `hooks::press_game_key` posts `WM_INPUT`
  with a marker handle (`0x7BF5A000`+n) and the `GetRawInputData` hook answers it (pipe `key <vk>`).

## The free hand kept out of the gun (#62, 2026-11-16, monitor, Baku, SCAR-H)

- `Wep_Root` is not at the grip: the SCAR-H's `Wep_Mag` (magazine top) sits at (0, -0.009, 0.465) in its axes, so
  the gun's boxes (body/hand_collision `gun_boxes`) are built from the bones (magazine top, the animated hand
  wrists), never from fixed numbers. Receiver from that: centre (0, 0.026, 0.396), half (0.025, 0.035, 0.149).
- `Wep_Mag` moves with the hand during a physical reload: it is sampled only while no magazine is detached.
- Monitor: `fakehand` left at x 0.15, z -0.45, raised y -0.25 to 0: from y -0.12 the palm (r 3.5 cm) is held
  at gun y -0.044 (the receiver bottom minus the radius) while the controller goes 89..209 mm in; the solved hand
  is 0 mm inside (`fingers`: `drawn_mm=0`). A hand that went through from a known side is held up to 0.35 m
  (a first build let go at 0.15 m: shorter than the receiver plus the palm, so slaps went through).
- The off hand near the magazine engages the magazine snap (#40): the push pauses there, but the side the hand is
  on must still be followed (a first build forgot it, and a slap from there went through).
- The game's reload (reload = button) moves `Wep_Mag` down: a sampling window of 2 cm crept along with it
  (-0.009 -> -0.043). Kept now: the highest magazine top and the furthest-forward support wrist per gun.
- Fake-hand sweeps sideways at y -0.25 never touch: that height is the magazine's, 15 cm below the magwell.

## Recoil data (2026-11-03, tools/recoil_probe.py, campaign checkpoint "Get Grenade Launcher")

```
WeaponFiringData +0x30 WeaponSway -> GunSwayData (0x450)
  Stand  +0x10   GunSwayStandData:       NoZoom +0x00, Zoom +0xBC (GunSwayBaseMoveJumpData, Recoil +0x90)
  Crouch +0x188, Prone +0x240 GunSwayCrouchProneData: NoZoom +0x00, Zoom +0x5C (GunSwayBaseMoveData, Recoil +0x30)
  +0x440 ShootingRecoilDecreaseScale, +0x444 FirstShotRecoilMultiplier, +0x448 CameraRecoil* (spring k, damping, min)
GunSwayRecoilData (0x18): RecoilAmplitudeMax, RecoilAmplitudeIncPerShot, HorizontalRecoilAmplitudeIncPerShotMin,
  HorizontalRecoilAmplitudeIncPerShotMax, HorizontalRecoilAmplitudeMax, RecoilAmplitudeDecreaseFactor
FiringFunctionData +0x168 FireLogic: +0x2C RecoilData (angle ranges), +0x60 RateOfFire
```

| Gun | Up per shot | Sideways per shot | Max (up / side) | Decrease | First shot | RoF | FireLogic.Recoil |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `U_AK12` | 0.30 | -0.12 .. 0.17 | 10 / 10 | 18 | x2.1 | 650 | all 0 |
| `U_SCAR-H` | 0.50 | -0.225 .. 0.225 | 10 / 10 | 12 | x1.75 | 620 | all 0 |

- All six blocks (stand, crouch, prone; hip, zoom) hold the same values for both guns: BF4's recoil does
  not depend on stance or zoom here (stance changes spread, not recoil). Grenade, knife and visor have
  no GunSwayData (null). Both guns: ShootingRecoilDecreaseScale 0.1, CameraRecoil spring 250 / 0.35.
- Units: the game's camera kick per shot, presumably degrees (Frostbite's convention; see the burst
  measurement below).
- The engine reads no scalar at GunSwayData +0x440/+0x444 directly (byte scan of `.text` for
  `[reg+0x444]`): the sway runtime copies the data. The aiming simulation adds its sway/recoil offset
  (aiming +0x28/+0x2C) after `0x140FA6640`, which writes it; not followed further.
- The mod's drawn-gun kick (`body/gun_recoil`) uses the hip values of the current stance relative to the
  AK-12's: the SCAR-H kicks 1.67x as far and settles 1.5x slower (18 / 12).
- Burst measurement (1.2 s, pad RT, `aim = controller`, fakehead + fakehand): the game's sway/recoil
  offset at aiming +0x28/+0x2C stayed exactly 0 for both guns, so with controller aim the game adds no
  camera recoil here; the units above stay unmeasured. Drawn kick: AK-12 first shot 5.1 deg (x2.1),
  peak 7.7 deg, sideways up to 1.5 deg (mostly right); SCAR-H peak 14.9 deg (cap 15), sideways
  +-1.3 deg, settle time constant 0.32 s (expected 0.33).

## Charging handles from the game's own reload (2026-11-03)

Method: `arm_ik = 0`, `reload = button`, write 0 into the server magazine (the game then does a full empty
reload), and sample the first-person local pose at ~100 Hz (forward kinematics in Python): the left
hand's Thumb4, Index2/Index3 and Wep_Slide in Wep_Root axes (+z along the barrel, +y up, **+x left**).

| Gun | What the reload does | Handle (Wep_Root axes) |
| --- | --- | --- |
| `U_AK12` | At 2.4-2.9 s the hand pinches (thumb to index side 3.0-3.3 cm) and pulls; Wep_Slide travels **10 cm** back | Pinch as the slide starts (-0.027, 0.062, 0.520) at 0.8 cm travel; at the peak minus the travel (-0.015, 0.060, 0.534): **(-0.02, 0.06, 0.53)**, right side ahead of the magwell. The old AK guess (0, 0.03, 0.40) was 13 cm back |
| `U_SCAR-H` | The bolt locks back on empty (Wep_Slide 12.4 cm); ~1.8 s later the open hand (thumb-index 12 cm) hits the bolt release left of the magwell, (0.02, 0.0, 0.46), and the bolt slams home | Not shown by the animation. The headset (2026-11-03) puts the real SCAR's handle front-left of the receiver: estimate **(0.035, 0.04, 0.57)**, ahead of Wep_Slide (0, 0.058, 0.505); to be checked against the drawn mesh |

- The empty AK reload ends with 30 in the gun, 30 taken from the reserve (as a real reload).
- Wep_Slide does animate on the AK-12 although offsetting it moves no visible mesh (A2): the bolt may be
  welded to the receiver mesh in first person.

## Charging handles, every crate gun (2026-11-17, monitor, tools/handle_probe.py)

The 11-03 method automated: own crate gives each gun, `reload = button`, `arm_ik = 0`, pipe `reload setammo 0` (research)
starts the game's empty reload, the local pose is read as fast as the pipe allows (~2500 reads/s, the game animating at
~5 fps) and forward kinematics give Wep_Slide and the left hand (thumb tip and index middle) in Wep_Root axes. The handle:
the median, over every frame of the pull, of the hand moved forward by the bolt's travel (the hand riding the handle).

- **Check:** AK-12 (-0.027, 0.056, 0.527) against the hand measurement (-0.02, 0.06, 0.53): 0.7 cm.
- **Taken (18, `profiles.cpp`):** a closed pinch with <= 3 cm spread (75 % of frames), or the hand riding the bolt rigidly
  (max spread <= 4 cm over >= 100 frames): Scorpion, JS2, MX4, PDW-R, PP-2000, Hawk (the pump), Saiga, USAS-12, A-91,
  ACE 52, G36C, FAMAS, SAR-21, Ultimax, QBU-88, RFB; SCAR-H SV takes the SCAR-H's estimate.
- **No pull in the empty reload (bolt release):** M4, M16A4, M416, MK11, SG553, AUG, UMP-45. **Bolt moved, hand away (own
  cycle):** FY-JS, Scout, SV-98, M82A3. **Too loose or too few frames:** CBJ-MS, P90, AK 5C, AEK-971, CZ-805, QBZ-95-1,
  QBB-95-1, M39, SVD-12 (its animation matches the AK-12's exactly), SRR-61. These keep the variant's default point.
- Dead end: requiring a closed pinch (thumb-index < 4.5 cm) dropped guns whose animation grabs with a wider hand.
- Seen twice: the mod's first-person skeleton read failed (`arms` skeleton=-, reload `points_valid=0`). Once after a run
  of gives; on 2026-11-17 straight after a `dev-run -Resume` load, before any give: animatable+0x230 held no skeleton
  (its "bone count" unreadable) and nothing in the component or animatable pointed at one. Loading the level again
  (`dev-run -NoBuild -Resume`) fixed it.

### Probe v2: raw frames, magazines, bolt actions (2026-11-17, monitor, Baku tunnel, ~10 fps)

`handle_probe.py record` saves every changed frame (Wep_Slide, Wep_Mag, both hands' pinch) per gun to
`re/dumps/gun_points/` (git-ignored); `analyse` re-reads them, `timeline --file <gun>.<event>` prints one. A hand
"rides" a part only on frames where both moved > 8 mm since the last frame, the same way within 1.2 cm.

- **Why the stricter test:** the game locks a hold-open gun's bolt back the moment `setammo 0` empties it, so on the
  SCAR-H the bolt sat back for the whole magazine swap and v1's "hand within 15 cm while the bolt is back" took the
  hand on the magazine (11 cm too low). The SCAR-H's empty reload ends with the left hand slapping the bolt release
  beside the magwell (t = 1.9 s): no handle pull.
- **`setammo 0` needs a fresh give:** on a gun that had been in hand for a while, nothing animated; right after
  `givegun` it always did.
- **Handles:** v2 reproduced the Hawk, Saiga, QBU-88, Ultimax, PDW-R and AK-12 points within 1 cm (JS2 3 cm) and
  added CZ-805 (0.055, -0.009, 0.549) and M39 (-0.102, 0.013, 0.428). Bolt actions from one shot (`--event shot`,
  pad RT): the game cycles the bolt with the **right** hand; knob SRS (-0.084, 0.116, 0.243), FY-JS (-0.097, 0.097,
  0.345), Scout (-0.085, 0.116, 0.439); the SV-98's hand never moved with its bolt. Still the variant's default:
  CBJ-MS, MX4, QBB-95-1 (hand spread 9-14 cm), P90, AK 5C, AEK-971, QBZ-95-1, SVD-12, SV-98, M82A3 and the
  bolt-release guns.

## Magazine grab points (2026-11-17, monitor, tools/handle_probe.py v2)

The left hand's pinch while it moves with Wep_Mag on the magazine's first 25 cm out, as an offset from the seated
Wep_Mag (Wep_Root axes, +x left). Taken for 24 guns (>= 4 frames within 6 cm, `magazine_grab_for` in `profiles.cpp`):
long boxes 8-9 cm below (M4 family, AK 5C, G36C, UMP-45), most 4-6 cm, the bolt actions' short boxes 1-2 cm, the
QBB's drum at its middle. The SCAR-H's hand is 3 cm to the left. Too few or loose frames (default 8 cm below):
CBJ-MS, MX4, PP-2000, SAR-21 (no hand moved with it), P90, PDW-R, AUG, ACE 52 (2-3 frames), A-91, AEK-971, CZ-805,
M82A3, USAS-12, Ultimax, Scorpion (spread 7-11 cm), SRS (4.9 cm but above the bone: doubtful).

**2026-11-21 (#141):** `analyse` also reports the steady core: the frames within 6 cm of the median, and their median. The
whole-spread rule failed guns whose few frames of the hand arriving or leaving lay far off while most agreed (A-91: 15 of
26 within 1.1 cm). One rule: a gun is taken when >= 4 frames lie within 6 cm of the median of all its frames (the point: their median).
Taken now: A-91, CZ-805, AEK-971, M82A3, USAS-12, Ultimax, QBB-95, and the MX4 (6 frames) and PP-2000 (7) after seven
takes each with BF4 in front (3 each before). Still the default although the rule would take them: QBS-09 (a tube gun: its magazine never leaves the gun) and SRS (above the bone, doubtful, as before). The MX4's hand is 13.7 cm
below Wep_Mag; `magazine_hold_drop` holds it at the 12 cm clamp.

Way out (the magazine's first 3 cm, unit vector): AUG (0.54, -0.83), QBU-88 (0.53, -0.84), RFB (0.35, -0.93),
SAR-21 (0.31, -0.94) seemed to swing out to the left, but that sideways part is the animation's hand carrying it away:
a magazine cannot leave its well sideways. **In the gun's mid-plane** (angle from straight down, + forward, at 3 and
6 cm out) almost every gun reads within 10 degrees of straight down, the AK-12 10/5 and the SCAR-H 1/4 among them, so
their straight rail (owner 2026-11-17: the AK and SCAR feel right, the reference) is the game's own. Clearly off and
steady: ACE 52 17/17, Saiga 26/38, QBB-95 26/25 forward; MX4 -11/-13, PDW-R -12/-12 back; P90 -102/-102 (back off the
top). Unsteady, left straight: SG553 29/-6, UMP-45 17/-6, Scout -14/3, G36C -3/-15, FAMAS -4/-14, QBU-88 8/17.

Used since 2026-11-17 (`magazine_way_out_for`, setting `gun_points`): the rail the magazine rides out and back in,
the drop when released and the AK knock-out follow the gun's way out; a gun without a measured grab point has its
grab zone along it (the P90's behind its magazine instead of inside the receiver). The Great Destroyer does the same
in its own way (`src/handmag.cpp`): button guns slide straight down until the top clears the well, rock-in guns turn
up to 20 degrees about the front hook over 5 cm.

Dead end, 2026-11-17: the empty reload does not start while BF4 is behind another window (11 fps, `setammo 0`
accepted, 2-6 changed frames in 7 s); in front it records 50-300. `tools\game.ps1 focus` brings it to the front.
Also since then: "ahead of the magazine" (the handguard guard, `magazine_ahead_limit`) counts from the grab point,
not the magwell: the AK-12's measured grab is 3.9 cm ahead of its magwell, which the old guard called handguard.

Monitor 2026-11-17 (fakehead, fakehand on each gun's zone, pad grips, B): AK-12 out at its grab point, rides the
straight rail 6 cm; SCAR-H the same (twice); Saiga out, a 6 cm straight-down hand move reads 5.1 cm on its 32 degree
rail. **P90, found and fixed:** taken 16 cm behind its magwell, its magazine came out and seated again within 250 ms.
The re-arm (`rearm_distance` 18 cm) measured the drawn fist, which eases from the controller onto the locked
magazine for a few frames: it read > 18 cm, armed, and seated when the hand arrived. Since then a magazine taken out
of the gun re-arms by where the controller carries it (`from_gun_`). After the fix it stays in the hand. The P90 also
had no handle of its own: the AR default sat 2 cm from its magazine grab, so a hand there was the handle's.

Handles from the moment before the pull (`handle_probe` `pull_start`): the hand on the handle in the last frame before
the bolt leaves home, if it then follows the bolt. At ~10 fps the pull is one or two frames and the hand trails the
bolt by ~2 cm, which the "moves with" test rejects. It gives the AK-12 within 1 cm and the FAMAS within 0.4 cm and
added the P90 (0.049, -0.004, 0.46: left side, forward), QBB-95 and SVD-12 (the AK-12's point).

### Tube shotguns from the game's own reloads (2026-11-17, `handle_probe --all-bones`, re/dumps/tube_points)

Every Wep_ bone recorded through the empty reload and a shot of the 870, M1014, SPAS-12, UTAS and QBS-09. On these guns
**Wep_Mag is the shell**: at rest it sits in the loading port (870 and SPAS-12 (0, 0.067, 0.486), UTAS (0, 0.112, 0.282)
behind the grip, QBS-09 (0, 0.082, 0.461)); during the reload it comes up from below and is pushed forward into the
tube about every 0.75 s (Wep_Mag_Ammo and Wep_Mag_Extra1 move with it). The 870's empty reload starts with the pump
back (Wep_Slide 7.6 cm, the left hand on it), the first shell dropped into the open ejection port (2.7 cm above the
loading port), the pump closed, then the tube. Fore-end (left hand at rest): 870 (-0.002, 0.065, 0.725), SPAS-12
(0.007, 0.078, 0.721), UTAS (0.003, 0.070, 0.696); pump travel 7.4-9 cm. The QBS-09's Wep_Slide is its bolt on the
right (-0.03, 0.121, 0.478), locked back as soon as the tube is empty and closed by a release, no hand on it; the
M1014 moves Wep_Extra1 instead. Capacity read live: the 870's tube holds 7 (`reload` capacity=7).

**Found, 2026-11-17 (monitor):** the Hawk's measured handle is its fore-end, so gripping it there to hold the gun
started a rack (`racking=1 busy=1`) and the two-handed hold never came (`held=0`). Pump guns now pump with the hand
that holds the fore-end (`hand_frame::pump`): no rack zone there; the action unlocks after a shot (or on an empty
chamber), a stroke back past `rack_pull` and forward again cycles it. After the change: `held=1 weight=1.00`.

### The MP-412 REX and the M249 in the soldier rig (2026-11-17, `handle_probe --all-bones`, raw local transforms)

**Revolver: the frame is Wep_Slide** (found the same day; the first pass missed it). The game's empty reload breaks the
REX open (top break), throws the six cases and seats a speedloader. Wep_Scope1/2 never rotate (their position jumps at
0.61 s: a relocated reference), and Wep_Slide never moves, so the first pass (`--all-bones` positions plus the extra
bones' locals, Wep_Slide's travel only) called the frame "not in the rig". Every bone's local rotation through the
reload (all 179, arms left out) shows it: **Wep_Slide turns 85 degrees in place** about +x, q (0.675, 0, 0, 0.737),
its local position (0, 0.026, 0.137) the hinge: the barrel tips down. Open at 0.68 s, held to ~2.8 s, shut by 3.3 s.
The cylinder is Wep_Physic1 (0, 0.041, 0.126), turned with the frame (and spun); Wep_Physic2 flies off and is scaled
to 0 (a case). The six cartridges are Wep_Belt1-6 (Belt1 under Wep_Root, the rest a chain): thrown ~2 m at ~1.0 s,
then seated in the open cylinder at (-0.007, 0.065, 0.141), turned (0.264, -0.622, 0.678, 0.289); the speedloader is
Wep_Mag, from the right side up to (0, 0.098, 0.144). Dead end: scanning memory for other Animatables (vtable
141CD6F40) found 21, none with a weapon skeleton; the weapon components' animatables hold no skeleton at +0x230.
Lesson: look for a turning bone by its local rotation over the whole rig, not by position.

**Built and checked live 2026-11-17 (`revolver_by_hand`, fakehead/fakehand):** two shots (6 -> 4), B broke it open
(`lid_opened`, the round under the hammer back in the cylinder, the frame drawn fully open), a speedloader of 6 from
the pouch at the open cylinder filled the two empty chambers and put 4 back (reserve 12 -> 16), a 35-degree flick of the
gun hand shut it (`lid_closed`, a round under the hammer), the trigger fired. The speedloader's seat is published by
arm_pose as the turned cylinder's rear face (Wep_Physic1 4.7 cm back), not edit_weapon's Wep_Mag (8 cm off when open).
The screenshot of the open frame was too dark to judge: the look of it is for the headset (GUN-39).

**M249, workable:** the lid is Wep_Extra1, hinged at (0, 0.058, 0.475) (the front of the feed tray), turned up by
q (0.781, 0, 0, 0.625) = 102.6 degrees about the gun's x axis; Wep_Scope1 (the optic on the lid) turns with it: its
open position is its rest turned 102.6 degrees about that hinge (checked: (0.075, 0.295) -> (0.230, 0.531)). The belt
is Wep_Belt1-10: Belt1 at the feed tray (-0.006, 0.051, 0.418), the chain running left and down into the box
(Belt5-9 at x 0.074); the game's hand lays it at 4.3-6.2 s. The box is Wep_Mag (0, -0.03, 0.44), the charging handle
Wep_Slide on the right (-0.027, 0.021, 0.466). The lid opens at ~3.4 s, after the box change.
All five belt-fed guns share the layout (Wep_Extra1's local position is each one's hinge): lid fully open M249, M240,
MG4 102.6 degrees, Pecheneg 93.7, Type 88 81.7; the Pecheneg's belt runs off to the right (-x), as a PKM feeds.

**Built and checked live 2026-11-17 (`belts_by_hand`, M249, fakehead/fakehand):** the lid taken at the optic and swung
~60 % up opened (`lid_opened`; the round on the tray back on the belt, 32 -> 33), stayed up when let go, the trigger
did nothing; the belt taken at the tray, carried below the box mouth, brought back: `belt_laid`; the lid pushed down to
3 % and let go shut it, and the trigger fired five shots. Pitfall: reading the tray right after firing gave a point
8 cm off (the gun still moving from the burst): read points just before using them.

### Bolt actions and the Hawk's pump by hand (2026-11-17, `manual_cycle`)

The game cycles a bolt action with the **right** hand after each shot (shot recordings): the hand takes the knob,
lifts it (SV-98: the knob from (-0.064, 0.042, 0.402) up to (-0.048, 0.111, 0.406)), rides the bolt back ~10 cm and
forward. Knob points: SRS, FY-JS, Scout from the riding frames, SV-98 read off its timeline. In the mod a shot on these
guns and the Hawk leaves the chamber empty without feeding (`reload_profile::manual_cycle`): the existing trigger block
(`block_trigger = !chamber`) holds the next shot until a rack at the knob or fore-end feeds it. The mod counts shots
from the game's ammo, so the game's own (automatic) bolt animation and timing stay as they are underneath.

## Sights and aiming down sights (2026-11-04, monitor: fakehead + fakehand, tools/sight_probe.py)

The game's first-person animation keeps the **CameraJoint on the gun's sight**: in its own aim down
sights (LT held, the zoom animation settled) the camera in Wep_Root axes is the eye point behind the
sight and the sight's line. At the hip the same relation is the rifle pose's cant and moves with the
game's aim pitch and the firing animation, so it is no sight line.

| Gun (optic) | ADS eye point from Wep_Scope1 (Wep_Root axes, +x left, +y up, +z barrel) | Sight vs barrel in ADS | Hip pose camera |
| --- | --- | --- | --- |
| `U_AK12` (red dot + flip magnifier) | (0.001, 0.035, -0.159) | 0.0 deg (0.03 up, 0.01 left) | 7.6 cm to the left, 5 cm up, 1.4 deg right of the barrel; after firing +-13 deg |
| `U_SCAR-H` (holographic) | (0.001, 0.036, -0.141) | 0.25 deg down | (0.075, 0.045, -0.202) from Scope1 |

- **Lenses**: the AK's red dot renders **opaque black** outside the game's ADS and **clear** in it
  (front post visible through it); the SCAR's holographic window is clear either way. No red dot is
  drawn in the lens on the monitor (red wall, maybe invisible); the mod's reticle (an XR layer on the
  sight line) stands in for it.
- **Gun pass FOV**: 45 deg at the hip, **17 deg in ADS** (the narrowest per-view constant block of the
  frame; the first-person shadow view also uses 45, the world its own). The life-size scale must use
  it, else the gun is drawn 2.7 times too large while aiming. The world FOV is the mod's and does not zoom.
- **Shots**: with the eye on the sight (ADS sample), five single AK shots at a wall ~2.5 m away made one
  hole, 2 px left and 20 px (~4 cm) below the view centre: a constant offset of the bullet origin, not
  an angle (it stays ~4 cm at any range).
- Mod: `body/arm_pose` samples the sight (steady only: not within 0.4 s of firing, within 5 deg of
  the barrel), prefers the ADS sample per gun (reset when the gun in hand changes), and before it
  uses Wep_Scope1 + (0, 0.035, -0.15) along the barrel. `weapon/two_handed` aims along it
  (`shot_line = gun`) and holds the game's LT while an eye is near the line (`sight_ads`; bands below,
  "The game's reticle follows the view").

## Magnified sights (2026-11-04, monitor: fakehead, LT with `ads_trigger 1`)

**The game's zoom.** The world FOV the game asks for is in the view-params block (`+0xB4`) before
the camera hook replaces it with the headset's. Live, AK-12: hip **45 deg**, red dot ADS **40 deg**
(1.14x), flip magnifier ADS **27 deg** (1.73x as tan(hip/2)/tan(aim/2)); it eases between them. The
weapon data has the pieces (SoldierWeaponData +0x138 WeaponZoomLevels: RenderFov 55/18 deg, the gun
pass; +0x148 AimingController +0x10 ZoomLevels: FieldOfView 55/42, FieldOfViewSP 45/-1), the
magnifier's value comes from a weapon modifier (+0x140, not decoded). The static candidate from REA,
the camera `+0x11C` override in `0x140FA8270`, stays -1/0 in ADS: not the zoom.

**The magnifier in the model**, from the sight's eye point (fakehead 1 mm), both eyes 64 mm apart:

| Part | Measured | Result |
| --- | --- | --- |
| Rear lens opening | 112 px across at 2160 px, tan(half FOV) 0.889 | 2.6 deg radius from the eye point |
| Housing | 522 px between the eyes | 14.9 cm ahead of the eye point, about 2 cm in radius |
| Rear lens | 0.73 of the housing | 1.45 cm radius (the `stereo/scope` lens) |
| `Wep_Scope2` | child of Wep_Scope1 at (-0.0185, 0.0013, 0) | probably the flip hinge, not the lens |
| Red dot ring (magnifier folded) | ~450 px between the eyes | ~17 cm ahead (Scope1 is 15.9 cm ahead) |

**What the mod does** (`stereo/scope`, `scope_compose`, `eye_pass` `render_scope`): when the game aims
at 1.25x or more and the drawn gun's sight is fresh, the world is rendered a third time from the sight's
eye point along the sight line (the gun's up), with the lens's narrow FOV (lens angle from the eye that
looks through it, divided by the magnification) widened so the lens circle covers 30 % of the render's
height. The constants are patched from the first eye's like the second eye's (a FOV change patches
correctly: `eyezoom` test, lighting matches); the gun's per-view blocks are blanked (gun and arms
not drawn). The lens circle is cut out with a pixel shader (round, premultiplied, a red dot on the
sight line) and shown on an OpenXR quad at the lens, for the sighting eye only; the aim reticle hides
meanwhile.

**Cost** (Release, 2160x2160 per eye, monitor), measured with GPU timestamps around each render
(`status`: `gpu_ms eye1 eye2 scope`):

| Version | Scoped fps | Scope GPU | Scope on the render thread |
| --- | --- | --- | --- |
| First, linear patch table | 33 | – | 22 ms (patching 11, render 7) |
| Patch table indexed + bit filter (a turned camera changes ~150 windows, not ~25) | 66-71 | 3.3-4.3 ms | 6 ms |
| Scope patching on a worker during the second eye | 72.5 | 4.3 ms | 3.4 ms |
| + scissor to the lens circle (`stereo/scope_scissor`) | **87-91** (50 s: avg 90.8, p5 88.8) | **1.2 ms** | 3.4-4.4 ms (overlapped) |
| Hip, no scope | 98-107 | – | – |

The frame is GPU-bound (hip: eye 1 ~5 ms + eye 2 ~4 ms of GPU per ~10 ms frame; the "readback" wait is
the CPU waiting for it). Tried and dropped: switching off shadow-map generation, the foreground passes
or the sky envmap update for the scope render (no measurable gain), and a scope at every second frame
(87.5 fps, but uneven frames and a 45 Hz lens picture: the scissor reaches the same with a steady one).
The scissor keeps 1.3x the lens circle on targets proportional to the back buffer whose viewport covers
them (shadow maps and other sizes untouched); compute passes still run over the whole image. Lens
images with and without it are identical (wall, and the room with a fake controller).

**Gun depth in ADS (bug found on the way, also on `main`)**: the life-size factor drops to 0.168 in ADS
(gun pass 17 deg), the gun camera's rows grow to 5.95, and `shift_per_view_block` refused rows over 5:
the gun had **no second-eye offset in ADS** (0 px between the eyes) and could not be hidden from the
scope. The limit is now 25 (g down to 0.04); ADS: 22 -> 56 per-view blocks moved per frame, the red dot
now ~450 px apart between the eyes (~17 cm, as expected).

## The game's reticle follows the view, not the sight (2026-11-10, monitor, #39)

Why the headset saw no red dot although the monitor did (AK-12 red dot, `gun_fov_life_size` on,
fakehead + fakehand, eye pass images):

- With the eye exactly on the sight line (0.4 cm) and the head looking straight down it, ADS engages
  and stays (`changes=1`), and the dot and ring sit centred in a clear lens.
- **The dot is drawn at the eye image's centre** (1080, 1080 of 2160), masked by the lens: it marks
  the view's forward axis, not the sight's. In the game's own ADS the camera always looks down the
  sight, so the two coincide.
- Eye on the line, head pitched **2 deg**: the dot moves up inside the lens. **5 deg** up or down:
  no dot, only an arc of the ring. Eye 2.6 cm off the line (still counted as aiming): no dot, the
  ring drawn outside the housing.
- In a headset the head is never held within ~2 deg of the barrel, so the lens shows nothing: the
  cause of "sights show nothing" (AIM-12), more than the 2.5/4 cm hysteresis flicker seen in the marks.
- Draw diff ADS vs hip (`meshprobe`): the same 933 draws in both; small gun-pass candidates for the lens
  and reticle are #594-596 (276/72/36 indices, blend `...271D88`) and #889-891 (24/72/474, HDR target).
  `eyeskip` on those ranges did not remove the dot (the second eye's draw numbering differs from the
  probe's), so the reticle draw is not identified yet.

**What the mod does** (`sight_dot`, chosen 2026-11-10): its own collimated red dot, an OpenXR quad
50 m down the sight line from each eye, shown (left/right eye visibility) only to an eye within the
lens radius (1.5 cm, the magnifier's rear lens) of the line and between 30 cm behind the game's eye
point and 2 cm short of the optic (`two_hand` `sight_dot_for_eye`), **aiming or not**: sights stay live
without the game's ADS, which (`sight_ads`) only clears the AK's lens and gives ADS accuracy. The green aim dot hides meanwhile;
the magnifier's own scope picture keeps its dot. `sight_ads` now enters at 3 cm (under half the eye
distance: a gun between the eyes does not aim) and leaves only after 0.3 s beyond 5 cm
(`sight_ads_latch`); monitor: held through a 0/4.5 cm shake and a brief 7 cm slip.

**The optics without the game's ADS** (monitor, `sight_ads 0`, sight on the left eye):

| Optic | Hip (no ADS) | Game ADS |
| --- | --- | --- |
| SCAR-H holographic | window clear, **no game reticle** (a faint glint only): our dot is the only reticle | the game's ring, cross and dots at the view centre |
| AK-12 red dot | lens **solid black** | lens clear, the game's dot and ring at the view centre |

**Hiding the game's lens and reticle (`eyehide`, 2026-11-10): not one draw.** No single gun-pass
draw (indexed, by pixel shader) and no single non-indexed draw removes the dot or ring; skipping
every non-indexed draw does (and also unlights the gun), so the reticle comes out of a full-screen
or compositing pass. With every gun draw hidden, depth-only draws included, the AK's black lens
still floats where the lens was: it is drawn outside the gun pass. Combinations of early draws on an
864x864 target (the first draws of the frame, where the gun pass also renders a small view) clear it,
consistent with the lens showing a separate small render of the scene (the "magnified grey patch"
first seen in #39). Draw order shifts between frames, so `eyeskip` bisection by index is unreliable.
Left for later: the 864x864 view and the compositing pass, or a game-side switch for the lens state.

Still open: with `sight_ads` on, the game's own reticle still shows when the head happens to look
down the barrel (then it nearly coincides with ours). Guns with iron sights
also get the dot (no optic type is read yet). The other route, turning the gun pass's view axis onto
the sight while keeping its view-projection, depends on whether the lens shader works in view space.

## Hip-fire spread (2026-11-10, monitor, #39)

With sights live without the game's ADS, the game's hip spread decides where shots go. Measured with
`recoil 0`, fake head and hand, the wall ~3.3 m away: in ADS 20 rounds made one hole; from the hip 12
rounds spread over a cone of roughly 3-7 degrees. The data (typeinfo, `GunSwayDispersionData`, degrees):

| Gun | Stand hip still / moving (min..max) | Stand zoom still / moving | Crouch hip | Prone hip |
| --- | --- | --- | --- | --- |
| `U_AK12`, `U_SCAR-H` | 3..7 / 3.5..7 | 0.2..1.7 / 1..1.7 | 2.5..7 | 2..7 |

Jumping (hip 6..6, zoom 7..7), sprinting and vaulting are not tighter zoomed. IncreasePerShot 0.11
(AK) / 0.08 (SCAR); DecreasePerSecond 15 hip, 9.2 / 14.7 zoom.

**The game reads these live**: writing the zoom values into the AK's standing hip block made the next
hip burst one hole (14 rounds). `weapon/hip_accuracy` (setting `hip_accuracy`, 1 = zoom values, 0 = the
game's) blends the still and moving hip blocks of every stance towards zoom for the player's carried
weapons (rescanned every 0.25 s), keeps the originals and writes them back at 0 or when the mod
disables itself. Monitor: patched hip bursts one tight group, `hip_accuracy 0` the game's spread again.
Headset 2026-11-11: at 1 a full-auto burst stays pin-point on the dot (before, it spread out a lot). Kept
at 1 for now; for more spread later, the blend is linear per field (`hip + (zoom - hip) * strength`), so
the standing-still cone (min..max degrees) is 0.2..1.7 at 1, 0.9..3.0 at 0.75, 1.6..4.35 at 0.5,
2.3..5.7 at 0.25 and 3..7 at 0; moving 1..1.7 at 1, 2.25..4.35 at 0.5. IncreasePerShot and the decrease rates
are blended the same way (their zoom values were not written down). `pipe hipaccuracy` shows the values as written.
GunSwayData is the weapon's data asset: soldiers carrying the same gun model may share it (not checked
for the campaign's AI).

## The magnifier without the game's ADS (2026-11-10, monitor, #39)

- Runtime zoom levels (weapon `+0x47D0`, `WeaponZoomLevelData*`) carry `SightType` at `+0x2C`
  (enum: 0 None, 1 Canted, 2 Magnifier). AK-12: level 0 hip, 1 the red dot, 2 **Magnifier**; SCAR-H:
  0 hip, 1 the holo (None). No world zoom there (`RenderFov` is the gun pass's, held at life size).
- Aiming simulation (weapon `+0x4988`) **`+0x1F8` = the level the next aim uses**: D-pad up at the hip
  flips it 1 <-> 2 with the magnifier (diff of the object around two flips); `+0x1E8` the level in use
  (0 at the hip, 2 while aiming through the magnifier).
- `weapon/sight_state` reads both; `stereo/scope` runs the lens picture at the hip when the selected
  level is a Magnifier (or any level with a learned zoom of 1.25x or more) and an eye is within 3 cm of the sight line, at the zoom learned while the game
  last aimed through that weapon and level (`scope_math::magnification_memory`; 1.725x measured, 1.73x
  until learned). Monitor: folded away no picture; flipped in, eye on the line: the 1.7x picture with
  its dot; 4.5 cm off: none; ADS learned 1.725 (and 1.14 for the red dot level).
- Found on the way: at 4-5 fps (Debug + the scope render) the drawn gun's data is sometimes older than
  250 ms; the sight latch reset on such a frame and ADS cycled ~3 times a second. A missing sight line
  now counts as "outside" for the 0.3 s hold. The scope's own 250 ms freshness still drops single
  frames there (not at headset frame rates).

## A gun's attachments (2026-11-10, monitor, #39)

The weapons component (soldier `+0x570`) keeps a record per slot at **`+0x120 + 0xC0 * slot`**: `+0x00`
the weapon's unlock, `+0x10` / `+0x18` the leftmost / rightmost node, **`+0x20` the root**, **`+0x28` the
count** (u32) of a tree of every unlock on that gun; a node has its children at `+0x00` / `+0x08`, the
parent (low bit = colour) at `+0x10`, **the unlock asset at `+0x18`** (name at asset `+0x20`). `+0xA0` is
the weapon blueprint. Live walk:

| Slot | Unlocks |
| --- | --- |
| 0 `U_SCAR-H` | `U_SCAR-H_EOTech`, `_Foregrip_Angled`, `_MuzzleBrake`, `_TargetPointer` |
| 1 `U_AK12` | `U_AK12_PK-AS`, `_Magnifier`, `_Foregrip_Folding`, `_HeavyBarrel`, `U_Grass_Woodland` |
| 6 `U_M67_SP`, 7 `U_Knife` | themselves only |

Found by scanning the weapon object (only `+0x4850`, the weapon unlock) and then the weapons component
for asset names.

**Foregrips (#91, 2026-11-21).** Names: `U_<gun>_Foregrip_Vertical|_Angled|_Folding|_Stubby|_Ergo` (all seen in
Shanghai's memory: AK-12, Galil ACE 23/53, Saiga 20K, AUG, SG553, Pecheneg, Type95B; "potato" not seen). `weapon/foregrip`
classifies them (vertical / angled / stubby); pipe `foregrip` lists the gun's unlocks and can force a kind.
- **Solved 2026-12-13: grips are plain `UnlockAsset`s.** The kit attachments come in two classes: `BFUnlockAsset`
  (vtable `0x141C46540`) and its base `UnlockAsset` (vtable `0x141D98A50`, 48785: `0x141D96ED8`, unique in both dumps,
  `class kit_attachment_vtable` in `tools/game_addresses.txt`). Every grip, barrel and some optics (the UMP-45's RX01) are
  the base class, so the old search of `BFUnlockAsset` alone found none. `unlockfind` and `givegun` now walk both:
  `unlockfind Foregrip` lists 200+ grips in Shanghai (every crate gun's, potato included), and `givegun U_M416 0
  U_M416_Foregrip_Angled U_M416_EOTech U_M416_GreenLaser` gives the kit; `foregrip` then reads `angled`.
- **Old pitfall (before that):** `unlockfind` (heap walk of the attachment-unlock vtable) found no grip in Shanghai, and `givegun` gave guns
  without attachments. Only the name strings are in memory (a text table: name pointer and length every 0x30 bytes).
  **The game's weapon crate gives its guns with their grips**: its menu shows each gun's kit (UMP-45: RX01, heavy barrel,
  angled grip; MX4: Kobra, flash hider, stubby grip), and the gun taken from it has the grip in its unlock tree
  (`foregrip`: `U_UMP45_Foregrip_Angled`). A later `givegun` of the same gun into that slot keeps the crate's kit.
- **Opening the crate headless:** stand at it (pad left stick walks with BF4 in front), then the use reach: `fakehand 0 0
  -0.15 -0.60 -0.45 0.085 -0.222 -0.300` and `pad 0 0 0 0 800 0100`. E from `game.ps1 keys` did not open it, and with
  BF4 in front neither the pad's right stick nor mouse moves turn the soldier (the head drives the aim). In the menu
  `pipe pointer <u> <v> 1` selects a gun (MX4 at 0.176 0.653 in the PDW row), but nothing closed it again (Done by pointer,
  by `game.ps1 click` at (1245, 992), Enter, Esc, E, pad A): a level restart did.
- The UMP-45's red dot `U_UMP45_RX01` is not in `weapon/optics` (sightstate `reflex=0`).

`weapon/optics` classifies the optic by its suffix (red dot / holo, magnified with a
nominal zoom, the magnifier; unit-tested; only PK-AS, EOTech and Magnifier seen live).
`weapon/sight_state` walks the tree when the record's unlock is the current weapon's: the red dot
(`sight_dot`) now needs a red dot or holo among the attachments (iron-sight guns and scopes get none;
unreadable attachments keep the old behaviour), and the scope at the hip falls back to a magnified
optic's nominal zoom before the game has shown it.

**No game aim for a clear holo**: `weapon/optics::needs_game_aim` is false for a gun whose only optic
is a holo (EOTech, clear at the hip, no game reticle there). With `hip_accuracy` at 1, `sight_ads` then
leaves the game's aim alone: no game reticle over the dot and full walking speed. Monitor: AK-12
aims (`aiming=1`), SCAR-H does not (`aiming=0`, dot shown), SCAR-H with `hip_accuracy 0` aims again.

## Why the headset never aimed: the two-handed hold ate the aim button (2026-11-12, #39)

Read from the headset marks of 2026-11-11 (`bfvr_marks`, their `twohand` / `scope` sections), then
reproduced on the monitor. Every headset mark had `held=1` (the gun in both hands); every earlier
monitor check used one fake hand.

- **Cause 1.** `weapon::filter_two_hand_pad` zeroes the pad's LT while the off hand holds the handguard (its
  trigger is the accessory toggle). It ran after `input::for_game`, which had set LT to 255 for `sight_ads`.
  So with both hands on the gun the game never aimed: lens black, `game_fov=45`, zoom level in use 0, no
  magnifier picture, while the mod reported `aiming=1`.
- **Cause 2.** `body/arm_pose` trusted that report: 0.5 s later it stored the hip pose's camera as the
  "ADS sight line" (`from_ads=1`, `eye_from_optic=(0.076 0.050 -0.223)`, 1.4 deg right). The line jumped
  7.6 cm to the left: the dot was gated on a line beside the optic, shots and the green dot followed
  it, and the left eye (2.4 cm from the wrong line) held the latch. Marks 2-4 show exactly these values.
- **Fix.** The sight aim's LT goes in after the two-handed filter (`input::with_sight_aim`, order in
  `hooks/xinput_hook.cpp`); `game_aiming` answers from the pad the game finally gets
  (`input::note_game_pad`); an ADS sample counts only with the camera behind the optic on its axis
  (`body::ik::ads_eye_behind_optic`, unit-tested with both guns' values and the hip pose).

Monitor, AK-12, fake head 6.4 cm, right hand (0.054, -0.166, -0.3), left (-0.024, -0.158, -0.60), pad
`300` (both grips; `free_hands 0`, else the fake gun hand without a grip slings the gun):

| Hold | Before (main 40ce38c) | After |
| --- | --- | --- |
| One hand (`200`) | `game_fov=40 current=1`, eye_from_optic (0.000 0.035 -0.159), eyes 6.5/0.1 cm, `dot_seen=0/1` | same |
| Both hands (`300`) | `game_fov=45 current=0`, eye_from_optic **(0.077 0.051 -0.222)**, eyes 2.4/8.0 cm, `dot_seen=0/0` | `game_fov=40 current=1`, (0.001 0.035 -0.159), eyes 6.5/0.1, `dot_seen=0/1`; `eyeshot2`: lens clear |
| Both hands, magnifier in | (not run) | `game_fov=27 magnification=1.725 active=1 eye=1 current=2` |
| Both hands, eye 1.9 cm off | | `dot_seen=0/1` (`sight_dot_reach` 2 cm) |

**The SCAR-H's dot is not explained by this.** Mark 1 (SCAR, right eye 0.9 cm off the correct line) had
`dot_seen=0/1`: the layer was submitted to the right eye and still not seen. Not verifiable on the
monitor (no compositor). Changed on suspicion: the dot was 0.3 degrees of plain red (core ~3 px) in a
red room, now 0.6 with a near-white middle; `sight_dot_reach` (cm, default 2) replaces the fixed 1.5 cm;
`sight_dot_test` shows it to both eyes wherever the gun is, to tell "layer not shown" (single-eye quads
have never been confirmed in the headset: the scope picture uses them too) from "shown but missed".
Needs the headset with a VR View capture.

**Headset 2026-11-12 (8 marks, VR View captured ~1 s after each mark; VR View shows the left eye).**
All two-handed (`held=1`). What the marks and captures show, before the user's own verdict:

- The game now aims with the AK-12 in both hands: marks 3-5 and 8 `game_fov=40 current=1`,
  `eye_from_optic=(0.001 0.035 -0.159)`; marks 6-7 the magnifier `game_fov=27 magnification=1.725 active=1`.
  `sight_dot_frames` rose from 1509 to 8666 over five minutes (997 in four the day before).
- **The single-eye dot layer is shown by the compositor**: mark 8 (left eye 0.3 cm off the line,
  `dot_seen=1/0`) has the red dot in VR View, beside the red dot sight's clear lens, about 50 px (~5-6
  degrees) left of the lens centre. Marks 1-6 had the right eye on the sight (`dot_seen=0/1`), which
  VR View cannot show.
- **The magnifier picture is shown too** (mark 7, left eye), but about a lens diameter down-left of the
  drawn magnifier housing, and larger than the housing's rear lens (picture ~100 px across, drawn lens ~60).
- Both offsets point at lead 2 of the brief (the drawn optic is not where the mod's points say), but one
  delayed capture each is weak: tapping both stick clicks jolts the gun and the scope picture is a few
  frames old. Settings in that session that scale the picture against LOCAL: `gun_scale 1.1`,
  `ipd_scale 1.15`. Next: a pipe report of the optic's and the dot's projected pixel per eye to compare
  with `eyeshot` off-axis, and a capture without the stick tap (`pipe mark` + `vrview-shot` from the PC).
- `changes` went 2 -> 21 in five minutes (11 by mark 3, steady through marks 3-5).

**The user's verdict on that run:** the AK-12 with the magnifier works as intended, best at the left
eye, with a white glitch at the bottom of the view; the AK-12's red dot alone shows a dot and circle
that are not centred and sometimes partly cut off (that is the game's own reticle, drawn at the view's
centre and masked by the lens: it shows now that the game really aims); the SCAR-H's holo: no change, no dot.

What follows from it:

- The SCAR-H's dot went to the right eye in both sessions (`dot_seen=0/1`) and was never seen; the only dot
  ever seen in a capture was a left-eye one. Whether SteamVR shows `XR_EYE_VISIBILITY_RIGHT` quads through
  Steam Link is therefore open. `sight_dot_eyes = both` draws one quad for both eyes (no single-eye layer)
  to decide it; VR View can also be switched to the right eye or both.
- `ipd_scale` (1.15 in that session) moves the rendered eyes apart, 0.5 cm each: the sight checks now use
  the rendered eye (`stereo::rendered_eye_position`), since that is where the drawn lens is seen from.
  Monitor with `ipd_scale 1.15`: `eyes off_line_cm=7.0/0.4` (was 6.5/0.1 with the runtime's eyes).
- Monitor, right eye on the line, magnifier in, two-handed: at the hip the eye looks into the magnifier
  (in line, lens dark where the scope quad goes). **In the game's ADS the right eye's image has a ring
  and mount about 210 px right of the sight and a second piece of the gun at the bottom right** (`eyeshot2`),
  where the left eye's image has the gun: parts of the gun are drawn at the first eye's place in the
  second eye while the game aims through the magnifier. Not followed up; a candidate for "best at the
  left eye". The white glitch at the bottom did not show on the monitor (asked for a mark next time).
  With the scope render on, two dark slivers appear on the wall below the gun and the window's glare changes.

**Second headset run, 2026-11-12 (12 marks, VR View on both eyes).** User: the green dot now turns red;
the grab rings got in the way (off from mark 9).

- **The red dot on the wall is the SCAR's laser** (`U_SCAR-H_TargetPointer`), not the mod's dot: it is in
  the marks' own game image too. It marks the game's aim (the body, `aim_with_body`), not the drawn barrel:
  on the monitor with the head turned 30 degrees it sits at the view's centre, 30 degrees from the barrel.
  It misled the first reading of these captures.
- **The mod's dot is shown by the compositor**, in both eye images, with `sight_dot_test 1` and
  `sight_dot_eyes both` (marks 8-12; the AK-12 has no laser, so its single red spot is the mod's). It is
  about 2 px in VR View's 830 px eye image. "The green dot turns red" is that test mode: the dot is
  always on, so the green one hides. With `sighting` and no test (marks 2-3) the captures, taken ~1.3 s
  after the tap, show no mod dot: undecided whether a right-eye-only quad is shown.
- **The mod's layers sit 15-20 degrees off the drawn optic in the right eye's image**: mark 7, same
  composited frame, the magnifier picture is ~11 degrees right and ~13 below the drawn magnifier (and has
  a white wedge at its lower edge: the "white glitch"); marks 10 and 12 have the dot the same way off the
  SCAR window and the AK sight. Run 1's mark 7 (left eye) had the picture down-left by as much.
- **Not reproduced on the monitor**: with the right eye on the sight line the SCAR's window is drawn where
  the barrel points with the head turned 30 degrees (32.3 seen, 30 x gun_scale 1.1 expected), pitched 25
  down (27.5 seen) and rolled 30 (centred), `ipd_scale 1.15`. `gun_scale` does move the drawn optic 10 %
  further from the view's centre than the mod's point (2.3 degrees at 30 off axis).
- So either the hold moved between the tap and the capture, or the layers lead the picture while the gun
  moves (quads use the newest pose, the eye images are frames older), or something only a real head
  sample has. Next: `grab_debug` now draws a small ring where the mod takes the lens to be
  (`grab_slot::sight_lens`, green while an eye sees the dot): held still in the headset it must sit on
  the optic. The capture script now keeps VR View frames from before each mark.

Test pitfalls: `pad` buttons replace the grips, so a fake gun hand needs `200` held or the gun is slung
(`free_hands`); `ctest` has only debug presets (`bf4-debug`, `bf3-debug`).

**Third headset run, 2026-11-12 night (no marks, VR View closed), `gun_scale` and `ipd_scale` 1.** User: no
large change; the AK's ring still shows to the right of the gun; no red dot but the mod's own (also at the
hip: `sight_dot_test` was left on and is saved as 1 in `bfvr.ini`, with `sight_dot_eyes both`); grab
distances felt off with the sizes at 1. Whether the lens ring sat on the optic was not reported
(`grab_debug` was saved off).

**Zoom meshes (typeinfo, static, 2026-11-12).** `WeaponMesh1p` has `Mesh` and `MeshZoom`;
`WeaponSocketObjectData` has `Used1p` / `Used1pZoom`; `WeaponStateData +0x48 ZoomMeshTransitionFactor`,
`+0x50 ZoomInOutMeshTransitionFactors`; `SocketData +0xD4 HideByZoomTransition`. The game swaps the weapon's
and each attachment's mesh part-way through its zoom. That would be the AK lens's two states and the
general switch for every optic. Not followed live yet; plan in `docs/tasks/sights-ads.md`
("Direction from 2026-11-12").

## The zoom mesh at the hip: one data field for every weapon (2026-11-12, monitor, #39)

Build: the deployed `test/headset-48-49` debug build (4 fps without SteamVR), SCAR-H with the EOTech,
fake head, right eye on the sight line (`eyes off_line_cm=6.4/0.0`), `aiming=0`, `game_fov=45.00`
throughout: the game never aimed.

| `WeaponStateData.ZoomMeshTransitionFactor` (SCAR-H state 0, `0x1777dc750` that session) | Right eye's image (`eyeshot2`) |
| --- | --- |
| 1.0 (the data's value) | Window clear, **no reticle** (only the laser's spot through it) |
| **0.0** (`pipe poke`) | **The game's holo reticle in the window** (ring arcs and three dots), and a **second copy of the sight about 250 px to the right** |
| 0.0, left eye (`eyeshot`) | One gun, no copy |
| 0.0, head turned 8 degrees, right eye still on the line | Window empty again, the copy still to the right |

So:

1. **The switch is data and is read live.** With the factor at 0 the game shows its zoom mesh (the optic's
   lens state and its own reticle art) without aiming: no LT held, no slower walk, no FOV change. The
   same field exists for every weapon (`SoldierWeaponData +0x88` `WeaponStates`), so nothing is keyed on a
   gun or an optic. `weapon/hip_accuracy` already patches weapon data the same way (keep originals, write
   back at off).
2. **The copy is the second eye's bug**, and is what the owner saw as "the ring to the right of the gun":
   with the zoom mesh shown, one of the two meshes is drawn at the first eye's place in the second eye
   (not in the first eye's own image). It also shows in the game's own ADS (2026-11-12, AK-12 magnifier).
   To find: which draws those are (`meshprobe` with the factor at 0) and why `eye_pass` does not move their
   per-view block.
3. **The reticle still follows the view's centre**: 8 degrees of head turn empty the window. Needs the
   reticle's placement (the zoom mesh's lens draw and its constants).

Not checked: the AK-12 (not carried in this checkpoint state; its black lens should be the hip mesh and
clear the same way), a factor between 0 and 1, the per-zoom-level `ZoomInOutMeshTransitionFactors`
(empty arrays on the SCAR-H), and whether other soldiers share the data asset.

**In the mod (`weapon/zoom_mesh`, setting `sight_zoom_mesh`, default on).** While an eye is behind the
sight (the same 3 cm / 5 cm + 0.3 s latch as `sight_ads`, but whatever the game's aim does) the factor of
every state of every carried weapon is 0; the data's values are kept and written back afterwards, and
only where our value still stands. Pipe `zoommesh [0..1|off]` reports and, for research, holds a value.
Release build, SCAR-H, right eye on the line, the game not aiming:

```
(gun away)   zoom_mesh=1 at_eye=0 forced=-1.00 patched=0 writes=0
(eye on line) eyes off_line_cm=6.4/0.0 ... aiming=0 ; scope game_fov=45.00 ...
             zoom_mesh=1 at_eye=1 forced=-1.00 patched=4 writes=4
             00000001787D7240 factor 0.00 (game 1.00)   (+3 more)
(gun away)   zoom_mesh=1 at_eye=0 forced=-1.00 patched=0 writes=4
```

`eyeshot2` with the eye on the line: the holo's ring and three dots in the window.

**The reticle is one draw.** `meshprobe` with the factor held at 1 and at 0 (same pose): the frames differ
in three skinned draws of 276 / 72 / 36 indices (the lens parts, other index buffers), two static ones of
7200 / 1260 and the frame's last draw: **6 indices** (a quad), VS `...6846F8`, PS `...183A78`, into the
final 2160 target, depth-stencil state shared with the zoom mesh's static parts, **stencil ref 2**, its
per-view block (32 constants) in the late constant buffer. `eyehide` with that pixel shader removes the
reticle and nothing else (the 2026-11-10 note "not one draw" was the AK-12 in the game's ADS; not
rechecked). So the reticle is a quad on the view's axis, cut to the lens by stencil.

Plan for the placement (not built): for that draw only, in each eye's render, a view turned so that its
forward axis is the sight line as that eye sees it, and without the second eye's shift, so the reticle
is collimated. The draw is to be recognised without names: it is what the frame gains in the final
target when the factor goes to 0 (learned per weapon, like the magnification), or by its stencil
reference and state. Needs a per-draw constant override in `stereo/eye_pass` (today blocks are patched
when bound, by layout).

**Headset 2026-11-12 evening (owner):** the holo sight's reticle seen for the first time; it follows the
head and does not stay in the optic.

**The reticle on the sight line (`sight_reticle`, default on; `stereo/eye_pass`, pipe `reticle`).**
Release build, SCAR-H, zoom mesh shown, fake head.

How the game draws it (pipe `reticle dump`, 413 stencil-tested draws of ~640 indexed in a first-eye render):

- A late pass of three blended draws without depth write, all "stencil reference 2, read mask F0, function
  GREATER_EQUAL, pass REPLACE, depth LESS_EQUAL" (the state of 347 other draws: no lens mask): 150 and 18
  indices from the gun's own index buffer (the holo's glass; the 18-index one is the tinted octagon) and
  the **6-index quad: the whole reticle, ring and dots**. A second 6-index quad earlier in the frame
  writes no colour.
- The quad sits at the lens, rigid with the gun. Its picture does not: the pixel shader takes the
  pixel's position times the per-view block's **inverse screen size (`+0x18`, `+0x1C`; `+0x10` / `+0x14`
  are the size)** and anchors the reticle where that is 0.5, the screen's centre. Hence "it follows the
  head": 8 degrees of head turn put the picture beside the quad.

How that was found (head turned 8 degrees, eye on the line, the window 141 px right of the centre):

| Change | Seen |
| --- | --- |
| none | window empty |
| the quad's viewport moved -141 px | the whole reticle, uncut, on the wall at the screen's centre |
| the 18-index draw's viewport moved | a dark octagon moves: the glass, not the dots |
| the quad drawn without stencil test, without depth test, without both | window still empty: no test hides it |
| view rows of every per-view block turned +-8 degrees (second eye) | nothing for the reticle (other draws break) |
| screen width times 1.13 or 0.885 | nothing |
| **inverse width times 0.885** | **the reticle in the window** |

The fix: for a draw that is "6 indices, stencil reference 2, blended, colour written, no depth write",
in both eye renders, the per-view block bound to PS (and VS) slot 2 is copied on the GPU into a buffer of
the mod's (the game's buffer cannot be read on the CPU during the first eye), the two inverse-size floats
are replaced by `1 / (width + 2 dx)` and `1 / (height + 2 dy)` with (dx, dy) the sight line's place on
screen from `weapon/two_handed` (the line in the rendered eye's view space, `camera_hook`), the quad is
drawn and the game's binding restored. The same anchor in both eyes: collimated.

```
straight R: eyes off_line_cm=6.4/0.0 | reticle valid=1 tan=(-0.0000 0.0000)
yaw8 R:     eyes off_line_cm=6.4/0.0 | reticle valid=1 tan=(0.1405 -0.0000)
yaw8 L:     eyes off_line_cm=0.0/6.3 | reticle valid=1 tan=(0.1405 0.0000)
yaw-8 R:    eyes off_line_cm=6.4/0.0 | reticle valid=1 tan=(-0.1405 -0.0000)
pitch-6 R:  eyes off_line_cm=6.4/0.0 | reticle valid=1 tan=(-0.0000 0.1051)
pitch+6 R:  eyes off_line_cm=6.4/0.0 | reticle valid=1 tan=(0.0000 -0.1051)
reticle ... draws=7691 moved=7465
```

In all six the ring and dots sit in the window (`eyeshot` / `eyeshot2`).

Limits: moving the anchor through the inverse size also scales the picture on that axis by
`1 / (1 + 2 dx / width)`: at 8 degrees the ring is about 13 % wider or narrower. The rule is the SCAR-H
holo's; other optics may draw their reticle with another index count (the AK-12's and scopes unchecked).
An earlier reading in this file, "the reticle is not one draw" (2026-11-10), was wrong for this optic.

**The stray piece in the second eye** came and went between captures of the same pose in the Release
build (a dark piece right of the gun in one, none in the next two); in the debug build at 4 fps it was a
full second sight. Not explained. The per-view blocks of a dumped frame (`eyeprobe`) are of two cameras
only, the world's and the first-person one in soldier space, re-uploaded many times late in the frame.

Test pitfall: a relative path given to `eyeshot` is written from the game's drive root (`E:\`).

## In-frame lens, step 0 (2026-11-13, monitor, Release, `fix/sights-in-frame`, #39)

Brief: `docs/tasks/in-frame-lens.md`. The saved checkpoint now carries only the SCAR-H (`slot_probe.py`:
0 `U_SCAR-H`, 6 `U_M67`, 7 `U_Knife`, 8 `U_SP_Visor`), so the AK-12's lens and the magnifier were not checked.

**Fake hold with the right eye on the SCAR-H's sight line** (`free_hands 0`, `fakehead 0.064`):
`fakehand 0 0 -0.003 -0.189 -0.60 0.075 -0.197 -0.3` gives `eyes off_line_cm=6.4/0.0 along_cm=-13.2`;
`... -0.70 ... -0.4` puts the gun 10 cm further out (along -23.2). The AK-12 hold above (`-0.024 -0.158 -0.60
0.054 -0.166 -0.3`) leaves the SCAR's line 3.8 cm from the right eye.

**The holo reticle is collimated** (`sight_zoom_mesh` and `sight_reticle` on). Eye fixed, gun moved sideways
by 0, 0.7 and 1.4 cm (`eyeshot2`, window cropped): the ring and dots stay at the same pixel while the window
slides left, as through a real holo. At 1.4 cm the dots are drawn just outside the window's inner edge, on the
housing: the stencil-2 lens mask reaches past the glass.

**The second eye's first-person draws change between frames.** With the gun, head and hands fixed, the lower
half of 6 `eyeshot` / `eyeshot2` captures (120x120 downscale, mean absolute difference against the first):

| Case | Left eye | Right eye |
| --- | --- | --- |
| Zoom mesh and reticle on, along -13 cm | 0.1 0.1 0.1 0.1 0.1 | 4.3 4.4 0.2 2.1 4.3 |
| `sight_zoom_mesh 0`, `sight_reticle 0` | | 0.1 0.1 4.4 0.1 0.1 |
| On, gun 10 cm further out (along -23 cm) | | 7.1 5.8 1.8 2.0 0.3 and 1.8 x5 |

The odd right-eye frames show a **second holo housing about 165 px right of the real one**, the gun body
drawn dark (unlit) instead of lit, or the hands in another place. It also happens with the zoom mesh and the
reticle fix off and with the gun 23 cm from the eye, so it is the eye pass, not the sights or the near
plane. This is the "ring to the right of the gun" and probably part of "best at the left eye".

**Lead: constant arenas are discarded during the eye renders.** A research counter (`eyepass`:
`arena_discards eye1= eye2=`, maps with `D3D11_MAP_WRITE_DISCARD` of a known arena while `in_eye_render`)
reads about **2 per first-eye render and 1 per second-eye render**, every frame (9401 frames: 18799 / 18415).
The first eye's blocks come from `begin_readback`, a `CopyResource` of each arena queued **before** the first
eye's draws. A block the first eye binds after a mid-render discard sits in the renamed arena, while the
read-back holds the pre-discard data at the same offset. `prepare_eye_blocks` then patches the wrong data, and
the second eye draws that piece with another camera (or another view's block). Which blocks fall after the
discard varies with how full the arena is, so it would come and go. **Not proven:** the next step is to count
first-eye bindings made after a discard of their arena, and to fix by copying such blocks at bind time on the
GPU (`CopySubresourceRegion` of the block from the arena into the mod's buffer, ordered in the command stream),
or by keying `patched_blocks` with an arena generation. The check is the table above: the right eye as steady
as the left (all values <= 0.2).

Test pitfall: `tools\pipe.ps1` takes the command's argument as one string: `pipe key "32 150"`, not `pipe key 32 150`.

**Steps 1 and 2 (2026-11-13 evening, Release, the red room again, the AK-12 now in the save):**

- **Stale second-eye lookups exist:** a new counter (`eyepass` `stale_after_discard`) counts second-eye binds that
  a copy made before an arena discard would answer: 637 in about 5 s, 4169 over a session. `eye_pass` now keys
  second-eye lookups by the arena's discards in this render (`discard_fix`, pipe `eyefix 0|1`, on by default),
  so such a bind takes the late path (the block as written now). Cost: none measurable (eye pass 1.36 ms,
  GPU 4.6 / 4.6 ms per eye). **The stray did not show in either mode here** (6 shots each, AK-12 and SCAR-H,
  lower-half differences 0.1-0.3): not proven to be the cause, kept because a pre-discard copy is wrong by
  construction.
- **The AK-12's lens without the game's aim:** with `sight_zoom_mesh` on and `sight_ads 0` (`aiming=0`) the lens is
  clear with the red dot, as in the game's ADS. The dot is the game's reticle re-anchored by `sight_reticle` and it
  is collimated: gun moved 0 / 0.6 / 1.1 cm off the eye, the dot stays at the same pixel (2 px) while the lens
  slides, the rim cutting it at 1.1 cm. So the AK-12 needs no game ADS either; `hip_accuracy` keeps the accuracy.
- **The magnifier (selected 2, type 2) with the zoom mesh:** the game hides the magnifier's mesh and shows the red
  dot's lens unmagnified (its own ADS magnifies by the camera's FOV, 27 degrees, which the mod does not use). Our
  scope render runs at the hip (1.725x, `scope_images` flowing) but is an OpenXR quad. With the zoom mesh off the
  lens is black and the magnifier's ring shows to the right of the sight in the right eye. Once, with the zoom mesh
  on, the first right-eye capture after flipping it in also had that ring: intermittent again.
- **Step 3, built (`scope_in_frame`, on by default):** the composed scope picture (round, premultiplied, with
  its dot) is drawn into each eye's finished image right after that eye's render, before it is copied out: a
  quad at the lens's LOCAL pose (the one the OpenXR quad used), seen from that eye (the first eye's pose from
  `camera_hook`, the second moved right by the eye shift), projected with `projection_sx/sy` as the reticle
  fix does. The theater leaves its scope quad out while it is drawn (`scope_drawn_in_frame`).
  - Monitor, AK-12 magnifier at the right eye, `sight_ads 0`: the magnified wall fills the lens in the right
    eye and sits on the magnifier housing in the left eye, at the scene's own brightness. 93.2 fps with it,
    93.8 without; the scope render 1.26 ms of GPU.
  - Dead ends on the way: drawn at the reticle quad's draw (inside the eye render) the picture came out nearly
    white (the frame is not tonemapped there); and the reticle's stencil state (reference 2, read mask F0,
    GREATER_EQUAL) is not a lens mask, it passes the world too. `VSSetConstantBuffers1` needs a multiple of 16
    constants: with 4 the binding was ignored and nothing showed.
  - Open: no occlusion (the housing does not cover the picture's edge; the quad is the lens's size); the left
    eye has the game's own stray lens picture left of the optic while the magnifier is selected (not the mod's:
    it did not move with `lensfix`); the picture is one frame old.

## The BF3-style lens on the game's reticle quad (`sight_lens`, 2026-11-13 night, monitor, #39)

Headset 2026-11-13 evening (owner) on the screen-space reticle (`sight_reticle`): sized right only at the game's
ADS eye distance (far too large with the gun held out), turning with the head, and the clear lens only within
3 cm of the sight line (the zoom mesh's switch). All three come from the game drawing its reticle in screen space
for its own ADS camera.

**What the reticle quad reads** (pipe `reticle grab <folder>`, SCAR-H EOTech and AK-12 PK-AS): ps `t3` 128x128
RGBA, **alpha = the reticle art** (EOTech: ring, four ticks, centre dot, two faint dots below; RGB white); `t4`
864x864 R11G11B10 (a small scene render, the lens reflection); `t5`-`t7` BC5 glass detail maps; `t1`, `t2` cube
maps. Material constants (ps cb1): **float 8 = the art's size as a fraction of the screen height** (EOTech 0.038:
72 px of ticks at 2160 measured; PK-AS 0.040), `0.5 0.5`, `0.00175 0.00175`, `6 6 6 6`. Two 6-index quads per
optic: the first writes no colour (stencil), the second is the reticle (blend ONE / INV_SRC_ALPHA).
At the game's 40 degree ADS view the EOTech art's ring is 1.13 degrees across: the real sight's 65 MOA.

**In the mod:** the zoom mesh is shown whenever a weapon is held (`set_zoom_mesh_always`), so the glass is clear and
the reticle quad is drawn at any distance. At that quad (both eyes) the game's pixel shader is swapped for ours
(VS, geometry, depth, stencil and blend kept): per pixel the ray from the eye, its slope off the gun's sight line
in the gun's own axes (`camera_hook`: the drawn gun's sight direction and up from `weapon_points`, in the view's
axes), and `t3` alpha at `0.5 + slope / span`, `span = size * 2 tan(fov / 2)` (`stereo/lens_math`, unit test
`lens_math`). Settings `sight_lens`, `sight_lens_fov` (40), `sight_lens_brightness` (4); the mod's own dot layer
(`sight_dot`) stays off meanwhile.

Monitor (Release, fake head and hands, `sight_ads 0`): SCAR-H with the eye on the line: ring and dot centred in
the window, art size 0.038 read from the material; 20 cm further out the ring keeps its angular size while the
window shrinks; 5 cm below the line no reticle in the window (the line passes above it, as a real holo); head
rolled 20 degrees: the eye 1 cm off the line, an arc of the ring at the window's edge. AK-12 PK-AS: clear lens
near and far, its own ring and dot, art size 0.040. Not checked: the colour per optic (all drawn red: `t3` RGB
is white, the game's tint not found yet), the magnifier with the zoom mesh always on (hidden at the hip), other
optics, the headset.

## The AK-12's optic "missing its top" (2026-11-16 night, monitor, Baku, #39)

Owner, headset 2026-11-15: the AK's scope shows a visual glitch, a missing texture on top. With `sight_lens` on
(default) the zoom mesh was shown **whenever a gun is held** (`set_zoom_mesh_always`): that is the optic as the
game's own ADS camera sees it, built without the parts that camera never sees, so from anywhere else the PK-AS
housing looks gutted. Pipe `zoommesh 1` (hip model) against `zoommesh 0` (zoom model) from above shows the
difference on the optic. Now the zoom mesh shows only while an eye looks into the lens from behind
(`weapon::eye_in_lens_cone`: up to 70 cm behind the lens, within `sight_lens_cone` degrees of the sight line
plus the lens radius; latched with 4 degrees more to leave). 15 degrees still caught a head looking down at the
gun from above (eye 12.7 cm off the line, 19 cm behind the game's eye point): default 8.

| Pose (fake head and hands) | `zoommesh` | Picture |
| --- | --- | --- |
| Head pitched 35 deg down at the gun at the hip | `in_view=0`, nothing patched | full optic (hip model) |
| Sight at the right eye (1.5 cm off the line) | `at_eye=1 in_view=1` | clear lens, the reticle's arc in it |
| Gun held out, eye 7.8 cm beside the line, 28 cm back | `in_view=1` | (zoom model) |

## Every optic kind at the eye: what BF4 draws (2026-11-19 night, monitor, Shanghai, #137)

Build of the captures: the #138 code (zoom power from data) on top of this S1 work, built as 710e93f, now
`sights/s2-zoom-power` 7e8c07d with the same sources. The draws do not depend on it; the mod's lens picture does (its
power came from the data, ACOG 2.74). Setup: own crate with attachments (`givegun U_CZ805 0 U_CZ805_EOTech U_CZ805_Magnifier`; attachments are
`BFUnlockAsset`s, vtable `0x141C46540`, found as `SoldierWeaponUnlockAsset`'s was: the getType `0x141A36B70` is
`lea rax,[0x142BE3090]; ret`, the typeinfo `BFUnlockAsset`, and slot 0 of `0x141C46540` points at it; put in the
weapon's `UnlockWeaponAndSlot.UnlockAssets` +0x18; pipe `unlockfind <text>` lists them). Release, `fakehead 0.064`,
`free_hands 0` and `use_reach 0` for the probe (else the gun drops to the sling after each grip hold and the off hand
reach presses "use" at the cache). Holds with the right eye on the line: CZ-805 `fakehand 0 0 0.007 -0.214 -0.600 0.085
-0.222 -0.300` (0.4-1.0 cm off), SRS `fakehand 0 0 -0.025 -0.090 -0.400 0.053 -0.098 -0.100` (0.8 cm); both grips by
`pad 0 0 0 0 9500 0300` (the pad holds at most 10 s). Per configuration: `sightstate`, then for `zoommesh 1` (hip model)
and `zoommesh 0` (zoom model) two `reticle dump`s (every stencil-tested draw of one first-eye render) and `eyeshot2`.
A draw counts as the optic's when it is in both dumps of the configuration and in none of the four dumps of the bare
gun (key: index count, start, pixel shader, target, stencil reference). Script and raw files: the run's scratchpad
(`s1probe2.py`, `s1analyse.py`, `s1b/analysis.txt`, not committed); the analysis is on #137.

Optic-specific draws (targets: `BF20` = the lit first-person pass, `DBE0` = a later blended pass, `D760` = additive):

| Configuration | Body (lit pass, stencil 32, opaque) | Blended (ONE / INV_SRC_ALPHA, stencil 2, no depth write) | Additive |
| --- | --- | --- | --- |
| CZ-805 PK-AS (red dot) | 5106 @780, 5106 @5916 | 6 @0, 30 @5886, 780 @0 | - |
| CZ-805 EOTech (holo) | 330 @6141, 5991 @0, 6321 @6489 | 150 @5991, 18 @6471 (zoom model: also 6 @0) | - |
| EOTech + magnifier, folded and flipped (identical) | the EOTech's + 6273 @48, 6273 @6351 | the EOTech's + 48 @0, 30 @6321, 6 @0 | - |
| CZ-805 ACOG (4x) | 6921 @0, 6951 @7071, **30 @6993** | 72 @6921, 24 @7023, 24 @7047, 6 @0 | **30 @6993** |
| CZ-805 IRNV (night vision) | 360 @0, 192 @360, 552 @582: **the only lit-pass draws left, the gun and arms are gone** (see below) | 24 @552, 6 @576 | **6 @0** |
| SRS Rifle_Scope | the same 3 draws, **the gun gone** | 24 @552, 6 @0, 6 @576 | - |

Answers to the issue's question, per kind:
- **Scope optics (IRNV, SRS rifle scope) hide the whole first-person gun while the game aims:** of the bare gun's
  draws present in every bare capture, the IRNV removes 34 (the lit pass drops from 10 stencil-32 draws to 3: gun body
  and arms gone), the SRS scope all 10 of its lit-pass gun draws; both leave the same three scope-model draws (360 @0,
  192 @360, 552 @582, same shaders on two guns). The red dot, holo, magnifier and ACOG remove nothing. **It is the
  game's aim with such a scope:** the bare SRS aiming keeps its gun; the scoped SRS at the eye with `sight_ads 0`
  (`current=0`) has 13 stencil-32 draws and the gun and hand in `eyeshot2`, with `sight_ads 1` (`current=1`) 3 and no
  gun, both ways twice (0, 1, 0). So the mod's forced aim hides these guns; that matches the headset's "long sniper
  rifles not supported" (mark 75, not re-checked in the headset) and may be the "pure black" scope (mark 21, unproven).
  Such optics need the game's aim left off (their picture from the mod) or the gun kept drawn.
- **The EOTech alone was not aiming** (`current=0`): by design, a clear holo skips the game's aim
  (`weapon/optics::needs_game_aim`); with the magnifier fitted it aims (`current` 1, flipped 2).
- **Stencil reference 32 is not a glass marker:** every first-person draw of the lit pass carries it (the bare gun's
  too). Great Destroyer's BF3 key does not carry over as is.
- **Magnified scopes have a glass mesh of their own:** the ACOG's 30-index disc (`@6993`) is drawn in the lit pass and
  again additively: that is the glass to draw on. The IRNV has a 6-index additive quad (`@0`). The SRS scope shows no
  additive glass draw in these dumps; its 6-index blended quads (`@0`, `@576`) are the candidates.
- **Reflex sights** (PK-AS, EOTech) have no additive glass: their lens is blended draws (the PK-AS a 6-index quad among
  them). The 6-index blended no-depth-write quads the mod's `reticle_draw` catches exist in every optic's frame
  (1-3 per frame), so "6 indices, stencil 2" alone does not name the lens.
- **The magnifier flip and the zoom mesh change no draw:** folded and flipped, `zoommesh` 1 and 0 give identical draw
  sets. They change which parts are shown (bones), not which draws run; the glass shader has to work from the draws
  above, whatever is shown.
- **Not answered here:** the USAS-12 (its optics are not loaded in Shanghai, `unlockfind USAS` finds none); the
  AUG A3 (`U_SteyrAug` lists a magnifier but no red dot or holo here); the AK-12's PK-AS (not loaded here).

What the right eye shows (`eyeshot2` on the capture build above, pictures not committed):
- EOTech: clear window, ring centred; the folded magnifier on its hinge. Flipped in: the mod's magnified picture in the
  round lens with a red dot.
- ACOG: the mod's picture (power 2.74 from the data on this build) with the mod's dot; the ACOG's own chevron is not seen.
- IRNV: **the whole picture turns green night vision**, the lens brighter: the game's full-screen effect comes on with
  the forced aim. A candidate for the owner's "pure black" scope (mark 21), not proven.
- SRS scope: the eyepiece a few cm from the eye fills the top of the view and its hole shows the world at 1x; the
  mod's magnified disc floats lower down, 10+ cm from it: `scope_in_frame` places the picture with the magnifier's
  constants for every optic.
- Every optic: a rounded square to the right of the optic in the right eye, the known second-eye stray (In-frame lens,
  step 0), not a sight draw.

## Every optic's zoom from the game's data (2026-11-19 night, monitor, Shanghai, #138)

The aiming simulation (ClientSoldierWeapon `+0x4988`) keeps the zoom levels as the optic makes them: a
`ZoomLevelData*` per level from `+0x238` (level 0 the hip), `FieldOfView` `+0x10`, `FieldOfViewSP` `+0x14` (the
campaign's when > 0). Found by `find_typed.py ZoomLevelData --root <aiming>`. `WeaponZoomLevelData.RenderFov` (the
weapon's level list) is 55/83.3 whatever the optic: the gun model's render FOV, not the zoom.

`weapon::zoom_power` = tan(hip / 2) / tan(level / 2) of the selected level, 1 below 1.25x. Monitor, at the hip with no
game aim before (`sightstate`), then the game's own ADS FOV (`ads_trigger 1` + LT, `scope` game_fov):

| Gun / optic | zoom_fov (hip/levels) | power | game ADS FOV |
| --- | --- | --- | --- |
| CZ-805, iron | 45/42 | 1.00 | 42 |
| CZ-805 PK-AS | 45/40 | 1.00 | 40 |
| CZ-805 EOTech + magnifier, folded / flipped (D-pad up) | 45/40/27 | 1.00 / 1.73 | 27 (flipped) |
| CZ-805 ACOG, AUG ACOG | 45/17.2 | 2.74 | 17.2 |
| CZ-805 IRNV | 45/40 | 1.00 | 40 |
| AUG magnifier (no red dot here), flipped | 45/42/27 | 1.73 | 27 |
| SRS Rifle_Scope | 45/8.7 | 5.45 | 8.7 |
| SRS CL6X (not in the name table) | 45/11.6 | 4.08 | 11.6 |

`stereo/scope` takes this power first (the learned zoom and the name table stay as fallbacks): at the hip the PK-AS
gets no picture (`at_hip=0`), the CL6X (4.08) and the ACOG (2.74, was the name table's 4.0) get one. The magnifier's
1.73 equals the 1.725 learned before from the game's ADS.

## The picture in the optic's own glass (2026-11-20 night, monitor, Shanghai, #139)

`scope_glass` (on, needs `scope`): a magnified optic shows the scope picture (the separate gun-free scope render,
`scope_compose`) composed into the eye's image only inside the optic's own glass, read by angle as Great Destroyer's
lens does (`scopezoom.cpp`: what is seen at a slope off the sight line through an optic of power P is the world at
slope / P). Scopes and magnifiers then go without the game's aim. What was learned on the way:

- **The eye's own HDR image cannot be the source.** A copy taken at the lens quad already holds the optic's housing:
  the first-person gun is drawn into the G-buffer (target `..BF20`, stencil 32) and lit together with the world, so
  there is no lit image without it (S1 dumps: the ref-32 draws all go to `..BF20` before the HDR pass `..DBE0`).
  Magnified, the housing filled the SRS glass black. Dead end; the picture is the scope render.
- **Corrected 2026-11-24 (#158): the scope render looks along the scope camera, the gun's sight line, not the eye.**
  With the head straight (all the measurements below) eye and gun agree, which hid it. A fake head turned 25 degrees,
  pitched 10 and rolled 20 (scratchpad `scoperot.py`: the picture's rotation and scale fitted against the eye's image)
  gave the picture along the line every time (yaw +20.0 = the line's +20.0 in the eye, pitch 11, roll 20 against the
  eye) at the asked FOV (scale 1.000). The glass then read the picture on the eye's axes: off by the angle between head
  and gun, rolled with the head (owner, headset: "leaning in on the buttstock the view in the scope tilts right"), and
  its render widened to 80-104 degrees to reach a line it already had at its centre (blurry). Now the glass reads the
  picture on its own axes (`scope_image::picture`, the scope camera's orientation in the eye's view) and the render
  reaches only the field stop around the line (ACOG 60 -> 32 degrees, `uv_per_tangent` 1.9 -> 3.1; 8x 6.2; `line_uv`
  0.5 0.5). Monitor magnification through the ACOG (scratchpad `magnify.py`, the glass against a lowered-gun shot):
  3.01 (head turned), 2.37 (rolled), 2.23 (straight, weak match) for its 2.74.
  Magnifiers (`dev` ba874dc, facing the lit towers; the match only counts the glass's own pixels from `glassdebug 1`):
  CZ-805 EOTech + magnifier 1.72 (straight, ncc 0.74), 1.88 (head turned 25, 0.66), 1.70 (rolled 20, 0.93, offset 0 px:
  the picture exactly on the line); AUG magnifier 1.72 (head rolled 15, 0.90, offset 0), for their 1.73. The glass is
  as sharp as the eye's image enlarged 1.73x (about one picture pixel per eye pixel). Pitfalls of the measure: a target
  of one straight edge (the curtain) or a repeating window grid gives false peaks; a glass lying mostly to one side of
  the line point (eye off the line) gives a one-sided patch; D-pad up toggles the magnifier, so a script must check
  `scope` `magnification=` (the lens report's `power=` is the last optic's) before measuring.
- (Superseded, see above.) **The scope render keeps the eye's orientation.** Matched against an eye shot of the same direction (`s3where`,
  correlation 0.5): its picture is centred on the view's axis whatever the gun's pitch (hold level: centre at
  (1108, 1079) with the sight line's point at (1108, 1215); hold pitched 6 degrees up: both at the centre within
  15 px), at the FOV it is given (scale within ~13 % of the prediction). `scope_math::compose_rows` matches
  `eye_math::compose_pose`; where the gun's turn is lost (the constant patch, `view_update`) is open. So the glass maps
  the world direction (line + slope / P along the gun's axes) into the picture by the picture's own axes, the eye's
  (`lens_math::glass_picture_uv`), and the render's FOV is widened to reach the line plus the field stop
  (`glass_picture_reach`). The old flat picture showed the view along the head, not the gun: likely why it "barely
  worked".
- **Lens draws show only where no first-person geometry is**: depth-stencil `func 7` (GREATER_EQUAL) with read mask
  `0xF0` against ref 2, so a pixel with the first-person bit `0x20` fails, and a draw's shape is not the glass. The
  candidates are every small (<= 64 index) stencil-ref-2, no-depth-write, ONE / INV_SRC_ALPHA draw of the eye render:
  the 6-index reticle quads and the scopes' glass (S1: the ACOG's 30-index, the SRS's 24-index). The glass is the ones
  the sight line passes through, per eye, by an occlusion query of a 3-pixel probe at the line's point
  (`lens_math::choose_glass`), kept while the eye leaves the line until the kept draws' total size halves or doubles.
- **The game's aim with a high-power scope is not the 3D optic**: the dark shape with a round hole seen with the SRS
  while the game aims is BF4's flat sniper overlay (the "gun hidden" of #137). With the glass on it no longer starts.
- **The SRS's hip model has a closed eyepiece**: `glassdebug` puts the sight line's point on the scope's solid rear,
  its three lens draws in front of it (43-52k pixels), none on the line. Such an optic gets a **virtual eyepiece**: the
  same angle mapping in a 2 cm disc on the line (where the flat picture's lens was), with an aim dot.
  #145 (headset 2026-11-24): it also came up for optics with their own glass whenever the eye was a little off the line
  (AUG magnifier, `virtual` counting at 1.6-2.7 cm off): a flat disc with a red dot 15 cm ahead, in front of the real
  optic. Now only for an optic that is no flip magnifier and has not had a lens draw on the line for 15 eye renders in a
  row since it was raised (`scope` `open_glass`), and only while the eye is within the field stop's reach of the line.
- The other eye gets no picture (a real scope shows nothing beside it); the flat picture never draws with the glass on.

Monitor (fake head 0.064, CZ-805 hold, right eye 0.3-0.4 cm off the line; `scope`, `eyeshot2`, `eyeshot`):

| Optic | power | shown as | notes |
| --- | --- | --- | --- |
| bare, PK-AS, EOTech, magnifier folded, IRNV | 1.00 | reticle lens as before | glass on vs off within shot-to-shot noise, at 0 and 1.7 cm off the line |
| magnifier flipped | 1.73 | its glass (3 draws on the line) | flip in 0.1-0.2 s, out 0.5-1.0 s |
| ACOG | 2.74 | its glass (2-3 draws) | the world along the line, magnified; the rim covers the edge; left eye: the plain optic |
| ACOG, eye 1.7 cm off | 2.74 | kept glass | field stop 0.064 (0.38 on the line, shut at 2 cm): darkens from the edge |
| SRS Rifle_Scope (hip model) | 5.45 | virtual eyepiece | its picture's line point at uv (0.39, 0.70), inside the disc |

fps: bare gun at the hip 159 with the glass on and off; with the ACOG ~75-81 on, 76 off (the scope render's cost; the
glass widens its scissor from 30 % to 45 % of the height).

## The reticle at each optic's own zoom (2026-11-20 night, monitor, Shanghai, #140)

`sight_lens` sizes the reticle art from the view of the zoom level the reticle belongs to (aiming simulation `+0x238`
levels, #138; `lens_math::reticle_level_fov`) instead of the 40 degree constant; `sight_lens_fov` of 10 or more
overrides. A scope's art (ACOG 17.2, SRS 8.7) at its own level; a flipped magnifier keeps the red dot's or holo's level
(40, not its own 27): inside the glass the art is magnified with the world (`glass_reticle_span` = span x power), so
the magnifier's ring grows with its power as through a real magnifier (owner's rule in #140; the game's own aim would
give 1.14x). Monitor (CZ-805 at the right eye; the red pixels' fitted extent inside the glass, 5 shots): flipped /
folded magnifier ring width 1.727, height 1.779 (expected 1.73); EOTech and PK-AS with data against a 40 override
1.02 / 1.00. In the glass, measured as drawn (pipe `glassdebug 2`: the glass black, its reticle art pure green, so no
red in the scene counts): ACOG override 10 / data 17.2 width 0.579 (expected 0.579; its height is clipped by the
glass), flipped magnifier override 20 / data 40 width 0.500, height 0.490 (expected 0.485). The AUG with only its
magnifier (no red dot or holo loaded in Shanghai; a hold searched to put the eye on its line, 0.00 cm) shows the
magnified world in its glass. It has no reticle quad: its only 6-index stencil-2 blended draws (`reticle dump`) are
the two additive (ONE / ONE) quads every gun draws, which `reticle_draw` still takes for one (its `reticle_span`
0.0292 = 0.038 at 42 degrees comes from them). That is the open lead of #93 (the red square on every sight):
`reticle_draw` on this branch still accepts any blend; restricting it to the lens blend is #93's own work. The red pixels near its optic are
the same with `sight_lens` on and off (92 / 107 with the magnifier in, 51 / 56 out): the scene's lamps, no reticle. Red-pixel counts are no size measure: the
folded ring is drawn in the HDR pass (tonemapped), the flipped one composed after it at full colour, so the same ring
has a different thresholded area (139 against 24 px for 1.73x); the extents agree.

**The game's aim picture never reaches the VR eye image.** With the glass and the forced aim off, the game aimed by
LT (`game_fov` 45 -> 17.2, `aiming=1`), the eye image above the gun changed by 0.71 (mean absolute, 0-255) against
0.61 between two hip shots: the eye renders keep the headset's view. A reticle cannot be compared against the game's
own aim picture in VR; its art spans `size` of the screen at the level's FOV by the game's own definition.

## Every optic's own reticle in its glass (2026-11-24, monitor, Shanghai, owner)

Owner: no mod dot in a scope; the game's own reticle (the ACOG's chevron, bars and range ladder, the 8x crosshair, the
PKS-07's chevrons). Found with pipe `reticle grab <folder> <count> <start> <dest blend> <nth>` (the eye render's nth
lens-state draw with those numbers: a plain grab caught fire particles, which share 6 indices, stencil 2 and
ONE / INV_SRC_ALPHA) and `glassdebug 1` + `scope` (every reticle quad's bound constant blocks, read at the draw).

- **The ACOG has two reticle quads**: lines (t3 512x256, alpha = the art, RGB **black**: the side bars with ticks and the
  4 / 6 ladder) and a chevron (t3 128x128, RGB **white**, the game tints it red: its own draw, `sight_lens 0`, gave
  (215, 36, 31)). The PSO-1 the same: lines 512x512 (rangefinder curve, 10 marks, chevrons) and the same chevron. The
  lens shader used only the art's alpha in one red, so the black bars were red and the art was assumed square and
  centred.
- **Their material (ps cb1, read at the draw with `read_arena_block`)**: float 8 the art's height (screen fraction at
  its zoom level), **float 12 the quad's aspect** (width / height: ACOG lines 2, chevron 0.65; the game's own draw of
  the chevron measured 0.62), **floats 16-17 the art's point on the sight line** (ACOG lines 0.5 0.11 = the bar line;
  PSO lines 0.6 0.162). A grab's late copy of a ring buffer block is unreliable (the SRS's read as garbage).
- **The SRS's scopes (8x rifle, PKS-07, ballistic) have no material**: another pixel shader, cb1 unused (it holds the
  previous draw's block), vs cb0 a plain world matrix. The art is a **quad of the scope's model**: vertices 28 bytes,
  position 4 halves at 0, uv 2 halves at 24, model +x left. Its origin is where the sight line crosses it: the ACOG's
  line quad puts the origin at uv (0.50, 0.11), exactly its material anchor. 8x: 6.6 x 6.4 cm centred; PKS-07: 6.6 x
  3.7 cm, origin at v 0.025 (the bar line, top chevron). Its scale is not in the data; in BF4's own scope pictures the
  art's width is about the scope's circle, 0.8 of the screen height at the zoom level (`lens_math::scope_art_span`).
- The ACOG also draws a material quad of size 1 anchored at its corner (1, 1) and a model quad with its origin at a
  corner: both are refused (the line must cross the art).

In the mod (`stereo/eye_pass`): each reticle quad of a magnifying optic is kept per eye render with its texture,
aspect, anchor and span (material, or the quad read back once per buffer place); the glass (and the SRS's virtual
eyepiece, whose red dot is now only a fallback) samples them by the slope off the line, magnified with the world, in
the art's colours (dark lines dark, white marks in the sight's red); scope quads are not drawn on the lens quads.
Monitor (fake head, right eye on the line, Shanghai's windows; `scope` `glass_arts`): AUG ACOG 2 arts (bars, 4 / 6,
chevron), SRS 8x 1 (mil-dot crosshair), PKS-07 1 (chevrons, 10 scale), ballistic 1 (fine crosshair), SV-98 PSO-1 2
(rangefinder, red chevron), each over the magnified city in its glass. The PSO-1 on the SRS's side mount was not
judged (the hold search put its glass at the wall).

## The red square on every sight (2026-11-20 night, monitor, Shanghai, #93)

Every gun draws two additive (ONE / ONE) 6-index quads with stencil ref 2 and no depth write, iron sights included
(#137 S1). `reticle_draw` took them for a reticle quad, so `sight_lens` drew their art by slope: `reticle grab` on a
bare CZ-805 saved the art (t3) as a 64x64 texture with alpha 255 everywhere, and its material size (ps cb1 float 8)
is 1, so the lens used its 0.038 default: a solid red square ~1.6 degrees wide on the sight line (owner's marks 8
Hawk, 9 M1014, 43 AUG). Fix: `reticle_draw` accepts only ONE / INV_SRC_ALPHA, every optic's own reticle quad's blend.
Monitor: lens reticle draws per second with iron sights 636 -> 0 (CZ-805, Hawk `U_870`, M1014), the EOTech's ring still
drawn (316 per second, the same red ring pixels). At the Shanghai night hold the square was not visible even before
(the only red near the sight is a city lamp, equal with `sight_lens` on and off): the headset check (AIM-21) is the
daylight one.

## Fast guns and the game's own reload (2026-11-20 night, monitor, Shanghai, #89)

The mod keeps the game's magazine at ours + spare rounds and blocks the trigger once our chamber is empty; the block
reaches the game a few frames later. With 2 spares a fast gun fired both and the game reloaded by itself
(`the game raised ... 2 -> full`). Reproduced only at a low frame rate (`user.cfg` `GameTime.MaxVariableFps`, removed
afterwards): at 155 and 39 fps the game's magazine stayed at 2; at 20 fps the P90 (2 -> 51), Scorpion (2 -> 31, twice)
and JS2 (2 -> 31, twice) did what the owner's headset run logged.

The spares now follow the frame time and the gun's rate (`spare_rounds_for` = the shots of three frames + 1, 2 to 8;
the rate averaged over a burst's frames and never below 15 a second, since the frames after the block count too):
2 at 90-155 fps, as before (the game's HUD counter reads 2 high, as always), 3 at 30-40 fps (and at 72 fps for a gun
measured above 24 rounds a second), 4 at 20 fps; at most 6 live (the frame time is capped at 0.1 s), where the P90, Scorpion and
JS2 then run dry with the game's magazine at 4 and no raise. A fixed 6 was tried first and dropped: the HUD read 6 high
(verifier, `pipe shot`: 6/153 with our gun empty). A raise is still taken as the game's rounds: an empty picked-up gun
gets its first load that way (above).

## The rack fist on the knob (2026-11-20 night, monitor, Shanghai, #87)

The rack fist's grasp centre is placed at the knob plus `rack_fist_offset` (settings `rack_over_out` / `rack_over_up`,
`rack_under_out` / `rack_under_down`); since 2026-11-15 5 cm out and 1 cm up (overhand), 3 cm out and 4 cm down
(underhand), to keep the hand out of the receiver. The owner's marks (2026-11-19) show it floating beside and above the
knob. New measure in pipe `fingers`: `rack_fist_grip_minus_knob` = the drawn fist's grasp centre after the arm's solve
minus the knob at the current pull (Wep_Root axes). Before: (0.050, 0.010, 0), 5.1 cm, at every pull (FAMAS). Defaults
now 5 mm each way: FAMAS 0.7 cm, SV-98 0.7 cm, M416 0.5 cm at pull 0, 0.04 and 0.08 (hand at the reload report's
`handle_zone` centre, a fresh off-hand grab). The knob here is the gun's handle point: for the FAMAS and SV-98 the game's
own animated hand on the knob (`handle_probe`, the FAMAS within 0.4 cm), so this is the fist against the real knob as
far as the drawn fist reaches it; for the M416 the AR default (#88), a placeholder. The measure is the configured offset
whenever the arm reaches (it shows the IK reaching, not the mesh contact). The FAMAS fist now sits on the receiver
instead of beside the gun; it may touch it (the 2026-11-15 reason, SCAR-H; the hand collision is off while the handle
is held), the panel sliders move it back out.

## Charging handles from the model (2026-11-20 night, monitor, Shanghai, #88)

11 guns whose empty reload never pulls the handle (the bolt release, or no hand on it: `handle_probe analyse` says
"bolt moved, no hand riding it" or "no pull") had no measured point. Their bolt bone at rest (`handle_probe record
--all-bones`, Wep_Slide in Wep_Root axes, +x left) fits the owner's side table: AUG (0.016, 0.025, 0.454) front left,
UMP-45 (0, 0.056, 0.576) front top ahead of the magwell, M240 / M249 (-0.027, ...) right, AEK-971 (-0.009, ...); the
M16A4, M416 and MK11 share the AR rig's bolt (0, 0.049, 0.373). Each side handle sits at a receiver's half width from
the centreline (x 0.030-0.035, belt-feds 0.045: 1.8-3.5 cm out from the bone) at the bone's height (+ up to 1 cm). The
AR T-handle sits at the rear end of the bolt carrier, 17.3 cm behind the bolt and 1.1 cm above it: (0, 0.06, 0.20),
the AR point; the owner's table calls its place right for these guns ("the hand placement is not": #87's fist). The
MK11's magazine sits 4.7 cm further forward and 4.2 cm lower than the M16A4's, but its bolt bone is the same. `handle_point_from_model` marks them; pipe `reload` says `handle_in_gun=model(...)`. Monitor: all
11 report `model`, and the off hand at the handle zone's centre gives `zone=handle`. Not checked against the drawn
mesh: the headset (GUN-45) and the grab-zone tuner (GUN-42) correct them.

## Magazines held by their body (2026-11-20 night, monitor, Shanghai, #90)

The drawn held magazine's place in the fist comes from the authored grip (`arm_pose` `magazine_grip_ar`, captured on the
SCAR-H, the game's hand 5.3 cm below the top; `magazine_grip_ak`, on the AK-12, 4.3 cm) whatever the gun, or a plain
fist's fixed 7 cm (the gun hand reloading, #38). Now (setting `magazine_by_gun`, on) each gun's magazine is moved by its
own game-hand depth (`magazine_grab_for`, `magazine_hold_drop`) minus the grip's gun's, along the magazine's own up, in
both paths (`contact::authored_grip_shift`, `held_fist_drop`, tested: the depth is the game's pinch, ~3 cm off the fist's
grasp centre, so only the difference applies). Unmeasured guns (MX4, PP-2000, CZ-805; the P90's hand is above its
top) keep the grip's own. Pipe `fingers`: `held_top_above_fist` (the drawn top after the palming turn, fist axes),
`hold_drop`, `held`. Monitor (`reload take`, the setting off -> on on the same build): FAMAS 0.086 -> 0.073, M416 0.082
-> 0.112, QBZ-95-1 0.086 -> 0.077; AK-12 0.076, Galil 0.079, MX4 0.066, CZ-805 0.082 unchanged. `reload grab` takes
only AK-pattern magazines (an AR one is latched until B): a held-magazine test needs `reload take`. Not done here
(#141): magazine lengths (the issue's bottom-within-3-cm check), cupped short magazines, the missing grab points, the
Galil's "cannot grab" (its zone and a held magazine worked on the monitor). Seen once: a NaN magazine zone right after a
gun switch (SCAR-H), not reproduced in 15 reads.

## Pump shotguns: the fore-end at rest, the first shell, the shell in the hand (2026-11-20 night, monitor, Shanghai, #94)

**The game's pump stroke after a shot.** The game's fire animation strokes the fore-end (Wep_Slide, a child of Wep_Root)
back 7.4 cm and forward again after every shot (870 at rest z 0.669, to 0.595; UTAS to 0.579), and first kicks it
~8 mm forward (0.677), so "the most forward pose seen" is no rest (tried first: the drawn fore-end settled 8 mm
ahead). Now (setting `pump_at_rest`, on, pump guns with `manual_cycle`) the rest is the pose the animation holds still
for 0.3 s (`contact::slide_rest`, tested) and the fore-end is drawn there; the hand's pump still moves it
(`set_handle_hold` pull on top). Pipe `arms`: `pump_rest= held= slide_animated_z= drawn_z= rest_z= hidden_frames=
hidden_max_mm=`. Monitor, a real shot (pad RT) with the off hand on the fore-end: animated 0.595..0.672, drawn
0.668..0.669 for the 870, SPAS-12, UTAS and Hawk; setting off: drawn follows the animation.

**The first shell (mark 20).** The state machine already chambers from the tube: one shell into an emptied 870 or UTAS
and pipe `reload rack`, or a hand stroke on the fore-end (fake hands), gives `chamber=1` (tube 1 -> 0, `chambered`);
the owner's own marks 18 -> 19 (SPAS-12, one shell in the tube) show the same on the headset. Mark 20's "via the
chambering mechanism" most likely means a shell dropped into the open ejection port (the game's own 870 empty reload
does that), which the mod does not have: an owner decision.

**The UTAS (mark 24).** The mod wants one pump per shot, as the real UTS-15 (a pump gun, its two tubes alternate but
every shot is pumped); unchanged, for the owner to confirm.

**The shell in the hand (mark 10).** A held shell was drawn as it sits in the gun relative to the fist frame (the gun's
barrel axis = the fist's +z, out through the curled fingers): it ran diagonally through the fingers (screenshot,
M1014). Now (setting `shell_across`, on) it is turned -90 degrees about the fist's x and lies across the knuckles
(+y), between thumb and index, its hull out at the index side. The tube's insert uses the hand's position only, not
the shell's rotation. One turn for every gun, on top of each gun's own seated shell rotation (the issue asked for a pose
per gun; nothing measured per gun yet). Monitor (M1014, off hand raised, screenshots): off, the shell crosses the
fingers diagonally; on, it is inside the closed fingers, the hull seen between thumb and index from the side.

**Tool pitfall: fake pump strokes.** With fakehand, the off hand must be on the gun's handle zone (the CZ hold is 17 cm
off the 870's fore-end: no stroke started); converge it against `reload` `handle_zone`/`palm` and let go of the grip
first so the pump starts on a fresh grip. Even then every second stroke in a row failed (the placement stalled at
1.4 cm, the pull at 1-2 cm), whichever the setting: off first then on, off chambered 3 of 3 and on failed 3 of 3; on
first then off, the other way round. A failed fake stroke says nothing about the pump; compare settings in separate runs.

## Belt-fed: the hand on the cover, an empty belt, the belt that dropped (2026-11-20 night, monitor, Shanghai, #95)

**The cover.** A held lid now holds the drawn off hand on its grab point (Wep_Scope1 as turned), the fist over it, as
the charging handle does (`set_handle_hold`, no pull; setting `lid_hand_lock`, on). The lid still follows the
controller's angle about the hinge (`reload_hands` reads the controller's palm, not the drawn hand). Monitor (M240,
fake hands, the controller 3 cm beside the grab point): `fingers` handle_hold 0.00 (before) -> 1.00, `fist_over`.

**An empty belt.** With the cover up on an empty box the links were still drawn (the `rounds` flag reached arm_pose
but only the revolver path used it): `edit_belt_feed` now scales Wep_Belt1-10 to 0.001, and `take_belt` refuses an
empty box (unit-tested). Pipe `arms`: `belt_feed drawn= rounds= lid= belt_scale=`. The box comes off with B (an AR-type
latch; `reload grab` leaves it on).

**The belt that dropped at once (marks 66-69: `belt_taken belt_dropped` pairs).** The likely cause (found by the
review in the owner's marks 67-68): the gun was carried in the off hand (`hand=1`, `off task=support`) and the gun hand
reloaded. In that state `grip_first` opens the reload's grip whenever the palm is within 12 cm of the pistol grip and
nearer it than the magazine, handle and pouch zones (`grip_before_reload`), which knew nothing of the lid, the tray or a
held belt: a belt carried back past the pistol grip dropped. Now a held belt or lid, or the hand at them
(`hand_result::belt_zone`), keeps the reload's grip (unit-tested). Not reproduced live: driving the off-hand carry with
fake hands dropped the gun instead (the fake off hand was not on the M240's handguard). Ruled out: the accessory touch
(off in the marks, `accessory_touch=0`; it now stands down at the lid and belt anyway); with the gun hand on the gun
(`hand=0`) the monitor holds the belt 15 cm to 1 m away. The grip is also opened by `accessory_busy` and `grip_first`,
not only by the controller's grip and invalid hands.

## Magazines pulled out by hand: the P90 and the AK 5C (2026-11-20 night, #98)

Owner (marks 31, 1): the P90's magazine should be taken out by hand, not thrown out with B; the AK 5C like an AK. Their
`gun_traits` release is now `none` (box or top feed, not rocked: the AR variant stays) and `profile_for` sets
`reload_profile::pull_out`: `press_button` never frees the magazine (the bolt catch after a new magazine still works),
`grab_magazine` takes it as an AK's. Setting `magazine_pull_out` (on; off: B as before, through `reload_options`).
Unit-tested in `gun_traits_test` (P90, AK 5C, M416, AK-12). No palming on them (`reload_hands` `can_palm`, `reload_test` `test_pull_out_no_palming`): it waited for a B that does nothing and a loaded well never takes the new one (review). A tactical reload there: the fresh magazine back to the pouch, the old one out by hand; an AK-style knock-out (`flick`) is the owner's call. The real P90's latches are squeezed by the hand that pulls
it; the AK 5C (an FNC pattern) has a button in reality: the owner's call to treat it as an AK.

## Charging handles from either side: the FAMAS and the AK-12 (2026-11-20 night, #97)

Owner (mark 52): the FAMAS (its handle under the carry handle) and the AK-12 can be racked from both sides. For them
(`profiles` `handle_both_sides`) `reload_hands` tests a second rack zone at the knob mirrored across the gun's mid-plane
(gun x flipped) and takes the nearer; the stroke keeps the side it was grabbed on (`rack_mirrored_`), and the drawn fist,
the rack side and the slide follow that knob. Pipe `reload`: `rack ... mirrored=`. Setting `handle_both_sides` (on).
Unit-tested (`reload_test` `test_rack_zones`: the mirrored grab racks a loaded AK only with the flag; `prefer_mirrored`:
only a zone that can rack is chosen, an underhand one only while the gun needs charging). Monitor (fake hands, the
mirrored point = the own zone's x reflected across the magwell's, read with the hand away first): FAMAS own x -0.006,
mirrored 0.146: `mirrored=1`, `round_ejected`; off: `zone=none`. AK-12 own 0.114, mirrored 0.014: `mirrored=1`, racks;
off, the same point still racks on its own zone (`mirrored=0`): its knob is 2 cm off centre and the zones overlap, so
there the setting mostly decides the fist's side. SCAR-H (one side): `zone=none`. The M416's T-handle is on the centre
line: its mirror is itself, no comparison. **Extended 2026-11-20 (owner: every gun that can):** the P90 (two cocking
handles), the G36C (its handle under the carry handle folds out to either side) and the QBB-95 (under its carry handle);
monitor: each `mirrored=1`, `round_ejected` at the mirrored zone, the P90 off `zone=none`. The QBZ-95-1's handle is on
the centre line already. Not added, with reasons: reversible handles fitted to one side at a time (SCAR-H, SG553,
CZ-805, MX4, CZ-3A1, SAR-21: the model shows it on one side), the AUG (left only), the Magpul PDR (an ambidextrous
handle not confirmed). The AK-12 2012 prototype's handle was reversible too (one side at a time, sources differ); it
stays both-sided by the owner's word (mark 52), its knob near the top. Sources: P90 "ambidextrous cocking knobs" (FN America,
fnamerica.com/products/rifles/fn-p90); G36 "the charging handle is centrally located under the carrying handle and
employs a swivelling lever", ambidextrous (gunsopedia.com Heckler & Koch G36); QBZ-95 family: the handle under the
integral carrying handle at the top of the receiver (modernfirearms.net Type 95; no source calls it ambidextrous: it
is reached from either side under the handle); AK-12 2012 prototype: a forward, non-reciprocating handle that could be
moved to either side (weaponsandhistory.com "AK-12 and its prototypes"). The one-side-at-a-time claims for SG553,
CZ-805, MX4, CZ-3A1 and SAR-21 rest on their published reversible-handle designs and on the BF4 models showing one
handle; only the SCAR-H was checked on the monitor (`zone=none`). Probe: `tools/handle_mirror_probe.py`.

## Bolt actions in four steps (2026-11-20, monitor, Shanghai, #96)

**The game's own cycle, measured** (`handle_probe record --event shot --all-bones`, Wep_Slide's local transform now
recorded too; re/dumps/bolt_cycle2): after a shot the game turns **Wep_Slide about its own -z** (through its origin,
Wep_Root (0, y)) by **56.4 degrees** (SRS, FY-JS, SV-98) or **73.7** (Scout), knob up, at ~0.6 s; slides it **10.3 cm**
back (~0.9 s, the case Wep_Physic1 thrown ~0.6 m), forward, and turns it down (~1.25 s). Pivots (Wep_Slide origin y):
SRS 0.006, FY-JS 0.035, Scout 0.034, SV-98 0.050 (`profiles` `bolt_geometry_for`). The knob points in `handle_point_for`
are the knob **lifted**: the game's right hand at full lift before the bolt comes back (SRS, FY-JS, Scout matched within
4-7 mm; the SV-98's old point was mid-stroke, 4.4 cm off, now (-0.049, 0.108, 0.408)); the rest knob is that point
turned back down.

**Built** (setting `bolt_steps`, on): `reload` holds the bolt's state (`bolt_lift`, `bolt_back`, `bolt_forward`,
`bolt_down`; `fire` does nothing while it is up; events `bolt_opened`, `bolt_closed`); `reload_hands` tracks the hand on
the knob: its turn about the pivot (`bolt_lift_of`: unlocks at 85 % of the gun's lift, locks again under 15 %), the pull
only once lifted (ejects at 85 % of the travel, feeds within 10 %); the bolt stays where it is let go. The drawn bolt is
Wep_Slide at its rest (the game's own cycle hidden through `set_pump_rest`; `slide_rest` counts a turn as movement: the game
turns the bolt in place for ~0.5 s, which a position-only stillness took for the rest, review) turned and pulled
(`body::set_bolt_pose`),
the hand on the knob as turned (the handle hold). Unit tests: `gun_traits_test` (the four steps, the trigger),
`reload_test` `test_turn_bolt_hands`. Live: `tools/bolt_probe.py` (all four rifles: a real shot with the game's bolt turning up to 56-74 degrees and
sliding 10.3 cm while the drawn one stays at 0 and at rest (`arms` `animated_turn_deg`, `drawn_turn_deg`); every step;
a second cycle on a live round: `round_ejected`; `fingers` `handle_hold=1.00 fist_over` on the knob throughout).

## Pistols and the revolver with both hands (2026-11-20, monitor, Shanghai, #99)

BF4's own first-person pose holds every pistol two-handed: the game's left hand sits at the gun hand. That gives a
data-driven test for "held at the grip": the two game hands' separation along the barrel (geometry hand[0] - hand[1],
Wep_Root z), **as the game holds it steady** (within 1 cm for half a second, kept per gun: draws, switches and reload
poses move the hands; `arm_pose` `along_max`, `body::support_along`). Measured (pipe `arms` `support along_now=`):
P226 0.012, M1911 0.012, Glock 18 0.012, REX 0.007; the shortest two-handed guns P90 0.141, MX4 0.163, FAMAS 0.180,
AUG 0.193; CZ-805 0.278, Scorpion 0.243, 870 0.369, M240 0.377. **Under 6 cm** (with the setting `pistol_two_hands`
on: `weapon::pistol_cup`) the gun gets:
- **The cup grip** (`two_hand_grip::update_pistol`): the off hand closing within 15 cm of the gun hand cups it (no
  handguard line: two hands a few cm apart give no barrel direction). The aim stays the gun hand's, blended half and
  half with the off hand's own aim as it was at the grab: one hand's shake moves the gun half as much; both hands
  turning turn it fully. A hold whose gun changes kind (a switch) lets go instead of mixing the two aims.
- **Drawn** exactly at the game's own left hand (no slide along a pistol: `arm_pose` `cupping`), the game's fingers.
- **The reload**: a pistol's magazine well is in its grip, under the cup; with the magazine seated and the hand empty
  that spot is the cup's (`hand_frame::cup_grip`): no snap or lock onto the seated magazine; a magazine brought there
  still goes in.
Monitor (`tools/pistol_probe.py`, the gun given into the slot in hand): P226, M1911, Glock 18, REX: the cupped grip
`held=1 pistol=1`, the drawn wrist = the game's hand ((0.031, -0.071, -0.031) in gun axes); the gun hand alone turning 4
degrees turns the barrel 2.0, both hands 4.0; P90, MX4, FAMAS, AUG, CZ-805, 870, M240: `pistol=0`, no cup hold; the P226
with the setting off: `zone=magazine busy=1`, no hold. The ordinary path, a real switch (`tools/pistol_switch_probe.py`, BF4 in
front, key 2) right after a level load: the P226 in slot 1 reads 0.008 within a second, the cup takes the hold, and the
**solved** off wrist (the hand bone after the IK, `arms` `solved_wrist_in_gun`) lands on the game's own hand,
(0.031, -0.071, -0.031) in gun axes. Tool artefact, not a pistol fault: right after a load the UMP-45 in hand reads
0.176-0.180 (its load pose) before 0.29, and a `givegun` into the slot in hand at that moment changed the weapon read but
the rig kept the rifle's pose (the 0.179 once seen on a P226); `givegun` into the other slot sometimes switches, sometimes
not: test weapon switches with the real key.
Unlock names: U_P226, U_Glock18, U_MP443, U_M1911, U_M93R, U_FN57 (`unlockfind`); there is no U_M9.

## Open

- Other magnified optics (4x ACOG, sniper scopes) carry SightType None: at the hip their lens picture
  runs once the game has aimed through that weapon and level (learned zoom >= 1.25x); before that only
  in the game's ADS. Their lens size and reticle are still the magnifier's (untested: no such optic in
  this checkpoint).
- Scopes on other guns (4x ACOG, sniper scopes): their lens size and distance (one `scope_math::lens`
  per optic, now the magnifier's for every gun), and the game's own scope overlay at high zoom.
- The scope's compute passes (tiled lighting, SSAO) still cover the whole image; a smaller render
  target for the scope pass would cut them too.
- Hardware-watch the writer of the server ammo to find the auto-reload decision, if the spare rounds
  ever show (HUD) or leak (a full-auto burst faster than one frame).
- Shotguns, bolt actions, belt-fed guns, pistols: variants and their bones (`Wep_Belt*`, `Wep_Slide`).
- Underslung launchers (`Wep_Grenade1/2`) use a second firing function.

## Where shots start (2026-11-05, monitor)

- Every shot starts at the weapon's **shot frame**: ClientSoldierWeapon `+0x49A8` -> ClientWeapon, `+0x40`: 4x4
  rows right, up, forward (`+0x60`), position (`+0x70`), world space. The game sets it every frame at the
  camera joint (0.000 m) along the aim (fake controller 30/10 deg -> 29.2/9.6, the sway). Found by scanning
  the weapon objects for a transform at the camera.
- Its only writer is a generic 32-byte setter `0x1401473B0` (copies rdx to rcx +0x40..+0x7F; 10 callers),
  called for the weapon from `0x141013119`. Read-watch while firing: `0x14092B0CB` reads it once per bullet
  (10 reads in 0.9 s of AK fire), others every frame.
- `weapon/shot_origin` hooks the setter; for the local player's current weapon (pointer cached 200 ms)
  under controller aim it moves the frame to the drawn gun's sight line (`weapon/two_handed`'s start, the
  sight eye point else the optic or Wep_Root) along the barrel, converted from OpenXR LOCAL with the body
  yaw and the position the game passes in (plus the physical-stance lift); never more than 0.8 m from
  the camera. Engine-free maths: `weapon/shot_frame`, `tests/shot_frame_test.cpp`.
- Check: gun 25 cm below and 5 cm left of the eye, wall ~2 m: a burst with `shots_from_gun 0` hit near
  the view centre (from the eyes towards the point 25 m along the barrel); with 1 the holes sat ~23 cm
  lower: the bullets leave the gun. Live frame: 37 cm from the camera, forward exactly the barrel's 20 deg.
- Still from the camera: the game's own aim (the aimer, so the body and dispersion) and the green dot's
  depth (drawn at 25 m: from the hip, a close hit sits off the dot by parallax; on the sight line it is on it).
- Since #37 the game's aim stays with the body (`aim_with_body`): the bullet direction comes from the
  shot frame alone (holes follow the gun 15 degrees left and right with the aimer fixed).

## Flashlight and laser at the drawn gun (2026-11-21, monitor, Shanghai, #92)

Owner (headset, 2026-11-19, marks 8, 12, 14): the lit circle sat well to the side of where the gun pointed, on the side
the head was turned. Two parts: the light's **entity** is placed right (below), but the **renderer re-bases** every
first-person light into the drawn view and turned it with the head (last bullets). First conclusion "nothing needs
changing" was wrong: every monitor test had the fake head straight at the game camera (`fakehead 0.064`, yaw 0), where
the re-basing is the identity. **Test head-vs-camera effects with `fakehead 0.064 <yaw>`.**
- **Where the light comes from**: the light is a `SpotLightEntity` (vtable `0x141DEFA70`), its world matrix at +0x50
  (rows right, up, forward, position; it shines along -forward). Only writer (write-watch): `0x140CCF9F0` <-
  `0x140FBA580` (accessory compose) <- `0x140FBB210` (the weapon's accessory records) <- `0x14100AC60`. The bone comes
  from `0x1407184F0`, which reads Animatable +0x58, and +0x58 is the **same buffer** as the model pose +0x50 that the
  mod's pose edit (`0x140716050` hook) writes. So the accessory is placed from the drawn Wep_Root.
- **Monitor** (`tools/light_probe.py`, MX4 + `U_MX4_Flashlight`): the light sits at (0, 0.084, 0.664) m in Wep_Root's
  frame, 0.00-0.01 cm and 0.00 deg from that with the drawn gun ahead, 30 cm right, turned 30 deg either way and pitched
  20 deg up. Over 20 moves of the drawn gun, polled every ~0.25 ms, the light took its new place at most 0.7 ms after
  the pose, and no frame was presented (pipe status `presents`) between the two: the same frame, no lag (two runs).
  Pitfall: an earlier version timed "first poll at the final value", which a light that never moved passes at once
  (a stale entity after a re-give) and a 50-90 ms pipe stall fails; the probe now checks that the light moved and
  counts presented frames.
- **Pictures**: with the gun turned 30 deg right the curtain beside the window is lit where the drawn gun points; ahead
  and left the light falls through the glass; with the light off the curtain stays dark. The green laser
  (`U_MX4_GreenLaser`) draws its beam from the drawn muzzle along the barrel to a dot on the curtain; its green pixels
  move with the gun and vanish when it is switched off: the probe's laser phase measured mean x 880 / 1238 / 1621 and
  831 / 1157 / 1566 px (of 2160) turned 30 deg left / ahead / right; the first run's counts were 106 / 47 / 120 laser
  pixels (seen nearly end-on, ahead, the thin beam covers 2-47 between runs: the probe now uses 15 deg right instead).
- **The renderer's re-basing** (read-watch on the light's +0x70/+0x80 found render-side readers under `0x140CDE7F0` <-
  `0x1408BE76B` <- `0x14083F49C`): `FUN_140CC9C50(lights, renderer, view, to, from)` draws every light whose byte
  **+0xDA** is set (the flashlight sets it while it shines, 0 when off) at **L x inverse(from) x to**: `to` is the drawn
  view (the caller's `[rbx+0x8F0]`, equal to the mod's world camera with the head in it), `from` the game's camera
  (`[rbx+0x1C80]`, no head). In the flat game they are the same view. Head and gun turned 45 deg right, without the
  fix: the light drawn 40.1 deg / 0.41 m off its entity (pipe `fplight`, re-based with the "from" actually passed), the
  lit disc at x 1794-1870 of 2160 on the far wall. Seen by eye only (screenshot, not measured): one tapped bullet (shots
  leave the drawn barrel) broke the window pane beside the door the gun pointed at.
- **Fix** (`stereo/first_person_lights`, setting `light_at_gun`, on): the hook passes `to` as `from`, so the light is
  drawn at its own world matrix. `tools/light_probe.py` step 4: with the setting the hook re-based 147-149 calls a
  second, with it off 0 calls and the game's re-basing put the light 40.11 deg / 0.41 m off its entity. (With the
  setting, the readout's "drawn" figure is L x inverse(to) x to, the identity by construction: it shows the swap, not
  where the light lands.) **Where it lands** is measured by the lit disc (light on minus off, switched by the flag)
  against the laser beam's far end in the same pose, taken from the beam's own pixels in the shot without the hook
  (the beam is drawn from the gun's mesh, not re-based; the dot, itself re-based, is excluded): **54 px with the
  setting, 833 px without** (2160 px wide image). Earlier runs measured from the topmost green pixel, which can be the
  dot: 12 and 102 px with, 712 and 788 without. The math is `stereo/light_rebase` (tests/light_rebase_test.cpp).
- **Measured only with the MX4** (flashlight, green laser), at the hip and head-turned. With the Saiga 20K + ACOG +
  flashlight and the game aiming (hip_accuracy 0 for the test), the light's *entity* matched the drawn barrel within
  0.0 deg ahead and turned 30 deg either way (scratch run before the fix, raw output on #92). The owner's Hawk and
  QBS-09 (marks 8, 12) were not measured; the cause is in the renderer, the same for every gun's light.
- **The laser**: its beam is drawn from the gun either way; its **dot is a first-person `SpotLightEntity`** too (census
  with the laser on). Head and gun 45 deg right: with `light_at_gun 1` beam and dot lie together (green x 1082..1173),
  with 0 the dot is thrown to x 1929 on the wall. Both are world objects, so both eyes see them from their own place.
- **Which lights the hook changes** (pipe `fplight census`, the renderer's set walked on the render thread with the
  game's own tree successor `0x140623390`): at rest with the flashlight on, one light (the flashlight, first-person); six
  censuses during a 1.5 s burst: the flashlight only, no muzzle-flash light; with the laser on, its dot only. Other
  first-person lights in other levels or with other gadgets were not surveyed.
- Pitfalls met: judging "light on" by total brightness failed twice (the curtain moves, the window dominates); the
  +0xDA flag (pipe `fplight <light>` `first_person_flag`) tells it. Bullet holes do not show on the frosted glass door.
  A readout that re-bases from `to` to `to` is the identity whatever the hook does: `fplight` now uses the "from" the
  game was actually called with.

## The muzzle flash: not at the drawn barrel (2026-11-16, monitor, #65)

Owner (headset): the flash comes from in front of the player, not from the barrel; it may show where the game
thinks the torso is. Earlier (#65, 2026-11-14) smoke and casings were seen at the drawn gun, the flash not caught.

- **Data** (`tools/fire_effect_probe.py`, typeinfo `FiringFunctionData` +0x150 `FireEffects1p`, +0x158 `3p`; each
  `FireEffectData` 0x50: Offset, Rotation, ZoomOffset, ZoomRotation, Effect, flags): SCAR-H three 1p effects at
  offsets (0, 0.019, 0.925) `UpdateTransform=1`, (-0.012, 0.022, 0.451) and (0, 0.019, 0.925) `StopLoopingEffects=1`;
  AK-12 the same at 0.890 / 0.440. The 3p list has the same offsets. Shot: `InitialPosition` (0, -0.064, 0),
  `SpawnVisualAtWeaponBone=1`, `ActiveForceSpawnToCamera=1`. So the flash is ~0.9 m straight ahead of some frame.
- **Where it shows** (fake head and hands, SCAR-H bursts, back-buffer shots during the burst): with the gun held 30-40
  cm right of and below the eyes and parallel to the view, the flash (the centre flame and the brake's two side jets)
  sat near the view's centre, about 1 m ahead, off the drawn barrel's line; turning the gun 50 deg right moved it only
  ~15 deg right; the shot frame meanwhile started at the drawn sight line (36 cm right, 20 cm down, 18 cm ahead of the
  camera) and points along the barrel, so a flash 0.925 m along it would have sat ~43 deg right. Neither the drawn
  barrel nor the shot frame places it; it follows the camera and the game's aim mostly.
- **Poking the shared offsets** (both 1p entries to 0, restored after): no visible change; the effect most likely takes
  its offset when the weapon is set up, not per shot.
- **Pinned down (second pass, same day):** projected with the game view's view-projection (RenderView +0x420), the
  flame lands on the flat gun's muzzle: rig bone **`Wep_Aim` (161)** plus the offset along its axes (gun straight:
  computed (1169, 1124), flame ~(1170, 1150); gun turned 50 deg right: drawn muzzle (1938, 1306), flame still at
  (1169, 1187), a jet ~90 px right of it, so its rotation may follow the drawn barrel). Raising Wep_Aim 0.3 m with
  pipe `bone 161 0.3 0 0` (local, model and FK copy all moved) left the flame where it was: the effect does not read
  the pose the mod edits. Read watches during 12-16 shot bursts on the FireEffects1p entries, the effect blueprint and
  Wep_Aim/Wep_Root in both poses found only per-frame animation readers, nothing firing-specific; full heap scans
  for a transform at the flat muzzle found casings, smoke and impacts only. The unedited animation pose lives at the
  rig's `+0x30` (re/symbols). The flash's transform is likely inside the emitter system (strings `EmitterSystem`,
  `EmitterManager`): not found.
- **Way forward:** move it at draw time, as The Great Destroyer does (src/effects.cpp `DrawQuadsMoved`, its quad
  compute shader; reuse allowed): the game's muzzle G = the unedited Wep_Aim x offset and the drawn one D = the edited
  pose's, both known in the pose hook; particle quads near G's barrel line are moved by D G^-1 (fully near the barrel,
  fading off along and across it), only while firing and shortly after. Needs a draw survey for BF4's particle
  batches (vertex stride, dynamic buffer) first.
- **Draw-level port, first try (branch `weapon/flash-at-gun`, setting `flash_at_gun`, off by default):** the pose hook
  records Wep_Root before and after the mod's edit (the move; Wep_Aim itself is not moved by the mod: game and drawn
  Wep_Aim 3 cm apart with the gun 35 cm off) and Wep_Aim (the game's muzzle point and barrel); `stereo/muzzle_move`
  (tested) and `stereo/muzzle_quads` (TGD's quad shader). Pipe `flash survey <ms>` during a SCAR-H burst, indexed
  draws from dynamic vertex buffers by kind: strides 16/24/44/64 are in another space (~870 m off), stride 48 (3 MB,
  BF3's particle layout) nearest 9.4 m, **stride 176 (1 MB, blended) nearest 0.21 m**. Moving stride 176 did nothing
  (pipe `flash check`: the quad nearest the game's muzzle 0.22 m before and after; `flash force` lifting all of them
  1 m did move them, so the shader writes): its indices are `0 1 5 5 4 0 2 6 7 7 3 2`, an 8-vertex box, not quads
  (probably the flash's light volume or a decal box). **BF4's flash particles are not among the indexed quad batches.**
  Next: survey `DrawIndexedInstanced`, `DrawInstanced` and `Draw` too (BF4 may instance its particles or draw them from
  a structured buffer), then point the move at that batch.
- **Instanced draws (same day, `note_instanced` from eye_pass's DrawIndexedInstanced):** BF4's instance streams are 4 bytes
  (an instance number: the per-instance data, positions included, is in shader buffers), so positions cannot be read
  from the vertex streams. The blended instanced kinds (instance stride 28 or 40, 12-2310 indices, 2-21 instances) are
  drawn every frame, not only while firing: none is the flash. Still open: `Draw`, `DrawInstanced` and the indirect
  draws (`DrawIndexedInstancedIndirect`, GPU particles), not hooked by the mod yet. The flash now follows the drawn torso
  at least (`aim_follows_torso`, main 4f3e8da): in front of the body, not on the gun.
- **Found (same day):** the flash particles are BF3's layout after all: indexed draws of 48-byte quads (4 vertices each,
  position first) from a 3 MB dynamic buffer, blended. The first try missed them because it read only each batch's first
  16 quads: **BF4's indices are absolute vertex numbers** (`2948 2951 2950 2948 2949 2951`, then `2568 ...`), so one
  batch's quads lie all over the buffer. The plain, non-indexed and indirect draws (now hooked for the survey) hold none:
  no indirect draws and no buffer-less draws at all while firing. **The move now copies the whole particle buffer**, moves
  every quad near the game's barrel line (TGD's shader) and draws with the game's own start, base and offset.
  `flash check` (whole buffer, gun 45 cm right and turned 40 deg, muzzles 0.76 m apart): before, a quad 0.05 m from the
  game's muzzle; after, the nearest quad 0.05 m from the drawn muzzle and none closer than 0.43 m to the game's. On by
  default (`flash_at_gun`). Pictures at ~8 fps with the recoil climbing are not conclusive; the headset judges (GUN-30).
  Cost: a 3 MB GPU copy and a 16k-thread dispatch per particle draw for 3 s after a shot. Like TGD's: dirt a shot throws
  up within ~3 m in front of the barrel moves with the gun too.
- **At 5 fps with recoil moving the view** the pictures cannot say more. Next: find the code that places the 1p fire
  effects (readers of `FiringFunctionData` +0x150 and of the effect's transform), and what frame it uses (the camera,
  the first-person rig's weapon bone before the mod's pose edit, or the aimer); then move that frame to the drawn
  muzzle, as `weapon/shot_origin` does for the bullets.
- **The cost (2026-11-22, #144, Release, monitor):** the per-batch copy halved the frame rate while firing. Headset marks:
  89 -> 22-25 fps in Shanghai's rain, each eye 5 -> 20 ms. On the monitor (`tools/fire_cost_probe.py`, G36C, fake head):
  each eye 3.0 ms idle, 7.1-7.3 firing (160 -> 83 fps); with `flash_at_gun 0` 2.9 firing; the game's aim (`sight_ads`)
  costs nothing. About 50 particle batches an eye per frame each copied the 3 MB buffer and ran the move. Now one copy
  and move per buffer and eye pass, later batches draw from it. Measured numbers with the raw probe output: #144's
  comment of 2026-11-22.
  - The game's writes to that buffer **never pass the hooked Map** (a write counter keyed to the buffer stayed 0 through
    bursts), so a copy cannot be invalidated by writes; it is trusted only within the eye pass that made it.
  - Proof that the reuse draws current particles: pipe `flash verify 200` copies the source buffer at a pass's first
    copy and at its last reused batch and compares the bytes: 200 passes while firing, 0 bytes different. The game fills
    the buffer before a pass draws from it.
  - `flash check 30` with the gun 1.49 m off the game's muzzle: the nearest quad 0.14 m from the game's muzzle before,
    0.14 m from the drawn muzzle after (0.31 m from the game's).
  - Debug builds cannot measure this: headless Debug shows 35-75 ms an eye idle (the CPU feeds the GPU too slowly), the
    firing cost drowns in it. Use `dev-run -Preset bf4-release`.

## Empty hands: the gun in the off hand (#38, 2026-11-09, monitor)

- `weapon/free_hands` (with `free_hands = 1`) has a third holder besides the gun hand and the floor: the
  off hand. Letting go with the gun hand while the off hand holds the handguard (the two-handed hold,
  `weapon/two_handed::off_hand_holds_gun`) hands the gun over; the gun hand gripping within 12 cm of the
  pistol grip takes it back; the off hand letting go drops it. Unit-tested (tests/free_hands_test.cpp).
- `body/arm_pose`: the carrying hand is solved first; the gun keeps its animated placement relative to it
  (for the left hand: where the animation holds the handguard) and turns with that controller as it was at
  the hand-over (no jump). The trigger is blocked, the two-handed lock is off. The pistol grip (the
  animation's right-hand point on the gun) is published (`weapon_points::grip`, pipe `holster` grip=).
- `weapon/physical_reload` passes the free gun hand as the reloading hand with `handle_only`: only the
  charging handle (no magazine or pouch grabs); it is drawn with the palm on the handle (the pinch and hook
  shapes are the left hand's).
- Monitor (fake hands, pad grips): two-handed -> right let go: in the left hand, no jump; left moved 15 cm
  and turned 25 deg: the gun follows (the grip point swings back to the right as expected); right hand at
  the handle zone, grip, 6 cm back: racking, pull 0.057; right grip at the published grip point: taken back.
  Test pitfall: `pad` holds for at most 10 s; the grips must be re-sent, or the off hand "lets go".

### Sling, grenade in either hand, finger shapes, the left-hand pistol grip (#38, 2026-11-09, monitor)

- **Sling** (`sling`, default on, with free hands): a gun let go by both hands hangs at `body_rig::sling_point`
  (belly height, gun side, 12 cm in front, in the holsters' lazy body frame), barrel 75 degrees down, and
  follows the body; the gun hand (or the off hand) grabs it back within 15 cm (`sling_reach`: the grenade
  pouch is 23 cm above it). Off: the floor as before. Monitor: let go -> slung; a room turn moved it with
  the body; gripped there -> in hand.
- **Racking hand's fingers**: the hook and underhand points are measured on whichever hand racks
  (`racking_hand()`); the right hand hooks the handle in its own index (the pinch is the left hand's
  authored pose). Monitor: the right hand's task is `handle` while racking.
- **Grenade in either hand** (`grenade_hands`, `either_hand` = the gun dropped or slung): whichever hand grips
  at the pouch takes it, the other pulls the pin, the holder throws; drawn at that palm (theater), the gun
  hand's fingers make a fist. Unit-tested incl. a throw by the gun hand; monitor: taken by the right hand
  (hand=gun, fist), let go unarmed -> put back (no throw in the checkpoint room).
- **Left-hand pistol grip**: the off hand picks the dropped/slung gun up -> `in_off_grip`: the gun upright
  along the left aim ray, placed so the right hand's spot on the grip, mirrored across the gun, is the left
  hand; the hand takes the mirrored gun-hand grip (`fingers::mirrored_hand`), its fingers `gun_grip`; the
  left trigger fires (the latched controller value, not the game's LT); letting go puts it back on the
  sling/floor. Monitor: picked up at the sling, aimed 20 degrees right, the left trigger fired 4 rounds,
  let go -> slung.

### Left-handed two-handed hold, use by reaching under #37, crate menu clicks (2026-11-09, monitor)

- **Two-handed with the left on the grip** (#38): `weapon/two_handed` swaps the roles while the gun is in the
  off hand by its grip (the left aims, the gun hand's grip and trigger are the support hand's, the support
  offset mirrored); `arm_pose` applies the barrel line to the hand on the grip and draws the gun hand on the
  handguard at the animation's left-hand spot mirrored across the gun (`fingers::mirrored_hand`). Monitor:
  held, steering the right hand 12 cm swung the barrel from -9 to -29 degrees, released.
- **Melee gesture** off while the gun is in the off hand or dropped: a fast reach of the free gun hand (the
  fake hand jumping to the handguard) counted as a strike, the game drew the knife for it, and the weapon
  change reset free hands.
- **Use by reaching** (`use_reach`) with `aim_with_body` (#37): the game picks the use target with its aim,
  which now stays with the body. While the off hand reaches to use, the aim goes from the head towards that
  hand (`weapon::use_reach_direction`, camera_hook): what the hand reaches for is used. Monitor: the gadget
  stash opened by reaching right-low while facing ahead.
- **Crate menu clicks (#34)**: with BF4 not the front window (the usual case in VR) the pointer posted
  WM_MOUSEMOVE (hover worked) and WM_LBUTTONDOWN/UP, which the game ignores: it reads mouse buttons as Raw
  Input. The click now also posts the synthetic WM_INPUT (marker handle, `GetRawInputData` hook answers
  RIM_TYPEMOUSE with RI_MOUSE_LEFT_BUTTON_DOWN/UP), like the keys. Monitor (pipe `pointer`, the same
  function as the headset pointer): C4 -> Gadget One, the Gadget Two tab, M320 -> Gadget Two, Done closed it.

## The dot on what the gun points at (2026-11-09, monitor: fakehead + fakehand in the prologue corridor)

- **Depth source**: while the HUD binds the back buffer (stereo/hud_capture's OMSetRenderTargets hook) the
  depth target is the resolved scene depth: `D24_UNORM_S8_UINT` view of an `R24G8_TYPELESS` 2160² texture,
  1 sample, bind `0x48` (depth-stencil and shader resource), so it can be read as `R24_UNORM_X8_TYPELESS`.
  In pair rendering it is the second eye's (the first eye's image was copied away before eye 2 drew):
  the readings were identical with the eyes 6.4 cm and ~23 cm apart.
- **Projection** (RenderView `+0x320`, `eye_pass::world_projection`): row-major x/y scale 0.9324/1.2272,
  `[2][2]` -1, `[3][2]` -0.06: reversed infinite depth with the near plane at 6 cm, depth = 0.06 / d, so
  d = -0.06 / (depth - 1).
- **Method** (`stereo/aim_depth`, math in `aim_depth_math`, tested): 32 points along the shot line
  (`input::shot_line`, 0.75 to 80 m, spaced geometrically) projected into that eye; a 32-thread compute
  shader reads the depth at each, after unbinding the targets and keeping the game's compute state; the
  result goes through a 3-deep staging ring read with `DO_NOT_WAIT`, so it is 2-3 frames old. The first
  point at or behind the surface (interpolated with the one before) is the hit; surfaces nearer than
  0.8 m (the drawn gun and arms) and points far behind a nearer surface (a pillar between eye and line)
  give no information. `weapon::two_handed` puts the dot there and converges the aim on it
  (`reticle_depth`, falls back to `aim_convergence` when nothing is hit or the reading is over 300 ms old).
- **Monitor**: aimed across the flat red wall at yaw -15/-25/-35/-45 degrees the hits (2.16, 1.92, 1.78,
  1.70 m) lie on one straight line within 0.7 cm, steady from frame to frame; 20 degrees down hits the
  floor at 1.5 m; down the corridor 9 m. Cost: no measurable frame time (131.3 fps on, 131.9 off).
- **Limits**: a line that leaves the view (aiming more than ~50 degrees from where the head looks) has
  no depth to read and the dot goes back to `aim_convergence`; so does a wall nearer than 0.8 m.

## The free right hand reloads while the left holds the gun (#38, 2026-11-09, monitor)

- **Roles**: while the off hand carries the gun (by the handguard or by the grip) the reload reads the
  right hand as the reloading hand (`physical_reload`: its palm, aim rotation, RB as its grip, haptics on
  it; B stays the release). `free_hand_reload` (default on) lets it change magazines; off, it only racks
  (`handle_only`, as before). AR palming stays the left hand's (the magazine turns to that hand's outside).
- **Drawing** (`arm_pose`): the held magazine goes in the reloading hand's fist (`attach_held_magazine` /
  `fist_magazine` on `racking_hand()`); the grasp frame comes out mirrored on the right hand, and a rifle
  magazine is symmetric across the gun, so the same placement holds. No palm cup and no authored magazine
  grip on the right (both are the left hand's). Monitor: the AK magazine upright in the right fist, its top
  11 cm above the palm.
- **Right-hand pinch**: the left hand's authored pinch applied to the right hand with each local rotation
  mirrored, `(-x, -y, z, w)` (the hand bones mirror in z). Monitor: the knob point in hand axes came out
  mirrored (left (0.126, 0.023, -0.036), right (0.117, 0.040, 0.037)), but the right thumb ends ~2 cm closer
  to the index (gap -11 mm vs +8 mm): its rest pose is not an exact mirror. Follows `rack_grip`.
- **Grip conflict**: with the gun carried by the handguard, a right grip near the gun can mean "take the gun
  back" (free hands) or "take the magazine / handle" (reload). `grip_before_reload` (tested): the pistol grip
  wins only within `regrip_reach` and nearer than every reload zone; the reload claims the hand while it
  holds a magazine or racks (`reload_claims_free_hand`, free hands' `busy`).
- **Monitor** (AK-12, prologue): by the grip: pouch -> magazine taken (30), seated, racked (round ejected),
  the left kept the gun; by the handguard: magazine out and dropped with the gun still in the left hand,
  then a grip at the pistol grip took it back.

### Use by reaching: why the stash would not open in the headset (2026-11-09, monitor, #34)

Headset: the gadget stash did not open with the left hand. The use pose (`weapon/use_reach`) was too narrow
for a natural reach; pipe `holster` now prints the off palm's `palm_forward`, `side`, `up` from the head.

| Rule (before) | Effect | Now |
| --- | --- | --- |
| Measured at the drawn wrist | ~8 cm behind the controller: a 33 cm reach read 25 | At the palm (controller grip point), like every grab zone |
| At least 40 cm ahead of the eyes | Needed a stretched arm | 28 cm (every body zone sits within 15 cm ahead) |
| Down to 70 cm below the eyes; ground pickup from 95 cm | A crate at hip height fell between the two | Down to 95 cm, meeting the pickup |
| Not within 30 cm of the gun hand | Reaching ahead-right for the crates with the gun held low was refused | Not within 18 cm of the gun itself (grip through handguard, 20 cm past it; the two-handed grab takes 12.5 cm); a dropped or slung gun refuses nothing |

Monitor (head level, gun held): a bent-arm reach 33 cm ahead, 30 cm right of centre, and one 40 cm ahead on
the off side count; the chest pouch (12 cm ahead) does not. Head pitched 30 degrees down, hand 40 cm ahead
toward the crates: the stash opened. Its menu closes with the pointer when it hovers before the click
(Done at 0.648, 0.736).

### Crate menu in the headset: what the monitor rules out (2026-11-13, monitor, #34)

Headset 2026-11-11 (CTRL-14, marks 16-19 in `E:\EA\Battlefield 4\bfvr_marks`): `menu_over_level=1` in all four, so the
stash menu **was** detected (it is letterboxed like the pause menu) and the flat screen with the pointer was up. The
game's red circle (its gamepad cursor) sat at the same lower-middle spot; the tabs alternated.

Monitor, Baku checkpoint, the owner's deployed Release build, stash opened with pipe `key 45` after walking up to it
(it is the black/green crate stack ~30 degrees right of the spawn direction, a blue stash icon above it). Every click
through `hooks::point_game_cursor` (pipe `pointer`, the function the headset laser calls) worked:

| Condition | Result |
| --- | --- |
| BF4 behind another window, virtual pad held connected and idle (`pad 0 0 0 0 8000`) | C4 -> Gadget One |
| BF4 in front (SetForegroundWindow), real cursor + SendInput path | Gadget Two tab, then M320 -> Gadget Two |
| BF4 behind, pad held connected with the mark's stick drift (`pad -0.1 -0.1 ...`) | Gadget One tab, M320 hovered |
| Pause menu, both paths, pad connected | hover follows (RESUME, RESTART MISSION, EXIT TO MENU) |

So neither the window focus, nor the gamepad mode, nor stick drift stops the pointer reaching the menu. What is left is
the headset-only stage before it: the laser tested against the flat screen (`theater::point_at_screen`), which needs an
XR session. If `point_game_cursor` had been called, `game_pointer_active` would have kept the triggers from the game,
and the tabs would not have flipped: the laser most likely never hit the screen (or the pointing hand was not tracked).

`pipe status` now has a line for the next headset run (branch `fix/crate-pointer`):
`menu_pointer frames=.. no_hand=.. misses=.. hits=.. hand=.. last_uv=u,v cursor front=.. behind=.. clicks=.. active=0|1`.
Marks save the status, so a mark in the stash menu shows which stage fails.

### Closing the stash (2026-11-13, monitor, #34)

Same checkpoint, stash open, both slots chosen by pointer clicks (C4 -> Gadget Two, M320 -> Gadget One):

| Input | Result |
| --- | --- |
| pipe `key 1B` (Escape through the Raw Input keyboard) | stash stays open |
| pad B (`pad 0 0 0 0 150 2000`) | stays open |
| a real Escape key (`tools\game.ps1 keys -Keys Esc`, BF4 in front) | stays open |
| pointer click on Done (0.648, 0.736) | closes; the soldier carries the M320, objective "Make an Exit" |
| pause menu (pad Start), then pipe `key 1B` | resumes the game |

So the stash has no back action: only Done closes it. The off-hand grip gesture (`input/menu_back`) sends Escape and,
if a menu is still up 500 ms later, clicks Done; the laser is kept off the cursor for 200 ms meanwhile. One observation:
the first pointer click after the stash opened (on C4) switched the slot tab to Gadget Two and filled nothing; the next
clicks behaved. Not explained yet.

### What the stash menu takes, and the stick cursor (2026-11-16, monitor, #34)

Baku checkpoint, the stash opened by the use reach (body snapped to face it, off hand ~45 cm ahead and low, off-hand
grip; E alone, sent with BF4 in front, opened nothing while the game's aim stayed level). Inputs tried in the open menu:

| Input | BF4 behind another window | BF4 in front |
| --- | --- | --- |
| pad left stick (0.6, 600 ms), D-pad down/right, RB | nothing | nothing |
| arrow keys (pipe `key 27` / `28`, Raw Input) | nothing (the game read them) | real Right key: nothing |
| pipe `pointer` clicks (the laser's path) | C4 -> Gadget One, M320 -> Gadget Two, Done closed it | (worked 2026-11-13) |

So this menu has no pad or keyboard navigation to drive; only the cursor clicks work, and they need no focus. The
headset failures (CTRL-14) are before that call: the laser test against the flat screen. `menu_input = stick` gives
the clicks a position without the laser: either thumbstick moves a dot over the flat screen (`input/stick_cursor`,
0.6 screen widths per second at full tilt, squared response, dead zone 0.15), either trigger clicks through
`hooks::point_game_cursor`; while it is active the sticks are kept from the game's pad.

### The hand locked on the magazine (owner 2026-11-16: "floaty", fingers not always on it)

- **Seated magazine:** the snap onto the seated magazine (#40) was a pure distance blend, so the drawn hand drifted with
  the controller even while gripping. Now a grip on the seated magazine that does not pull it out (an AR's) sets the
  grip lock's hold (`lock_hold_`): the drawn hand holds it at the magwell with the game's grip until the grip opens or the
  controller is `lock_leave` (16 cm) off. Monitor (SCAR-H): `lock=1.00/1.00`, the drawn left wrist unchanged to the mm
  with the controller 8 cm one way and 7 cm the other; let go released it. Unit test `seated hold`.
- **Palming (AR):** once palming is ready (a new magazine beside the seated one) and `grip_lock` is on, the off hand's
  pose is stored in the gun frame and the whole reload logic sees that frozen hand; the drawn hand is locked on the new
  magazine (`hand_lock`). The real controller `palm_lock_leave` (12 cm) away lets go; B still catches. Unit test
  `palm lock`; pipe `reload` shows `palm_lock=`. Not shown live: headless the fake hand reached palming-ready in one of
  two runs.

## The weapon crate and unlocks (2026-11-15, monitor, Shanghai-tower checkpoint "Reach the VIPs")

- **Weapon census**: every `SoldierWeaponUnlockAsset` (vtable `0x141E76F40`) is in memory during a level: 259 assets,
  167 without underslung variants (`_M320_*`, `_M26_*`), i.e. every BF4 gun and gadget including the MP-only ones.
  `tools/unlock_census.py` reads them; it needs a full heap walk (pipe `scan` returns at most 64 hits per region).
- **The crate menu** ("[E] OPEN WEAPON CRATE") is a `UIWeaponSelectorGridWidget` (vtable `0x141BF9970`, one instance).
  Its data at widget `+0x28`: `CategoryDisplayOrder` (+0x78) = SIDEARM, SHOTGUN, PDW, CARBINE, ASSAULTRIFLE, LMG, DMR,
  SNIPER; `SlotPrimary`/`SlotSecondary` 0/1; **`UnlockEverything` (+0xA0) = 0**.
- **The crate's list**: widget `+0x148` -> 51 entries of 0x38 bytes `{unlock asset, slot (0 primary / 1 secondary),
  attachment list, shared ptr, -1, 0, 1}`, once for each slot (102). No per-entry lock flag. The 51 in list order:
  MP412Rex | CBJ-MS Scorpion JS2 MX4 P90 MagpulPDR PP2000 UMP45 | 870 HAWK M1014 QBS09_SP SAIGA_20K SPAS12 USAS-12_SP UTAS |
  A91 GalilACE52 AK5C G36C M4A1 SG553LB | AEK971 AK12 SteyrAug CZ805 FAMAS M16A4 M416 QBZ951 SAR21 SCAR-H |
  M240 M249 MG4 Pecheneg QBB95 Type88 Ultimax | MK11 M39EBR QBU88 RFB_SP SCAR-HSV SVD12 | SRS FY-JS M82A3_SP Scout SV98.
  On screen the rows reorder: Shotgun shows 870, HAWK, M1014, SPAS-12, USAS-12, UTS, ... (QBS-09 and Saiga later);
  PDW shows MX4 ... UMP-45 then CBJ-MS. Whether the moved ones are the locked ones is not verified.
- **`SyncedBFSettings`** (constructor `0x141A39F90`, vtable `0x141C58A20`): three instances, `AllUnlocksUnlocked`
  (+0x54) 0 in each. Poked to 1 (all three) and `UnlockEverything` to 1 with the menu open: the open menu did not
  change. **Owner, after closing and reopening the crate: every gun selectable** (2026-11-15). Which of the two
  flags is needed is not known. Design and work order for all 51 guns: `docs/tasks/all-weapons.md`.
- **Which flag** (static, 2026-11-15): every reader of `SyncedBFSettings` goes through the cache `0x1423717C0`, and
  the unlock check `0x140157D10` tests `AllUnlocksUnlocked` before the player's unlock sets, so that flag on the
  cached instance is the lever. **Confirmed live** (fresh start, 2026-11-15): with only that flag held at 1 by
  `weapon/unlock_all` (the crate's `UnlockEverything` untouched, 0) the owner found every crate gun selectable. The
  level-load settings sync (`0x1402BA570`) writes the flag from the server's copy, so it must be set after it:
  `weapon/unlock_all` (setting `unlock_all_weapons`, pipe `unlocks`) holds it at 1 while a campaign level runs.
- **Per-gun data**: unlock asset +0x78 `StoredWeaponData` {WeaponClass, MagCount, MagCapacity} for every gun;
  +0x58 NonStreamedBlueprint is null until the gun is spawned, so its firing data (FireLogic: ReloadType +0x9C,
  FireLogicType +0xA0, BoltAction +0x1C) is read from the spawned weapon (+0x30 SoldierWeaponData -> +0x90
  WeaponFiringData -> +0x10 FiringFunctionData -> +0x168): `tools/weapon_catalog_probe.py [--held]`.
- **Clicks**: in this menu background pointer clicks (BF4 not in front) only hover; Done, the row arrows and items
  did not react, and a click on an item flipped the Primary/Secondary tab instead (as in the gadget stash, #34).
  Pad D-pad does not move the selection. `pipe watch <UnlockEverything> rw` saw no read while the menu was idle.

## Own crate: a gun into a slot without the game's menu (2026-11-16 night, monitor, Baku tunnel, #80)

The owner wants our own crate instead of the game's menu (which takes clicks only with BF4 in front). The level scripts
hand out kits with `ServerCustomizeSoldierEntity` (vtable `0x141E695A0`): its event `0x0C487271` passes its
`CustomizeSoldierData` to the soldier's `customize` (ServerSoldierEntity slot 100, `0x140FC0F30`), args
`{soldier, player (soldier+0x240), data, 0}`. With a player the call goes to every soldier component (slot 17) and
the weapons component (`0x140F7FDC0`) puts each `UnlockWeaponAndSlot` of `data+0x38` into its slot.

- **Works:** `weapon/own_crate`, pipe `givegun <debug id> <slot>` (research). The call runs on the camera hook's thread
  (the view-params copy, the one pipe `entityevent` uses). **Not established** whether that is the thread that updates the
  server soldier: a write watch on the soldier's feet (+0x720) while walking caught `rip 0x140FCE9AC`, call chain
  `0x1409FCF27 0x1409764E3 0x1407EC922 0x140988E3F 0x1409D6ADC 0x1409D7E23`, without a thread id. Eight gives so far ran
  without a fault; a race stays possible.
  `givegun U_M416 0` with the SCAR-H in slot 0: `ok`, 3.5 s later `reload: U_M416 slot 0 AR, capacity 30, gun 31,
  reserve 124`, slot listing `0 U_M416, 1 U_AK12, ...`, the M416 in hand on screen (carry handle, no attachments).
  A gun the level had never spawned: its bundle loads by itself (the 3.5 s).
- **Dead end:** copying the first `CustomizeSoldierData` found (the class prototype, header `0x01000001`) let a
  release free our copy during the call (`C0000005` at `0x140F7FE6F`, our object filled with `cc`/`fe`). Copy a level
  asset (top byte `0xB1`) and give the copy a large count (`0xB1001000`); the call is under `__try`.
- **The picker (#80):** settings `crate_primary` / `crate_secondary` (Weapon > Weapons). The panel row is a stepper,
  so a choice is given only after it has rested 1.2 s and no give runs (latest wins; `crate::change_watch`).
  MP412 Rex into slot 1 and 870 into slot 0 worked too. Each pick keeps one 4 KB page (the engine may keep pointers).
  A pick due while there is no soldier (cutscene, respawn) is offered again after another settle.
- **Known limit:** some given guns have no reload SoundEntity in the level (AK 5C, 2026-11-16; the M416 had one). The
  lookup stops after 3 searches (`game_reload_sounds`, it repeated a full heap search every 7.5 s before) and the
  synthesised reload cues play.
- **Not done yet:** attachments (`CustomizationUnlockAssets`, e.g. the crate list's attachment arrays at widget
  `+0x148`).

## Fist rack, two handle zones (2026-11-15, monitor: fakehead + fakehand, AK-12 from the crate)

- `rack_grip = fist`: the grab's zone decides the hold. AK-12 (handle on the right, (-0.02, 0.06, 0.53)): the left
  palm at the overhand zone's centre took `fist_over` (no game pinch, `authored=none`); 6.0 cm back and let go
  chambered (magazine 30 -> 29). Palm up 12 cm below the knob took `fist_under` (stroke palm-up 0.94); the same pull
  chambered (29 -> 28). Both holds put the fist on the same knob point, at the front of the receiver on the right,
  the left arm reaching over the top for overhand.
- SCAR-H's point (0.035, 0.04, 0.57) as `reload handle` on the AK: the overhand zone moved to the gun's left (centre
  x 0.064 against 0.179); overhand and underhand both chambered. The SCAR's own mesh was not in hand (see below).
- Crate: `pipe key 69` (E) did not open "[E] OPEN WEAPON CRATE" here; `game.ps1 keys -Keys E` (focus) did. In the
  menu keyboard Down scrolls the rows (three presses show Carbine and Assault Rifle); `game.ps1 click` works with
  the client at 1920x1080 and the menu in the 2160x2160 back buffer's centred 16:9 band (client x = bb x * 0.889,
  y = (bb y - 472) * 0.889). Done: client (1245, 992).
- With BF4 in front the pipe's `pad` stick no longer turned the soldier (it did while BF4 was behind), and
  `fakeyaw` turns only the camera, so the crate could not be faced again for the SCAR-H. A `fakehead` yaw turns
  the body with the head.
- **2026-11-15 evening (monitor, SCAR-H in Baku, empty gun)**: overhand fist with `rack_over_out` 0 sat on the
  receiver; with 0.05 / up 0.01 it holds the knob from outside with a gap to the gun. The SCAR-H's handguard spot
  lies inside the underhand rack zone (its handle sits above the front of the handguard), so the zone claimed the
  off hand and the two-handed grab never started (`busy=1`); the underhand zone is now only there while the gun
  needs charging (`needs_rack`: nothing chambered or the bolt open). Handguard lock (`support_lock`): grabbed at
  4.8 cm ahead of the magwell, the controller 7 cm forward left the hand at 4.8 cm (unlocked: 11.4 cm), 7 cm back
  moved it 3 cm with the game's own support spot as the barrel tilted; no regrab (`grabs` unchanged).

## Every optic name in Shanghai, and the second-eye stray again (2026-11-25, monitor, Release, #165, #162, #164)

**Optic names the table missed (#165).** `unlockfind` over Shanghai's attachments, grouped by the part after the gun:
ACOG 34, ATN-Thor 3 + ATN_Thor 59, Ballistic_Scope 7, Compact4X 49 + Compact4x 6, Coyotee 14, EOTech 13, IRNV 55,
Kobra 14, M145 55, Magnifier 46, PK-AS 14, PKA 55, **PKS-07 8**, PSO-1 55, CP1_Prismatic 55, RX01 13, Rifle_Scope 6 +
RIfle_Scope 1. `weapon/optics` matched only the part after the last underscore, so PKS-07 (`pks07`), Compact4X, IRNV and
Thor fell through to "no optic", and `Ballistic_Scope` matched the generic "scope" row (its "ballistic" row was never
reached). An unrecognised optic counts as iron sights, so the mod forces the game's aim, and with a scope-type optic BF4
then hides the whole first-person gun (In-frame lens, step 0): the SV-98's "black" PKS-07 was the gun gone with only the
virtual eyepiece left (`sightstate` optic=none, `current=1`). Fixed for PKS-07 (7x), Compact 4x and the ballistic scope
(`*_Scope` tries the part before it first); after: optic=U_SV98_PKS-07 magnified=1, `current=0`, the gun drawn, the
chevrons and scale over the magnified city in the eyepiece.

**Still open: IRNV and ATN Thor (thermal).** Both still count as iron sights. The CZ-805 with the IRNV at the eye: the
forced aim turns the whole eye image into the game's green night vision, the optic's small glass a little brighter.
A real one shows night vision only in its eyepiece. Neither choice is right yet: without the game's aim the effect is
gone, with it the whole view is green.

**The second-eye stray, reproduced and measured.** Type 88 + PKA held at the right eye: after a switch to slot 2 and
back, `scope` showed `on_line=0/0/0` (before 28/28/28) and the second eye drew the gun twice: a second receiver and
PKA tube where the first eye sees them (the first eye's camera), and in some shots a dark disc beside the optic (the
first eye's closed tube): the "dark square" of #162. At a fixed pose about one second-eye shot in four carries it.
`tools\stray_check.ps1` scores it (eye-2 shots of one pose against their median; the rain gives a baseline of ~5).
Variants on branch `eyepass/fresh-blocks` (pipe `eyefix`, `eyefresh`; not merged):

| Variant | Stray shots, on | Stray shots, off | Cost |
| --- | --- | --- | --- |
| Blocks the first eye binds after an arena discard copied on the GPU at bind time, keys by the arena's discard generation | 0 of 18 | 5 of 18 (only one of the two: 3-4 of 8) | 200 -> 140 fps, read-back 1.1 -> 4.7 ms: mapping the copy waits for the whole first eye |
| Same, read on the CPU at bind time | as off | | none |
| Read on the CPU after the first eye, through the bound version's mapping | 3 of 34 | 9 of 34 | none |
| Older versions read when the game discards them, the current one after the first eye | 2 of 12 | 1 of 12 | none |

So the stray comes from first-eye blocks bound after an arena discard (the GPU copy removes it), but their CPU-visible
data is not what the draw used: reading at bind time is too early (the game writes some blocks after binding them),
and reading later does not reliably give the bound version (a ring reused without a discard, or the driver reusing a
discarded version's memory, are the candidates). Next: GPU copies without the wait (patching those blocks on the GPU,
or copying them into the eye buffer and shifting only the camera rows with a small compute pass).

Test pitfalls: piping `tools\optic_shots.ps1` into `Select-Object -First n` stops the script before its shots. During
an hour of optic tests in the weapon cache room the mission went on by itself (black screen, the car drive, then
"Reach the Hotel" in an alley); later `dev-run -Resume` may start there.

## The first magnified raise, the arena table and the stray again (2026-12-04, headset log + monitor, Release, Prologue)

**First-raise flicker (owner, headset: the view flickered the first time a magnifier came up; a pause fixed it).** The
session's `bfvr.log` shows what the first magnified raise did: the scope scissor's five hooks were installed then
(08:35:52.636 to .793, 157 ms: each `MH_EnableHook` suspends every thread), the compose shaders compiled, the 2160x2160
glass mask was made, and the eye pass met new constant arenas. It tracked 8; with the scope up BF4 maps 11 (monitor: the
first raise adds arenas 8 and 9), so the table dropped the oldest about 160 times a second and logged every re-add
(19,889 `constant arena` lines in one session; a dropped arena is neither read back nor keyed by its generation). Now
(`stereo/scope-warmup`): the scissor hooks and the compose pipeline are made with the eye pass's own hooks at the level
load, the table holds 32 (`eyearenas <n>` caps it for an A/B, `status` `arena_evictions=`), each arena is logged once.
Monitor: hooks at the load, nothing at the first raise, evictions 0 with 9 arenas. Headset: AIM-28.

**The GPU copy of fresh blocks (`eyepass/fresh-blocks`, `eyefresh`), measured again: no gain here.** Prologue, Type 88 +
PKA held at the right eye (`tools/stray_check.ps1 -Configs`, branch `eyepass/arena-table`), 20 second-eye shots each,
scored on the gun's own pixels (the rest of the outdoor scene moves): arenas 8 / no copy 6 of 20 outliers, arenas 32 /
no copy 4 of 20, arenas 32 / copy 5 of 20. The outliers are **the whole gun drawn in another place** (shifted by about the
eye spacing at its distance), sometimes a translucent second forearm or a sliver of the optic (`glassdebug` shot with
both fixes on). Cost of the copy at a steady pose: 195-198 fps off, 148-152 on (CPU waits for the first eye). Not
merged: the stray is not only blocks bound after a discard; it is the replay of the first eye's draws with patched
constants failing for whole draws now and then.

**The AUG magnifier's glass is not found in the Prologue.** AUG + magnifier, flipped (`magnification=1.725`), the right
eye 0.1-0.2 cm off the line from 16 cm behind to 1.5 cm: `on_line=0/0/0`, `areas=0/0/0`, `glass_composed` does not
move; the eye sees the world at 1x through the magnifier's tube (no picture). It worked on 2026-11-24 in Shanghai
(1.72x). Not investigated further yet; the optics architecture brief (`docs/tasks/optics-architecture.md`) takes it.

## The optic model, the glass memory and the virtual eyepiece (2026-12-04, monitor, Release, Prologue, O1/O2)

`docs/optics.md` has the model and the catalog. What the monitor showed on the way (sweep: the right eye found on the line,
then along it from 30 cm back, on a diagonal from 8 cm aside and 24 cm back, and sideways at 4 cm back; pipe `optic`):

- **Light now changes continuously with the eye's place.** M39 EBR + ACOG: light on the line 0, 0.25, 0.97, 1 at 30, 20, 14,
  10 cm back; 1, 0.98, 0.41, 0 at 0.5, 1, 1.5, 2 cm aside. AUG + magnifier: 0.03, 0.60, 1 at 30, 20, 14 cm back. Before,
  the scope render started at 3 cm off the line and the field closed by an eye box: a switch.
- **In the Prologue no lens draw of either optic covers the sight line** (`on_line=0`): the AUG magnifier's lens draws reach
  43 pixels here (5,800 in Shanghai's night). The M39's ACOG then got the virtual eyepiece; the magnifier, excluded from it
  since #145, got nothing: the 2026-12-04 "no glass" finding. The virtual eyepiece is now allowed for every magnifying optic,
  is a disc square to the line at the catalog's eyepiece (it was a cone round the line's direction, which slid off the
  optic as the eye moved), and is see-through where no light comes through. AUG magnifier after: its picture and red dot
  in its housing at 10 cm back. The M39's ACOG eyepiece is not in the catalog yet: its disc (the 14.8 cm stand-in) does
  not sit on the ACOG.
- **With the game's own aim on, the M39's ACOG (zoom model) is a magnifying lens of BF4's own**: its glass shows the scene
  behind it enlarged (left eye, `scope_glass 0`, which forces the game's aim). The game's eye point then moves: 22.1 cm
  behind Wep_Scope1 (`twohand` `eye_from_optic`), against the hip estimate.
- **The second-eye stray was frequent on this run**: about 5 of 8 right-eye shots of the AUG sweep and most of the M39's
  draw the whole gun twice (a second receiver and optic beside the real one), only one of them with the picture.
- Dead end of the session: `ps_glass` used `pass` as a variable (an HLSL keyword); the lens pipeline failed to build for
  the session and nothing composed, which looked like a geometry bug for three runs. `optic` now prints `exit=` (the line
  of `draw_lens_picture`'s last early return) and `bfvr.log` has "lens shader failed".

## Eyepiece census and the live finder (2026-12-04, monitor, Release, Prologue, O1)

**Method.** The HUD-time depth-stencil (`stereo/aim_depth`, the depth the aim dot reads) holds the world only: the
first-person gun is not in it (depth 1.0 or the world behind it at the optic; stencil 0/1/2, never 0x20). The eye render's
own depth-stencil, bound at the hooked lens draw (`draw_reticle_lens`), has the gun: stencil bit 0x20 marks the gun and the
arms, and its depth is true view distance `b / (depth + a)` with the world projection (a = -1, b = -0.06; sx 0.9324,
sy 1.125). Pipe `depthprobe optic <file> [step px] eye` copies it at the next right-eye lens draw and writes a 128x128 grid
round the sight line: per sample depth, distance, the point in the optic's frame (along, right, up from the game's eye
point; right = along x up, OpenXR LOCAL is right-handed) and the slope from the eye. The file's header gives the eye in the
same frame. The rendered eye includes `physical_stance_lift()`; the gun's points do not (the first grids put the eye 12 cm
above the line until it was taken off).

**Analysis** (`stereo/eyepiece_math`, unit-tested): from the line, in 64 directions, the first first-person sample is the
housing's edge; a circle fit through their slopes, times the median distance, gives the rear opening's centre and radius.
A line that lands on first-person geometry (a closed cap: the rifle scopes' hip model) walks the cap's surface instead
(within 5 mm of its depth) and counts only walks that leave it.

**Census** (fake head and hands, the right eye brought onto the line 6-8 cm behind; radius, distance ahead of the eye point):

| Optic | Radius | Distance ahead |
|---|---|---|
| ACOG | 1.04-1.11 cm | M39 10.6, M16A4 11.2, AK-12 14.7 cm |
| PKA | 1.54-1.56 cm | M39 18.6, AK-12 20.5-20.8 cm |
| M145 | 1.57-1.63 cm | M39 18.7, AK-12 21.5 cm |
| PSO-1 | 1.59 cm | M39 15.2 cm |
| CP1 Prismatic | 1.38-1.42 cm | M39 13.9-15.4 cm |
| Compact4X | 1.01-1.10 cm | M39 10.9 cm |

- **The distance belongs to the gun, not the optic**: the same ACOG sits 4 cm farther ahead on the AK-12 than on the M39.
  The catalog keeps typical values; the live finder (below) measures each gun's own.
- **The hip estimate of the sight line is a few mm off the optic's axis**: eyepiece centres 0.5-0.9 mm left and 1-3.8 mm
  below it (M145: 2 mm above).
- Not measured: the rifle scopes (SRS): the fake-hand hold of a bolt gun puts the glove before the eye and the line misses
  the scope; the finder measured the glove. The AUG magnifier in the Prologue (the flip never happened under fake hands),
  VariableZoom (no edge round the line), JGM-4 (not loaded).

**Live finder** (`stereo/eyepiece_finder`, setting `eyepiece_finder`): at most every 100 ms, while the eye is 2-25 cm behind
and within 1.2 cm of the line of a magnifying optic, the eye render's depth-stencil is copied at a lens draw and read back on
a later one (Map, DO_NOT_WAIT). After 3 agreeing readings (centre within 3 mm, radius within 1.5 mm) it keeps the eyepiece in
the gun's frame (Wep_Root) per gun and optic (`optic_key_now`); the virtual eyepiece uses it, and while the game's aim has
given no sample the hip estimate of the line moves onto its centre (`set_sight_axis_offset`, at most 5 mm: the SRS glove
reading wanted 1.5 cm). Monitor, finder on and off (`eyeshot2`, eye 6-7 cm behind): M39 ACOG confirmed after 3 readings
(10.5 cm, centre (-0.6, -1.9) mm, radius 1.07 cm): the picture sits in the ACOG's rear opening; off, the 14.8 cm / 2 cm
stand-in spills over the housing. AK-12 PKA: 20.5 cm, radius 1.54 cm, the picture inside the PKA's ring; off, over it.
The stencil marks hands as well as the gun: a hand before the eye is measured as a housing (the 3-reading agreement and
the 5 mm cap limit it).

## The glass at the eyepiece (2026-12-04, monitor, Release, Prologue, O3)

The glass is no longer found among the game's lens draws. At the optic's first lens draw of each eye render
(`draw_reticle_lens`, the game's depth buffer bound and holding the first-person gun), `draw_eyepiece_disc` draws a
48-sided disc square to the sight line at the eyepiece (the finder's, else the catalog's) into the glass mask's green
channel: depth test LESS_EQUAL, no depth write, the disc's depth 3 mm nearer than its outline (`eyepiece_math::disc_clip`,
depth = b / distance - a, unit-tested). `ps_glass` takes it as the glass (`glass.y = -2`). Pipe `optic`: `discs=`,
`disc_glass=`, `source=` (1 catalog, 2 finder), `disc_exit=`.

- **AUG + magnifier** (the optic whose lens draws barely reach the screen here): the disc drawn and composed in every eye
  render; the finder measured the AUG's own eyepiece at 15.0 cm, radius 1.03 cm (the catalog's 14.8 / 1.45 is the AK-12's).
  With the eye 1.2 cm aside, the tube's near wall covers part of the glass (with `eyepiece_glass 0` the depth-free disc is
  a whole circle over the wall).
- **M39 + ACOG sweep**: at 30 cm back a small bright disc inside the ACOG's opening, filling it by 10 cm; from the side the
  crescent; the catalog's value for the first step, the finder's from the next.
- **Second-eye strays** in 4 of 12 shots with the disc and 7 of 12 without (in bursts): not caused by it (O5).
- Dead end: a fake off hand cannot be put in front of the sight line to show the occlusion: at 12 cm before the eye the
  arm's solver swings the arm up over the gun. The tube wall seen from the side is the test instead.
- `givegun` names are case-sensitive: the M39's ACOG is `U_M39EBR_Acog` (`U_M39EBR_ACOG`: "no attachment").

## What cuts an optic open when the eye is pressed to it (2026-12-04, monitor, Release, Prologue, O4)

Measured with the M39 + ACOG, `fakehead 0.064`, the gun held by fake hands and the eye moved along the sight line past
the game's eye point (scratch press series, `eyeshot2` at each step).

- **The near plane cut the gun, not the world.** The eye render's projection is depth = b / distance - a with a = -1,
  b = -0.06 (`world_projection_copy[10]`, `[14]`): a 6 cm near plane shared by the world and the first-person draws. With
  the eye 5 cm from the ACOG's rear the housing was sliced, at 3 cm it was cut away and the world showed through.
- **Fix: depth clamp for the first-person draws only** (setting `gun_depth_clamp`, panel row "Gun close to eye"). In the
  eye render a draw whose depth-stencil state writes stencil ref 32 (0x20, ALWAYS, REPLACE: the 23 gun and arm draws) gets
  a clone of its rasterizer state with `DepthClipEnable = FALSE` (`depth_clamp_scope` in `draw_indexed_detour` and
  `draw_indexed_instanced_detour`, a 16-entry cache of clones). Geometry nearer than 6 cm is drawn at the plane's depth
  instead of being cut. With it the housing stayed whole down to 0.75 cm from the eye; no arm blobs seen;
  `clamped=` ~1.2 million draws in the run. The scope render is not touched (`scope_rendering`).
- Dead end (not tried here, learned from Great Destroyer `src/views.cpp`): lowering the global near plane to 1 cm made far
  mountains and sun glare flicker with the 24-bit depth, and was reverted there. Never move the shared near plane.
- **The picture vanished pressed in because the exit pupil was at the game's eye point**, 10.5 cm behind the M39's ACOG
  eyepiece, where a real ACOG's exit pupil sits 3.8 cm behind it. The catalog now has each optic's real eye relief
  (`eye_relief`: ACOG and Compact4X 3.8 cm, PSO-1/PKS 6.8, magnifier, PRISMA, M145 7, PKA, JGM4 6, rifle scopes 9) and the
  exit pupil sits that far behind the measured eyepiece (else the catalog's), on the line (`scope::optic_pupil`, the same
  rule in `draw_lens_picture`). Pressed series after it: fully lit from 0 to 6.5 cm behind the eyepiece, vignetted at
  8 cm, as a real ACOG (before it the light came through only round the game's eye point, 10.5 cm back).
- Pitfall: holding the fake grips while moving the right fake hand back past the head enters the holster zones (gadget
  slot: the C4; hip: the MP412 Rex); there is no setting to turn the holsters off. Reload the level and give the gun again.
- **The single dot in the AUG magnifier's pictures is not a lost holo** (2026-12-04, same run): `givegun U_SteyrAug 0
  U_SteyrAug_Magnifier` gives the magnifier and no reflex sight (the Prologue has none for the AUG; folded, the rail in
  front is bare), so no art reaches the glass (`glass_arts=0`) and `ps_glass` draws the mod's fallback aim point. The
  CZ-805 with `U_CZ805_EOTech U_CZ805_Magnifier` (both in the Prologue): `glass_arts=1`, `art_size=0.038`, the EOTech's
  ring, four ticks and centre dot magnified in the glass. Test magnifiers with a reflex sight given alongside.

## Rifle scopes on bolt guns: the zoom card, the aim line and the finder (2026-12-04, monitor, Release, Prologue)

The owner asked for the 6x, 7x and 8x scopes on the bolt guns. Tested on the M40A5 with the CL6X (6x), PKS-07 (7x) and
Rifle_Scope (8x), also Ballistic_Scope, VisionKing, VariableZoom and M145; eye moved along the sight line by fake hands.

- **The zoom model of a rifle scope is a black card with a hole** (the game's own flat aim view, in 3D): CL6X, PKS-07,
  Rifle_Scope, Ballistic_Scope and VisionKing. The mod showed the zoom mesh whenever a gun is held (`sight_lens`,
  `set_zoom_mesh_always`), so in the headset these scopes were a black rectangle in front of the eye with the picture in
  its hole, the scope's body gone. The M145's zoom model is the optic itself; VariableZoom drew no scope at this level
  (O6). Fix: the catalog's `zoom_card` (docs/optics.md column "Zoom model"); `weapon/zoom_mesh` never forces the zoom
  mesh for such an optic (`zoommesh` reports `card=`), the hip model, the real scope, is drawn.
- **The sight line ran 10 cm below the scope, through the action.** Until the game's aim is seen the line is the
  optic bone plus (0, 3.5, -15) cm (assault-rifle optics). During the game's aim the M40A5 CL6X's camera sits
  (0, 13.9, -37.2) cm from Wep_Scope1; `ads_eye_behind_optic` took at most 8 cm up, so all 378 samples were refused.
  Now 16 cm (unit test `two_hand`). Pipe `gunlook` reports `ads_sight= candidates= last_eye_from_optic= taken=`.
- **Samples were forgotten by the game's own animation.** A grip that moved more than 1 cm in the gun's frame counted as a
  gun swap; the bolt cycle takes the right hand 15 cm to the bolt, and the melee gesture brings the knife for 0.4 s
  (fake hands teleported 20 cm read as a strike). Now the swap is the **gun kit** (stereo/scope: the gun's and optic's
  unlock names, `set_gun_kit`; kept through frames the sight state drops out), and each kit's samples (sight line,
  magwell, handguard) are remembered and come back with it (`gunlook` `resets= kit= restored=`). The grip rule remains
  only while no kit is known. bfvr.log `scope: gun kit <gun> + <optic>` at each change.
- **The finder measured on the wrong line and kept it.** Its readings are stored in the gun's frame; readings taken on the
  hip estimate (through the action: "eyepiece" 3.6 cm ahead, radius 0.8-0.9 cm) outlived the line's correction. The finder
  key now includes the line source (estimate or the game's aim). On the aim line: CL6X eyepiece 21.1 cm ahead of the eye
  point, radius 1.82 cm (catalog, measured).
- Approach series with the hip model (M40A5 CL6X, the first `eyeshot2` of each pair): the real scope centred from 24 cm
  back, its eyepiece filled with the magnified picture from 12 cm back to the exit pupil (9 cm behind the eyepiece),
  black 4 cm past it, as a real scope pressed too close.
- **The crosshair is captured once per gun and scope** (2026-12-04). A rifle scope's reticle is a quad of its zoom model
  (`scope_art_for_draw`); with the hip model drawn it never came (`glass_arts=0`, the glass showed the mod's fallback dot).
  Now (stereo/eye_pass, setting `scope_reticle_capture`): once the kit has stood 60 eye renders (the kit is published as
  the gun is given, before it is drawn: learned at once, the whole new gun counted as zoom model and vanished), the
  stencilled draws (first person: stencil 32 replaced; lens: stencil 2) of 3 eye renders are learned as the hip model's,
  the zoom model is forced (`weapon::set_zoom_mesh_capture`), every stencilled draw not learned is left out (the card, the
  zoom model's parts), and the reticle quad among them is read: its texture view (kept alive by the cache) and art. Then
  the zoom model is released and the hiding goes on 12 renders while the hip model comes back. The glass takes the cached
  art when no art came in its render (`cached_glass_art`). Measured (M40A5, Prologue, release build): the zoom model forced
  to read in 12 ms, done 90 ms later, 40 draws hidden per capture; only the scope's body is missing in those frames (the
  gun stays). All five card scopes captured: CL6X (aspect 1.03, anchor centre), PKS-07 (aspect 1.79, anchor (0.50, 0.03):
  the chevron at the art's top), Rifle_Scope, VisionKing, Ballistic_Scope; each shows its own reticle in the glass.
  Pipe `scopecapture [clear|hold 0|1]` (research `hold 1`: stays forced and hidden: what the eye sees during a capture),
  `optic` line `reticle_capture=`; bfvr.log `scope reticle capture` / `captured` / `done`.
- Test tools: pipe `holster zones off` (research) stops the holster zones until `zones on`, through settings changes;
  the line of a scoped bolt gun needs the game's aim once first (`setting set ads_trigger 1`, `pad 0 0 0 0 4000 0000 1 0`,
  then `ads_trigger 0`); the second `eyeshot2` of a pair often holds the second-eye stray (the whole gun shifted right,
  O5): judge from the first.

## Night vision and thermal in the glass (2026-12-04, monitor, Release, Prologue, #166, O6)

`unlockfind IRNV` lists 55 guns' IRNV in the Prologue, `unlockfind Thor` 62 ATN Thors (`U_M416_IRNV`, `U_M416_ATN_Thor`).
The game's zoom data for the selected level: IRNV level FOV 40 against the hip's 45 (`level_power` 1: a 1x sight, below
`min_optic_power`), the Thor 26.6 (1.75x; BF4's own name for it is "FLIR 2x"). Both were iron sights to the mod, so the
game aimed: the whole view green and the gun hidden. Now `kind=2` with the catalog's `vision`; `stereo/scope` wants the
picture at the hip at any power for them, and every glass gate in `eye_pass` goes through `glass_power()` (1.25x, or a
vision optic at 1x). `optic` on the M416 + IRNV: `power=1.000 ... picture=1`, glass composed; eye shots: green in the
glass, the housing and the world round it as before; `setting set scope_vision 0` gives the plain picture back.
First try: a fixed gain of 5 saturated a daylight scene to flat green; the mean of nine points across the picture now
sets the gain (an intensifier's automatic brightness control; the Thor's automatic gain the same way). The first
`eyeshot2` after a pipe command was black twice (the known pair-render first shot); judge from the second.

**Real heat, not done.** The Thor's white-hot is the picture's light. Leads for the game's own thermal: typeinfo
`RegularCameraViewData +0x44` and `AlternateCameraViewData +0x129` `FLIREnabled` (vehicle camera views turn FLIR on per
view), `SoldierEntityData +0x158 FLIRValue` / `+0xE0 FLIRKeyColor` and the same on `VehicleEntityData` (+0x28C / +0x110):
each entity's heat. If the render view carries a FLIR flag, setting it in the scope render's view block alone
(`render_scope` already swaps the view blocks) would render the scope's world in the game's thermal with no effect on the
eyes. Not traced: which renderer flag `FLIREnabled` sets.


## The UMP-45's RX01: a scope bone far from its sight (2026-12-10, build 48785, monitor, #143)

The UMP-45's Wep_Scope1 sits far down the barrel and low (hip pose: 16 cm below the camera, 47 cm ahead; the M39's sits
7 cm above). The game's aim camera is (0, 0.154, -0.465) from it (`gunlook` last_eye_from_optic, centred: x 0), outside
`ads_eye_behind_optic`'s old 40 cm depth, so the aim point was never taken and the fallback line (3.5 cm above the bone)
ran through the gun's body. A fake hold that puts the eye on that line turns the gun onto its side. Now: the window is
50 cm and `arm_pose` seeds measured eye points per kit (`measured_eyes`), so the gun stays upright and `twohand`
reports dot_seen=0/1.

**2026-12-11: the line was right; the dot was too small to see.** The "RX01 above the line" in eye shots was the fake
hold pitching the gun 4 degrees up (`depthprobe optic` header: `along=0.040 0.073 -0.997` in view space), not a line
error. Measured in the gun's own frame, the window's centre is on the game's aim line to 0.1 mm (right eye's
depth-stencil at the lens draw, `depthprobe optic <file> 4 eye`; gun cells chosen by distance < 1 m, the window by the
far cells between its walls: centre (0.01, 0.02) cm, 1.9 cm wide, 30 cm ahead of the line's eye point). The game's
reticle quad fills that window (new research mode `glassdebug 3`: the lens reticle quads magenta, their art green) and
`draw_reticle_lens` draws the art there every frame. The RX01's art is small: material size 0.008 (EOTech 0.038, PK-AS
0.040), a 64x64 texture whose dot is a plain disc 22 texels across (`reticle grab`): at true size 0.11 degrees (~7 MOA,
the real RX01 has 4), about 2 pixels in a 2160 eye image (3 red pixels found by a brightness-difference shot). The
headset through Steam Link shows nothing of it. Fix: `sight_lens_min_size` (default 0.8 degrees: the art at least that
wide, so the RX01 dot ~0.28 degrees, ~6 px) for every sight that does not magnify (`glass_power` false); the EOTech's
and PK-AS's arts are larger and keep their size. Monitor: dot inside the window in 4 of 6 right-eye shots at 0.8, none
at 0. Dead end on the way: a "+3 cm" line correction measured with the zoom mesh still forced from a `zoommesh 0/1`
comparison (the forced model's window sits elsewhere); `zoommesh off` frees it.

## The second-eye stray found: late blocks the arena's mapping no longer shows (2026-12-13, monitor, Release, Shanghai, #162)

Pipe `eyecensus <renders>` counts, per second-eye render, the draws whose vertex-shader blocks were none redirected, and
classifies each 512-byte block at VS slot 2 by the first eye's read-back copy. Type 88 + PKA and M39 ACOG held at the
right eye: in 94-110 of 400 renders the first-person camera blocks stayed on the first eye's camera, always in bulk
(65-399 draws: the whole gun and arms), never one or two; the other renders had none. That is the stray (one shot in
four, the whole gun shifted). Every such block was **late** (bound by the second eye only, so not in the prepared set)
and its patch had failed: `eye_block` reads late blocks through the arena's current CPU mapping, and at those offsets the
mapping never holds a camera (read again at the draw, and after the render: 0 of 13,126 a per-view layout), while the
first eye's read-back (the GPU copy made before the first eye) holds a valid first-person block there. The game's jobs
wrote them before the first eye; the mapping the mod sees has moved on. No arena discard in the render (`discards` 0),
no eye-buffer overflow, no first-eye draw reading the mod's buffer (pipe `eyeleak`, 0 of 1.2 million draws).

Fix (setting `eye_late_readback`, default on): a late 32-register block whose patch fails is patched from the read-back.
After: 0 of 400 and 0 of 600 renders with a first-person block left behind (off again: 103 of 400); 210 of 210 fallback
blocks in soldier space carried this frame's first-person camera exactly (the other 46 are cameras at level coordinates,
other views); fps 111 on, 112 off. The earlier attempts (#162 comments) went at blocks bound after a discard; the GPU copy
at bind time worked because it copied exactly these blocks. `tools/stray_check.ps1` cannot show it in the hotel room:
the rain and the fake hold's renewals keep every shot above its threshold (16 of 16 on and off).

### The fallback lights the room in the right eye: off by default (2026-12-14, monitor, Release, Shanghai hotel room)

Owner, headset 2026-12-13 (first session with the fallback): "Lights flickering in and out", fine with the left eye alone.
On the monitor (UMP-45 RX01, `fakehead 0.064`, standing still): with the fallback on, about one right-eye shot in eight
(`eyeshot2`, 23 of 145) shows the room lit as by lightning through the window (mullions white, the curtain glowing, the
crate's face lit; whole-picture brightness ×1.15-1.27); the left eye never (0 of about 600), and with the fallback off
neither eye (0 of about 140). Matching each shot's `copies_at_capture` to a per-render log: every flash render took fallback
blocks (11 of 11), renders without any never flashed. So `eye_late_readback` is **off by default** until the cause is found;
#162's gun stray is back as before (`eyecensus`: 46-79 of 300 renders with a first-person block left behind).

What the fallback blocks are, and the rules that did **not** separate the flashing ones (research patch kept outside git):
- they are the **previous frame's** block at that offset (the camera 1 mm behind, time a frame older; never byte-equal to
  a block the first eye bound), the arena's mapping at the offset holds an object block (time, world matrix) instead;
- all bound at the vertex stage, all inside the first eye's first-person draws, all outside the register range the first eye
  bound in that buffer; the draws that use them are the gun pass's (vs/ps pairs of the 200-draw gun, arms, optic);
- floats 92-127 hold a second matrix: zero or the gun pass's 45-degree projection in the frame's block, sometimes an
  orthographic one (scale 0.176, offsets -57 to -135) in the fallback block;
- flashes still came with any of: the second matrix matching one the first eye bound; within 2 cm/1 % of any first-person
  block the first eye bound, or of the first one; equal (1e-4) to any of them; only one fallback per render; only vertex
  stage; only inside the first-person draws. Rates 2-7 of 40-50 shots each. Exact equality to the frame's *first*
  first-person block gave 0 of 80 but halves the fallbacks (stray 55-69 of 300).
- hiding the one full-screen-looking draw (ps 006B8F78) changed nothing (6 of 40).
**Cause found (2026-12-14 night, monitor, Release, research patch outside git).** Every second-eye draw that used a
fallback block went into one target: a **1296x1296 depth-only** pass (no colour target, one depth-stencil view), never the
eye's 2160x2160 colour passes (a draw-time swap back to the game's block for depth-only draws switched 106 times, back to
the fallback 0 times). Skipping every second-eye draw into that 1296 pass lit the room in **every** right-eye shot (80 of 80)
exactly as the flashes do: the curtain glowing, the floor lit through the window. So that pass is the **shadow map of the
light through the window**: with it empty or wrong the room is unshadowed, the "lightning". The fallback patched those
shadow-pass blocks (whose layout carries the first-person camera at 0x140, so they count as first-person views) and broke the
shadow map. Substituting this frame's own first-person block instead of last frame's still flashed (16 of 160): the shadow
pass must not get an eye's camera at all. Rules tried that night: colour target bound at the binding (never true: the game
binds blocks before it sets the targets), draw-time swap (0 of 240 flashes, but it simply undoes every fallback), substitute
(flashes).

Consequence for #162: the `eyecensus` count it was measured by ("renders with a first-person block left on the first eye's
camera", 46-79 of 300) is these **shadow-pass draws**: 7,900 of 8,230 such draws went into depth-only 1296/648 targets, about
220 into the eye's colour target (full-screen passes, one draw each). Leaving a shadow pass on the first eye's blocks is right:
a shadow map is the same for both eyes. The fallback never touched the gun's colour draws, so it cannot have fixed a visible
stray; it stays off (and can go). Whether the gun stray of 2025-11-25 (`tools/stray_check.ps1`, Type 88 + PKA) is still seen
is a headset question (VIEW-23). Do not judge the stray by that census line again; `eyecensus` should count colour-target
draws only.

## Off hand and handles on the PDWs and DMRs (2026-12-13, monitor, Release, Shanghai hotel room)

Owner's request: check the 8 PDWs and 6 DMRs for finger position, the chambering point and whether both hands sit on the
gun without clipping. Bare guns from `givegun <gun> 0`, `fakehead 0.064`, both fake grips held (`pad ... 0300`),
`free_hands 0`, `use_reach 0`, `holster zones off`; the gun turned 90 degrees (`fakehand 90 0 ...`) so the camera sees
its right side, eye shots brightened in a script.

- **Fingers:** both hands use the game's own animated fingers (`fingers` task gun_grip / support, animated=1): the
  trigger finger in the guard and the off hand's grip are the game's authored poses for each gun; none looked wrong.
- **The gun hand:** on the pistol grip on all 14 (the gun hangs from the game's own right hand).
- **The off hand:** the game's own support spot (x, y and rotation) slid along the barrel within `support_slide_back`
  (6 cm) and `support_slide_forward` (8 cm). On short PDWs the game's spot already sits at the end of what a hand can
  hold, so the forward slide put the hand in front of the gun: stepped 0/2/4/6 cm ahead, the CBJ-MS and JS2 hand reached
  the front edge at 2 cm and left it at 4; the P90 (front loop), PP-2000 (trigger-guard front) and UMP-45 were at the
  edge at once; CZ-3A1 and MX4 at 3; PDW-R at 2-3. At 8 cm the hand held air ahead of the CBJ-MS, JS2, P90 and PP-2000.
  6 cm back took the P90's hand into its trigger hole and the PP-2000's onto the gun hand inside its guard. The six DMRs
  held their handguards at 8 cm ahead and 6 cm back. **Fixed:** `support_slide_limits_for` caps the range per gun
  (always on since 2026-12-13, no setting; `arms` support line shows `range=`). Monitor after: CBJ-MS +2.0 cm
  on its front (off: +8.0 cm, ahead of the muzzle), P90 and PP-2000 +1.0 cm on the loop and guard; QBU-88, RFB +8.
- The CZ-3A1, MX4 and UMP-45 did not take the hold with the controller 6-17 cm ahead of the gun hand (`held=0`): their
  handguard zone starts further forward, so the backward slide is hardly reachable there.
- **Charging handles:** every DMR and PDW racked (`reload` racking=1) and the fist locks onto the stored point (#87,
  `rack_fist_grip_minus_knob` 0.7 cm). Whether a point lies on the drawn handle could not be judged: from the handle's
  side the off arm hides the fist (side views at head height, a gun rolled onto its side or upside down: tried, none
  clear). Suspicious and open: the M39 (-0.102, 0.013, 0.428) and QBU-88 (-0.104, ...) points sit 10 cm right of the
  centre line and the JS2's (0.071, 0.111, ...) 7 cm left and 11 cm up, wider than their receivers: the measured pinch
  (thumb tip and index middle) may lie off the knob. The CBJ-MS has no handle point at all (its reload's hand was too
  loose, `variant-default`); the real gun's handle position was not found (Uzi-derived receiver).
- Dead end for views: `Wep_Aim` cannot give the gun's front for a cap (it hangs from the spine, not the gun).

## The magazine hand on thin magazines (2026-12-13)

- Checked on the monitor (Release, Shanghai, fake hands, the gun seen from its right side): the off hand on the seated
  magazine, pulling it out along the rail, and a new one from the chest pouch, on 16 guns (AK-12, SCAR-H, 8 PDWs, 6 DMRs).
- The held magazine uses one of two grips captured from the game (AK-12, SCAR-H), both for a 7.5 cm deep rifle magazine.
  They fit the AK and AR rifles and the DMRs. On the pistol-calibre magazines (MX4, CZ-3A1, PP-2000, UMP-45, CBJ-MS, JS2)
  the hand stayed open with the thin magazine standing in the gap. Worse, the game's own hand takes these near the base
  plate (`magazine_grab_for`: MX4 13.7 cm, CZ-3A1 11.7 cm below the top), so with the rifle grip three fingers were
  below the magazine.
- Fix (always on, no setting since 2026-12-13): `weapon::thin_magazine_for` gives each such gun's magazine body (width, depth: the round
  plus the walls). For those guns the hand holds it at the grip's own depth (no per-gun hold drop, snap or lock depth),
  and `close_authored_on_thin` closes each finger from the grip until it touches that body (held, on the rail, or
  seated while snapped). Pipe `fingers` `thin_fit=1` and the per-finger gaps.
- Not judged: the bullpups' magazines (P90 on top, PDW-R, QBU-88, RFB behind the grip) are hidden by the gun hand from
  the side. The P90 and PDW-R new-magazine path from the pouch did not take a magazine in this scripted test.
- Bullpups (2026-12-13, seen from the gun's left side, where the gun hand does not hide the magazine): the PDW-R, QBU-88,
  RFB, AUG, FAMAS, SAR-21, QBZ-95-1 and A-91 hold their magazines like the rifles. The P90's magazine lies flat on top,
  and with the rifle grip it stuck out of the hand at about 45 degrees, held by one end. It now has the game's own P90
  grip (`magazine_grip_p90`, re/notes/skeleton.md "Authored grips"). From the
  rear (yaw -30) the gun forearm runs tight along the AUG's seated magazine: whether it passes through is for the headset.

## The knife held still through its attack (#76, 2026-12-13)

- The game's knife attack spins Wep_Root 103-113 degrees in the hand and animates the 34 bones below it (the mesh hangs on
  one of them); the hand followed Wep_Root and twirled. Holding only Wep_Root failed (2026-12-04: the blade floated off on
  its own bones). Now `hold_knife_at_rest` (body/arm_pose.cpp) keeps Wep_Root at its rest place in the hand **and** every
  bone below it at its rest local transform (the game's scale kept: scale 0 hides parts). The rest is taken once the drawn
  knife's Wep_Root has kept within 3 degrees in the hand for 0.6 s; kept until the next rig, so the melee gesture's quick
  knife (in hand ~0.3 s) holds too once a knife was drawn.
- Monitor (Release, Shanghai, `holster knife` with BF4 in front, fake hand `fakehand 75 0 ... 0.05 -0.05 -0.40`: blade
  side-on in view; straight ahead it hides behind the fist): hold off, the knife spins in the hand at 100-600 ms after RT;
  hold on, hand and knife unchanged in every shot. Pipe `arms knifehold 0|1`, `arms` shows `knife_rest= knife_held_frames=`.
- Open: a quick knife before any knife was drawn this session still twirls (no rest yet).

## The crate attachment survey (2026-12-13/14, monitor, Release, Shanghai, `tools/attachment_survey.py`, A2)

All 50 crate guns after the REX, each part given alone with the gun (`survey.json` under `re/dumps/attachment_survey`,
git-ignored): 723 optic takes, 211 grips, 365 accessories.

**Optics.**
- 679 of 723 are read as the optic given. The 44 misses:
  - LS06 on 42 guns is read as no optic: there is no catalog record and the sight state says `optic=none`. What the LS06 is
    stays open (A5).
  - `RX_01` on the A-91 and G36C: fixed (`optic_catalog` joins the two parts, branch `fix/rx-01-name`).
- Magnified sights composed their glass picture within 1.5 s in 346 of 401 takes. The 55 misses:
  - mostly the IRNV and Thor, and every scope on the SRS and FY-JS. Bolt guns need the game's aim seen once (CLAUDE.md
    pitfall "rifle scopes"), so these are survey artefacts until a take with `ads_trigger` says otherwise;
  - 6 takes where the eye never reached the sight line (`eye_off` 8-15 cm: M240 IRNV, MG4/Type 88 Thor, SCAR-H SV PKA and
    Thor).
- The game's power is 0.685 of the catalog's nominal power on every fixed combat optic: ACOG and PSO-1 2.74 against 4,
  PKA, M145 and Prismatic 2.35 against 3.4, CL6X 4.08 against 6, PKS-07 4.78 against 7. That is how the game's zoom FOV turns
  into power, not a fault: the glass shows the game's. Not on that ratio:
  - Ballistic Scope 26.4 against 14, and VisionKing 13.6 against 8 (both higher);
  - VariableZoom 1.0 (its first zoom step?). Check before trusting the variable-zoom record (O6).
- Reflex sights: 213 of 278 takes showed the mod's dot in at least one eye.

**Grips.**
- Measured only on the CBJ-MS through the M1014 (24 grips): every grip read as its kind, the off hand on the game's spot
  (0.0 cm), `on_grip=1`.
- From the QBS-09 on, the grip checks came back empty (187 grips **not measured** in that run). The `arms` support line had
  gained `sprint=` before `along_now=` (2026-12-13), which the tool's regex did not expect; fixed. The run's relative
  output folder also lost every picture (the pipe's `shot` wrote nothing, with no error back).
- Rerun with the fixed parser (2026-12-14 06:20, `re/dumps/attachment_survey_grips`): all 187 grips on the 32 guns are held
  (`on_grip=1 held=1`) with the drawn off hand on the game's own spot, at most 0.1 cm off. Read as vertical 94, stubby
  62, angled 31 (Ergo and Folding count as vertical, Potato as stubby). So every crate grip (211) passes.

**Accessories (first-person light count given / after the toggle).**
- These toggle as expected (1 / 0): Flashlight, GreenLaser, TargetPointer, TriBeam.
- PEQ15 stays 1 / 1 (the toggle changes its mode, not off: check its modes).
- Tactical_Light gives no first-person light: -1 on 34 guns, 0 / 0 on 13. A fault (A5).
- Storm: -1 on the five bolt guns.
- CantedIronSights: no light, as expected.
- The picture-change measure failed with the pictures (same relative-folder cause).

## Long scopes: the black screen (2026-12-14, monitor, Release, Shanghai)

Owner: "the longer scopes, the one that generally covers you with a black screen such as the IRNV, 8x". Method: give the
gun and sight, let the game aim once (`ads_trigger 1`, LT held 3 s; `gunlook` last_eye_from_optic), hold the left eye on
that point with the fake gun hand and take `eyeshot`s there and 4 / 7 cm nearer the optic. With `ads_trigger 0` and
`sight_ads 1` (the owner's ini) the game never aimed during any of it (`scope` aiming=0): BF4's flat sniper overlay was
not the black screen.

- **IRNV and ATN Thor: their zoom model is a black card** round a small hole (CZ-805, M416, SRS alike). The mod drew it
  (`sight_zoom_mesh`) because the catalog did not mark them `zoom_card`, as it does the rifle scopes; with `sight_zoom_mesh 0`
  the hip model and the world came back. Now both are `zoom_card` (measured): the hip model is drawn, the vision picture
  in its glass and the room round it. Their reticle capture fails (`reticle_capture ... failed=`, one 6-index quad read and
  rejected), so the glass shows no reticle yet; it showed none before either.
- **The M98B's 8x had a dark glass**: its aim camera sits 18 cm above the scope bone, (0, 0.180, -0.366), outside
  `ads_eye_behind_optic`'s 16 cm, so the sample was never taken (`ads_sight=0`) and the fallback line missed the scope.
  The window is now 22 cm (unit test); after it `ads_sight=1` and the glass shows the 5.4x picture and the mil-dots.
- **Rifle scopes' rear lens** (SRS, from the hip model's outer silhouette at two eye distances): Rifle_Scope ~10.5 cm ahead
  of the game's eye point (outer radius ~2 cm), VisionKing ~11, Ballistic ~12, PKS-07 ~12, CL6X ~18.5 cm. The game's eye
  point is thus about a real scope's eye relief behind the rear lens, where the stand-in exit pupil already sits. Nearer
  than the rear lens the eye is inside the tube: the depth-clamped tube wall is black round a small picture (no real eye
  gets there; a headset can).
- The eyepiece finder never runs on these (`dispatches=0`): it hooks the optic's lens draws, and a closed hip model has
  none on the line (`lens_draws=0`); pipe `depthprobe optic` waits for the same draw and never writes.
- Open: the M39's IRNV draws no body at the hip (only the green disc over the rail); the SRS and CZ-805 IRNV do.
- Pitfall: a fake-hand test re-sending `pad ... 0200` while a 4 s LT pad hold is running sometimes drops the gun to the
  sling; check `eye valid off=` (cm, not 0.000) before reading a shot.

## Long scopes: where the picture sits (2026-12-14, monitor, Release, Shanghai)

Owner: the magnified picture "placed very much ahead of the scope". Scopes without a measured eyepiece put their picture
disc at the 14.8 cm / 2 cm stand-in ahead of the game's aim camera. **Parallax test**: the eye 1.5 cm beside the line, the
picture compared at two depths (`optic_picture_forward`): only at the lens's depth does it stay centred in the housing's ring.

- **The rear lens belongs to the gun**: SRS 8x 10 cm ahead of its aim camera (silhouette fit 10.5, housing radius 2.0 cm;
  the picture at 10 cm / 1.6 cm fits); the M98B's 8x, the SV-98's VisionKing and the CZ-805 IRNV fit the 14.8 cm stand-in
  (at 9-10 cm they float nearer than the ring). A rule from the eye relief (aim camera = exit pupil) fits the SRS only.
  Now `weapon::eyepiece_for(record, gun)`: a per-gun table (`gun_eyepieces`, the SRS's), then the catalog, then the stand-in.
  A known eyepiece is drawn as the depth-tested disc (O3), so the housing covers the picture's edge.
- **Open glass on a closed scope**: with the eye 2-5 cm behind the SRS's aim camera its front-lens draws lie on the line for
  15 renders, `open_glass` was set for the optic and its picture went dark for the rest of the session (exit 1782/1754).
  A `zoom_card` optic is never taken for open glass now.
- **The finder cannot measure closed scopes yet** (tried and reverted): it needs the eye 2-25 cm behind the aim camera;
  its request made at a lens draw put the eye 5-10 cm off the place the compose sees (pipe `optic` `model eye` vs the
  request's eye in its frame), and a depth copy kept from the lens draws was always older than 50 ms at the picture's
  compose, or labelled with the other eye: the hip model's lens draws do not fall inside their eye render's window in the
  pair rendering. The depth bound at compose time is the HUD's (no gun): 3 readings there found nothing.
- Pitfall (scratch scripts): PowerShell variables are case-insensitive: `$back` and a parameter `$Back` are one variable;
  a placement script put the eye 41 cm behind the aim point ("behind=0.413") until renamed. `free_hands 0` / `use_reach 0`
  live keep the gun from dropping during long fake-hand holds (restore both).

## The reticle beside the housing (#185, 2026-12-14, monitor, Release, Shanghai, M416)

The game's reticle quad (the lens quad the mod's `lens_reticle` shader draws the reticle on) **is not on the glass**: it lies
farther down the gun and lines up with the window only as seen from the game's own camera. From an eye a few cm beside the
sight line it shifts toward the barrel's end and partly past the housing (ACOG, EOTech, RX01: `glassdebug 3` paints the quads
magenta, `eyeshot` from 3-4 cm aside). The shader draws the reticle wherever the sight line's direction falls on the quad, so
it showed outside the housing near the muzzle: the owner's report.

Fix: a pixel counts only where its ray passes through the optic's opening, a disc around the sight line (the game's eye
point, `points.sight_eye`) at the opening's plane: a scope's eyepiece (`optic_eyepiece_now`, known only), else a reflex
sight's window at the optic bone (Wep_Scope1, 20 cm ahead of the M416's eye point for the RX01) with
`weapon::reticle_window_for`. Measured with rings every 5 mm at that plane (pipe `reticlewindow <radius> <ring step>` with
`glassdebug 3`; `reticlewindow -1` turns the limit off for comparison): EOTech window 10 x 13 mm, RX01 10-11 mm; the
stray part beside the housing lay beyond 15 mm. Radii 14 mm (holo) and 12 mm (red dots); the housing covers the margin.
The glass mask (`mask`) is limited the same way, so a magnified optic's picture never spreads past its eyepiece.
Not limited: scopes without a known eyepiece (rifle scopes, IRNV, Thor) and red dots without an optic bone.
