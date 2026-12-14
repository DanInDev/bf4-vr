<p align="center">
  <img src="docs/img/banner.jpg" alt="BF4-VR: the Battlefield 4 campaign in VR" width="100%">
</p>

<p align="center">
  <b>Play the Battlefield 4 single-player campaign in virtual reality</b><br>
  Full head tracking, a picture for each eye, and the gun in your own hands.
</p>

<p align="center">
  <a href="CHANGELOG.md"><img alt="Version 0.2.0" src="https://img.shields.io/badge/version-0.2.0-f5871f"></a>
  <img alt="Platform: Windows" src="https://img.shields.io/badge/platform-Windows%2010%2F11-2b3035">
  <img alt="Headset: Meta Quest 3" src="https://img.shields.io/badge/headset-Meta%20Quest%203-2b3035">
  <img alt="Campaign only" src="https://img.shields.io/badge/mode-campaign%20only-2b3035">
  <a href="https://ko-fi.com/danindev"><img alt="Support on Ko-fi" src="https://img.shields.io/badge/Ko--fi-support-ff5e5b?logo=ko-fi&logoColor=white"></a>
</p>

---

## About

BF4-VR is a fan-made mod that turns the Battlefield 4 campaign into a VR game. You look around with your head,
aim with the controller in your hand, reload by grabbing a magazine and draw weapons from your hips and back.
Menus, loading screens and cutscenes appear on a large virtual screen that you point at with a laser.

Currently only tested on a Meta Quest 3 through Steam Link and SteamVR. Requries a valid copy of Battlefield 4 on PC.

## Features
**Gameplay trailer**

[![BF4-VR gameplay trailer](https://img.youtube.com/vi/q4n2ddnZFJ8/maxresdefault.jpg)](https://www.youtube.com/watch?v=q4n2ddnZFJ8)

**See it in VR**
- Both eyes rendered from the same game frame, with head tracking, leaning and peeking.
- A flat virtual screen for menus, loading screens and cutscenes, with a laser pointer for the menus.
- The HUD on its own layer: the minimap on your forearm, the ammo counter beside the gun, and each element
  switchable on or off.

**Your hands**
- Arms follow the controllers and hold the gun; shots leave the barrel where it points.
- Two-handed grip, free hands, and holsters on your body for weapon swaps.
- Physical reloads, grenades with a pin to pull, melee and using objects by reaching for them.
- Controller rumble that follows the game.

**Comfort and setup**
- Snap or smooth turning, crouching from the stick or by really crouching, and a T-pose body calibration.
- An in-VR settings panel, plus a desktop launcher for installing, configuring and starting.
- Every button can be remapped.

## Screenshots

<p align="center">
  <img src="docs/img/showcase/slideshow.webp" alt="A slideshow of headset captures from the Baku level: aiming through the holographic sight over a sunlit street, the skyline from a balcony, a magazine in the hand, a courtyard" width="100%">
  <br><sub>Captured in the headset, Baku (Quest 3, 2026-11-13)</sub>
</p>

<table>
  <tr>
    <td><img src="docs/img/showcase/holo-street.jpg" alt="Aiming through the holographic sight at a sunlit street, its reticle in the window"></td>
    <td><img src="docs/img/showcase/balcony-skyline.jpg" alt="Both hands on the rifle on a balcony, the city skyline and the sun ahead"></td>
    <td><img src="docs/img/showcase/street-towers.jpg" alt="The rifle at a window, the street and the towers beyond"></td>
  </tr>
  <tr>
    <td><img src="docs/img/showcase/hand-reload.jpg" alt="A new magazine in the left hand during a reload by hand"></td>
    <td><img src="docs/img/showcase/sunlit-room.jpg" alt="The rifle in both hands in a sunlit room"></td>
    <td><img src="docs/img/showcase/courtyard-holo.jpg" alt="The holographic sight raised over a courtyard, a squadmate beside"></td>
  </tr>
</table>

<p align="center">
  <img src="docs/img/showcase/settings-panel.jpg" alt="The BF4-VR settings panel inside VR, operated with a laser pointer" width="100%">
  <br><sub>Every setting is reachable from inside VR</sub>
</p>

## Status

**Very much work in progress: Most items are subject to change** The parts tested so far play in the
headset with free hands and physical gun handling, but every mission still has stretches nobody has played in
VR, or something that does not work there yet.

| Mission | In VR |
| --- | --- |
| Baku | Mostly playable. Using C4 is wonky and the helicopter at the end uses the right stick for aiming instead |
| Shanghai | Played in parts (the tower checkpoint with the weapon crate); not finished |
| South China Sea | Not tested |
| Singapore | Not tested |
| Kunlun Mountains | Not tested |
| Tashgar | Not tested |
| Suez | Not tested |

### Weapons

The 51 guns of the campaign's weapon crate and the gadgets, with what the headset has confirmed so far. The guns' data
are in [docs/weapons.md](docs/weapons.md); how each should handle in [docs/tasks/all-weapons.md](docs/tasks/all-weapons.md).

<!-- weapon-checklist:begin (tools/weapon_checklist.py) -->
🟢 implemented, fully done in VR | 🟡 usable, with gaps | ⚪ not checked in the headset yet. Every crate gun has its own handling built (the mechanism below, checked on the monitor); the mark says what the headset has confirmed.

| Class | Gun | In VR | Handling |
| --- | --- | --- | --- |
| Sidearm | MP412 Rex | 🟡 ([#132](https://github.com/DanInDev/bf4-vr/issues/132)) | cylinder, speedloader, lever, double action |
| PDW | CBJ-MS | ⚪ | box magazine, release button |
| PDW | CZ-3A1 | ⚪ | box magazine, release button |
| PDW | JS2 | ⚪ | box magazine, release button |
| PDW | MX4 | 🟡 ([#112](https://github.com/DanInDev/bf4-vr/issues/112)) | box magazine, release button |
| PDW | P90 | ⚪ | top magazine |
| PDW | PDW-R | 🟡 no red dot ([#143](https://github.com/DanInDev/bf4-vr/issues/143)) | box magazine, release button |
| PDW | PP-2000 | ⚪ | box magazine, release button |
| PDW | UMP-45 | 🟡 no red dot in its RX01 ([#143](https://github.com/DanInDev/bf4-vr/issues/143)) | box magazine |
| Shotgun | 870 MCS | ⚪ | tube, shell by shell, pump |
| Shotgun | Hawk 12G | ⚪ | box magazine, release button, pump |
| Shotgun | M1014 | ⚪ | tube, shell by shell |
| Shotgun | QBS-09 | ⚪ | tube, shell by shell |
| Shotgun | Saiga 12K | ⚪ | rock-in magazine |
| Shotgun | SPAS-12 | ⚪ | tube, shell by shell, pump |
| Shotgun | USAS-12 | ⚪ | drum, release button |
| Shotgun | UTS-15 | ⚪ | tube, shell by shell, pump |
| Carbine | A-91 | ⚪ | rock-in magazine |
| Carbine | ACE 52 CQB | 🟡 magazine in the hand ([#141](https://github.com/DanInDev/bf4-vr/issues/141)) | rock-in magazine |
| Carbine | AK 5C | 🟡 ([#100](https://github.com/DanInDev/bf4-vr/issues/100)) | box magazine, release button |
| Carbine | G36C | ⚪ | box magazine |
| Carbine | M4 | ⚪ | box magazine, release button |
| Carbine | SG553 | ⚪ | box magazine |
| Assault rifle | AEK-971 | ⚪ | rock-in magazine |
| Assault rifle | AK-12 | 🟢 | rock-in magazine |
| Assault rifle | AUG A3 | ⚪ | box magazine |
| Assault rifle | CZ-805 | ⚪ | box magazine, release button |
| Assault rifle | FAMAS | ⚪ | box magazine, release button |
| Assault rifle | M16A4 | ⚪ | box magazine, release button |
| Assault rifle | M416 | 🟡 reflex sight works | box magazine, release button |
| Assault rifle | QBZ-95-1 | ⚪ | box magazine |
| Assault rifle | SAR-21 | ⚪ | box magazine, release button |
| Assault rifle | SCAR-H | 🟡 reload and palming: retest | box magazine, release button |
| LMG | M240B | ⚪ | belt and feed cover, lever |
| LMG | M249 | ⚪ | belt and feed cover, lever |
| LMG | MG4 | ⚪ | belt and feed cover, lever |
| LMG | PKP Pecheneg | ⚪ | belt and feed cover, lever |
| LMG | QBB-95-1 | ⚪ | drum |
| LMG | Type 88 LMG | 🟡 PKA picture lost after a switch ([#164](https://github.com/DanInDev/bf4-vr/issues/164)) | belt and feed cover, lever |
| LMG | U-100 MK5 | ⚪ | box magazine, release button |
| DMR | MK11 MOD 0 | 🟡 ([#129](https://github.com/DanInDev/bf4-vr/issues/129)) | box magazine, release button |
| DMR | M39 EMR | ⚪ | rock-in magazine |
| DMR | QBU-88 | ⚪ | box magazine |
| DMR | RFB | ⚪ | rock-in magazine |
| DMR | SCAR-H SV | ⚪ | box magazine, release button |
| DMR | SVD-12 | ⚪ | rock-in magazine |
| Sniper | SRR-61 | ⚪ | box magazine, release button, bolt action |
| Sniper | FY-JS | ⚪ | box magazine, release button, bolt action |
| Sniper | M82A3 | ⚪ | box magazine, release button |
| Sniper | Scout Elite | ⚪ | box magazine, release button, bolt action |
| Sniper | SV-98 | 🟡 ([#131](https://github.com/DanInDev/bf4-vr/issues/131)) | box magazine, release button, bolt action |
| Gadget | M67 grenade | 🟡 thrown by hand; taking it from the belt is fiddly ([#84](https://github.com/DanInDev/bf4-vr/issues/84)) |  |
| Gadget | Knife | 🟡 held and stabbed by hand; the attack twirls it ([#76](https://github.com/DanInDev/bf4-vr/issues/76)) |  |
| Gadget | C4 | 🟡 placed and thrown by hand; wonky |  |
| Gadget | M320 | ⚪ reloaded by hand; headset check open |  |
<!-- weapon-checklist:end -->

Progress and plans are tracked in the [roadmap issue](https://github.com/DanInDev/bf4-vr/issues/21); headset test
results are in [docs/HEADSET-TESTS.md](docs/HEADSET-TESTS.md).

## Requirements

- Tested to work on a Windows 10 or 11 and a VR-capable PC.
- Battlefield 4 on PC through the EA app (the campaign, game build 179547).

## Getting started

<p align="center">
  <img src="docs/img/launcher.png" alt="The BF4-VR launcher: status, Start Battlefield 4, Setup and Settings tabs" width="640">
</p>

The full walk-through, with what each button changes, picture-quality tips, updating and removing, is in
**[docs/INSTALL.md](docs/INSTALL.md)**. In short:

1. **Get the mod**: the zip from the [releases page](https://github.com/DanInDev/bf4-vr/releases), or build it from
   source ([build instructions](docs/architecture/README.md#build-and-run)).
2. **Open the launcher** (`bfvr_launcher.exe`). On **Setup**, press **Set up for VR**: it installs the mod, writes
   its VR settings and sets BF4's own video settings (your normal ones are kept). **Settings** has every option,
   the same as the panel inside VR.
3. **Start SteamVR for OpenXR** I used through Steam Link.
4. Press **Start Battlefield 4** and continue your campaign. The **VR mode** switch on the Play tab goes back to
   normal play on the monitor and back again; each mode keeps its own BF4 settings.

### Recommended settings

BF4's own **Options > Video**, with VR mode on (the setup sets most of these; check them if you changed video
settings in the game):

| Setting | Recommended | Why |
| --- | --- | --- |
| Antialiasing Post | **Off** | It blurs the whole headset image |
| Antialiasing Deferred (MSAA) | **Off** | Frame time the headset needs more; the lenses soften edges anyway |
| Motion blur, weapon depth of field | **Off** | Blur that your eyes and head should make, not the game |
| Vertical sync | **Off** | The headset paces the frames |
| Resolution Scale | **100%** | Raise in steps only while the headset still holds its refresh rate |

On the mod's panel (hold **≡**):

- **Low-spec vignette** (Display > Picture, NVIDIA cards): **Off** on a strong PC. On a weaker one, Light or Medium
  renders the edges of your view blurrier, where the lens blurs them anyway, for more frame rate.
- The defaults are the developer's own tuned values (hands, HUD, knife on the chest, cutscenes in 3D); change what
  does not fit you. Calibrate your body once (Body > Calibration).

More picture-quality notes: [docs/INSTALL.md](docs/INSTALL.md#picture-quality).

> [!IMPORTANT]
> BF4-VR is for the **single-player campaign only**. It switches itself off outside the campaign, but always
> switch **VR mode** off (or use **Remove mod**) in the launcher before playing multiplayer. See [docs/SAFETY.md](docs/SAFETY.md).

## Controls

![Quest 3 controllers in BF4-VR: what each button and gesture does](docs/img/quest3-controls.svg)

### Grabbing

Grab by putting a hand into a zone and squeezing its **grip**.

![Grab zones around the body: shoulders, chest and hips](docs/img/grab-zones.svg)

Let go of a gun and it flies back to the sling at your belly (a pistol to its hip holster); grab it there again. The
off hand on the handguard, or on the magazine in the gun, holds the gun with both hands.

### Squad attack

The campaign's "engage" order (keyboard **Q** on the PC).

1. Raise your **off hand** to **eye level or above**, a little ahead of your head (a fist held over your head).
2. Squeeze that hand's **grip**: your squad attacks **what you are looking at**.

Don't want it? Switch off **Squad order by hand** on the panel (**Weapon > Hands and melee**).

### Ladders

Climb with your hands, as on a real ladder.

1. Let go of your gun (it goes to the sling), reach out to a **rung** and squeeze the **grip**: you step onto the ladder
   with your hand closed on it.
2. **Pull the rung down** to climb up, **push it up** to climb down; take the next rung with the other hand and let go of
   the first, hand over hand.
3. Let go with both hands and you hang where you are. At the top, keep pushing the top rung down and you climb over the
   edge; at the bottom you step off onto the ground.
4. To climb down from the top, kneel at the edge and squeeze a grip on the ladder's **hooks** (or the top of its rails):
   you step back over the edge onto the ladder, your hand on it.

With no hand on a rung the **left stick** climbs as before.

### Driving

By default you drive with the **left stick**, and the view rides with the car. A **steering wheel** in front of you
is the other choice.

| Control | Left stick (default) | Steering wheel |
| --- | --- | --- |
| Steer | **Left stick** sideways | Squeeze **both grips** to hold the wheel, then turn it |
| Throttle | **Left stick** forward | **Right trigger** |
| Brake / reverse | **Left stick** back | **Left trigger** |

To drive with the wheel, set **Drive with** to **Steering wheel** on the panel (**Controls > Driving**); let go of it
and the left stick still drives. **Wheel turn for full lock** sets how far the wheel turns (less is quicker steering).

**Getting out:** reach a hand out to your side, as if for the door (or the boat's side), and hold its **grip** for half
a second, or hold the **left X** (in a vehicle the left X gets out instead of opening the game menu; the left menu
button still pauses).

### Settings and remapping

Hold the **left menu button (≡)** for the settings panel inside VR. Its **Help** page has short how-tos for everything
above. Buttons can be remapped on its **Controls**
page or in the launcher, with presets such as "Jump on B, reload on A". The full controller mapping for menus is
in the [technical notes](docs/architecture/README.md#controller-mapping-in-menus-theater-mode).

### The game's menus need BF4 in front

The laser points at the game's own menus (main menu, pause menu, weapon crate, gadget stash) only reliably while
the **BF4 window is the active window on the PC**. If you clicked another window (Steam, a browser), the menus may
show the cursor but ignore the clicks; the headset then says "Click the BF4 window on the PC". Click once into the
BF4 window, or start the game and leave the PC alone before putting the headset on. The VR settings panel works
either way.

## Support the battle

Enjoying the fight? You can [call in a supply drop on Ko-fi](https://ko-fi.com/danindev). The mod stays free.

## For developers

The technical side lives in **[docs/architecture/](docs/architecture/README.md)**: how the mod is built, how it
works with the Frostbite engine, the reverse-engineering notes, the tools and the development loop. Read
[docs/SAFETY.md](docs/SAFETY.md) before running anything. Development happens on the `dev` branch; `main` holds
the released versions. Pull requests go to `dev` ([CONTRIBUTING.md](CONTRIBUTING.md)).

## Credits

- **[BF3 VR: The Great Destroyer](https://github.com/criminalvictory/Battlefield-3-VR-The-Great-Destroyer)**, a
  Battlefield 3 campaign VR mod on the same Frostbite generation, has helped with many of this mod's problems,
  among them the muzzle flashes, the physics of loose objects, and the scopes and sights; its maintainer allows
  its code and setup to be reused. Where code or a design comes from it, the comment and the note name the file.
- **[Overlord](https://github.com/Aeka0/Overlord)** set the bar for the skeleton, weapon handling and interactions
  (studied for its design only).

## Licence

The mod's code is under the [MIT licence](LICENSE): use it, change it and build on it however you like, keeping
the copyright notice. Credit is welcome, and so is any other Frostbite mod using it as a reference. The licence
covers this project's own code only, not the game or its files.

## Disclaimer

BF4-VR is a fan project. It is not affiliated with or endorsed by Electronic Arts or DICE. Battlefield is a
trademark of Electronic Arts. You need your own copy of Battlefield 4; the mod ships only its own code and
contains no game files.
