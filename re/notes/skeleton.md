# First-person skeleton and arm pose — BF4 build 179547

Status: **arm IK works in the headset (2026-10-25).** The first-person arms follow the Quest
controllers (two-bone IK in the pose-conversion hook, `src/body/arm_pose.cpp`, `arm_ik.cpp`); the
gun follows the right hand. Injection point proven earlier the same day (left hand pushed 0.3 m
along the forearm moved the glove and forearm up to the sight).

## Where the pose lives

| Path | Content |
| --- | --- |
| `[0x14230F260]` local `ClientSoldierEntity` | |
| soldier `+0x1E8` | first-person `ClientAntAnimatableComponent` (skeleton `Animations/Skeletons/Warsaw1pAntSke01`, 179 bones) |
| soldier `+0x1F0` | third-person body component (`WarsawAntSke01`, 213 bones) |
| component `+0x128` | `Animatable` (typed) |
| Animatable `+0x230` | `SkeletonAsset` (+0x10 name, +0x18 BoneNames, +0x28 Hierarchy, +0x30 LocalPose, +0x38 ModelPose; arrays keep their count at data−4) |
| Animatable `+0x48` | **local pose**: QuatTransform[bones] (0x20 each: translation xyz + scale, then rotation quaternion xyzw), relative to the parent bone |
| Animatable `+0x50` | model pose (same format, rig space: shoulders ~1.9 m, hands 0.25–0.55 m ahead) |
| Animatable `+0x40` | another per-bone buffer (matrix rows; probably skinning data) |

First-person bone indices: CameraBase 4, CameraJoint 5, Spine 8–10, LeftShoulder 45, LeftArm 46,
LeftForeArm 48, LeftHand 51, LeftWeapon 52, Neck 81, Head 83, RightShoulder 90, RightArm 91,
RightForeArm 93, RightHand 96, RightWeapon 97 (read live from BoneNames; tool: tools/find_typed.py).

## Who writes it (hardware write-watch, 200 writes/s at 200 fps, worker threads)

- local pose: `0x14071BCD2` via `0x140712996` (animation evaluation)
- model pose `0x140716550` and the +0x40 buffer `0x140716946`, both inside the conversion
  `0x140716050` (prologue `40 53 48 83 EC 20 45 33 C9 48 8B D9 44 38 89 6A 01`), called from `0x140712EC8`
- The object passed to `0x140716050` is the Animatable − 0xE0: +0x120 → Animatable +0x40,
  +0x128/+0x140 → local pose, +0x130/+0x138 → model pose.

## Hook (`src/body/arm_pose.cpp`)

MinHook on `0x140716050`; recognises the local soldier's first-person pose object by its buffer
pointers and edits the local pose before calling the original. Research command
`bone <index> <dx> <dy> <dz>` adds a translation to one bone every frame (`bone -1` = off).

## Rig facts (live, 2026-10-25)

- **Hierarchy** (`SkeletonAsset +0x28`, `Array<Int32>` parent indices, parent < child): Reference 0 ->
  AITrajectory 1 -> CameraBase 4 -> CameraJoint 5; 1 -> SpineX 43 -> SpineXLeft 44 -> LeftShoulder 45 ->
  LeftArm 46 -> LeftArmRoll 47 -> LeftForeArm 48 -> LeftForeArmRoll 49 -> LeftHand 51 (-> LeftWeapon 52,
  fingers 53-76); right side mirrored: SpineXRight 89 -> RightShoulder 90 -> RightArm 91 -> RightArmRoll 92
  -> RightForeArm 93 -> RightForeArmRoll 94 -> RightHand 96 (-> RightWeapon 97). ForeArmRoll1 50/95 are
  siblings of the hands.
- **The gun does not hang from the hand:** `Wep_Root` 126 is a child of SpineX 43 and parents every
  weapon bone (Trigger, Slide, Mag, Scope, Belt, Bipod, `IK_Joint_LeftHand` 149, `IK_Joint_RightHand`
  150, ...). `Wep_Aim` 161 is another child of SpineX.
- **Spaces:** the local pose's root (Reference) carries the **world** transform, so forward kinematics
  over the local pose gives world positions. The engine's model pose (+0x50 / object +0x130) is the
  same with the root left out (our FK matches it to 0.00000 m; reading the quaternions as conjugates
  is off by 0.4-1 m). Quaternions are Hamilton xyzw, model = parent * local, translation scaled by the
  parent's scale (all 1 seen).
- **First-person camera = CameraJoint + aim pitch:** the world first-person camera (view params
  `+0xF10`) has exactly the CameraJoint position and yaw, but the joint carries no pitch:
  camera = joint rotation * 180 deg about y (joint x points left, z forward; OpenXR x right, -z
  forward) * pitch about x, pitch = soldier `+0x4DC` (matched the camera to 1e-6 rad).

## Arm IK (`arm_ik = 1`, default on, also in release builds)

1. The frame waiter records the predicted display time; the Present thread locates the grip and aim
   poses (OpenXR LOCAL) right after `xrSyncActions`, under the XR-call lock, and publishes them
   (`stereo::hand_sample`).
2. In the conversion hook (local soldier's first-person rig, matched by its local-pose pointer,
   refreshed every 250 ms; bones found by name) the IK'd bones are first restored to the animation
   if it has not rewritten them since our last write (the conversion can run on a pose the
   animation skipped).
3. Rig frame F = CameraJoint (world) with the rotation above. Wrist goal = F * (grip position + grip
   rotation * `arm_ik_wrist`); hand goal = F * aim * F^-1 * animated hand rotation (the controller turns
   the authored hand, so pointing straight ahead keeps the authored grip); elbow pole = shoulder +
   F * `arm_ik_pole`.
4. Two-bone solve (`ik::solve_arm`): upper arm and forearm by shortest arcs to the law-of-cosines elbow,
   half the wrist-twist change to the forearm roll bone, then the hand rotation. Out of reach: arm
   straight towards the goal (rig arm about 0.56 m shoulder to wrist).
5. `Wep_Root` is set to right hand * (animated hand^-1 * animated Wep_Root), so the gun keeps its
   authored grip in the moved hand (`arm_ik_weapon`).

Pipe: `arms` (rig, controller validity, FK check, camera joint, per-arm shoulder/elbow/wrist/goal and
wrist in camera axes), `armik 0|1`; research: `hand <l|r> <x y z> [yaw pitch] | off` (synthetic
target relative to the tracked head), `armaxes <q>`. Unit test: `bfvr_arm_ik_test`.

## Verification (2026-10-25)

| Test | Result |
| --- | --- |
| FK vs engine model pose (root removed) | 0.00000 m |
| `hand r 0 0 -0.5` before the pitch fix | hand above the target; camera pitch -7 deg equals soldier +0x4DC -> added to F |
| Synthetic targets (r 0.1 -0.15 -0.4, l -0.2 -0.25 -0.35) | both wrists on their goals; gun in the right hand after the Wep_Root fix (before: gun stayed at its animated place) |
| `hand r ... 40 0` / `... 0 35` | gun turns left / points up |
| Headset (Quest 3, Steam Link) | both hands follow the controllers in position and rotation; guns track the right hand "flawlessly". Knife and other odd items: hand rotation wrong. Shoulders/arms not judged (viewpoint) |

## Open

- Other items (gadgets): their animated hand pose is not a gun grip, so "aim turns the animated hand"
  gives the wrong rotation; needs per-item handling like the knife below.

## Knife (`knife_grip`, 2026-10-27, monitor)

The knife (`U_Knife`, slot 7) hangs from `Wep_Root` like a gun, but its frame differs: the gun's
Wep_Root sits at (0,-1,0,0) in camera axes when aimed ahead (+z along the barrel, +y up); the knife's
idle sits at (-0.5,-0.5,0.5,0.5) and its blade lies about 30 degrees off -z towards +y, edge on +y,
saw back on -y (found by turning a fake controller 70 deg up and 80 deg left/right and reading the
profile). With the knife out, the hand goal is chosen so that Wep_Root = F * aim * Rx(knife_pitch) *
(0,0,1,0), and the hand = that * (animated hand^-1 * animated Wep_Root)^-1: the blade follows the
controller ray, edge down, the hand keeps the knife's authored grip. Verified: pitch 70 up = blade up,
80 left = blade level to the left. `arms` prints `knife=` and `wep_root_in_camera`.
- Bullets still go where the aimer points, not the gun (decoupled aiming, #12).
- Left hand on the weapon (`IK_Joint_LeftHand`) for two-handed aiming; shoulder (clavicle) reach;
  tune `arm_ik_wrist` / `arm_ik_pole` in the headset.
- With `gun_scale` != 1 the drawn arms are scaled about the view and no longer line up with the controllers.

## Fingers (`finger_poses`, 2026-11-03, monitor)

Every finger is `<Left|Right>Hand<Finger>0..4` under the hand bone (Index, Middle, Ring, Pinky: 0 =
metacarpal, 4 = tip end; Thumb1..4), left 53-76, right 98-121 (`tools/skeleton_probe.py --match LeftHand`
lists them with the live local pose). Joints 1-3 bend about their local **+z on both hands** (the right
hand's quaternions come with w < 0: same rotation). Live bends on the AK-12: left hand on the handguard
62/45/43 deg (middle 1-3), right hand on the pistol grip 83/56/67, its index 25/34/95 (on the trigger).
The thumb bends at Thumb2/Thumb3; Thumb1 swings it across the palm and is left as animated.
SkeletonAsset +0x30 is not a QuatTransform bind pose (values read as unit axes); not needed.

`src/body/finger_pose` replaces each joint's twist about z (keeping its spread) with a bend from an
open/fist range, blended with the animation per finger; `arm_pose` applies it after the arm solve with
the same "restore what the animation did not rewrite" memory as the arms. A held magazine is placed in
the drawn fist (grasp frame from Index1, Pinky1, Middle1, Middle3, Thumb3) and published back
(`weapon_points.held_magazine`), so the reload inserts what is drawn. Racking moves `Wep_Slide` (child
of `Wep_Root`) back along its local -z by the pull.

## Torso (#13, 2026-11-03, monitor with fakehead yaw + fakehand)

- The first-person clavicles hang off the CameraJoint, which under controller aim follows the aimer,
  i.e. the gun: the rig's shoulder line already turns with the gun's yaw (in the rendered frame it
  faces -turn.yaw, `stereo::first_person_view_turn`). Pointing a one-handed gun 60 deg right twisted
  the whole shoulder line 60 deg right with the body facing ahead.
- `body/torso` estimates the real torso yaw (head within 40 deg of it, both hands' midpoint when out in
  front, 0.25 s easing); `arm_pose` turns both clavicles about a vertical axis 10 cm behind the head
  by torso - shoulder yaw before the arm solve (`torso_follow`, pipe `arms` prints `torso_deg`).
- Measured (reach = shoulder-to-goal over arm length): everything ahead 0.70/0.72; body and gun turned
  50 deg: torso 47.7, unchanged arms (the gun had turned the shoulders already); gun 60 deg right
  one-handed, body ahead: torso 0, right reach 0.81 -> 0.76 (shoulders stay with the body).

## The whole body turns with the aimer (2026-11-05, monitor)

- Children of `AITrajectory` 1: `Trajectory` 2, `CameraBase` 4, `Hips` 7 (spine, chest, legs), `SpineX` 43
  (spine, both clavicles, neck, `Wep_Root`, `Wep_Aim`), `Connect` 162, `TempFillJointRoot` 164. Under
  controller aim the game turns all of them with the aimer, i.e. with the gun: turning only the clavicles
  back (the torso section above) left the chest swinging with the wrist (headset 2026-11-04: a wrist turn
  swung the whole shoulder; the knife at the left vs right shoulder spun the body out of view).
- `arm_pose` now turns `Hips` and `SpineX` (found as the arms' branch off the bone where their chain meets the
  camera's, plus `Hips` by name) back to the rendered frame about the camera joint (by `turn.yaw`, the
  same angle `camera_frame` uses), then by the torso estimate about the spine, before the arm solve.
  Turning `Trajectory`/`Connect`/`TempFillJointRoot` as well moved the drawn gun out of view: they are left.
- Check: fake gun hand turned 0/45/90 deg right, the right shoulder stays at (-0.33, -0.22, -0.04) from the
  camera joint while the joint turns 90 deg; with both hands IK'd the arms and gun look the same with and
  without the turn (pipe `bodyturn 0|1`), only the body parts no longer swing. 12 snap turns (360 deg): the
  arms and gun stay in front of the view throughout.
- `AITrajectory` sits on the soldier's ground: 1.56 m below the camera joint standing (free hands drop the
  gun onto it, `weapon_points.floor_y`).

## SpineX also pitches with the aim (2026-11-05, monitor)

- The yaw fix above held (fake gun hand 60/100 degrees left and right: hips, neck and clavicles in place),
  but pitching the gun moved the upper body: 40 degrees up swung the neck from (0, -15.5, +12.1) cm to
  (0, -19.6, -0.6) cm from the camera joint (x right, y up, z back, rendered frame), 40 down to
  (0, -4.3, +19.2); both are a pure rotation of `SpineX` about the camera joint by the aim pitch (to 2 mm).
  `Hips` and the spine below it do not pitch. Looking down with the gun pointed up, the shoulder and vest
  swung into view (the headset's "a wrist turn changes the whole shoulder").
- The joint carries no pitch (camera = joint * 180 deg about y * pitch about x), so `SpineX` sits at
  joint * Rx(-pitch) * level. `arm_pose` now also undoes that for `SpineX` only (rotation about the joint's
  x by soldier `+0x4DC`, under controller aim), before the yaw turn back. Check (a probe reading the
  model pose, Animatable +0x50): neck within 1 mm and clavicles within 2 mm for gun pitch +40/-40 and
  yaw/pitch 60/30 and -60/-45.
- 7 snap turns (210 degrees) kept hips, neck and gun in front: no mirrored body on the monitor.

## Torso turned about the wrong point (2026-11-05 evening, monitor)

- Headset: "the torso spins like a turret" when turning in the room, and after snap turns it seemed
  turned only about half. The torso turned by the right angle (torso_deg = room turn) but about a point
  10 cm behind the head along tracking's +z, i.e. behind where the player faced at the start. Turned in
  the room, the drawn body was laid out from the eyes as if facing ahead, then turned there: at 90 degrees
  the shoulders sat ~10 cm sideways and forward, at 180 the neck and shoulders 20 cm in front of the face.
- Now the neck is 10 cm behind the eyes along the head's own yaw (`body::neck_offset`), the body is laid
  out from a head looking ahead with its neck there, and the torso turns about the neck. Room turns 0, 90,
  135, 180, -45, -90: neck and both shoulder joints exactly at the turned layout (0.1 cm); 6 snap turns
  while turned 90 in the room moved nothing.
- Fast sampling (model pose every few ms) after a snap turn: Hips, Spine2 and Neck follow within one
  frame, no turn-in-place lag in the game's first-person body. One frame shows the body 30 degrees off (the
  turn angle comes from the previous view copy); not visible as more than a flicker.

## The torso followed one hand (2026-11-05 late, monitor)

- Headset: "the body turns faster than the head", and swinging the gun hand round the face (a lasso) spun
  the body. Monitor: the game's own turn was fully undone at every hand angle, but the torso estimate
  leaned to the midpoint of both hands: one hand circling the head swung the chest 40 degrees to it, then
  flipped it to the other side (+40 to -21) as the hand passed behind.
- Now (`body/torso`): a base from the head alone (dragged past the 40 degree twist limit, settling onto
  the head over 1.2 s, so a glance barely moves it) plus a lean towards the hands only while both are
  in front of the face (within 45 degrees, fading out by 70) and together (within 30 cm, fading out by 45
  cm: a two-handed gun); the lean eases back to none when they stop counting. Monitor: lasso 0 degrees
  beside and behind the head, up to 22 while the gun hand passes in front; two hands together 30 degrees
  left lean it ~20; a 90 degree room turn one-handed: 83 after 0.2 s, 90 after 1 s.

## The game no longer turns its body with the gun (#37, 2026-11-05 night, monitor)

- Headset after the torso fix: still "spinning". Like a native VR game, the body should turn only with the
  head (past ~40 degrees) or the stick.
- With shots taking their frame from the gun (`weapon/shot_origin`, re/notes/weapon.md), the game's aimer
  no longer has to follow the controller: `aim_with_body` keeps it level along the body (the stick turn),
  so the game never turns its first-person body with the gun and the turn-back has nothing to undo. The
  torso estimate in the game is head-only (no settle, no hand lean unless `torso_hands`).
- Lasso on the monitor (gun hand round the head at 0..360 degrees, 20 up): game turn 0.0, torso 0.0, hips
  and neck fixed to 0.1 cm at every angle (before: the game turned with the hand and was turned back, the
  torso leaned up to 40).
- Shots still follow the gun with the aimer fixed: gun 15 degrees left and right of the view, two hole
  groups left and right of the centre: the game takes the bullet direction from the shot frame.

## Forearm twist wrapped (2026-11-05, monitor)

- `ik::solve_arm` gives the forearm roll bone half the hand's twist change. The change quaternion was not
  sign-normalised, and the game's hand quaternions often come with w < 0: a twist of a few degrees read
  as ~356 and the roll bone turned ~178. Measured on the gun arm at the neutral hold (twist about the
  forearm axis, model pose): animated ForeArm>Roll +15, Roll>Hand -81; with IK -167 / +96 (the forearm
  wrapped on itself); fixed +13 / -84. Wrist rolls of -150..150 now split about half and half.
  `tests/arm_ik_test.cpp` checks that q and -q give the same roll.
- With `body_shoulders = 0` the knife animation holds the right shoulder joint 3 cm below the eyes and
  5 cm in front (the arm comes out of the face, the sleeve stretches across the view when the knife points
  across); with it on (default) the joint stays at (+18, -22, +4) cm.

## Checking what each eye sees (2026-11-05)

`pipe shot` is the game's back buffer, **not** the left eye's headset image in pair rendering: the second
eye's gun ends up in it, so the gun there looks shifted the wrong way (a false lead on 2026-11-05). Use
`eyeshot` / `eyeshot2` (the images sent to the headset). There both eyes are right: the gun moves the
expected way with the eye distance, and with the left eye on the sight line the red dot sits in the left
image's centre.

## Contact grips (2026-11-03, monitor)

- Fingertips: `<Hand><Finger>4` for all five (Thumb4 included); used as the finger's end point.
- Hand bone +y is the palm on both hands: rolling the fake left controller -90 deg (pipe `fakehand`, 11
  numbers: ... left yaw pitch roll) gives palm . up = 0.94, +90 gives -0.94, 0 gives 0 (palm sideways).
- Cup on the AK-12 (magazine box 3 x 19 x 7.5 cm, base 2 cm above the hand bone's axis): middle and ring
  touch at curl 0.54 / 0.51 (0 mm), index and pinky pass beside the 3 cm magazine (8 / 11 mm) and are held
  at 0.64 by the coupling, the thumb closes fully 16 mm off the back face.

## Pinch (2026-11-03)

- Curling Thumb2/Thumb3 cannot bring the thumb onto the index's side: at curl 1 it stayed 6 mm short, at
  1.4 (extrapolated) 19 mm short. A key pinch needs Thumb1's swing across the palm.
- The game's own rack (AK-12 empty reload) has it: the left hand's local rotations of Thumb1-3 and
  <Finger>1-3 at the moment the slide starts back are `authored_pinch` in `arm_pose.cpp` (Thumb1
  (0.550, 0.266, -0.093, 0.786), ~70 degrees). Through the 10 cm pull thumb and index change < 2 deg,
  middle/ring/pinky up to 8.5 deg.

## Authored grips (2026-11-03)

The game's own reload animations, captured with `arm_ik = 0`, `reload = button` and 0 written into the
server magazine (an empty reload), sampled at ~100 Hz (forward kinematics over the live local pose):

| Grip | Moment | Magazine (Wep_Mag) relative to the LeftHand bone |
| --- | --- | --- |
| Pinch (`pinch_grip`) | AK-12 rack, as the slide starts back | - |
| AK magazine (`magazine_grip_ak`) | AK-12: the old magazine out (0.61-0.69 s) and the new one in (1.15-1.37 s) hold it the same within 3 mm | (0.1146, 0.0441, -0.1175), rot (0.2538, -0.2256, 0.6042, -0.7208) |
| AR magazine (`magazine_grip_ar`) | SCAR-H: the new magazine (0.77-1.28 s, rigid for 60 samples) | (0.1558, 0.0372, -0.1136), rot (-0.0958, 0.4847, -0.7140, 0.4961) |
| P90 magazine (`magazine_grip_p90`) | P90 (2026-12-13, build 48785): the magazine riding the hand 1.15-1.75 s, two takes within 0.1 mm | (0.0461, 0.0254, 0.0984), rot (0.1428, 0.0180, -0.9863, 0.0804) |

The P90 capture: a scratch script on `handle_probe`'s readers (LeftHand and Wep_Mag model transforms, the left
fingers' local rotations per frame, the longest run with the magazine fixed in the hand within 4 mm and 5 cm or more
from its seat). On 48785 `skeleton_probe.SOLDIER_GLOBAL` must be lowered by 0x2000 first. BF4 in front (`setammo 0`).

`arm_pose` eases a grip's finger rotations (Thumb1-3, <Finger>1-3) in over ~50 ms and places a held
magazine where the grip holds it relative to the hand bone; the cup (palm up) still overrides.

## One magazine mesh (2026-11-05, monitor, AK-12 and SCAR-H)

- Magazine bones: `Wep_Mag` 131 (child of `Wep_Root`), with children `Wep_Mag_Ammo` 132 (live (0, -0.0004,
  -0.025)) and `Wep_Mag_Extra1` 133 (live (0.036, -0.007, 0) on first read, (-0.002, -0.108, 0.010) later).
- `Wep_Mag_Extra1` carries no mesh on either gun: offset 29 cm out (pipe `bone 133 0 0.15 0.25`) nothing
  moves on screen, while the same offset on `Wep_Mag` lifts the magazine into view.
- The game's own AK-12 reload (`reload = button`) moves only `Wep_Mag`: down ~0.5 m and back (the same mesh
  plays old and new); `Wep_Mag_Extra1` stays put relative to it through the whole reload.
- So a magazine in the hand while another sits in the gun (pouch take with one seated, AK flick, AR
  palming) cannot both be drawn from the rig: physical_reload moves the one mesh to the hand.

