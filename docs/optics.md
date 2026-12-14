# Optics: the catalog and the optic model

Every sight the mod knows, one record per optic (not per gun), with what is measured about it and what is still assumed
or open. Plan and work order: `docs/tasks/optics-architecture.md` (#168). Code: `src/weapon/optic_catalog.cpp` (the
records), `src/stereo/optic_model.cpp` (how light comes through), the glass in `src/stereo/eye_pass.cpp` (`ps_glass`).

## How an optic is shown (O2, 2026-12-04)

A magnifying optic passes the world at slope / power through its **exit pupil**, a small disc on the sight line the
optic's real eye relief behind its eyepiece (O4: the record's `eye_relief`, behind this gun's measured eyepiece, else the
catalog's; the game's eye point when neither is known; the M39's eye point is 10.5 cm behind its ACOG, a real ACOG's eye
relief 3.8 cm). A ray from the eye at slope `s` off the line shows the world when
it crosses that disc (`|eye offset + s * distance back| < exit pupil`) and lies inside the field stop. So, as through a
real scope, the picture grows from a bright spot as the eye comes up behind the sight, narrows to a tunnel too far back or
pressed in, and shows a dark crescent off to the side. Nothing switches: the scope picture is rendered from 2 cm before any
light could come through (`optic_model::reach`), and the glass shows dark until then.

- **Exit pupil:** the record's (the real optic's class: objective / power) with the setting `scope_eye_box` (cm, default
  1.5) as its floor, because a head in a headset is never held to a few millimetres.
- **Field stop:** Great Destroyer's 0.38 (slope) for every optic until measured.
- **The glass (O3):** a disc square to the sight line at the optic's eyepiece (the gun's own measured one, else the
  catalog's), drawn into the glass mask at the optic's first lens draw of each eye render with the game's depth buffer
  bound: the first-person gun, the hands and the tube's own wall in front of it cover it, as they cover a real eyepiece
  (setting `eyepiece_glass`, panel row "Glass at eyepiece"). Solid (dark where no light comes through) once it is this
  gun's measured eyepiece, see-through there while it is only the catalog's typical place. An optic with no known
  eyepiece (the rifle scopes) keeps the older way:
- **The glass found among the lens draws:** the game's own lens draws on the sight line, remembered by their identity once seen on the line for 5
  renders (`lens_math::remember_glass`), so the glass is still found when the eye comes from the side. Where none is
  found (the M39's ACOG and the AUG's magnifier in the Prologue: their lens draws barely reach the screen there) a
  **virtual eyepiece**: a disc square to the line at the gun's own measured eyepiece (below), else the record's (14.8 cm
  ahead and 2 cm across while open), see-through where no light comes through.
- **The eyepiece, per gun:** the same optic sits at a different distance on each gun's mount (the ACOG 10.6 cm ahead on
  the M39, 14.7 cm on the AK-12). The live finder (`stereo/eyepiece_finder`, setting `eyepiece_finder`, panel row "Fit
  eyepiece to gun") reads the eye render's depth-stencil at a lens draw while the eye is 2-25 cm behind the optic and
  within 1.2 cm of the line, finds the first-person housing's rear opening round the line (64 directions, a circle fit),
  and after 3 agreeing readings keeps its centre and radius in the gun's frame for that gun and optic. The virtual
  eyepiece uses it, and while the game's aim has given no sample yet, the sight line's hip estimate moves onto its
  centre (by at most 5 mm). Pipe `optic` reports it (`eyepiece_finder=`, `measured_eyepiece=`).

- **Pressed to the eye (O4):** the eye render's near plane (6 cm, shared by world and gun) no longer cuts the gun: the
  first-person draws are drawn without depth clipping (setting `gun_depth_clamp`, panel row "Gun close to eye"), so a
  housing nearer than 6 cm is drawn whole at the plane's depth. The world's near plane stays (a 1 cm one made distant
  terrain flicker in Great Destroyer).

- **Rifle scopes (zoom card):** the game's zoom model of the CL6X, PKS-07, Rifle_Scope, Ballistic_Scope and VisionKing is a
  black card with a hole (its flat aim view); for an optic the catalog marks `zoom_card` the zoom mesh is never forced and
  the hip model, the real scope, is drawn. Their reticle is a quad of that zoom model: it is captured once per gun and
  scope (the zoom model forced for a few frames, its parts the hip model does not draw hidden) and drawn in the glass
  (setting `scope_reticle_capture`, pipe `scopecapture`).
- **Night vision and thermal (O6, #166):** the IRNV and the ATN Thor are magnified sights with a `vision` in the catalog:
  no game aim (that turned the whole view green and hid the gun), their picture in their own glass at their power, 1x
  included (the IRNV's campaign zoom data is 1x, the Thor's 1.75x). The scope compose gives the picture its look: the
  IRNV an image intensifier (green phosphor, grain, automatic brightness), the Thor a white-hot imager at 320 pixels
  across with automatic gain. The Thor's "heat" is the picture's light: soldiers do not glow yet (the game's FLIR, a
  per-view render mode, is the lead). Setting `scope_vision`, panel row "Night vision and thermal".
- **The finder keeps one memory per line source** (the hip estimate, the game's aim line): a reading on an estimate that
  misses the optic (a bolt gun's, 10 cm low) never stands for the aim line.

Pipe `optic` reports the held optic's record, the eye in its frame (`off`, `behind`), `reach`, and the glass counters
(`light_on_line`, `dark`, `remembered`, `exit`). The sweep script of 2026-12-04 (the eye brought in along the line, on a
diagonal and sideways, `optic` and `eyeshot2` at each step) is the check for a new optic.

## Status (what the census still has to fill)

- **Power:** the game's zoom data gives it live for every optic (#138); the catalog's column is the fallback.
- **Eyepiece:** measured for the magnifier (AK-12, 2026-11-04) and, by the census of 2026-12-04 (Prologue, the eye
  render's first-person depth round the line), the ACOG, PSO-1, PKA, CP1, M145 and Compact4X; the table gives typical
  values, the live finder each gun's own. Open: the rifle scopes (the census's fake-hand hold on the SRS put the glove
  before the eye), JGM-4, the variable and thermal optics.
- **Exit pupils** are assumed from the optic's class, never measured (there is nothing in the game to measure).

<!-- optic catalog: tools/optics_doc.py -->
| Optic | Kind | Power (nominal) | Campaign zoom data | Field | Exit pupil mm | Eye relief cm | Eyepiece cm ahead / radius | Glass in the eye render | Zoom model | Evidence |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Magnifier (`magnifier`) | magnifier | 1.73 (measured) | 1.73 | 0.38 | 7 | 7 | 14.8 / 1.45 (measured) | its own lens draws, 3 on the line (CZ-805 + EOTech, Shanghai); none found in the Prologue (AUG, 2026-12-04) (measured) | - | power: CZ-805 and AUG, Shanghai 2026-11-19 (#138); eyepiece: AK-12 housing in ADS, 14.8 cm ahead, rear opening 1.45 cm (2026-11-04) |
| PK-AS (`pkas`) | reflex | 1 (measured) | 1 | 0.38 | 60 | - | - | a 6-index reticle quad among its blended draws (measured) | - | CZ-805, Shanghai 2026-11-19 (#137, #138); black at the hip |
| EOTech (`eotech`) | reflex, clear at the hip | 1 (measured) | 1 | 0.38 | 60 | - | - | 150 @5991, 18 @6471 blended (measured) | - | CZ-805 and SCAR-H, Shanghai and Baku (#137, #138) |
| Holo (`holo`) | reflex, clear at the hip | 1 (assumed) | - | 0.38 | 60 | - | - | - (open) | - | - |
| Kobra (`kobra`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - | - (open) | - | name in Shanghai's unlocks (#165) |
| RX01 (`rx01`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - | - (open) | - | BF4's Reflex (RDS): the crate UMP-45's (2026-11-21) |
| RDS (`rds`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - | - (open) | - | - |
| Reflex (`reflex`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - | - (open) | - | - |
| Coyotee (`coyote`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - | - (open) | - | BF4 spells it Coyotee (#165) |
| HD-33 (`hd33`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - | - (open) | - | - |
| Mini (`mini`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - | - (open) | - | - |
| TruBrite (`trubrite`) | reflex | 1 (assumed) | - | 0.38 | 60 | - | - | - (open) | - | the Armory's lists (2026-11-25) |
| ACOG (`acog`) | magnified | 4 (assumed) | 2.74 | 0.38 | 8 | 3.8 | 11.2 / 1.08 (measured) | a 30-index glass disc, lit and additive, 2-3 draws on the line (measured) | - | power: CZ-805 and AUG, Shanghai 2026-11-19 (#138); glass: CZ-805 (#137, #139); reticle: bars and chevron (2026-11-24); eyepiece: census, Prologue 2026-12-04 (M39 10.6, M16A4 11.2, AK-12 14.7 cm) |
| PSO-1 (`pso`) | magnified | 4 (assumed) | - | 0.38 | 6 | 6.8 | 15.2 / 1.59 (measured) | - (open) | - | reticle: rangefinder and chevron (SV-98, Shanghai 2026-11-24); eyepiece: census, M39, Prologue 2026-12-04 |
| PKA (`pka`) | magnified | 3.4 (assumed) | - | 0.38 | 8 | 6 | 19.5 / 1.55 (measured) | 28 pixels on the line (Type 88) (measured) | - | Type 88, Shanghai 2026-11-25 and Prologue 2026-12-04 (the stray tests); eyepiece: census, Prologue 2026-12-04 (M39 18.6, AK-12 20.5-20.8 cm) |
| CP1_Prismatic (`prisma`) | magnified | 3.4 (assumed) | - | 0.38 | 8 | 7 | 14.6 / 1.4 (measured) | - (open) | - | eyepiece: census, M39, Prologue 2026-12-04 (13.9-15.4 cm) |
| M145 (`m145`) | magnified | 3.4 (assumed) | - | 0.38 | 8 | 7 | 20 / 1.6 (measured) | - (open) | the optic (measured) | eyepiece: census, Prologue 2026-12-04 (M39 18.7, AK-12 21.5 cm) |
| JGM-4 (`jgm4`) | magnified | 4 (assumed) | - | 0.38 | 8 | 6 | - | - (open) | - | - |
| Compact4X (`compact4x`) | magnified | 4 (assumed) | - | 0.38 | 8 | 3.8 | 10.9 / 1.05 (measured) | - (open) | - | #165: both spellings; eyepiece: census, M39, Prologue 2026-12-04 |
| PKS-07 (`pks`) | magnified | 7 (assumed) | - | 0.38 | 4.2 | 6.8 | - | - (open) | a black card: the hip model is drawn (measured) | SV-98, Shanghai 2026-11-25 (#165): chevrons and scale in the eyepiece |
| CL6X (`cl6x`) | magnified | 6 (assumed) | 4.08 | 0.38 | 5 | 10 | 21.1 / 1.82 (measured) | - (open) | a black card: the hip model is drawn (measured) | power: SRS, Shanghai 2026-11-19 (#138); eyepiece: the finder on the game's aim line, M40A5, Prologue 2026-12-04; zoom card: M40A5 |
| VisionKing (`visionking`) | magnified | 8 (assumed) | - | 0.38 | 5 | 10 | - | - (open) | a black card: the hip model is drawn (measured) | - |
| VariableZoom (`variablezoom`) | magnified | 8 (assumed) | - | 0.38 | 5 | 10 | - | - (open) | - | O6: more than one power |
| Hunter (`hunter`) | magnified | 6 (assumed) | - | 0.38 | 5 | 10 | - | - (open) | a black card: the hip model is drawn (assumed) | - |
| Ballistic_Scope (`ballistic`) | magnified | 14 (assumed) | - | 0.38 | 3 | 10 | - | - (open) | a black card: the hip model is drawn (measured) | reticle: fine crosshair (SRS, Shanghai 2026-11-24) |
| Rifle_Scope (`scope`) | magnified | 6 (assumed) | 5.45 | 0.38 | 5 | 10 | - | hip model: closed eyepiece, 3 lens draws ahead of it, none on the line (virtual eyepiece) (measured) | a black card: the hip model is drawn (measured) | SRS, Shanghai 2026-11-19 (#138, #139); reticle: mil-dot crosshair (2026-11-24) |
| IRNV (`irnv`) | magnified, night vision | 1 (measured) | 1 | 0.38 | 8 | 5 | - | a 6-index additive quad (measured) | a black card: the hip model is drawn (measured) | CZ-805, Shanghai (#137, #165): the game's aim turns the whole view green; zoom card: CZ-805, M416, SRS, Shanghai 2026-12-14 |
| ATN_Thor (`atnthor`) | magnified, thermal | 2 (assumed) | 1.75 | 0.38 | 8 | 5 | - | - (open) | a black card: the hip model is drawn (measured) | thermal; also spelled ATN-Thor (#165); 2x is BF4's FLIR; zoom data: M416, Prologue 2026-12-04 (#166); zoom card: CZ-805, SRS, Shanghai 2026-12-14 |
<!-- end of optic catalog -->

## Findings on the way (2026-12-04, Prologue)

- With the game's own aim on, BF4 draws the M39's ACOG eyepiece (zoom model) as a magnifying lens of its own: the glass
  shows the scene behind it enlarged, inside the housing. Not used yet; it may be the cheapest picture with the right
  parallax for a reflex-like optic.
- `ps_glass` once failed to compile (`pass` is an HLSL keyword): the lens pipeline is then off for the whole session and
  `optic` shows `exit=` at the pipeline check. Shaders compile at run time; the gate does not catch it.
