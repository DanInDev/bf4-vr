# Task brief: one optics architecture for every sight (scopes, magnifiers, red dots)

Written 2026-12-04 after the owner's headset run on `dev` + `test/eyepass-gpu` and a monitor session (Release, Prologue).
Read `CLAUDE.md`, `docs/SAFETY.md`, `re/notes/weapon.md` (the optic sections from "Every optic kind at the eye" on, and
"The first magnified raise, the arena table and the stray again") and `docs/tasks/in-frame-lens.md` first.

## Goal (owner, 2026-12-04)

2x and 4x optics "generally work, but look janky": the picture **pops in** as the eye comes up to the sight, the view
**clips** through the scope's picture, and the **edges look wrong** when the head moves. Wanted: optics that behave like
real ones, all through one architecture, and a map of every optic kept on its own, so that multiplayer's many scopes on
many guns can be added as data and all work the same way.

## The pipeline today (who does what)

| Stage | Where | How it decides |
| --- | --- | --- |
| 1. Which optic | `weapon/sight_state`, `weapon/optics` | Unlock names (`U_<gun>_<optic>`) through a suffix table (`classify_optic`), plus the aiming simulation's zoom levels (#138) for the power. Kind: reflex, magnified, magnifier |
| 2. Game aim or not | `weapon/optics::needs_game_aim` | Kind and glass setting |
| 3. The picture | `stereo/eye_pass` `render_scope`, `stereo/scope_compose` | A third world render along the sight line at the optic's FOV, gun hidden, scissored to a disc, copied into `scope_image` |
| 4. Where the glass is | `stereo/eye_pass` glass code, `stereo/lens_math::choose_glass` | Every eye render: small stencil-2 blended draws; an occlusion query of a 3-pixel probe at the sight line's point picks the ones on the line; kept until their size halves or doubles; `open_glass` latch after 15 renders; a virtual eyepiece when an optic shows no open glass; the eye box (`scope_eye_box`) and a field stop by slope |
| 5. Drawing it | glass mask + lens shader (`eye_pass`), reticle arts from the game's quads | Per glass pixel: slope off the line / power, looked up in the picture; the game's own reticle art sampled the same way |
| 6. The second eye | `stereo/eye_pass` + `constant_patch` | Not a render of its own: the first eye's draws replayed with their constant blocks patched to the second eye's camera |
| 7. The headset | `xr/theater` | Stereo pair submission, stereo hold, flat fallback |

Stages 3-5 are thresholds and latches decided anew every eye render. Stage 6 underlies everything the second eye shows.

## What is wrong, with the evidence

| Symptom | Cause found or most likely | Evidence |
| --- | --- | --- |
| Flicker the first time a magnifier comes up; a pause fixes it | Lazy set-up at the first raise: five MinHook installs (each suspends every thread), shader compiles, the glass mask, and an arena table of 8 against 11 arenas | Headset log 08:35:52 (157 ms of hook installs; 19,889 arena lines). **Fixed** on `stereo/scope-warmup` (AIM-28) |
| The picture pops in when approaching | Binary state: glass found on the line or not, the `open_glass` latch, the virtual eyepiece, the eye box. A real optic has no switch: the exit pupil fills in as the eye reaches eye relief | Code (stage 4). Monitor 2026-12-04: the AUG magnifier in the Prologue never found its glass (`on_line=0` from 16 cm to 1.5 cm behind, eye on the line): 1x through the tube, no picture at all |
| Edges look wrong when the head moves | Edges are not optics: a slope-threshold field stop and eye box, a glass shape taken from lens draws that only draw where no first-person geometry is (their shape is not the glass), and a glass kept or dropped by size | `re/notes/weapon.md` "The picture in the optic's own glass" |
| The view clips through the scope | The eye render's 6 cm near plane cut the first-person housing (sliced from 5 cm, gone at 3 cm); the picture died pressed in because the exit pupil sat at the game's eye point, 10.5 cm behind the M39's ACOG (a real ACOG's eye relief is 3.8 cm) | Monitor 2026-12-04 (O4). **Fixed** on `optics/o4-clipping`: depth clamp for the first-person draws, exit pupil at the real eye relief (AIM-32) |
| Doubled gun pieces, a dark square, a lost picture after a switch (#162, #164) | The second eye replays the first eye's draws; now and then a whole draw keeps the first eye's camera | Monitor 2026-12-04: 4-6 of 20 second-eye shots draw the whole gun shifted by about the eye spacing, with or without the 32-arena table and the GPU copy of fresh blocks (that copy costs 195 -> 150 fps and is not merged) |

## Target architecture

**1. An optic catalog (data, one record per optic).** `weapon/optic_catalog` (engine-free, with a generated table like
`weapon/zone_defaults`) and `docs/optics.md`. A record per optic asset (ACOG, PKA, PSO-1, Magnifier, EOTech, Kobra, CL6X,
PKS-07, Rifle_Scope, IRNV, Thor, ...), not per gun:
- kind: reflex, fixed magnified, variable, flip magnifier, night vision, thermal, canted/backup;
- power per zoom level, from the game's data (#138), the table only as a fallback;
- the eyepiece in the optic's own frame: eye point on the sight line, eye relief, exit pupil diameter, field of view
  (field stop), glass radius at the eyepiece and the objective;
- the reticle: art from the game's quads (material or model quad, #140), anchor, colour, first or second focal plane;
- how the optic finds its glass in a frame: the measured draw key, with the generic search as the fallback;
- status per field: measured (which level, which gun), assumed, or open.

For multiplayer the record is the optic, and the mount per gun (where the optic's frame sits on that gun) is measured
from the gun's model, so a new gun with a known optic needs no new optic work.

**2. One optic model (engine-free, unit tested).** `stereo/optic_model`: given the eye's position in the optic's frame,
answer per glass pixel how much light gets through (the overlap of the eye's pupil with the exit pupil: a smooth fade and
the crescent "scope shadow" off axis, sharp field stop), which world direction it shows (slope / power), and where the
reticle sits. Every kind is the same function: a reflex sight is power 1 with an exit pupil larger than the eye box, a
magnifier switches power, a sniper scope has a small exit pupil. No eye box, no virtual eyepiece, no `open_glass` latch:
the picture fades in as the eye comes to eye relief, the way a real scope does.

**3. The glass from the catalog, not found anew every frame.** Draw the glass where the catalog says it is in the
optic's frame (depth-tested against the first-person depth, so the rim and the housing cover it), instead of probing
the game's lens draws with occlusion queries each render. The game's lens draws are used once, by the census, to
measure. This removes "glass not found" (the AUG magnifier above) and the draw-shaped edges.

**4. The picture always ready while an optic is near the eye.** The scope render runs at a fixed size per optic
whenever the optic is within reach of the eye, with nothing to start at a threshold; its set-up is made at the level load
(done for the hooks and shaders). The near plane stays at 6 cm; the first-person draws are drawn without depth clipping
instead (O4), so a housing pressed to the eye is not cut.

**5. The second eye.** The replay is the root of the stray class (#162, #164 and the doubled gun). First find which draws
fail on an outlier frame (pipe `eyeskip` / `meshprobe` on a captured stray). Then choose: a per-eye world render
(Overlord's way; blocked on 2026-10-25 by a sub-renderer's per-frame pointer at `[obj+0x200]` being nulled after the
first call, `docs/tasks/per-eye-rendering.md`), or patching the failing blocks on the GPU without a CPU wait.

**6. Diagnostics that follow the optic.** A pipe `optic` report per frame (catalog record, eye in the optic's frame,
light through, glass source, picture age) and a monitor sweep (the approach and off-axis series of 2026-12-04, as a tool)
that saves a contact sheet per optic and records pass or fail in `docs/optics.md`.

## Work order

| Step | What | Done when |
| --- | --- | --- |
| O1 | Optic census: a tool that gives each gun its optics in turn (`givegun ... <optic>`), measures power per level, the glass draws, the eyepiece position and the reticle art; writes `docs/optics.md` and the generated table | Every optic loaded in Shanghai and the Prologue has a record with its status |
| O2 | `stereo/optic_model` with unit tests (exit pupil, field stop, magnification, reticle by slope, reflex as power 1) | Tests for each kind; the lens shader takes its numbers from it |
| O3 | The glass drawn from the catalog's eyepiece, replacing stage 4's search, latch, virtual eyepiece and eye box | The AUG magnifier in the Prologue shows its 1.73x; the monitor sweep shows a fade, no switch, for every optic |
| O4 | Clipping: measure what cuts the scope's view (near planes, the scope render, strays over the glass) and fix that | An eye pressed to each optic shows its housing whole and the picture uncut |
| O5 | Second-eye strays: name the failing draws, then per-eye render or GPU patch | `tools/stray_check.ps1 -Configs` (on `eyepass/arena-table`) shows no whole-gun outliers over 40 shots |
| O6 | The special optics on the same model: night vision and thermal inside the eyepiece only (#166), variable zoom, canted sights | Each in the catalog with a sweep result. 2026-12-04: IRNV and Thor in their glass (`vision`, AIM-34); open: real heat for the Thor, variable zoom, canted |

Each step: gate green, the monitor sweep's contact sheet, a headset row; the catalog's status column is the checklist.

**State 2026-12-04 (`optics/model-catalog`):** O1 started: `weapon/optic_catalog` (28 records, status per field, the unlock
classifier reads it), `docs/optics.md` generated from it (`tools/optics_doc.py`, checked by the gate), pipe `optic`. The
census tool itself (eyepiece per optic) is still to do. O2 done: `stereo/optic_model` (tests), the glass lit by it, the scope
render planned by its reach, the glass dark without a picture, the glass draws remembered by identity, the virtual
eyepiece at the catalog's eyepiece for every magnifying optic (AIM-29).

**State 2026-12-04 (`optics/eyepiece-census`):** the eyepiece census is done for the ACOG, PSO-1, PKA, CP1, M145 and Compact4X
(the eye render's depth-stencil at a lens draw, `depthprobe optic`; `re/notes/weapon.md` "Eyepiece census"); the distance is
the gun's mount's, so a live finder (`stereo/eyepiece_finder`) measures each gun's own and the virtual eyepiece sits on it
(AIM-30). Open: the rifle scopes' eyepieces (the fake hold of a bolt gun puts the glove before the eye).

**State 2026-12-04 (`optics/o3-glass`):** O3 done for every optic with a known eyepiece: the glass is a disc at the
eyepiece drawn into the mask with the eye render's depth (`draw_eyepiece_disc`, setting `eyepiece_glass`), so the gun,
hands and tube wall cover it; the AUG magnifier shows its 1.73x in the Prologue; the M39 ACOG sweep fades in with no
switch (AIM-31). The lens-draw search, the open-glass latch and the depth-free virtual eyepiece remain only for optics
with no known eyepiece (the rifle scopes) and for an eye render with no lens draw. Next: O4 (the
glass drawn from the catalog, depth-tested), and O5, whose strays were in most second-eye shots of this run.

**State 2026-12-04 (`optics/o4-clipping`):** O4 done for the ACOG on the M39: the 6 cm near plane cut the housing; the
first-person draws now skip depth clipping (`gun_depth_clamp`), the housing stays whole down to 0.75 cm; each optic has its
real eye relief in the catalog and the exit pupil sits there, so the picture is lit from 0 to 6.5 cm behind the eyepiece
(AIM-32). Not measured: the scope render's own near plane (no cut seen in its picture). The single dot in the AUG
magnifier's test pictures is the mod's fallback aim point: the test AUG carries only the magnifier (no reflex sight in
the Prologue for it); the CZ-805 with EOTech and magnifier shows the EOTech's ring, ticks and dot magnified. Next: O5.

## Settings

The optic features stay on the existing panel rows (Weapon > Aiming): `scope`, `scope_glass`, `scope_eye_box` (goes
when O3 replaces it), `sight_lens`, `sight_lens_fov`. New features follow the project rule: a live setting, a panel row
and a line in `tools/bfvr.ini.example`.
