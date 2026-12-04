# Changelog

Each release's section is also its GitHub release notes. Headset checks still open are listed in
[docs/HEADSET-TESTS.md](docs/HEADSET-TESTS.md) by ID.

## Unreleased

- **Armory attachments (#80):** pick each crate gun's scope, flip magnifier and accessory on the panel, only from what
  that gun has.
- **Empty hands** turn on all three axes (Body > Hands: wrist turn, turn sideways, tilt); the defaults are the
  owner's headset-tuned hold.
- **New defaults** from the owner's headset settings: cutscenes in 3D with your own hands, left-stick driving, a
  smaller reticle, a lighter comfort vignette, the HUD and hit markers closer, the knife on the chest re-placed,
  no stream view in the game window, Low-spec vignette off.
- Foveated rendering is now called **Low-spec vignette** on the panel (the ini key stays `foveation`).
- README: recommended video settings (no anti-aliasing).

## 0.2.0 (2026-12-01)

Four weeks of work since 0.1.0: optics you look through, most guns reloaded by hand the way the real gun works,
ladders climbed with your hands, driving, and a cleaner settings panel.

### Works as intended

- **Magnifiers and 4x scopes.** The picture is in the optic's own glass, at the optic's own zoom, with the game's own
  reticle (the ACOG's chevron and range ladder, the magnifier flipped in front of a red dot or holo). Red dots and
  holographic sights show their dot; iron sights and holos no longer show a red square.
- **Most weapons, by hand.** Every crate gun can be fired and reloaded with your hands:
  - Charging handles, measured per gun; the FAMAS, AK-12, P90, G36C and QBB-95 from either side, as on the real guns.
  - Bolt actions in their four real steps.
  - Pump shotguns shell by shell, the pump worked by the holding hand.
  - Belt-fed machine guns: lift the feed cover, lay the belt.
  - The MP-412 REX revolver: swing the cylinder out, tip it, load it with a speedloader, flick it shut.
  - Magazines pulled out by hand on guns without a release button (P90, AK 5C and the paddle-release guns).
  - Each gun's magazine taken where the game's own hand takes it.
  - Foregrips held where the game holds them, and pistols with both hands.
- **The game's own reload sounds** for every gun.

### Known limits

- **8x and stronger sniper scopes** do not work as intended yet.
- **Hand poses still need calibration:** how the hands sit on handguards, magazines, charging handles and grips is close
  but not right on every gun.

### Being tested (new, not yet confirmed in the headset)

- **Ladders by hand (#134).** Reach out, squeeze a rung and pull it down to climb, push it up to climb down, hand over
  hand. Let go with both hands and you hang; at the top you climb over the edge, at the bottom you step off. From the top:
  kneel at the edge and squeeze the ladder's hooks to step back onto it. Headset checks CLIMB-1 to CLIMB-3.
- Everything else marked `open` or `retest` in the headset checks.

### New since 0.1.0

**Weapons and hands**
- Optics in the glass (#137-#140), the RX01 red dot recognised (#143), the flashlight and the laser's dot where the gun
  points, also with your head turned (#92).
- One-handed rifles kick far harder than two-handed ones (#60); grip lock on the magazine rail; a magazine you let go flies
  and lands on the real ground (#61).
- Grenades: pull the pin, the throw follows your hand (#85); the C4 pack in your hand; the knife and a grenade drawn on
  your chest, placeable on the panel (#151).
- An own weapon crate on the VR panel: any gun into a slot without the game's menu (#80); grab zones tunable per gun.
- The game's unarmed item counts as no gun: both hands are yours (#136).

**Body and view**
- Legs and torso shown (#147); the forearm shares a wrist's turn.
- The 3D view held through short tracking gaps instead of dropping to a flat screen (`stereo_hold_ms`).
- Scripted scenes with a weapon are aimed the game's way (#133).

**Driving**
- Drive with a steering wheel in your hands (default) or the left stick.

**Settings and controls**
- VR features are always on; the panel keeps only real choices (#150). HUD element placement offsets (#156).
- Inputs still held after a system menu are released (#72), and after a death (#73).
- A notice when BF4's own menus need its window in front.

## 0.1.0 (2026-11-03)

First release: both eyes from one game frame with head tracking, the HUD on its own layer, arms on the controllers,
two-handed grip, free hands, holsters, physical reloads and grenades, melee, using objects by reaching, the in-VR
settings panel and the desktop launcher.
