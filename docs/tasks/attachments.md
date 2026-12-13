# Task brief: one attachment architecture (campaign first, multiplayer next)

Written 2026-12-13 during the crate attachment survey (`tools/attachment_survey.py`). Read `CLAUDE.md`,
`docs/tasks/optics-architecture.md` (the optic catalog and model this extends), `docs/tasks/all-weapons.md` (the per-gun
handling) and `re/notes/weapon.md` ("Foregrips", "Flashlight and laser at the drawn gun", "The weapon crate and unlocks").

## Goal (owner, 2026-12-13)

Every attachment works as the real one on every gun: the sight shows right, lasers, lights and the magnifier switch, the
off hand holds the grip the gun carries. The campaign's 51 crate guns and their attachment combinations are the
foundation; the architecture must take **multiplayer's attachment changes** without new per-gun work: a player swaps a
scope or a grip in the loadout screen, the server spawns the gun with that kit, and the mod handles it.

## The rule: the game's kit decides, the mod's records say what each part does

1. **The kit comes from the game.** A spawned gun carries its attachments as a tree of unlock assets in the soldier's
   weapons component (`weapon/sight_state`: +0x120 + 0xC0 x slot, the tree at +0x20). The mod reads that tree and nothing
   else to learn what is mounted. It never keeps its own idea of a gun's kit: in multiplayer the loadout and the server
   decide, in the campaign the crate, `givegun` or the Armory panel. Whatever the source, the tree is the truth.
2. **One record per attachment type, never per gun.** An unlock name is `U_<gun>_<part>`; the part decides the record
   (`U_M416_Foregrip_Angled` and `U_UMP45_Foregrip_Angled` are the same angled grip). A record says what the part does
   in VR. A gun the mod has never seen works with every part it knows; a new part is one record.
3. **Where a part sits on a gun is measured from that gun's model and the game's animation, never tabled.** The game
   already places everything: the optic's sight line (zoom levels, lens draws), the off hand on a grip
   (`IK_Joint_LeftHand` and the game's own hand animation), the light at its bone. The mod reads those places.
4. **The Armory panel only chooses a kit** and gives it (`own_crate`); it does not take part in handling.

## Slots and records

| Slot | Parts (BF4 names) | Record says | Built |
| --- | --- | --- | --- |
| Optic | RX01, Coyotee, Kobra, PK-AS, EOTech, TruBrite, HD-33, Mini; CP1_Prismatic, M145, PKA, ACOG, PSO-1, Compact4X, CL6X, VisionKing, VariableZoom, Hunter, Ballistic_Scope, Rifle_Scope, PKS-07; IRNV, ATN_Thor | kind, power, eyepiece, glass, vision (day, night, thermal) | `weapon/optic_catalog` (O1-O6) |
| Secondary optic | Magnifier (flips behind a red dot), CantedIronSights | power when flipped, the sight type the game switches to | magnifier: optic catalog; canted: sight type only |
| Underbarrel | Foregrip_Vertical, _Folding, _Ergo, _Angled, _Stubby, _Potato; Bipod; the launchers and underslung shotguns (40mm_*, 12g_*) | how the off hand holds it (fist round a post, palm on the angled face, fist round the ball); bipod: deploys on a surface; launcher: its own trigger and reload | grips: `weapon/foregrip` (three kinds); bipod: counted as no grip; launchers: not built |
| Rail accessory | Flashlight, Tactical_Light, GreenLaser, TargetPointer, TriBeam, PEQ15, PistolCombo, Storm (rangefinder) | light, laser, both; modes the toggle cycles; the first-person light it makes | lights and lasers are the game's own entities drawn at the drawn gun (`stereo/first_person_lights`); the toggle is the game's |
| Muzzle | Silencer, R-II_Silencer, PBS-4, Compensator, MuzzleBrake, Flash_Suppressor | nothing in the hands; the game's sound and flash | nothing needed |
| Barrel | HeavyBarrel | nothing in the hands | nothing needed |

The records stay where each slot's code lives (`optic_catalog`, `foregrip`, the accessory list), joined by one entry
point, `weapon/attachment_kit`:

- `classify_attachment(unlock name)` -> slot, kind and key (and the optic record for an optic), for any part, from the
  part after the gun's name. Unknown parts come back as `slot::unknown` with their name, so a census lists them.
- `read_kit(names)` -> the kit: the optic, the secondary optic, the grip kind, the rail accessory, the bipod, the muzzle,
  and every unknown part. Engine-free; `sight_state` feeds it the tree's names.

The Armory's key table (`weapon/armory`: "acog", "angled", "flashlight") becomes the keys of these records, so the
panel, the survey and the handling speak one vocabulary.

## Multiplayer: what changes and what does not

- **Unchanged:** the records, the kit reading, the handling. A kit change in the loadout is a new tree on the next spawn
  (or a respawn with the gun swapped); the mod reads it like any other.
- **New:** where a server lets a player swap parts mid-life (none in BF4's own modes: the loadout applies at spawn),
  `sight_state` already rereads the tree every 0.5 s and on a slot change. The Armory panel is a campaign tool and stays
  off in multiplayer; the game's own loadout screen is the chooser there (a VR pointer on it: `ui/` pointer work).
- **The asset classes:** attachments are `BFUnlockAsset` (vtable `0x141C46540`) or its base `UnlockAsset`
  (`0x141D98A50`): grips, barrels and some optics are the base. Every search of attachments walks both
  (`own_crate`: `unlockfind`, `givegun`). A multiplayer level loads only the parts of the loadouts in play: the records
  never assume a part is loaded.

## The survey: the campaign as the foundation

`tools/attachment_survey.py` gives every crate gun after the REX each of its parts alone (grips, optics, the magnifier
behind a red dot, accessories) and checks:
- **Optic:** the optic is recognised (`sightstate`), the sighting eye is brought onto its sight line by the fake hands,
  a magnified optic composes its picture in the glass within 1.5 s, and a crop of the eye's view round its centre;
- **Magnifier:** folded 1x, flipped its power and a picture in the glass;
- **Grip:** the kind it is read as, and the drawn off hand against the game's own animated hand for that grip (gun
  axes, must be within 2 cm), plus the game's hand per grip (does the game change its hold between grips);
- **Accessory:** the first-person light census before and after the toggle (`fplight census`), and the lit and laser
  pixels between the two pictures (gun turned 30 degrees right at the curtain).
Its findings go into `re/notes/weapon.md` "The crate attachment survey" and the faults become issues, one per record
or per mechanism (never one per gun: a fault is a gap in a record or in the code that reads it).

## Work order

| Step | What | Check |
| --- | --- | --- |
| A1 | Grips and barrels findable: the `UnlockAsset` class in `unlockfind` and `givegun` | done 2026-12-13: the M416 takes every grip; `foregrip` reads each kind; off hand 0.1 cm from the game's |
| A2 | The survey over the 50 guns after the REX | `survey.json`, the fault list in the note |
| A3 | Armory grip row (`crate_<slot>_grip`), each gun's grips | done 2026-12-13: grips from `unlockfind <prefix>Foregrip`/`Bipod` (41 guns; SPAS-12 none, USAS-12 ergo); live: the M416 given angled, then potato, from the setting (GUN-63) |
| A4 | `weapon/attachment_kit`: one classifier for every slot, `read_kit` from the names; `sightstate` prints the kit (`kit optic=... grip=... rail=... unknown=...`); next, the handling reads the kit instead of its own classifiers | built 2026-12-13: `tests/attachment_kit_test.cpp` (every M416 part); live: the kit line on the crate guns |
| A5 | Records for what the survey finds missing (accessory modes, the tactical light, IRNV/FLIR in the glass, unknown optics such as LS06) | per fault, the survey's check for that part |
| A6 | Bipod: deploy on a surface under the drawn gun, the game's own bipod state | monitor: the gun rests, the shots steady; headset row |
| A7 | Underslung launchers and shotguns (M320, M26 on rifles): their own trigger, reload and sight | separate brief when started |
