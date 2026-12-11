# Task brief: flicker, optics and red rectangles, from the owner's footage of 2026-12-04

Written 2026-12-09 from the owner's FilmCraft project "Battlefield" (`D:\Artcraft\FilmCraft\Projects\Battlefield.fcproj`):
nine short clips cut from two monitor recordings of 2026-12-04, gone through frame by frame. Read `CLAUDE.md`,
`docs/tasks/optics-architecture.md`, `docs/tasks/in-frame-lens.md` and `docs/bf3-comparison.md` first.

What the recordings show: the game window with the **stream view** (`stereo/stream_view`), which is the **left eye**,
`eye_pass_image(0)`: the game's own render plus the mod's draws, not the replayed second eye. Every glitch below is
therefore in the first eye too, not only in the second-eye replay that #162 measured.

Frame sheets (local, git-ignored): `re/screenshots/footage-2026-12-04/`. Frame numbers below count from each clip's
first frame at 60 fps. The recordings repeat many frames (consecutive frames identical: the stream view updates less
often than 60 times a second), so a glitch that lasts "3 frames" can be one game frame.

## The clips

| Mark | Clip | Gun, optic | Source (recording, time) | What the owner meant to show |
| --- | --- | --- | --- | --- |
| before 1 | 1-3 | AUG A3, holo + flip magnifier | `2026-12-04 21-32-49.mp4` 385.3 s, 389.3 s, 392.1 s | Jitter and flicker |
| 2 | 4 | M249, the 3.4x scope (owner: "MLA5"; BF4's 3.4x LMG optic is the M145) | same, 606.3 s | Scope not fully drawn, drawn oddly |
| 2 | 5 | M249, the same | same, 547.8 s | The same down a hallway |
| 3 | 6 | M39 EMR, ACOG | `2026-12-04 08-36-47.mp4` 388.0 s | All three: gun/screen flicker, weak ACOG zoom, red walls |
| 4 | 7 | A DMR, ACOG | same, 95.7 s | The weak ACOG zoom |
| 5 | 8 | M416 | `21-32-49` 1192.2 s | Red walls in the distance and at the aim |
| 5 | 9 | C36C | same, 1296.0 s | Large red walls ("best showcase") |

The 21:32 session ran the build deployed before 22:27 with `lens_flares` off: `bfvr.log` 21:31:49 "camera: the game's
lens flares off (setting lens_flares)". The 08:36 session predates the flare switch (`52ef570`, 19:16).

## What is wrong, symptom by symptom

| # | Symptom | Where (clip, frames) | What it looks like |
| --- | --- | --- | --- |
| F1 | First-person pieces drawn from another camera | Clip 1 f4 (two left gloves side by side), f1-f12 (the gun jumps sideways frame to frame while the world stays still); clip 3 f37, f61 (a second glove bottom right); clip 6 f92 | The near pieces (gun, gloves) move by roughly the eye spacing's parallax; the far world does not. Same family as #162 ("the whole gun drawn shifted by about the eye spacing, sometimes a translucent second forearm") |
| F2 | The whole gun drawn in another pose for one game frame | Clip 3 f45-47, f58 (AUG seen from its right side, magnifier at the edge); clip 6 f181-183 (a second M39 with its hand, turned right, beside the aimed one) | Not a parallax shift: the gun's orientation is the game's own (non-VR) pose. Both times during firing (muzzle flash f48). Leads: a frame where the arm pose hook's result is not used, or BF4's hip/zoom model swap (`zoommesh`) drawing the other model at the game's own pose |
| F3 | A dark round ghost of the optic | Clip 4 f101 (a second scope body to the right of the real one) | #162's "dark square over the optic" |
| F4 | Magnified picture weak, milky or missing | Clip 6 f100-111 (ACOG: the picture barely larger than the world round it, hazy); clip 5 f1-29 (the 3.4x in a dark hallway: the lit doorway blown out to grey-white); clip 7 (DMR ACOG: glass black, only the chevron); clip 4 f96-107 (the 3.4x: the picture a small disc inside a wide black eyepiece ring) | Against a real 3.4-4x optic: the field should be crisp, as bright as the eye's view, and fill the eyepiece at eye relief |
| F5 | Red inside the scope | Clip 6 f107-111 (a red mark at the aim point); f188-189 (the lower half of the ACOG picture solid red) | The lower-half cover matches #177's "terrain covering the lower half"; on the monitor it is red, not terrain |
| F6 | Red rectangles in the world | Clip 8 f16, f31, f43 (a tall red box on a distant red lamp by the crane; the lamp itself shows as a red dot in f28, f34, f46); clip 9 f258, f267, f271-272, f275 (boxes of every size over the red machine with lamps, the largest a third of the view) | Hard-edged, translucent, screen-aligned, 1-2 frames each, always on a red light. With flares on, #146 saw "red ghost rectangles" go away with `LensFlaresEnable` off; here flares were off and they still come. The round red blotches in clip 9 are the game's damage overlay, not this |

## How Great Destroyer does it differently (BF3, same engine generation)

| | Great Destroyer (`..\bf3-vr\bf3-vr-gd`) | BF4-VR | Symptoms it bears on |
| --- | --- | --- | --- |
| Two eyes | `GameRenderSettings.SplitScreenTestViewCount = 2` on the live settings object (`src/views.cpp` `SetViewCount`): the engine itself builds two complete views per frame ("Root", "SecondaryRoot"), each with its own main, cull and **first-person** camera; the mod only rewrites the cameras in the view builder | The game renders one eye; the eye pass replays its draws for the second eye with constant blocks patched (`constant_patch`) | F1, F3: with native views no draw can keep the other eye's camera |
| BF4 has the same switch | **Yes, unexplored:** `GameRenderSettings +0x70 SplitScreenTestViewCount`, `+0x74 SplitScreenTestCase` (typeinfo). Our October attempt (`viewcount`, `research_views`, `re/notes/stereo-rendering.md`) forced the count inside the view setup `0x140848B00` and crashed the render thread; it never set the engine's own setting | | |
| The frame's memory | `src/framemem.h`: the game's per-frame block (`shaderFrame`, 16 MB: `ShaderSystemSettings.FrameMemoryBufferSize`) feeds every draw list, matrix and bone set of a frame and **nothing checks a request**. Sized for one view, it overflowed with two eyes plus a scope (bones copied to address 0). They enlarge it to 64 MB, measure each frame's use and drop the scope view from a frame that would pass 85 % | **Measured 2026-12-10: not the cause.** BF4's block is **32 MB** (twice BF3's) and a busy level frame uses **1.8 MB** (6 %); 0 of 15,899 frames went over. Our second eye and scope picture replay the game's render (`original_per_view_render`) instead of building new draw lists, and the second eye adds **0.01 MB**. GD's overflow came from its native extra views, which each build a whole frame's lists | F1, F2: ruled out as their cause (step 1 below) |
| First-person pose | Re-skins the arms and gun as their bones are uploaded (`skin.cpp`), per view | Arm pose edited in the pose conversion hook `0x140716050` | F2 |
| Where the scope picture goes | On the game's own glass draw, in the lit HDR scene pass, before the tone map: only the pixel shader is swapped, the picture is linear light (`scopeview::Picture`), so it gets the eye's own exposure, bloom and tone map | A third render with its own post chain, tone-mapped, laid onto the eye's finished image (`eye_pass.cpp` 2188: "tonemapped, as the scope picture is") | F4: own exposure in a dark hallway gives the blown-out, milky picture |
| Finding the glass | A draw key per sight; the glass draw itself carries the picture | Per eye render: occlusion probes, size thresholds, an `open_glass` latch, a virtual eyepiece | F4: the black DMR ACOG and the AUG magnifier "never found its glass" (`optics-architecture.md`) are this |
| The scope render's own settings | Own settings object: no first-person, lens flares, motion blur, screen effects; **particles and terrain borrowed from the eye** ("own particles came out as squares") | A full world render | F5: squares and red boxes in the scope |
| Lens flares | Off in the scope view (`scopeview.cpp` +0x1BE); the sun's flare and dirty-lens quads in the eyes are found by their pixel shader and skipped (`effects.cpp` `LensFlare`) | `WorldRenderSettings +0x25A LensFlaresEnable` held at 0. Untouched: `+0x25B DrawDebugLensFlareOccluders`, `+0x25C DrawDebugLensFlares`, `+0x25D LensFlareOcclusionEnable`, and the level's own flare entities (`FlareEntityData`, `LensFlareComponentData`) | F6 |

## Next steps, in order

1. **Measure the frame memory block**: done 2026-12-10, **ruled out**. BF4's shader system (vtable `0x141DCEB00`)
   holds the block at `+0xB8` (0x30 bytes: buffer `+0x00`, size `+0x08`, used `+0x14`), its settings at `+0xA8`; the frame
   start (slot 9, `0x140BB4D30`) empties it. `src/stereo/frame_memory.cpp` hooks that frame start and reads the use just
   before it is emptied, and the eye pass marks each stage (pipe `framemem`; `bfvr.log` says when a frame goes over).
   Debug build, headless, `SP_Airfield` boat fight under fire, 2160x2160: size 32.00 MB (settings 32.00), peak 1.84 MB,
   0 frames over in 15,899; the game's build 1.81 MB, its eye render +0.01 MB, our second eye +0.01 MB. Not measured:
   the scope render (the game refused a gun switch in the scripted boat; the SCAR-H has a holo sight). It runs the same
   per-view render as the second eye, so a similar share is expected; the meter will show it in any session with a
   magnified optic. Enlarging the block is therefore not worth doing; F1/F2 point at the replay itself (steps 3 and 2).
2. **Name the red rectangles** (F6). Live on a red lamp (clip 8's crane): `frametrace` one frame where a box shows,
   find the draw (blend, texture, shader); try `+0x25D LensFlareOcclusionEnable` and the flare entities; check whether
   it is the first eye, the second, or the scope render (`eyeshot` / `eyeshot2` / `scopeshot`).
3. **Try the engine's own two views** (F1, F3): `SplitScreenTestViewCount = 2` from the front end, as GD does, before
   any level loads; record what the view builder does with view 1 (viewport, first-person camera). If BF4 builds two
   views without the crash the forced count gave, this replaces the second-eye replay and its whole stray family.

   **2026-12-10, step 2:** not reproduced at Shanghai's hotel window (night, red aviation lamps on the towers): 323
   back-buffer shots over head sweeps of ±40 degrees, Debug at 3 fps and Release at 200 fps, lens flares off and on,
   show no red box (a red-region search finds only the lamps, 15 px). The game never wrote `LensFlaresEnable` (8 s
   write watch). The footage's boxes are in a daytime construction level (cranes with red lamps, blue glass towers),
   which only Replay mission loads (it overwrites the campaign checkpoint): waiting on the owner. What they look like
   (hard-edged, see-through red, over sky and ground alike, sized from a lamp outward) fits a light or flare element
   drawn over its screen rectangle without its depth or occlusion rejection; the scope scissor cannot be it (it is
   active only during the scope render, and clip 8 has no magnified optic).

   **2026-12-10, step 3: no.** BF4 ignores `SplitScreenTestViewCount` (`re/notes/stereo-rendering.md`, Experiments):
   its views come from the split-screen path (display windows × player views), so the native-view route needs a second
   display window and player view built by the mod. That is per-eye-rendering work (`docs/tasks/per-eye-rendering.md`),
   not a setting.
4. **The scope picture before the tone map, on the glass draw** (F4): the O3/O5 work of `optics-architecture.md` with
   GD's placement: compose in the lit HDR pass so the picture shares the eye's exposure.

   **2026-12-10, step 4: not started; measure first.** On the way, an ACOG given with the fake hold crashed BF4 (a null glass
   mask, fixed on `fix/glass-mask-crash`). With that fixed, the M39 ACOG at Shanghai's night window shows its 2.74x picture
   at the same brightness as the room's view around it, so the exposure mismatch the clips show needs a scene with a dark
   eye and a bright target (clip 5's hallway and doorway) to be seen. Before rebuilding the composition: a tool that crops
   the scope render (`scopeshot`) and the eye render (gun lowered, same head) to the same directions and compares their
   brightness, run in such a scene. If the scope picture is brighter or flatter there, the change is to take the scope
   render's HDR target before its tone map (its post module, the second call of the world module hook) and compose it in
   the eye's HDR pass before the eye's tone map, over the eyepiece disc that already marks the glass.

   **2026-12-11, step 4: measured; the exposure is shared, but the scope render drove it.** BF4 computes one exposure per view
   on the CPU from a 4-slot read-back ring of the scene's 1x1 luminance, and only the first eye's post pass adapts it: the
   second eye and the scope render use the same exposure, so the "own exposure" premise above is wrong. What was wrong: the
   scope render's luminance (mostly the black round its lens: 3 stops darker than the eyes') reached the first eye's next
   read, and with a scope up the adapted exposure rose 15x in 3 s (Release, Shanghai hotel window; the night room's clamp hid
   it on screen). Fixed: `scope_exposure_guard` (default on) keeps the scope render's copy out of the eyes' slots; same run,
   the exposure fell back to the no-scope value. Details: `re/notes/stereo-rendering.md` "Exposure". Moving the composition
   before the tone map is therefore not needed for brightness; what remains of F4 (milky picture: the scope render's own
   bloom over its scissored target, the weak ACOG zoom) is a separate question for the headset check SCOPE-EXP-1.

Each step ends with the gate green, a monitor check with raw output on its issue, and a headset row.
Related: #162, #163, #164, #146, #168, #169, #177.
