# Optics: the catalog and the optic model

Every sight the mod knows, one record per optic (not per gun), with what is measured about it and what is still assumed
or open. Plan and work order: `docs/tasks/optics-architecture.md` (#168). Code: `src/weapon/optic_catalog.cpp` (the
records), `src/stereo/optic_model.cpp` (how light comes through), the glass in `src/stereo/eye_pass.cpp` (`ps_glass`).

## How an optic is shown (O2, 2026-12-04)

A magnifying optic passes the world at slope / power through its **exit pupil**, a small disc at the game's eye point on
the sight line (where the game's own aim puts the eye). A ray from the eye at slope `s` off the line shows the world when
it crosses that disc (`|eye offset + s * distance back| < exit pupil`) and lies inside the field stop. So, as through a
real scope, the picture grows from a bright spot as the eye comes up behind the sight, narrows to a tunnel too far back or
pressed in, and shows a dark crescent off to the side. Nothing switches: the scope picture is rendered from 2 cm before any
light could come through (`optic_model::reach`), and the glass shows dark until then.

- **Exit pupil:** the record's (the real optic's class: objective / power) with the setting `scope_eye_box` (cm, default
  1.5) as its floor, because a head in a headset is never held to a few millimetres.
- **Field stop:** Great Destroyer's 0.38 (slope) for every optic until measured.
- **The glass:** the game's own lens draws on the sight line, remembered by their identity once seen on the line for 5
  renders (`lens_math::remember_glass`), so the glass is still found when the eye comes from the side. Where none is
  found (the M39's ACOG and the AUG's magnifier in the Prologue: their lens draws barely reach the screen there) a
  **virtual eyepiece**: a disc square to the line at the record's eyepiece (14.8 cm ahead and 2 cm across while open),
  see-through where no light comes through.

Pipe `optic` reports the held optic's record, the eye in its frame (`off`, `behind`), `reach`, and the glass counters
(`light_on_line`, `dark`, `remembered`, `exit`). The sweep script of 2026-12-04 (the eye brought in along the line, on a
diagonal and sideways, `optic` and `eyeshot2` at each step) is the check for a new optic.

## Status (what the census still has to fill)

- **Power:** the game's zoom data gives it live for every optic (#138); the catalog's column is the fallback.
- **Eyepiece:** measured for the magnifier only (AK-12, 2026-11-04). Open for every other optic: the virtual eyepiece
  uses the stand-in and does not sit on the real eyepiece (the M39's ACOG: the disc slides off it as the eye moves).
  The census (O1) is to measure it per optic from the lens draws' geometry or a parallax sweep.
- **Exit pupils** are assumed from the optic's class, never measured (there is nothing in the game to measure).

<!-- optic catalog: tools/optics_doc.py -->
| Optic | Kind | Power (nominal) | Campaign zoom data | Field | Exit pupil mm | Eyepiece cm ahead / radius | Glass in the eye render | Evidence |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Magnifier (`magnifier`) | magnifier | 1.73 (measured) | 1.73 | 0.38 | 7 | 14.8 / 1.45 (measured) | its own lens draws, 3 on the line (CZ-805 + EOTech, Shanghai); none found in the Prologue (AUG, 2026-12-04) (measured) | power: CZ-805 and AUG, Shanghai 2026-11-19 (#138); eyepiece: AK-12 housing in ADS, 14.8 cm ahead, rear opening 1.45 cm (2026-11-04) |
| PK-AS (`pkas`) | reflex | 1 (measured) | 1 | 0.38 | 60 | - | a 6-index reticle quad among its blended draws (measured) | CZ-805, Shanghai 2026-11-19 (#137, #138); black at the hip |
| EOTech (`eotech`) | reflex, clear at the hip | 1 (measured) | 1 | 0.38 | 60 | - | 150 @5991, 18 @6471 blended (measured) | CZ-805 and SCAR-H, Shanghai and Baku (#137, #138) |
| Holo (`holo`) | reflex, clear at the hip | 1 (assumed) | - | 0.38 | 60 | - | - (open) | - |
| Kobra (`kobra`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - (open) | name in Shanghai's unlocks (#165) |
| RX01 (`rx01`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - (open) | BF4's Reflex (RDS): the crate UMP-45's (2026-11-21) |
| RDS (`rds`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - (open) | - |
| Reflex (`reflex`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - (open) | - |
| Coyotee (`coyote`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - (open) | BF4 spells it Coyotee (#165) |
| HD-33 (`hd33`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - (open) | - |
| Mini (`mini`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - (open) | - |
| TruBrite (`trubrite`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - (open) | the Armory's lists (2026-11-25) |
| ACOG (`acog`) | magnified | 4 (assumed) | 2.74 | 0.38 | 8 | - | a 30-index glass disc, lit and additive, 2-3 draws on the line (measured) | power: CZ-805 and AUG, Shanghai 2026-11-19 (#138); glass: CZ-805 (#137, #139); reticle: bars and chevron (2026-11-24) |
| PSO-1 (`pso`) | magnified | 4 (assumed) | - | 0.38 | 6 | - | - (open) | reticle: rangefinder and chevron (SV-98, Shanghai 2026-11-24) |
| PKA (`pka`) | magnified | 3.4 (assumed) | - | 0.38 | 8 | - | 28 pixels on the line (Type 88) (measured) | Type 88, Shanghai 2026-11-25 and Prologue 2026-12-04 (the stray tests) |
| CP1_Prismatic (`prisma`) | magnified | 3.4 (assumed) | - | 0.38 | 8 | - | - (open) | - |
| M145 (`m145`) | magnified | 3.4 (assumed) | - | 0.38 | 8 | - | - (open) | - |
| JGM-4 (`jgm4`) | magnified | 4 (assumed) | - | 0.38 | 8 | - | - (open) | - |
| Compact4X (`compact4x`) | magnified | 4 (assumed) | - | 0.38 | 8 | - | - (open) | #165: both spellings |
| PKS-07 (`pks`) | magnified | 7 (assumed) | - | 0.38 | 4.2 | - | - (open) | SV-98, Shanghai 2026-11-25 (#165): chevrons and scale in the eyepiece |
| CL6X (`cl6x`) | magnified | 6 (assumed) | 4.08 | 0.38 | 5 | - | - (open) | power: SRS, Shanghai 2026-11-19 (#138) |
| VisionKing (`visionking`) | magnified | 8 (assumed) | - | 0.38 | 5 | - | - (open) | - |
| VariableZoom (`variablezoom`) | magnified | 8 (assumed) | - | 0.38 | 5 | - | - (open) | O6: more than one power |
| Hunter (`hunter`) | magnified | 6 (assumed) | - | 0.38 | 5 | - | - (open) | - |
| Ballistic_Scope (`ballistic`) | magnified | 14 (assumed) | - | 0.38 | 3 | - | - (open) | reticle: fine crosshair (SRS, Shanghai 2026-11-24) |
| Rifle_Scope (`scope`) | magnified | 6 (assumed) | 5.45 | 0.38 | 5 | - | hip model: closed eyepiece, 3 lens draws ahead of it, none on the line (virtual eyepiece) (measured) | SRS, Shanghai 2026-11-19 (#138, #139); reticle: mil-dot crosshair (2026-11-24) |
| IRNV (`irnv`) | none | 1 (measured) | 1 | 0.38 | 8 | - | a 6-index additive quad (measured) | CZ-805, Shanghai (#137, #165): the game's aim turns the whole view green |
| ATN_Thor (`atnthor`) | none | 1 (assumed) | - | 0.38 | 8 | - | - (open) | thermal; also spelled ATN-Thor (#165) |
<!-- end of optic catalog -->

## Findings on the way (2026-12-04, Prologue)

- With the game's own aim on, BF4 draws the M39's ACOG eyepiece (zoom model) as a magnifying lens of its own: the glass
  shows the scene behind it enlarged, inside the housing. Not used yet; it may be the cheapest picture with the right
  parallax for a reflex-like optic.
- `ps_glass` once failed to compile (`pass` is an HLSL keyword): the lens pipeline is then off for the whole session and
  `optic` shows `exit=` at the pipeline check. Shaders compile at run time; the gate does not catch it.
