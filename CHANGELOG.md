# Changelog

Each release's section is also its GitHub release notes. Headset checks still open are listed in
[docs/HEADSET-TESTS.md](docs/HEADSET-TESTS.md) by ID.

## Unreleased

- **Reticles stay in their sight's glass** (#185): looking along the side of the gun, a red dot's, holo's or scope's reticle
  no longer shows beside the housing toward the barrel's end; it is seen only through the window or the eyepiece.
- **The SRS's 8x scope shows its picture in its own glass**, not 4-5 cm in front of it; a closed scope no longer loses its
  picture when your eye comes a little behind the aim point (it was taken for an open lens).
- **Night-vision and thermal sights (IRNV, ATN Thor) no longer black out the view**: held to the eye they showed the game's
  aim card, black everywhere but a hole; now the real sight is drawn, the green or white-hot picture in its own glass and
  the world round it as normal.
- **Scopes whose aim point sits high above the gun (the M98B's 8x)** get their sight line from the game: their glass was
  dark, now it shows the magnified picture and reticle.

## 0.3.0 (2026-12-14)

Two weeks since 0.2.0. Most important: **the mod runs on the current BF4 (1.8.2.48785)** and **you can move in the Steam
version**; both stopped many of you from playing (#167, #175, #176, #183, #184). If 0.2.0 did not work for you, try this one.

### Fixes that let you play

- **The BF4 update of 2026-12** (1.8.2.48785): every hook is now found by its byte pattern, so the mod runs on the
  current game and on the old one.
- **Movement with the Steam copy** (#167): the virtual pad reaches the game whoever asks for it.
- The right eye's light flashes are gone; the right stick no longer looks around after a stance change.
- The first magnified raise no longer freezes the game.

### New

- **Help page** on the panel, with short how-tos; a tip pops up the first time you need one (e.g. in your first vehicle).
- **Getting out of a vehicle:** reach a hand out to the side and hold its grip, or hold the left Y (#180).
- **A gun you let go flies to its sling** (a pistol to its hip) instead of falling (#171).
- **Armory:** pick each crate gun's scope, flip magnifier, grip and accessory on the panel (#80).
- **Sound page:** hear each reload sound, the mod's and the gun's own, side by side.
- **Sight picture tuning** (Weapon page): move and size a magnified sight's picture by hand.
- Rifle scopes show the real scope with its own crosshair instead of a black card; night vision and thermal only in
  their own glass (#166); the RX01 red dot is recognised (#143).

### Better handling

- Optics: the picture fades in like a real scope's, sits at the eyepiece, and stays whole with your eye pressed to it.
- The off hand on a seated magazine holds the gun firmly; it stays on the handguard while sprinting.
- Thin SMG magazines, the P90's top magazine and short PDWs are held as the real guns are.
- Grenades: a larger pin zone, and the free hand can take one while the other holds the gun (#182).
- The knife stays still in the hand through the attack (#76); the REX keeps its frame open until reloaded.
- Each magazine kind leaves the gun at its own speed (#157).
- Empty hands turn on all three axes; the owner's headset settings are the new defaults; lens flares are off.

Still open headset checks: [docs/HEADSET-TESTS.md](docs/HEADSET-TESTS.md).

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
