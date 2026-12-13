# The camera

How Tonic Trouble's camera works (read from the exe and the level data, 2026-11-01), how the port's camera worked
before, the original's weak points, and a list of improvements. **The user chose the suggested first set (A1, B1, B2,
C1, D1, E1), with recentring as the only way out of free view; it is implemented: see "6. Implemented" and the passes
after it. The camera today: "Sixth pass" near the end.**

Sources: the camera's scripts (dumped as `level-ai` dumps Ed's), the typed decompiles of its primitives
(`files/out/_decomp_artifacts/typed/ai/`), the camera module `0x4A0B70`–`0x4A5F00`, the type 3 mechanics
(`DNM_IntegrateType3_004b2900`, `DNM_RequestType3_004b3810`, `FUN_004b3d33`, `FUN_004b533c`), and the camera's
record and dsgvars read from bar / sud0. Names added to `tools/exe/ai_names.tsv` (PROC 156–197).
Confidence is marked: **read** = followed in the code; **inferred** = from usage or values, not traced.

## 1. How the original works

### The pieces
- **StdCam**, the fix perso 1 (family `Camera`, instance `StdCamer`): 35 behaviours, 25 reflexes, 126 dsgvars, 2 states
  with **card type 3** (camera mechanics). Its scripts decide *what kind* of shot; the engine's camera module decides
  *where the camera goes* each frame; the type 3 mechanics *move it there*.
- **The camera record** ("cine block", Perso `+0x10`): pointers to three parameter records — `+0` the default, `+4` the
  current, `+0xC` a second one used by the special modes (0x65 / 0x68 / 0x69) — plus the target perso (`+0x10`),
  per-frame scratch, flags (`+0xC4` / `+0xC6` / `+0xC8`) and counters (`+0xB8`–`+0xC2`). The engine accessors
  that read and write them are the `GAM_cineinfo_004266xx`–`00427470` one-liners. **read**
- **Per frame:** every camera behaviour ends with **PROC 156 UpdateCamera**. That builds a context (`FUN_004a0f90`:
  the camera's dynamics, record, position), runs the mode logic (`FUN_004a3130`), and queues mechanics request 0x11.
  The type 3 request handler then moves the camera towards the wanted position at a capped speed, and the type 3
  integrator sweeps a **collision sphere** from the old position to the new one (`MEC_SweepSphere_0043d480`) and
  builds the look-at orientation with angular smoothing (`FUN_004b533c`). **read** (the smoothing maths: not traced
  line by line)

### The parameter record (defaults from the data; the same in every level checked)
| Offset | Default | Meaning | Set by |
|---|---|---|---|
| `+0x0C` vec | 0 | pivot offset, in the target's frame: the point the distance is kept from (`FUN_004a1e10`) **read** | PROC 170 |
| `+0x18` vec | 0 | look-at offset, in the target's frame; 0 means (0, -0.05, 0) (`FUN_004a1c60`) **read** | PROC 171 |
| `+0x24` vec | 0 | another offset; the follow preset puts (0, 0, 1.35) here **inferred**: aim height | PROC 172 |
| `+0x2C` | 1.35 | aim height above the target's origin **inferred** | — |
| `+0x30` / `+0x34` | 8 / 8 | distance min / max: the camera stays this far from the pivot (`FUN_004a2380`) **read** | PROC 163 |
| `+0x38` / `+0x3C` | 5 / 8.5 | a second distance range; under its minimum the camera looks for a new spot (`FUN_004a5600`) **read** | PROC 164 |
| `+0x40` / `+0x44` | 0 / 0.15 rad | horizontal angle round the target, and its tolerance (`FUN_004a2180` -> `FUN_004a1f30`) **read** | PROC 173 slots 0 / 5 |
| `+0x48` / `+0x4C` | 0.6 / 0 rad | elevation, and its tolerance **read** | PROC 173 slots 1 / 6 |
| `+0x50` `+0x54` `+0x58` | 0 | three more angles, copied to the mechanics **inferred**: the view's own turn / tilt / roll | PROC 173 slots 2–4 |
| `+0x5C` `+0x60` `+0x64` | 0.35 | three smoothing factors **inferred** | PROC 195 |
| `+0x68` / `+0x6C` | 200 / 12 | linear speed max / min: the camera may move at 2 × the target's speed within these (`FUN_004a2a10`) **read** | PROC 165 |
| `+0x70` / `+0x74` | 25 / 7 | **read** (fifth pass): the mover's speeding-up divisor (a step <= the last + speed dt / +0x70) and its ease-in divisor (a step <= d / (+0x74 - d)); camera B0 sets 10 / 10 | PROC 166 |
| `+0x78` | 3.14 | copied to the proposal's `bank_step` (+0x340), times dt in the request; use not traced | PROC 167 |
| `+0x7C` / `+0x80` | 10 / 5 | **read**: +0x7C the look-at lag (the look-at point closes 1 / +0x7C of the way per frame, FUN_004b514b); +0x80 copied to the proposal (+0x378), use not traced. B0: 10 / 10 | PROC 168 |
| `+0x84`, `+0x88` | 0.6, 0.04 | not identified | PROC 196, 169 |
| `+0x8C` | 1.5 | **inferred**: the field of view (rad); PROC 178 / 179 animate it (flag 0x20 = zooming) | PROC 178 / 179 |
| `+0x92`, `+0x94` | flags | two flag words (behaviour switches: slope tilt 0x800 on `+0x94`, axis lock 0x80 / 0x100, ...) **read** (bits only partly named) | PROC 184 |
| `+0x98` | 0 | **the mode** | PROC 177 |
| `+0xA0` | 0xFF | the target's channel to follow (0xFF = its origin) **read** | PROC 197 |

### Modes (`+0x98`, PROC 177) **read** unless marked
- **0, follow** (the normal camera, the only one with the full pipeline):
  1. *Target and pivot:* the target perso (default Ed; any perso via PROC 180) or one of its channels; pivot and
     look-at points = its world matrix applied to the two offsets.
  2. *Direction:* it **keeps the camera's current direction from Ed** (a lazy follow), measures that direction's
     horizontal angle relative to *behind Ed* and its elevation, and clamps each into [angle, angle + tolerance].
     With the defaults that is "behind Ed within 0.15 rad (9°), at exactly 0.6 rad (34°) up". The follow preset (camera B2)
     uses 0.45 rad.
  3. *Distance:* clamped into [min, max] (B2: 7 ± 0.3, stretching up to 1.5× (10.5) as the camera swings round to Ed's front).
  4. *Height band:* the camera's z clamped to `cine +0xA4 .. +0xA8` (`FUN_004a1690`).
  5. *Slopes:* with flag 0x800 the elevation follows the slope Ed runs on, rate-limited (`FUN_004a2e20`).
  6. *Speed:* the move is capped at 2 × Ed's speed, within [12, 200] u/s, and raised while Ed stays hidden.
  7. *Visibility watchdog* (the camera's behaviour most players notice): every few frames it casts a ray from the camera to Ed
     (`FUN_004a4260` / `FUN_004a42c0`, collide mask 0x2F). After enough failures **it searches 13 candidate spots and
     jumps there** (`FUN_004a5400`, `FUN_004a5c60`): a hard cut. It does the same with 7 candidates when the camera
     gets closer than the second range's minimum (`FUN_004a5600`), and when Ed runs at the camera (`FUN_004a5860`).
  8. *Ideal position:* the same computation with zero tolerance, kept as "where the camera would be dead behind"
     (`FUN_004a2c80`); used when the camera resets.
- **1, freeze:** the camera stays where it is, recording its position and angles (fixed shot from the current spot).
- **2, locked position, turning to the target:** used by first person (attached to a bone, below) and by fixed shots.
- **3:** a fixed offset from the target (set from where the camera is when flag 0x40 is on). **inferred**
- **5:** a path (the cine `+0x14` / `+0x18` counters). **inferred**
- **6: stay and watch** **read** (2026-11-05, `FUN_004a3130` case 6): the proposed displacement (context +0x48..+0x50)
  and +0x90..+0x9C zeroed, request flags 0x514 (mode 3 without flag 0x40 does the same with 0x14): the camera stays
  where it is and turns to its target (the bits of 0x514 not named one by one). The SE outro's director uses it
  (POC_Actor1: target POC_GenVisee, mode 6, focal 1.35); the pits' "watch him fall" probably does (NOTES, not traced). Ported for the cast's scripts:
  tc_viewer's director's shot (docs/SE.md "The outro"); the pits' camera writes go to the camera ghost, still not shot.
- **0x65, 0x68, 0x69:** special or cinematic modes, not read.

### The camera's scripts: presets around one follow loop
- **B0** is the main loop: it reads Ed's state, applies the per-situation settings, calls UpdateCamera.
- Most other behaviours are **presets**: they set distance, angles, offsets, speeds and flags from the camera's own
  dsgvars, then return to B0. B2, the standard follow, uses elevation `dsg113` 0.45, distance `dsg114` 7 (± 0.3), a
  second range −1.3 .. +3, aim offset (0, 0, 1.35), and distance × 1.5 at most when the camera is in front of Ed.
  Close-up preset (`dsg54` = 1): elevation 0.15, distance 4. Tight preset (`dsg39` = 2): 2.3–3 at 0.3.
- **Reflex 2 dispatches Ed's situation code** (camera `dsg40`, written by Ed's scripts) to a preset:

| Code | Ed's behaviours that send it | Camera behaviour | Situation |
|---|---|---|---|
| 0 | most | B0 (follow) | normal |
| 10 | B2, B4, B8, B17 | B14 | swimming (B4 = treading water) **inferred** |
| 11 | B9, B18, B61 | B12 | dying (B61 = the deadly-liquid death) **inferred** |
| 12 | B1, B45, B46, B50, B74 | B16 | flight (B45 / B46 = the flight loop) **read** |
| 13 | B28, B29 | **B1: first person** | stick mode (B29 reads the camera button) **read** |
| 14 | B86, B94, B105 | B2 (+ PROC 189 / 191) | not identified |
| 15 | B44, B50, B54, B62, B90 | B18 | landing, dropping from a hang (B62 / B90) **read** |
| 16 | B85, B89, B91 | B26 | jumping (B85 / B89) **read** |
| 17 | B54, B58, B78 | B31 | not identified |

- Other dsgvars Ed writes: `dsg38` (0 / 1, 64 times), `dsg1`, `dsg18`, `dsg39` (shot variant), `dsg53`, `dsg69`, `dsg71`.
  Ed reads `dsg20` (8 times; the idle gate in NOTES "AI interpreter"). Not yet mapped one by one.

### Field of view and zoom **read** (2026-11-01, after the user asked)
- **The original's field of view is horizontal: 1.5 rad (85.9 degrees).** Every engine camera is made with
  `GLIGLOU_004420e0(cam, 1.5, 1.0)` (GAM_Initeng_0040de70, GAM_Basic_00410380 / 00410480 / 004105a0), type 0x67,
  near 0.1, far 1000 (`GLIGLOU_00442070`). Each frame `GAM_00424a60` copies the camera record's `+0x8C` (1.5 by default)
  into the engine camera's `+100`. The projection (`GLIGLOU_004421a0`, case 0x67): focal = viewport width x k x 0.5 /
  tan(angle / 2), and the vertical angle is then *derived* from the viewport's height: 2 atan(height x k' / 2 focal). So
  the horizontal angle is fixed and a wider viewport would see less vertically ("Vert-"). k, k' are the device
  viewport's two factors (`GLIGLOU_DevVpt_0043dad0` +0x10 / +0x14), taken as 1 (square pixels): **inferred**.
- At 4:3 (the game's era; Ubi.ini has no resolution setting to check): **vertical 69.9 degrees**.
- Scripts can change it: PROC 178 / 179 animate `+0x8C` (flag 0x20 while zooming). StdCam's own scripts never call them;
  the level scripts were not checked.
- **The original has no player zoom:** the distance comes from the presets (7 normally, 4 in flight, ...).
- **The port today:** vertical FOV 80 degrees by default ("Hor+": wider windows see more at the sides), `,` / `.` in
  5 degree steps (30-100), carried through portals. Horizontal at 4:3: 96.4 degrees, at 16:9: 112.3 (the original:
  85.9 at 4:3). Zoom = the wheel on the follow distance (default 7, the original's), x1.1 per notch, 1.5-25.
- **Done 2026-11-01 (the user: "definitely"):** vertical 69.88 degrees (`TC_CAMERA_FOV`), so 4:3 frames exactly as the
  original did, Hor+ beyond it (16:9: 102.3 horizontal, 21:9: 117.7); below 4:3 (tall windows) the horizontal held at
  85.94 instead (`tc_camera_fov_y`), so it never gets narrower than the original. The title and `,` / `.` (5 degree
  steps, 50-120) use the original's measure, the horizontal at 4:3: "FOV 86°". camcheck checks the mapping.

### The player's camera keys in the original **read** (2026-11-01)
Decoded from the camera's button entries (the Buttons formulas, DIK codes): the camera reads **Numpad 4, 5, 6** (5 also
pad button 15); Ed's "camera" button is **Numpad 0** (DIK 0x52; the stick / first-person mode toggle).
- **Numpad 4 / 6 held: orbit round Ed**, `SetCameraAngle(Me, 0, add, -/+0.04)` per camera tick on the follow's
  horizontal angle (slot 0, the centre of its tolerance window). Only while Ed lets it: his scripts set the camera's
  `dsg38` to 1 in his still behaviours, 0 in the moving ones. Idle follow B24 -> (dsg38 = 1 and 4 / 6 held) B32, the
  orbit loop; B27 the same from the idle side.
- **Ed moves: back behind him.** B32 / B24 go to B0 when the stick is pushed, and B0 sets the angle back to 0 every tick
  (the lazy follow then swings the camera behind him). So the original's orbit is "look round while standing".
- **Numpad 5: the close-up toggle** (dsg54: elevation 0.15, distance 4, stretch up to 2.5x), also only with dsg38 = 1.
- **Locked presets** (swimming, dying, flight, code 17 set dsg8 = 1): a numpad press only shows an icon and plays a
  sound (camera reflex 23 scripts 6 / 7).
- No vertical control and no zoom for the player.

### First person (stick mode, E) **read**
Camera B1 (code 13): target = Ed (`KW_5`), Ed's channels 0, 1, 2, 3, 5 hidden (his head and the parts that would
block the view), all angles 0, look-at offset (0, 0, −3) and pivot (0, 0, −0.2) in Ed's frame, **mode 2 on Ed's
channel 0x27** (a bone, presumably the head), speeds 1. So first person is the normal camera machinery, attached
to a bone and looking along it, with Ed's head hidden.

**The port's first person and the game's are kept as one (2026-12-10).** With the blowpipe out, Ed's camera button takes
him into B28, then B29, his aim, which sets his dsg0 to 10 and the situation to 13; the button again (B32) ends it.
Puzzles ask for that 10: north's two far targets count a hit only then (others in marmite, pyramide and Land test it too).
The port's first person was the viewer's alone, so they could not be solved. Now `tc_game.c aim_button` presses the button
for him until the two agree (with the blowpipe away nothing comes of it). **Port:** the eye stays the port's, and a shot
leaves towards what the gunsight covers (tc_main.c `aim_at`): the original's camera hangs on his head and pitches with the
blowpipe, the port's does not, so a shot along the look passed up to a unit under what was aimed at.

### Level scripts
Each level has its own camera directors: `GenD_Cam` (fixed shots, e.g. sud0 `JFR_cutentreemaisonsud`,
`NBD_SiEdMonteChgCam`), `genplaine*` generators, bosses and set pieces (mummies, Pyrex, Sud_bloc, boats, balancing
platforms). They mainly call **PROC 180 SetCameraTarget** (sud0 ×28, north ×20: "look at me"), **PROC 165** (speed),
**PROC 182 LockCameraAxis** (camera height kept in a band) and write the camera's dsgvars. sud0: 18 persos drive the
camera directly, north 16, bar 1 (the barman). The portals' camera places (TC_AI_POP_CAMERA) are another of these.

## 2. The port's camera today
`core/src/tc_viewer_play.c` `update_play` / `look`:
- **A manual orbit round Ed's chest** (his drawn position + 1.1 up), 6 units (wheel 1.5–25, kept across levels).
- **Yaw and pitch only from the player:** mouse 0.003 rad per pixel, keys and the right stick at `turn_speed`. Pitch is
  limited to ±1.5. There is no invert and no sensitivity setting, and the camera never comes round behind Ed by itself
  (except in the demo, which has its own smoothed follow: NOTES "demo").
- **Collision:** one ray from the chest backwards; on a hit the camera is put 0.3 in front of it. Nothing smooths that,
  so it pops in and out; thin gaps or a corner the ray misses let it see through walls.
- Portal arrivals aim it from the level's camera place (`aim_camera`). None of the camera perso's scripts run.

## 3. The original's weak points
From the user (2026-11-01: "one of the game's weak points"; its fixed shots hid imperfections) and from the code above:
1. **No player control in the normal follow.** The camera decides; the player can only recentre or use first person.
   (Ed's scripts read a camera button in four places; what it does is not traced yet.)
2. **Hard cuts when Ed is hidden.** The watchdog teleports the camera to a searched spot rather than moving it, so
   walking behind a pillar or under a ledge cuts the shot. The 13-spot search is also slow to react (every few frames,
   after several failures).
3. **A rigid angle.** Within 9° of directly behind Ed at a fixed 26–34° elevation, the camera swings behind him
   whenever he turns, which is disorienting when he turns often (and on slides).
4. **Collision by a sphere sweep only** stops the camera at walls but does not choose a better view; combined with
   the cuts, corners produce both sticking and jumping.
5. **Scripted shots override everything.** Level directors take the target (PROC 180) or lock the camera's height,
   with no way for the player to look around.

## 4. Improvements to choose from
Each is marked **F** (keeps the original's behaviour or data), **E** (an enhancement over it), with its cost on the
Vita. Constraints for all of them: the camera logic lives in the core only (a camera module beside tc_viewer), the
frontends keep taking just the matrix, and the camera's sector already picks the frame's lights and fog.

**A. Structure**
- **A1. A core camera module (`tc_cam`)** that owns the follow, collision and input, with the original's parameters
  (the record above) as its tunables. *Recommended first step*: everything below builds on it. Cost: negligible.
- **A2. Run the camera perso's own scripts and the type 3 mechanics** (tc_ai already holds a second perso's
  dsgvars), so presets, Ed's situation codes and the level directors drive it as in the game. **F**. The most faithful;
  a large port (the camera module is ~3000 decompiled lines). Can come later on top of A1, feeding it parameters.
- **A3. Read the presets from the data instead** (the dsgvars above, exported in the .ttai) and switch them by Ed's
  situation code without running the camera's scripts. **F** (approximate). Much smaller than A2.

**B. Player control (the user's main request: free-cam built in, no mode switch)**
- **B1. Free look always available:** the player's mouse or stick input takes over at once; after a quiet period
  (e.g. 1.5–3 s of no look input, configurable) or on an event (Ed starts a new action, a director shot starts) the
  automatic follow eases back in. **E**. *Recommended.*
- **B2. Recentre button** (behind Ed, eased, not snapped). **E**, cheap.
- **B3. Director shots as hints:** a level's fixed shot or PROC 180 target *suggests* a direction; the player can
  still look around, and letting go returns to the shot. **E**. Needs A2 or A3 to know the shots.

**C. Follow behaviour**
- **C1. The original's lazy follow** (keep the current direction, clamp into angle + tolerance, distance range,
  speed cap 2 × Ed's), with a **wider horizontal tolerance** than 9° so it doesn't swing behind him on every turn. **F/E**.
- **C2. Slope tilt** (flag 0x800 behaviour, rate-limited). **F**.
- **C3. Look-ahead:** aim a little in front of Ed in his direction of travel, more at speed (slides, flight). **E**.

**D. Collision and visibility**
- **D1. A swept sphere** (the original's) with **smooth pull-in and slow release**: in fast when the view is blocked,
  out gently, never past a wall. Replaces the port's popping ray. **F/E**. *Recommended.*
- **D2. Replace the cut-and-search with a gradual move:** when Ed is hidden, swing round (along the angle range)
  towards an open direction instead of teleporting; cut only if no open direction exists. **E**.
- **D3. See-through for small occluders** (fade a thin pillar between the camera and Ed rather than moving).
  **E**; costs a draw-list pass. Probably later.

**E. Settings and input**
- **E1.** Sensitivity and invert (separate X / Y, mouse and pad), field of view (the original's 1.5 rad as the default
  if C1 confirms it), the same acceleration curve on mouse and pad. **E**, cheap.
- **E2.** First person in stick mode as the original's (attached to Ed's channel 0x27, his head hidden), which the
  shooting work needs next. **F**.

**Suggested set for a first pass:** A1 + B1 + B2 + C1 + D1 + E1, with A3 next so Ed's situations (swimming,
flight, jumps, landings) get the original's presets, then E2 for shooting. A2 and D2 / D3 later.

## 5. Not read yet
- (Read in the fifth pass: the type 3 mover and look-at lag, the candidate search, the visibility rays.) Still open:
  the 0.35 factors (+0x5C..+0x64), the orientation angles' use (`FUN_004b533c` with +0x50..+0x58), the candidates'
  score `FUN_004a4660`.
- The record fields marked "not identified", the `+0x92` / `+0x94` flag bits by name, modes 3 / 5 / 6 / 0x65+.
- Ed's camera button (B29 and three other places) and the meaning of codes 14 and 17.
- Whether `aicheck`'s skipped primitives (3_164 × 214, 4_290 × 87, ...) are camera calls.

## 6. Implemented (2026-11-01: A1, B1, B2, C1, D1, E1)
- **A1: `core/include/tonic/tc_cam.h`, `core/src/tc_cam.c`.** `tc_camera` (the view: moved there from tc_viewer) and
  `tc_cam`, the play camera. tc_viewer keeps one (`tc_viewer.cam`) and runs it in `update_play`; the frontends still
  take only the view's matrix. Cost per frame: one sphere sweep through the collision grid.
- **C1, the follow.** Pivot = Ed's drawn origin + 1.35 (`TC_CAM_AIM_HEIGHT`); elevation 0.45 rad; distance 7 (the wheel
  zooms it: `tc_viewer.orbit_distance`, carried across levels as before; the old default was 6), stretched linearly up
  to 1.5x as the camera swings round to Ed's front. The camera keeps its direction while it is within 0.7 rad of behind
  him (`TC_CAM_TOLERANCE`; the original's 0.15), and is dragged along at that edge beyond it, easing with a 0.35 s lag.
  The numbers marked "original" in `tc_cam.h` are the original's data (camera B2, the record, the camera's ZDM); the
  tolerance, the lags and the minimum distance are the port's choices, not read from the exe.
- **B1 / B2, free view and recentre.** Any look input (mouse, arrow keys, right stick) takes the camera over; it keeps
  following Ed's position, never his direction, until a recentre (X, the middle mouse button, the pad's L2): it eases
  back behind him (a 0.15 s lag: about 0.75 s from the tolerance's edge) and follows again. Recentring is the only way out of free view (the user's
  choice); entering play (Tab), a new level and the demo start in follow mode. The title shows ", free camera".
- **D1, collision.** The camera perso's own sphere (r 0.37) swept from the pivot out towards the wanted spot with the
  exe's sphere sweep (`tc_mec_sweep`, FUN_0043bff0's port), against every surface of the level (no sector row; since
  2026-11-21 not the sectors nothing collides with: "What the camera collides with" below).
  Blocked: in at once, the same frame; clear again: back out with a 0.6 s lag. Minimum 0.5 from the pivot.
- **E1, settings.** `tc_viewer_set_look` (sensitivity 0.25-4 for mouse, keys and stick alike; invert X, invert Y);
  keys `;` / `'` (x1.25 steps) and Y (invert up / down); the title shows ", look 125 %" and ", invert Y" when not the
  default. The Swift app keeps them in UserDefaults (`lookSensitivity`, `invertX`, `invertY`); the SDL build starts
  from `TONIC_LOOK=percent` and `TONIC_INVERT=x|y|xy` and keeps them across levels for the run. Field of view: the
  existing `,` / `.`.
- **Checks:** `make -C core camcheck` (hand-made geometry: placement, the lazy tolerance and drag, the stretch, free
  view, recentre, the wall: in at once, out eased, nothing between Ed's head and the camera; then 60 s demos on north,
  sud0, Land, bar and LeCanyon: 0 frames with a surface between his head and the camera). viewcheck: free camera,
  recentre, the look settings and their title text.
- **Known effects:** Ed's scripts read the camera's position (FUNC 2: its angle round him, for the controls), so
  moving it to the original's 7 units changes the seeded runs a little: viewcheck's north demo (seed 12345) now has 4
  jumps and 4 kinds of act where its check wants 5. Over 24 seeds that check passes 15 times before the change and 13
  after (a scratch probe): it is that sensitive to any change, not a camera fault. Left failing for the user to decide
  (a sturdier check would look at several seeds). With the follow, holding a direction sideways makes Ed run in wide
  circles (the camera drags round, the controls are camera-relative): the original does the same, tighter.
- **Not done (from the list):** A2, the rest of A3 (below), B3 (director shots), C2 (slope tilt), C3 (look-ahead), D2 (swing round instead of the original's cuts; the port never cut), D3,
  E2 (first person). Portal arrivals still aim the camera from the level's camera place; the follow then drags it in
  if it is beyond the tolerance. docs/controls.png is not re-rendered yet (`tools/render_controls.sh`).

### Second pass (2026-11-01, after the user's first playtest: "works well in some places and quite bad in others")
- **Free view ends by itself** after 3 s without look input (`TC_CAM_FREE_IDLE`, the user's call), easing back behind Ed
  (0.4 s lag, gentler than a recentre's 0.15 s); each look input restarts the clock; recentring still ends it at once.
- **The mouse looks from the start of a level** (both frontends; not in the demo; the Swift app only while it is the
  active app, as capturing detaches the pointer system-wide). Esc releases it, a click takes it again. The first mouse
  movement after capturing is dropped. The user saw a click "cause a re-centre": nothing in the code recentres on a
  click (not reproduced headlessly); the likely cause is that jump in the first movement (or SDL moving the pointer to
  the window's middle as it enters relative mode), which the drop covers either way.
- **A3, the presets read so far,** chosen by what Ed's scripts write into the camera's dsg40 (`tc_viewer_camera_situation`;
  the port's AI already held the camera's dsgvars: `tc_ai_other_dsgvar_float`). Headless (the demo on north and Land):
  16 while he rises from a jump, 15 while he falls, 12 flying, 0 on the ground.
  - **Jump (16) and fall (15): the camera's height is held** (camera B26 sets its z band to its own z with PROC 188 /
    190; read: PROC 188 / 190 set, 189 / 191 clear the band, cine +0xA8 / +0xA4), so it looks at Ed without bobbing
    with him. It lets go when his origin is 3 below his take-off pivot less 0.2 (B17: `dsg74 - 3`), when he flies (B15
    clears it) or when he is back to normal (inferred: reflex 12, the camera's reset, clears it; not traced who calls
    it), then eases to the follow's height.
  - **Flight (12):** distance 4 (B16: 3.5 .. 4.5), level with the pivot (all angles 0). B16 also sets two offsets
    ((0, 0, 5) look, (0, 0, -2.5) at +0x24) that are not understood: not used, so the flight view is only part of the
    original's.
  - **Dying (11):** distance 2.6 (B12: 2.2 .. 3).
  - Distances ease between presets (0.4 s); the wheel's zoom scales them.
  - Not read yet: swimming (B14 -> B13 holds the camera's offset from Ed while the stick is pushed, B27 after), the fall's
    speed-ups (B17 raises the linear speed with the fall speed), code 14 and 17 (17: B31 puts the camera in front of Ed,
    angle pi, 0.15 up, 5 .. 6 away; who sends it is not identified), 13 (first person, E2).
- **Fixed on the way:** collision used to ease *every* lengthening of the distance (Ed rising in a hold, a preset change);
  now only what the level takes off it is eased (`tc_cam.pull`), the wanted distance is followed exactly.
- **Checks:** camcheck adds the idle return, the flight distance and elevation, the jump hold (height constant to 1e-4
  while Ed rises 2, still looking at him), its release (no jump that frame, then back to the follow). viewcheck passes
  again, the north demo included, but that is the seed's luck as before: 15 of 24 seeds pass (the same as before any
  camera change).
- **"Quite bad in others":** not known where. Candidates seen headlessly: tight interiors (bar: the camera nearer than
  2 units in ~10 % of a 60 s demo), where the next item would help (D2: swinging round to an open side instead of
  coming in close). Ask the user for the places.

### Third pass (2026-11-01): one camera, the original's orbit (the user: "option 2"; free view removed)
The user found free view janky (an implicit mode entered by any mouse twitch, left on a timer). Replaced by the
original's model, its numpad orbit mapped onto the mouse and stick (see "The player's camera keys in the original"):
- Mouse, right stick, arrow keys and **Numpad 4 / 6** turn the camera round Ed at once; up / down raise or lower it
  round him (`tc_cam.rise`, -0.8 .. +0.85 rad on the elevation; the original has no vertical control).
- **Ed standing: it stays** where the player put it. **Ed moving** (over 1 unit/s) **and no turning for 0.5 s: it eases
  back behind him** (0.45 s lag, about a second to settle) to within the original's tolerance, 0.15 rad (the record's
  +0x44; the port had used 0.7), and the height change eases back too. The original snaps back as soon as he moves (B0
  sets the orbit angle to 0 every tick); easing, and waiting while the player turns, is the port's.
- **Recentre** (X, middle mouse, L2): behind him and the default height, quickly (0.15 s lag).
- **Numpad 5: the original's close-up** (elevation 0.15, distance 4, stretch up to 2.5x; title ", close-up"). The
  original allows the toggle only while Ed stands; here always.
- Gone: `tc_cam.free`, the 3 s return, ", free camera", `tc_viewer_free_camera`. New: `tc_cam_look`,
  `tc_viewer_toggle_closeup`. Numpad 0 (the original's stick / first-person button) is still unbound.
- Checks: camcheck rewritten for it (placement, the orbit held while Ed stands, the 0.5 s grace, the ease back to the
  tolerance with the height, lazy within it, recentre exact, the close-up, the presets, collision); viewcheck (the stick
  turns it and it stays, recentre, close-up, look settings). All checks pass; the north demo seed passes (seed luck as
  before).

### Fourth pass (2026-11-01, after the playtest: "extremely jittery when Ed starts moving ... especially walking towards it")
Causes found (headless, `camcheck`'s new "no shaking" checks: Ed's AI walking as a player, the yaw per frame):
- **The ease back behind his facing fed on itself:** his controls are camera-relative, so walking at the camera meant
  "behind" was ~pi away, the short way round flipped side to side, and every turn of the camera changed his way. His
  facing also steps at the AI's 30 Hz. **Replaced by a rope** (the port's): the camera turns by his speed across its
  view over the follow's distance (smoothed 0.2 s, the first 0.5 units/s ignored), so it doesn't turn at all as he walks
  towards it (it backs off), comes round behind as he runs sideways or away, and has nothing to flip at pi.
- **A collision bug:** an older, larger wall pull-in on a distance that had since shortened (Ed walking at the camera)
  made the distance negative: the camera went through Ed for a frame and was re-placed behind him the next (a 2.3 rad
  jump in bar). The pull is now capped at what there is.
- **The front stretch** followed his 30 Hz facing in steps: now eased (0.5 s).
- Measured after (largest yaw step per frame / direction reversals): bar 0.005 / 0, north 0.018 / 1, sud0 and Land
  smaller (before: north 0.39 / 20, bar 2.3 / 39).
- **First person (0 keys, pad L3)**, the user's "free camera through pressing 0": at Ed's head (1.9 up), looking where
  the mouse / stick turn it; Ed is hidden and stands (his movement inputs held back; Action and Shoot pass). The
  original's camera button (Numpad 0, DIK 0x52) enters Ed's stick mode (B28 / B29, camera code 13 -> camera B1, which
  hangs the camera on his channel 0x27); the port can't use that path: its gate, Ed's dsg25, is never set by his
  scripts (an ability given by something else: not traced). Aim and shooting from it: later.
- **The gunsight (2026-11-05, the user's request):** in first person, while Ed is in a behaviour that shoots (its scripts
  hold META 11: his stick mode B29, B69, flying B45, B74, B105), the original's gunsight texture
  (`gen_viseur/gen_viseur_nz.png`, four yellow triangles) is drawn in the middle (`tc_viewer_crosshair`, overlay mode 3
  in both frontends; its size 9 % of the viewport's height: **port**). The original's stick mode shows text 7 of its 3D
  font FontFix3D (Ed's B29 rule 2, `Proc_DisplayString`), whose glyph is this texture (**inferred**: the font is not
  read). In first person Ed now faces where the player looks (**port**; B29 turns him with the stick), so what he shoots
  goes towards the gunsight. Checked headless (a probe: shown only in first person and a shooting behaviour, Ed's
  heading = pi - the look's yaw); the frontends' drawing is not seen (the SDL build not compiled here: no SDL3 /
  glslangValidator; the Metal shader is compiled by the app).
- **Keys:** 5 and 0 on the number row and the numpad (close-up, first person), across both frontends; the lighting
  variants moved to Alt / Option + 1-9 and Alt / Option + 0.

### Fifth pass (2026-11-04): the original's motion model, clipping (the user: "a lot of jank is stemming from it")
Read this time (exe and data; the decompiles of the camera module and the type 3 mechanics, the code at 0x4a1080 that
the dump never decompiled, disassembled; the camera's sud0 scripts dumped with `ai.dump`):
- **`GAMEDATA/Camera.cst` is a development leftover:** the retail exe never reads it (no strings). Its constants are
  compiled in, set by `GAM_00425ee0` into 0x521320..0x52137a, and scripts can change them with **PROC 198**
  (SetCameraConstant(index, value)). Retail values (Camera.cst's dev values in brackets): sphere 0.45 (0.35, unused),
  can-go rays 0.35 / 0.35 x 3 (0.30, 2), can-see ray 0.1 / 0.1 x 1, base angles pi/4 and pi/8, target averaging
  window **0.4 s** (0.75), speed window 0.4, angle parsing step pi/8 (pi/4), find-better / force-position ticks 60 / 60,
  watch ticks 1 (camera B0 sets 8 with PROC_198(15, 8)), slope tilt 0.01 rad per frame.
- **The target is averaged:** `FUN_004a1aa0` follows `GAM_0042b730`, a time-weighted mean of the target's last 8
  positions (the dynamics' history, pushed by `GAM_DynamHistPosition_0042af40` each mechanics frame) within 0.4 s; at
  30 Hz that is all 8 (0.27 s). Flag 2 on +0x94 switches to `GAM_0042b89b` (the same plus a least-squares slope).
- **The speed** (`FUN_004a2a10`): 2 x the target's averaged speed (`GAM_0042b5b0`), within [+0x6C, +0x68] = [12, 200];
  x1.5 when the hidden counter passes 1/3 and again 2/3 of 60 ticks.
- **The mover** (`DNM_RequestType3_004b3810` -> `FUN_004b29fa`, `FUN_004b2e4b`): a step towards the wanted spot of at
  most speed x dt; near it (d < speed dt (P0 - d)) at most d / (P0 - d) per frame (an ease-in, P0 = +0x74); and at most
  the last frame's step + speed dt / +0x70 (gaining speed gradually). Flag 0x80 on +0x92 skips both; flag 2 moves on
  an arc round the pivot instead (not ported); `FUN_004b3034` keeps it 1.5 from the pivot horizontally (not ported).
- **The look-at point lags** (`FUN_004b514b`): 1 / +0x7C of the way per frame (B0: 10; riding a perso 2; first
  person 1).
- **The body** collides and slides along walls (`FUN_004b3d33`, up to 5 contacts); nothing pulls it in towards Ed.
- **The watchdog** (`FUN_004a56e0`, every 8 ticks in B0) and the too-close check (`FUN_004a5600`): when Ed can't be
  seen, or the camera is nearer than the second range's minimum, it builds candidates (`FUN_004a4f20`: the ideal offset
  turned by the angle table of `FUN_004a3760`, k pi / 4 all round; variants when the camera is above the pivot; one
  behind the target's velocity), sorts them (`FUN_004a4660`, not decoded), validates them (`FUN_004a4bb0`) and cuts
  (`FUN_004a5c60`).
- **The camera's collide set** (read from the data 2026-11-20): the fix camera StdCamer's has priority **74** and meets
  persos (+0x35), Ed's 127. Its sweep meets a perso's meshes only when their priority is 74 or less (`FUN_0043c640`; above
  it, their ZDR zones only). Port until 2026-11-20: the camera's sweep took the world's settings as the last mover left
  them (Ed's 127, his `self`), and met every perso Ed meets. Now .ttlv PCOL's tail carries the camera's (ttlv.py
  `perso_collision`; `tc_pcol.camera_*`), and tc_cam.c `clear_distance_r` sweeps with them, itself none.
- **What the camera sees is the drawn geometry:** its ray (`FUN_004a3a00` -> `FUN_00484210`) tests the visual objects
  (`GLIGLOU_004427d0`) of the camera's and the target's sectors, and the persos in them (`FUN_004a3920`).
- **CameraFlag (PROC 184)** masks: word 0 (+0x94) bits 1..7 = 1, 2, 4, 0x10, 0x200, 0x400, 0x800; word 1 (+0x92)
  1..12 = 1, 2, 4, 0x10, 0x40, 0x100, 0x80, 0x20, 0x200, 0x8000, 0x400, 0x800. B0 sets +0x94 0x1 and 0x400, clears
  0x2 / 0x4 / 0x10 / 0x200 / 0x800; on +0x92 resets 0x1 and 0x40 to the defaults and clears the rest (so: the mean
  average, no slope tilt, the linear mover with its limits, the look-at lag on).

Ported (core/src/tc_cam.c; `tc_cam.h` lists each number with its source):
- **A 30 Hz camera tick** (`TC_CAM_TICK`), drawn between its last two ticks: target history and average, pivot, speed,
  the wanted spot, the mover (ease-in and speeding-up with B0's 10 / 10), the look-at lag (10). Read from the exe.
- **The lazy follow** from the camera's own position with B2's distance band (7 -+ 0.3, stretched in front of Ed), the
  preset's elevation exactly (tolerance 0, as the exe), the horizontal window wide open (**port**: the exe's 0.15 rad
  swings it behind Ed; the user's orbit choice stands). The rope of the fourth pass is gone: a camera that lags behind
  Ed on its own position is what the rope imitated.
- **The player's orbit** (mouse, stick, keys, recentre, close-up, first person) as before, applied to the camera's last
  two ticks at once (**port**).
- **Collision, the port's way:** the rig (the original's camera) is not pulled in; the **eye** is, on the line from Ed
  to the rig, in at once and back out at the mover's pace, and checked again every frame from Ed as drawn. The view
  looks the way the rig looks, Ed's pivot kept within 0.2 rad of the centre (`TC_CAM_LOOK_OFF_MAX`, **port**): a
  pulled-in eye near Ed would otherwise swing with each of his 30 Hz steps. No more minimum distance: the old 0.5
  floor put the eye inside walls (cavedoc's swim along a wall: 305 frames) and inside Ed. **Ed is hidden** when the eye
  is nearer than 0.9 to his pivot (`TC_CAM_HIDE_DISTANCE`, **port**; the original's first person hides his channels).
- **The line of sight against the drawn persos** (`camera_sight` in tc_viewer_camera.c, from last frame's draw list; not
  sprites, water or blended draws), as the exe's ray does; the level itself by its collision (its visual geometry is
  not tested: **port**). This catches the moving platforms whose collision the exporter bakes at frame 0 (Land's slab,
  cavedoc's cone, until moving collision comes: docs/ENGINE.md) and the characters with none.
- **The watchdog swings instead of cutting** (`search`, every 8 ticks): only when a wall has the eye nearer than 2
  (`TC_CAM_SWING_NEAR`, **port**: from the exe's 5.7 it turned Ed mid-run on every rock, his controls being
  camera-relative), the most open of the 8 turns of the wanted offset, 0.6 s lag, handing back to the follow within
  0.05 rad or once clear.
- Not ported: the angle window and its parsing step, slope tilt, the hidden-counter speed-ups, the arc mover, the
  keep-away, the body's slide, the candidates' score and validation, modes other than follow.

Checks (camcheck; all suites pass: viewcheck, aicheck, mechcheck, crashcheck, skicheck, portalcheck, sectorcheck,
castcheck):
- The synthetic checks were rewritten for the new model (what changed on purpose: the look-at lags, so "looking
  straight at Ed during a jump" became "Ed in view, within 0.4 rad"; recentre ends within 1e-3 rad; the distance
  settles in the band, not on 7 exactly). New: Ed bobbing 0.3 at 5 Hz moves the camera < 0.1; Ed moving 3 at once
  moves it < 0.5 per frame; the watchdog swings to an open side; a wall 0.3 behind Ed's head keeps the eye this side
  and hides him.
- **No shaking:** the follow's frames keep the old bound (0.03 rad per frame, <= 3 reversals). The watchdog's swing
  is deliberate and has its own bound (0.1 rad per frame, no reversal of over 0.002 rad on both sides): **changed
  in the test this pass**, said here so it isn't read as tuned to pass.
- **Clipping, against what is drawn** (new, `level_clip`: every drawn triangle against the eye and the line from Ed's
  head; a scripted walk with the follow camera, and the 60 s demo), before -> after:

| | near plane in level geometry (walk) | persos between Ed and the eye | Ed hidden (eye in him) |
|---|---|---|---|
| cavedoc | 305 -> 0 | demo 13 -> 1 | walk 318 frames |
| pyramide | 67 -> 0 | demo 92 -> 0 (a see-through beam: not a blocker) | walk 1121 (a small room he fell into) |
| Land | 0 | walk 40 -> 0 | 0 |
| bar | 0 | demo 6 -> 10 (an animated character, one frame late) | walk 471, demo 266 |
| sud0, north | 1 -> 0, 0 | 0 | 140, 132 |

  The old camera had the eye inside Ed in those frames instead (pyramide 505 frames touching his mesh).
- Not seen in the app (never run here): the feel of the lag (the look-at point trails Ed by ~2.7 at a run, held to
  0.2 rad), the swing, Ed vanishing in tight spots.

### After the fifth pass's playtest (2026-11-04): the classic camera is back as the default
The user: the faithful model "stays lazy way too long, while still being jerky, and is completely wrong on Totalski".
The fourth pass's camera is restored as the default (`tc_cam_classic` in core/src/tc_cam.c, unchanged except: its line
of sight also tests the drawn persos, and the 0.5 minimum distance is gone, so walls no longer put the eye inside them;
Ed is hidden when the eye is nearer than 0.5 to his pivot instead of being drawn round it). **9** (number row or
numpad, both apps) switched to the fifth pass's faithful model and back (removed in the sixth pass). Not
looked into yet: why the faithful model is wrong on Totalski (the skier's averaged target and speed cap at ski speeds
are the first suspects). In camcheck's harsh scripted walks (Ed pushed into walls, camera behind him) the classic eye
is within 0.5 of him in many frames (bar 1,114, pyramide 1,160, cavedoc 770): there the old floor had it inside Ed or
the wall; now he is hidden. If that vanishing reads badly in play, the floor can come back (TC_CAM_CLASSIC_MIN).

### Sixth pass (2026-11-04): one camera, merged (the user: "take elements from both")
The 9 toggle is gone; `tc_cam` is one model again (core/src/tc_cam.c, the numbers and their sources in `tc_cam.h`).
**Measured first, then built** (a scratch probe: camcheck's scripted walk with Ed's AI on bar, sud0, north, Land,
cavedoc, pyramide, LeCanyon, and random steering on Totalski / skymap, per frame: the eye's acceleration, the view's
angular acceleration, Ed's jitter on screen, the distance while running, frames Ed is hidden). What it showed:
- **The faithful model** trailed: 9-10 units behind a running Ed instead of 7, **14-16 on Totalski / skymap** (the
  averaged target ~0.13 s behind, the mover's ease-in, the look-at lag: the "lazy" and "completely wrong on Totalski").
  Its turning was 3-10x rougher at the 99th percentile (the look-at clamp and the mover's regimes switching), and
  its averaged target did *not* steady Ed on screen (his on-screen jitter was worse than the classic's): Ed as drawn is
  already blended between his AI's ticks (`pose_draw`), so a 30 Hz camera only added lag.
- **The classic model** was responsive and smooth in the open, but: **snaps of ~0.4 rad in one frame when Ed jumped
  near a wall** (on 6 of 7 levels: the jump's height hold took the *pulled-in eye's* height, level with his head, so the
  view swung from 0.45 rad down to level); Ed hidden far more in tight rooms (bar 1114 of 3440 walk frames); the
  world bobbing with his height (steps, bumps); and, found on the way, two jolts: the front stretch and the hold's
  release both started at full speed (the release: from standing still to Ed's fall speed plus the catch-up, ~13 u/s
  in one frame; the old fall test dropped him 1 unit at once while still held, which hid it).

The merged camera (**port** unless marked):
- **The classic's base:** per frame round Ed as drawn, the player's orbit, the rope, the presets eased (the original's
  data), recentre, close-up, first person, the drawn-perso sight, no minimum distance.
- **Rig vs eye (the fifth pass's split):** the rig is where the camera would be with no walls; walls only pull the eye
  in along the line to it. The jump's hold takes the rig's height: the snaps are gone.
- **The watchdog's swing (the original's watchdog, FUN_004a56e0, every 8 ticks; the original cuts):** when a wall
  has the eye nearer than 2 and the player isn't turning, it looks round Ed in pi / 4 steps for an open side and turns
  there. Now critically damped (gathers speed and slows down, ~1.4 s), starting from the camera's current turning
  speed, its speed dying out after it ends, and 1 s of rest before the next (it hunted in pyramide's small room).
- **The camera's height** goes through a second-order filter (two 0.08 s lags combined as 2 h1 - h2): **no lag on a
  steady climb or fall** (slopes, lifts, the slides), steps and bumps rounded off (a 0.5 step: 0.17 per frame at most,
  0.055 overshoot). The camera orbits and aims at Ed's head with that height, so the world doesn't bob; Ed moves a
  little on screen instead. A teleport of over 5 (a respawn) places it afresh behind him.
- **No jolts:** the front stretch eases in two stages (0.25 s each); the hold lets go as a critically damped spring
  from standing still; the rope fades in over 0.25 s whenever it takes over again (after the player's grace, a
  recentre or a swing: on Totalski it came back at -4.4 rad/s in one frame after a long swing).
- Ed is hidden when the eye is nearer than 0.9 to his head (the classic: 0.5, which let the near plane cut his mesh).
- Not taken from the faithful model: the 30 Hz tick, the averaged target, the speed-capped mover, the look-at lag.

Measured after (the probe; the classic -> merged; p99 = 99th percentile over the walk):

| | view turning p99 / max (rad/s²) | eye acceleration p99 (u/s²) | distance running (7 wanted) | Ed hidden (walk frames of 3440) |
|---|---|---|---|---|
| bar | 11 / 1544 -> 16 / 121 | 1366 -> 604 | 4.0 -> 6.7 | 1114 -> 249 |
| sud0 | 26 / 1706 -> 10 / 118 | 564 -> 545 | 7.2 -> 7.2 | 202 -> 88 |
| north | 10 / 1542 -> 14 / 109 | 421 -> 474 | 6.8 -> 7.1 | 206 -> 71 |
| Land | 8 / 126 -> 6 / 118 | 1345 -> 412 | 6.6 -> 7.2 | 197 -> 6 |
| cavedoc | 26 / 1709 -> 27 / 78 | 558 -> 552 | 6.2 -> 7.1 | 748 -> 289 |
| pyramide | 10 / 1546 -> 22 / 85 | 526 -> 553 | 6.2 -> 6.0 | 1160 -> 970 |
| LeCanyon | 9 / 1532 -> 7 / 116 | 439 -> 412 | 6.2 -> 6.2 | 234 -> 99 |
| Totalski | 6 / 19 -> 12 / 28 | 865 -> 737 | 7.4 -> 7.4 | 42 -> 60 |
| skymap | 5 / 13 -> 9 / 34 | 390 -> 269 | 8.2 -> 8.2 | 13 -> 16 |

(The faithful model for comparison: distance running 7.6-9.9, Totalski 14.3, skymap 15.9; turning p99 14-68.)
The higher turning p99 in bar / pyramide / the slides is the swings (deliberate turns, smooth now); without them the
classic's numbers hold. Cavedoc's remaining bumps (~30 rad/s², every 1/3 s) are Ed's swim strokes, followed exactly.

camcheck (all pass; what changed in the test, so it isn't read as tuned to pass):
- The synthetic part ran the faithful model (`c.faithful = true`); now the one camera. Ed's synthetic position moves
  every frame (the viewer blends his ticks), his facing still steps at 30 Hz.
- "Walking at the camera: no frame's move over 1.5 x Ed's speed" (the fifth pass's mover) became "the front stretch
  starts smoothly" (the change of the camera's own speed per frame < 0.02, from the two 0.25 s stages: 56 u/s² at
  most; one 0.5 s stage started at 7 u/s at once). The stretch has to back off faster than he walks to open the
  distance in front of him.
- "Ed bobbing 0.3 at 5 Hz moves the camera < 0.1" and "Ed moved 3 at once: no jump" (the averaged target's) became
  "a step up 0.5 rounded off (< 0.2 per frame, overshoot < 0.08)", "a steady 3 u/s climb followed with no lag", and
  "a teleport of 41 places it afresh". The merged camera follows Ed horizontally exactly, as the classic did.
- The fall now continues at 8 u/s until the hold lets go (it dropped him 1 at once, which his drawn origin never does).
- New: a jump with a wall 1.6 behind him: largest pitch step 0.013 rad (the classic snapped ~0.4).
- The jitter check judges each frame by the state it started in (the watchdog sets its flag at the end of a frame) and
  counts swing reversals within one swing (it counted across two swings, and the rope's last frame before a swing).
- Clipping (the walks / demos): Ed's mesh cut by the near plane: bar 14 -> 3, north 76 -> 0, pyramide 4 -> 5;
  persos between Ed and the eye: Land walk 3 -> 0, bar demo 4 -> 2. Worse: **the bar demo hides Ed in 286 frames
  (102 before**: the 0.9 hide distance; the demo uses its own direction, without the watchdog), and **one Land walk
  frame has the near plane 0.036 above a floor** (not looked into).
- All other suites pass (check, aicheck, mechcheck, crashcheck, skicheck, viewcheck, portalcheck, sectorcheck,
  castcheck), `swift build`, the SDL frontend compiles (syntax check). docs/controls.png re-rendered (9 is free).

Not seen in the app (never run here): the feel of all of it; in particular the swing (does turning round Ed on its own
in tight rooms feel helpful, or does it turn his camera-relative controls under the player), and Ed moving slightly on
screen on steps now that the world doesn't.

### Seventh pass (2026-11-04): the sliding stages' camera, from the exe (the user: "look at the sliding camera next")
**Read** (the camera's scripts dumped on Totalski, skymap and sud0: identical but for button addresses; the skier's and
the level persos' scripts; the decompiles):
- Totalski and skymap use the same StdCam. **What differs is the shot the level asks for: the camera's dsg39**, which
  its reflex 2 dispatches: 0 B2 (the walking follow), 1 B4, 2 B5, 4 B22, **5 B6, 6 B8**, 7 B10, 8 B20.
  - **5 (B6 -> B23, the ski follow)** is set by the skier's B1 / B11 / B17 / B22, Totalski's start trigger
    (YBA_GenD_DepartMap: once the skier is in his riding behaviour) and skymap's JET_InitSkymap.
  - **6 (B8 -> B7, a fixed place looking at the target: mode 3, PROC 183 / 192 / 194, the place in dsg92 / dsg93)**:
    the finish and retry triggers (SYM_Gen_Arrivee, NBD_Arrivee_Et_Retry), the skier's crash and respawn (B10, B17,
    B22), skymap's JET_InitSkymap (first) and its arrival cut (EBK_Cam_Arrivee, which also sets the speed and later 255).
  - Ed's own scripts write dsg39 once (0) and never read it.
- **Camera B6:** mode 0 (follow); look offset and +0x24 = 0, so it aims at the target's origin (B2's +0x24 is
  (0, 0, 1.35): +0x24 is added to the target point itself, FUN_004a1aa0); angle 0 within 0.05 rad of behind his facing,
  elevation 0.2 within 0.1 (measured from the world horizontal: FUN_004b6909 projects on the plane under world up);
  distance 2 .. 2.7, second range 1.9 .. 7; SetCameraLinearSpeed(110, 130) (FUN_004a2a10 raises 2 x his speed to +0x6C,
  130, then caps it at +0x68, 110: always 110 u/s); SetCameraPair70(1, 15) (record +0x70 = 1, +0x74 = 15: PROC 166);
  SetCameraPair7C(2, 2) (the look-at lag 2); dsg8 = 1 (the numpad locked). CameraFlag word 0: mask 1 off, **2 on
  (the target is GAM_0042b89b: a least-squares line through the last 8 positions, read at the newest; constants 0.5,
  1/3; no lag at a steady speed)**, **4 on (FUN_004a1f30: an angle outside its window steps back at most DAT_0052134c =
  pi / 8 a tick, instead of snapping to the edge)**, 0x10 / 0x200 / 0x800 off, 0x400 default; word 1: 0x800 on (not
  found tested anywhere: unknown), 0x1 / 0x40 default (the record's default flags: +0x92 0, +0x94 8), the rest off.
  CameraFlag's op -1 = the default record's bit (PROC 184 reads record +0).
- **Not resolved: which of +0x70 / +0x74 is the mover's ease-in and which its speeding-up limit.** FUN_004b2e4b reads
  the ease-in from the proposal's +0 and the speeding-up divisor from its +0x30 (or the card's +0xC with word-1 flag
  0x40); the camera's values reach the proposal through untyped copies not followed (the record is copied each frame
  to the working record at 0x521380, GAM_cineinfo_004271b0; nothing reads its +0x70 / +0x74 by name). The fifth pass
  took +0x70 = speeding-up, +0x74 = ease-in: for B6 that is ease-in 15, no speeding-up limit, a camera trailing
  2.7 + 15 s / (1 + s) behind (s his move per tick): measured ~11-12 at the port's 60-90 u/s, looking down up to 1.05
  rad on descents. The other way round (ease-in 1 = none, speeding-up 15) is a tight chase at 2 .. 2.7 gaining speed
  at 220 u/s^2. **The port takes the second**: it fits B6's other settings (the forced speed 110, just above the
  skier's top speed, does nothing with an ease-in of 15; the second range ends at 7). All other behaviours set equal
  pairs (10 / 10, 1 / 1, 2 / 2, 20 / 20). One swap of TC_CAM_SKI_EASE / TC_CAM_SKI_ACCEL tries the other.

**Ported, then dropped after the playtest** (the user: "pure garboleum: way too jittery, jumping everywhere, moving too
fast with Ed, zooming too close"; see "Eighth pass" for what replaced it; this was `ski_rig` in core/src/tc_cam.c):
- The shot: `tc_viewer_camera_shot` (the camera's dsg39), passed as `tc_cam_target.shot`. 5 -> the ski follow; 6 keeps
  the ski follow going (B8's fixed places are **not ported**); anything else -> the walking camera.
- **The start trigger's write stands in the viewer** (port): YBA_GenD_DepartMap is not in the cast (the converter
  reduces it to the port's ski start, PROC 6), so once the skier rides (his card type 2) on a level where he is the
  player (the cast's main alias), the shot is 5 unless the scripts set 5 or 6. And the cast may now write the camera's
  dsg39 (`TC_AI_CAMERA_SHOT_DSG`, the one exception to read_only_for_cast; Ed's scripts never read it).
- From the exe: the follow from the body's own direction, the angles into their windows (yaw within 0.05 of behind his
  facing, elevation 0.1 .. 0.3 + the player's rise; pi / 8 a tick at most outside), the distance into 2 .. 2.7 (times
  the wheel's zoom), aimed at his origin; the type 3 mover at 110 u/s with the two limits (per tick in the exe, as
  rates here); the fitted target (a least-squares line over 0.27 s of frames, read at now).
- **The port's, beyond the exe:**
  - his facing from his drawn pose (blended between his AI's ticks, as his position already was) through a lag-free
    0.05 s filter: the camera held to the tick's facing stepped with him every other frame (0.1-0.19 rad when steering);
    only on the slides (the walking camera keeps the tick's facing, unchanged);
  - the body collides and slides (up to 3 contacts: the exe's FUN_004b3d33 idea; the sphere sweep): it rides on the snow
    rising behind him and along the banks;
  - the line of sight is the exe's thin can-see ray (r 0.1) from 0.45 out of his origin (the body's sphere from his
    origin, 0.63 above the board, scraped the snow and the banks he rides against: he was hidden 33-51 % of a ride);
  - blocked from him, it rises (0.1 s ease) to the lowest elevation that sees him; hidden 0.5 s, it cuts to the spot
    its follow wants (the original's watchdog, every tick on skis, cuts);
  - the player's turn moves it at once and the window takes it back after 0.5 s (B6 locks the numpad); no watchdog
    swing; leaving it, the walking follow starts from where it is.

Measured (scratch probes; the walking camera's numbers on every walking level unchanged from the sixth pass):
- Totalski, a ride with gentle steering: 2.60 from his origin on average, hidden 1.6 % (spans under 0.5 s); skymap
  2.51, 3.8 %. Riding without input (he drifts into the banks): 4.9 % / 7.7 %.
- Turning, the probe's hard steering (left / right every 1.5 s): p50 2 rad/s^2, **p99 ~340 (Totalski) / ~280 (skymap)**
  against the walking camera's ~12 there: this camera turns with his facing within 0.05 rad at 2.7 units, as B6
  does. The largest single-frame jerks come with the eye pulled in against a bank during crashes, where the exe's pi / 8
  a tick catch-up turns it hard.
- camcheck (new, "the ski camera"): down a 27 degree slope at 30 u/s it settles 2.67 behind, on the snow, never
  pulled in; a 1 rad turn in 0.5 s (his facing in 30 Hz steps): largest yaw step 0.0485 rad a frame (the bound 0.05,
  set below stepping with him: 0.067), back in the window; leaving it moves the eye 0.4 in the first frame (bound 1).
- Not seen in the app: all of the feel. In particular: is 2.7 behind and ~1 above the snow what the original looked like
  (the reading question above), the turning with his steering, and the rise over banks.

### Eighth pass (2026-11-04): the slides on the approved camera, with a ski preset
The B6 port is gone (the user's playtest above; its own probe had shown turning 25x rougher than the sixth pass, which
I reported as "inherent in B6" instead of stopping). Kept from the seventh pass: the reading (above), the shot plumbing
(`tc_viewer_camera_shot`, `tc_cam_target.shot`), the start trigger's stand-in, the cast's dsg39 exception, and his
facing from the drawn pose on the slides. The slides now run the sixth pass's camera with a preset (**all the port's**,
not the original's B6; `TC_CAM_SKI_*` in tc_cam.h), chosen when the shot is 5 and the close-up (5) is off:
- 7 behind plus 0.04 per u/s of his speed, at most +3 (9 at 50 u/s), eased as the presets are; 0.35 rad up; no front
  stretch (it zoomed out whenever he turned sharply);
- the rope with his velocity smoothed over 0.45 s (0.2 walking) and 3 u/s of sideways speed ignored (0.5): his steering
  wobble doesn't swing the view, a real turn brings it round;
- the height filter at 0.1 s (0.08), still with no lag on a steady descent;
- no watchdog swing (tried: at his speed it turned the view three times as much, p99 13.5 against 4.0, and hid him no
  less, 72 against 66 frames).

Measured (the probe's hard steering; the sixth pass on the slides -> this): Totalski turning p99 11.7 -> 4.0, max 28 ->
18, hidden 60 -> 66 frames of 3440; skymap 9.5 -> 2.9, 34 -> 17, 16 -> 21. The walking levels' numbers are unchanged.
camcheck "the slides' preset": 9.00 behind at 50 u/s at -0.35; weaving -+ 0.2 rad at 1.5 Hz turns the view not at all
(the smoothed sideways speed, ~2.3 u/s, stays under the dead zone); a 1 rad turn is behind his new way within 0.06
after 4 s; the close-up still wins. Not seen in the app: the feel, in particular whether 7-9 back and 0.35 up suit the
slides, and how quickly it comes round in sharp turns.

### The close-up kept (2026-11-04, the user: "persist the camera height level set by 5")
The close-up (5) was already kept through jumps, swimming, flights (the flight and dying presets take over meanwhile,
then it is back) and in-level teleports and respawns. It was lost by `tc_cam_reset` (entering play with Tab, a new
level's start, the demo) and by a portal to another level (a new viewer). Now `tc_cam_reset` keeps it, and the portal
carry takes it along (`tc_viewer_carry.closeup`, beside the zoom and the field of view). Not carried: a level opened
from the level select (the zoom isn't either). Checks: camcheck (survives a reset; still on after a flight and a
teleport), viewcheck (bar keeps sud0's close-up through the portal).

### Next (user, 2026-11-04)
1. ~~One camera~~ (the sixth pass above), awaiting the user's playtest.
2. ~~The sliding stages~~: the B6 port (seventh pass) dropped; the slides' preset on the approved camera (eighth pass),
   awaiting the user's playtest. Open: B8's fixed places (finish, retry, respawn, skymap's transition and arrival).
3. Candidates seen on the way (not done): hold Ed's control frame while the stick stays pushed, so the rope and the
   swing don't curve his path (his controls are camera-relative: Ed's scripts read the camera's angle, FUNC 2); raise
   the eye over his head when a wall pulls it in close, instead of hiding him.

**2026-11-06:** Ed's autopilot is removed, and with it the `manual` camera input it used. The demo measurements above are history: camcheck's line of sight and clipping reports now come from its scripted walk (the real follow camera; the autopilot had its own direction), and the walk and jitter results did not change.

### The fixed shot (2026-11-13; the user: "do the camera fixed shot", then "make it possible to move it around still")
The camera's shot 6 (its dsg39; camera reflex 2 -> B8, then B7 each tick), read from the fix camera's scripts:
- B8: dsg89 1 -> it moves to the place dsg92 (B7's Action_Camera_GoToPosition, META 30 = META_30Cont_0049daf0: while
  further than 0.1, the place goes to the camera's cine record, GAM_cineinfo_00426f20, and its own mechanics carry it);
  dsg89 0 -> mode 3, put at dsg92 at once. dsg91 1 -> it looks at its target perso (Function_Camera_GetTargetCamera:
  Ed, his origin), else at dsg93; dsg95 1 (and dsg91 0) -> the look point eases to dsg93 by 1 / dsg94 of the way per
  tick. Reflex 2 leaves it when dsg39 changes.
- Who picks it, and the place: the arches (glide to the arch's waypoint, look at the arch, while Ed walks in), the walk-in
  passages (put at the far end's waypoint, look at Ed: the passages into Doc's house, the tower, the ice; three ends,
  TransMaison03 and the stairs Nik_Actor2/3, never give it back: in the original the camera stays there until a camera
  director or another passage changes it), Land's sub-map passages, pyramide's teleporters, cavedoc's Doc, the ski
  finish and retry, the pits.
- Port (tc_viewer_camera.c `update_fixed`): the glide is an ease (TC_VIEW_FIXED_GLIDE_TIME 0.35 s; the camera's
  mechanics' speed is not read). The player's camera: see "The directors' shots" below (turning moves the shot's
  camera; a fresh Jump, Action or Shoot gives the follow back).
- Who may pick it: since the camera directors run (below), every cast perso; the refusal of the characters' fixed
  shots (Suzy, sud0's Doc in his cage, the chameleons, the levels' entrance cameras ...) of earlier that day is gone.
- Checked: portalcheck "in the game" (Land's blue arch: the eye glides 6.2 to the waypoint and holds through the cover;
  turning the camera gives it back and Ed still goes through; sud0's passage: put at the far end's waypoint, 2 s).

### The directors' shots (2026-11-13; the user: "when characters can also take hold of the camera")
The camera directors (family GenD_Cam, 83 level persos; tools/ttre/cast.py no longer leaves them out; CAST flags2
TC_CAST2_DIRECTOR) and the characters pick the camera's shots by its dsg39 and write each shot's parameters, which the
camera's own behaviours read (fix camera, read from its scripts; reflex 2 picks the behaviour by dsg39, 255 = 0):
| Shot | Camera | Directors | What it is | Port (tc_viewer_camera.c `scripted_shot`) |
|---|---|---|---|---|
| 2 | B5 -> B28 | GenCamRap (SDO, MLK), SRU's tunnels | the follow at base distance (dsg76 + dsg77) / 2, elevation dsg78 (B28's `If dsg39 == 2`) | the follow's preset replaced (tc_cam_target.shot_distance / shot_elevation), no front stretch |
| 4 | B22 -> B21 | YBA Rail | mode 3: the eye on dsg82 -> dsg83 at Ed's projection (clamped, + dsg85), eased by dsg84 ((1.95 - 0.15 dsg84) / 9 a tick), looking at him; a zero segment ends it | as read |
| 6 | B8 -> B7 | Cut, ReOrient, the characters | the fixed shot (above) | as above |
| 7 | B10 -> B9 | YBA Orient | the follow at dsg102 (>= 1.6), elevation dsg103, its reference direction dsg106 = dsg100 (turned round at the start with dsg104 when Ed faces along it): SetCameraPivotOffset op 100 stores it (DAT_0051af90, flag DAT_004ffd00) and FUN_004a1310 takes -it for the target's front, so the camera sits on the dsg100 side | the follow's yaw eased onto it (TC_CAM_AXIS_TIME 0.3 s, critically damped), the director's distance and elevation |
| 8 | B20 -> B19 | JFR Mirroir | as 7, along dsg100 or its mirror in dsg107 (B20's formula, dsg108) by which way Ed faces against dsg107, switching after 600 ms (the camera's flag word 2 not read: its 600 ms default) | as read |
- The cast may write the camera's shot dsgvars (TC_AI_CAMERA_SHOT_PARAM: 39, 41, 44, 67, 68, 76-78, 82-96, 100-110);
  the ones the main actor's scripts use (1, 18, 20, 38, 40, 53, 69, 71, 140) stay his.
- Port (the user, 2026-11-13: first "give me the free camera", then "don't just give me back my regular camera; make
  it possible to move around the custom camera"): turning the camera (look keys, right stick, mouse) turns the shot's
  own camera and the shot stays: a fixed or rail eye orbits its look point (yaw, and rise within 1.2 rad; pulled in
  before a surface, as the follow's), a director's follow keeps the player's turn on top of its direction. From the
  fixed and rail shots a fresh Jump, Action or Shoot gives the follow back. A new shot, or the same with another
  place, rail, distance or axis, starts from the scripts' framing again.
- FUNC 59-66 (FUNC_58Etc_0049cc70: Function_Camera_GetDistMin ... GetShiftTeta, the camera record's +0x30 .. +0x4C):
  with 0 the default record (8, 8, 5, 8.5, 0, 0.15, 0.6, 0: the same in every level), else the current one (the
  port's follow: its distance -0.3 / +0.3, -1.3 / +3, elevation). Before, not modelled: cavedoc's ruby lifts
  (SDO_PFDeplaceAscenseur) took shot 7's distance and elevation from them, a number that was not one, and the follow
  kept it for good (the user: "stuck in a top-down state"). The camera now never keeps such a value (tc_cam.c: placed
  afresh; the viewer reads one as none). camcheck rides the lift.
- At the levels' starts: Land's entrance camera (POC_CameraEntree, 7 s), cavedoc's and Transit's spies, cock01's
  armour room (SLY_CamOriente, 12 s), pyramide's slide projector (Gun_ProjecteurDiapo, 13.6 s), BigBoss's intro then
  an Orient director; each gives the camera back by itself (its line taken away with Jump: headless, 30 s each).
  camcheck's Land walk now heads into the return arch by Ed's start (his controls follow the entrance camera).
- The hint scenes (docs/ENGINE.md "Walkable scenes": bar, mammyon, pharmmap, pyr_fou, SpyCarota, spynorth): Ed still
  walks about freely until he talks; then the speaker and the scene's own camera perso (JFR_cam*) take the camera (the
  fixed shot; pharmmap's an orientation too) until the line hands over to the next level: bar 6.3 s to cock01,
  mammyon 23.1 s to lecanyon, pharmmap 8.1 s to marmite, pyr_fou 6.0 s to pyramide, SpyCarota 8.2 s to carota,
  spynorth 5.7 s to north (headless, the line taken away with Jump). viewcheck checks bar's.
- Checked (camcheck "the camera directors"): Ed put at each of the 83 directors for 2 s on 12 levels: 46 pick a shot
  (2: 13, 4: 2, 6: 16, 7: 11, 8: 4; the others trigger on waypoints or other conditions, not met there), the camera a
  number all along, turning it turns the shot's camera and the shot stays (45 of 45). Values seen: shot 7 at 10-20 units and 0.2-1.0 rad, shot 2 at
  3-9 units and 0.3 rad. Not read: the camera's speed caps and smoothing in these shots (the follow's own are used),
  PROC 165 (the speed record), the directors' force on Ed (SRU_ForceToWalkToWayPoint: kept off the main actor).


### Player and directors (2026-11-16; the user: "don't let custom camera scripts take over if the user has already moved the camera", "disallow zoom-level blocking", "if the transition between two angles is too harsh ... animate between them")
**Read first** (the fix camera's scripts, every level's camera writers dumped): the original locked the player's camera
keys in **every** scripted shot: camera B5 (shot 2), B6 (ski), B8 (fixed, 6), B10 (axis, 7), B20 (mirror, 8), B22 (rail,
4) and the dying, swimming, flight and code 17 presets set dsg8 = 1 (numpad 4 / 5 / 6 then only show an icon); only B0,
B2, B18, B25-B27 free it. And the fixed shot looks at **the camera's target perso** (B7 / B8: dsg5 =
Function_Camera_GetTargetCamera, the cine record's +0x10 that PROC 180 SetCameraTarget sets), not always at Ed: the
directors point it at what they show (Land's bridge SDO_BaissePont, cock01's fridge switches, north's flying guard
KEV_ActiveGardeVolantEtCamera, the toaster cameras ...) and back at Ed after. Of the level persos' 345 SetCameraTarget
calls, nearly all non-Ed targets come with shot 6. No level perso calls SetCameraMode (mode 6 is the SE outro's alone).

**Changed** (tc_viewer_camera.c "The player and the directors", "The transition"; all port choices unless marked):
- **The fixed shot looks at the camera's target** (faithful, B7): `shot_target` (tc_ai_globals.cam_target; Ed when none,
  the main actor or his alias). Before, every such reveal stared at Ed.
- **Reveals and framings.** A *reveal* is a fixed shot looking at a place (dsg91 0) or at another perso; a *framing* is
  any shot that frames Ed (the follows 2 / 7 / 8, the rail 4, a fixed shot looking at him). Reveals always take the
  camera (they show what a switch did); framings are hints the player can override.
- **Turning and zooming a shot against walls (2026-11-17, the user: "zooming causes the camera to clip through walls,
  but simply moving it gets it stuck"; wanted: zooming never clips, moving slides along walls, in as far as needed and
  back out after).** look_from used to test the eye's move from where it was: a blocked turn went back to the last one
  that fitted (stuck), and a blocked zoom was kept through the wall. Now it works as the follow does: the turn and the
  zoom are always taken, the eye stands on their line from the look point at full aim height (a perso's feet are on the
  ground) no further than the camera's sphere gets, pulled in at once and easing back out over TC_CAM_RELEASE_TIME.
  Never nearer than TC_VIEW_SLIDE_NEAR (2) by a turn: there (the ground under a low turn, a wall at the perso's side) the
  turn first slides up (the least rise that clears), else stops at the last turn that left the room; when even the
  scripts' own framing has none (an eye designed beyond a wall, as the original's may be) the turn goes on with the eye
  kept 2 out until it finds room, so that case can still show a wall's back face. The follow camera already behaved as
  wanted: on the user's recording no follow frame had a wall between Ed's head and the eye. Turned or zoomed shot frames
  with one: 92 -> 0 (f0-12880). viewcheck's Transit spy orbit now measures from him as drawn and accepts 2 exactly.
- **Shots on a moving perso shook (2026-11-17, the user: carota's green bean, cavedoc's rolling stone and Doc).** The
  persos are drawn between their last two ticks (tc_cast_pose), but the director's shot (mode 6) and a fixed shot
  looking at a perso aimed at its last tick's place (tc_cast_position): at 120 fps the aim jumped every 4th frame while
  the perso glided, a 30 Hz sawtooth on screen. Both now aim at its drawn place (tc_cast_drawn_position, the draw's
  tick fraction), as the shots on Ed always did (ed_drawn). Measured on the user's recording (the bean, f3812-5496:
  the bean's drawn place against the view axis, frame to frame): on-screen jerk 0.0046 -> 0.0019 rad per frame, and
  0 where the player is not turning the camera (what is left is the player's own turn and the glides). The cavedoc
  shots are fixed shots looking at actors (EbK_RoulePierre, FRB_DocCave), the same path: not measured, no recording.
- **A reveal's sector (2026-11-17).** The port draws from Ed's sector and finds the camera's (lights, fog) by walking
  the portals from Ed's head to the eye. A reveal can cut the eye far away (carota's guided platform: 41 units, from
  sector 29 to 21), where that walk stops short and Ed's list hasn't the far sectors: the platform was shown as a void.
  During a reveal the camera's sector is now the floor below the eye (tc_sectors_find, as the exe places its camera
  perso after a jump) and the frame draws its list as well as Ed's (tc_viewer_light.c camera_sector,
  tc_viewer_draw.c tcv_shown_sectors). Framings and the follow are unchanged. Not done: the exe's camera perso tracked
  through the portals every frame (the port's camera has no sector of its own).
- **The player's hold, per directed stretch** (from a director's shot until none has been on for 1 s,
  TC_VIEW_STRETCH_GAP; the directors hand over from one to the next as Ed walks): once the player turns the camera
  during a framing, takes a fixed or rail eye back (fresh Jump / Action / Shoot, as before), or turned it less than 2 s
  (TC_VIEW_OWN_RECENT) before a framing begins, the camera is his for the rest of the stretch: the follows keep their
  distance and elevation but stop turning onto their axis, new framing eyes don't take it. A framing eye already on
  stays on when turned (the 2026-11-13 orbit).
- **Recentre gives it back** (X / middle button / L2): the hold and the release cleared, the follow recentres onto the
  director's axis when one is on (tc_cam.c `turn`), else behind Ed as before.
- **No zoom blocking:** the close-up (5) wins over a director follow's distance and elevation (its direction kept;
  tc_cam.c `preset`); in a fixed or rail eye the wheel and 5 dolly the eye along its line to the look point by the
  ratio they change the follow's distance (`shot_dolly`, not nearer than 1.5, pulled in before surfaces).
- **The transition:** switching into or out of a fixed or rail eye (the original cuts) eases from the view shown before
  (smoothstep on position, yaw, pitch; 0.3-1.0 s by distance and turn, the turn at most ~3.5 rad/s at its middle), when
  the two eyes are within 25 units, look within 2 rad of the same way and no surface is between them; otherwise it
  stays a cut (a swoop through a wall, across the level or round to face the other way reads worse). The follow's own
  yaw runs on underneath (tc_viewer_shot.live_yaw); teleports, first person, a pause, a portal's camera settle it.
- **The scripts' eye (2026-11-20).** The cast reads the camera perso's place (InPersoContext(camera, GetPosition)):
  cock01's guards' scenes (SDO_GNPSActive / ArreteED / BasFrigo / HautFrigo / HautFrigo2, B15 and B16) wait for the camera
  within 0.2 of the place they sent it to before they let Ed go. The port fed them the shown eye, which the player's
  turn of a shot, or his taking it back, keeps elsewhere: in the user's recording 2026-11-20_023738 the mouse moved as
  B15 began and Ed stayed held (the exe's camera goes there whatever the player does). Now (tc_viewer_shot.scripts_eye,
  tc_cast_set_scripts_eye; port): while the scripts' shot is the fixed one, the cast's copy of the camera is the shot's
  own eye when shown (without the player's turn), else a glide of its own to the place (the same timing, a straight
  line); otherwise the shown eye, as before. **The player steers by the shown eye**: Ed's scripts turn the stick by
  FUNC 2, the angle from him to the camera perso (dsg68 = 180 + it, every tick); the camera's ghost now holds both eyes
  (tc_ai_perso.shown_position beside position) and the player character's reads of its place (perso_position: Ed, a
  chameleon, the skier) get the shown one. The attempt of 2026-11-20 (commit e1c8642, removed in 5bd89b5) wrote the
  shot's eye for everyone during every scripted shot, follows included (where that eye is stale): his steering went by
  it, the likely cause of the broken tracking. Checked: the recording to 25 s (Ed walking in camera 119's fixed shot),
  then the shot turned, or dismissed with Jump, and the stick held 3 s: Ed's place, heading, dsg68 and the camera the
  same on both builds. Left alone, the two eyes are the same: from the recording's 56.5 s with no input, both builds
  print the same 60 s. Not covered: a chameleon or skier reading the camera other than through FUNC 2.
- **The fixed shot's glide** (dsg89 1, B7's GoToPosition; the camera's mechanics' speed not read): was an exponential
  ease of the eye's position (0.35 s, full speed at once, and a straight line that swung the view round Ed when it
  passed near him); now a smoothstep round the look point (direction, height angle and distance eased together),
  0.5-1.6 s at ~15 u/s, and its first frame's turn to the look point is the transition's.

camcheck (new and changed; the walk / jitter / clipping numbers unchanged): each director now starts with a recentre
(the hold of the last one's turn would otherwise keep the next framing off: the test turns, then teleports within 1 s);
Ed stays 2.5 s per director (the glide is longer; BigBoss picks 5 shots of 10 at 2.5 s, 6 at 2 s, test timing only),
the turn waits for a glide to arrive. "The player turns their shots' camera and the shot stays" 43 of 45 picks (the
other two never got a turn in the window); "the reveals look at the perso the director named" 1 of 1; "the wheel
dollies a fixed shot's eye back" 8 of 15 (the others against a surface behind); "switches animated" 2 of 12 (10 stay cuts:
far apart, a wall between, or a turn round), the blend adding at most 0.055 rad a frame; "a glide turns the view at most
0.046 rad a frame"; "the player's hold" (cavedoc's first axis director: left alone it turns onto the axis; turned just
before, it stays where it was 2.5 s on; recentred it is on the axis; turned again, it stays turned).
Not seen in the app: all of the feel; in particular whether 2 s / 1 s are the right windows, and whether the reveals'
targets look right in each level.

**After the user's first look (2026-11-16, same day):** "the camera lock for the moving ruby platform does not fire at
all; it might have to do with the Ed camera closeness (5)". Changed:
- the close-up no longer replaces a director follow's framing: it **scales** its distance (x 4 / 7, as it does the
  follow's) and keeps its elevation and direction (tc_cam.c `preset`). With 5 on, cavedoc's crumbling rubies' shot 7
  (distance 8, 0.6 rad) is now 4.6 away at 0.6 rad; before, 4 away at 0.15 rad, the framing all but gone.
- only a deliberate turn counts for the hold: TC_VIEW_TURN_MIN 0.08 rad within ~0.3 s (a decaying sum; a mouse's nudge
  or a stick's drift no longer takes the camera); the "turned just before" window is 1.5 s (was 2).
- the hold ends once the camera is left alone 4 s (TC_VIEW_HOLD_IDLE): the follow's axis comes back (critically damped).
  An eye the player dismissed (Jump / Action / Shoot) stays dismissed until the scripts give a new shot.
- camcheck: "the player's hold ends when he leaves the camera alone (4 s)", "with the close-up on, the director's
  framing still fires" (cavedoc's first axis director: on its axis, 5.71 = 10 x 4 / 7 away, at its 0.6 rad).

**The game menu** (the user, 2026-11-16): leaving it for the game goes on from where its drift left the camera, not
back to the view the game was paused on (tc_viewer_set_game_menu; menucheck). Photo mode (P) still puts its camera back.

**Turning a fixed or rail shot: the eye's collision (2026-11-16; the user: turned round Agent XYZ in Transit, the camera
"clips through and gets stuck between Xyz and the ground").** Cause: a shot looking at another perso looks at its
origin, at its feet, and the turned eye was kept off the level by one ray from that point back to the eye. Transit's
spies stand inside invisible collision walls 0.4-2 from them (they keep Ed off them; the original's fixed camera,
which never collides, looks through them): the ray met them at once and the eye was put 0.3 from his feet, against the
ground. Now (tc_viewer_camera.c `look_from`, `eye_path_clear`, `orbit_eye`; port):
- unturned and unzoomed, the eye is the scripts' as it is (no collision, as the original's);
- turned, it orbits a pivot at the scripts' eye's distance (times the zoom's): a perso's feet raised to the follow's
  aim height (1.35), eased in over the first 0.3 rad of turning; within the follow's elevations (-0.35 .. 1.3 rad);
- it moves from where it was shown last frame only where the camera's sphere passes (tc_cam_clearance, the follow's own
  test: the level swept, the drawn persos' surfaces; the perso it looks at left out), else the turn stops where it last
  fitted (the scripts' framing at worst).
viewcheck "turning the spy's shot orbits him": Transit's sheep spy (18), 4.5 s of turning down, up, left: never nearer
than 11.05 to him (the scripts' 11.15), the eye above his feet; before, 0.03 from his chest.

### After a death (2026-11-17; the user: the camera "gets stuck behind walls")
- **Read:** a fall's death shot is the level's own (north's World WNorth2, its R0 at z < -105: a fixed shot 6 above the
  spot, looking down at it, then Ed's death); the original then reloads the level (GameAction0, engine state 9), so the
  camera starts afresh.
- **Port:** the level goes on after a respawn (docs/ENGINE.md "Saved variables, the skier's start, restarts"), and the
  camera's dsg39 stayed 6: the eye sat above the pit, behind every wall between it and Ed's checkpoint. Now a respawn
  puts the camera's variables back to the level's (those the data saves with the player or the level kept; tc_ed_ai.c).
  Whether the exe's reload re-inits the fix persos' variables so is not read.
- **Measured** (camcheck's clipping audit, level geometry between Ed's head and the eye): the follow camera 0 frames on
  all walked levels; what is left are cutscene reveals while Ed walks off (north's flying guard, cock01's armour room:
  docs/BUGS.md "Linux playtest up to Glacier Cocktail") and sud0's mummy waiting for its dialogue to be passed (a test
  artefact: the walk presses no Jump). Check: viewcheck `platforms_scenario` (north's fall).

### What the camera collides with: not the foliage (2026-11-21; the user: "the camera goes all haywire when Ed clips through something")
- **Found** (the user's recording 2026-11-21_133144, sud0's start, replayed exactly; a scratch build logging
  `clear_distance_r`): the eye was put on Ed's head six times in 14 s and Ed hidden, then eased back out, and the
  watchdog, every side "blocked", swung the view round (0.8 rad between 4.0 and 4.9 s, no input). Every one of those
  pull-ins was the sweep and the ray meeting sud0's **sctfeuille3**, a bush about 1 unit across that Ed was standing
  in. It is a virtual sector on no sector's collide list: nothing collides with it, so Ed walks through it, as in the
  exe. The camera did not: it tested every surface of the level (no sector row).
- **Read** (earlier, not re-read: docs/NOTES.md "The other two sector lists", "Fifth pass" above): the exe's camera
  perso sweeps its own sector and that sector's collide list, its can-see ray the camera's and the target's sectors; it
  never meets a sector on no list.
- **Port:** the camera's tests (the follow's sweep, ray and watchdog search; the shots' turning and zooming,
  `shot_clearance`; the blend-or-cut ray, `blend_begin`) take `tc_sectors_camera_solid`: every sector that is solid for
  anyone (not virtual, or on a collide list). That leaves out the skies, foliage, sud0's falls and the like. Still no row
  of its own: the camera must not see through anything Ed could not walk through. Retail only: the Special Edition's
  sectors have no virtual flag (docs/SE.md "Sectors"), so there it still tests everything.
- **Checked** (headless): no portal leads into a left-out sector and no perso is placed in one (two of Totalski's are in
  Univers, which has no triangles). Ed placed in the bush with the camera turned once round him: the eye within 0.9 of
  him in 243 and 191 samples of 421 at two spots before, 0 after (never nearer than 6.3). A static scan (the follow's
  line, 7 units up 0.45 rad, 8 ways from floor points of every sector) finds the lines that now go on past a left-out
  sector rare (0 to 2.7 %), almost all through skies, foliage, falls and gates. The most is carota's ceiling
  **sctplafond01** over the sctrepair01* rooms (139 of 5840 lines): one-sided, facing down, so from above it is not
  drawn and the camera looks down into the room through it (not looked at on screen). camcheck's walk audits use the same
  set; their numbers and the jitter's are unchanged.
- **Not this:** at the recording's 9.79 s Ed stood inside HEG_SuzieTotalski (no collision of her own), and the sight
  test against the drawn persos put the eye on his head the same way (docs/BUGS.md "Camera Inside Persos").

### Persos at Ed (2026-11-21; the user's recording 2026-11-21_140656: "the bug on both Suzie and the thermometer", and "free-cam when he's talking to other characters")
- **Found** (headless, a scratch build logging the camera's tests): in the recording the eye went onto Ed's head at the
  thermometer HEG_PiqueArgentTomate (4.98 s; Ed's head 0.07 from it) and at HEG_SuzieTotalski (10.76 s; his head inside
  her), then sat with its near plane in them (115 and 136 frames). Both are cast actors without collision, which Ed
  walks into. The sight test against the drawn persos stopped the eye at the first perso surface on the line from his
  head; its test for "inside one" counted crossings over all persos at once, and Suzy's open parts gave an even count.
  The same rule took the eye into his head beside anyone he talks to: Ed 0.8 in front of seven sud0 characters, the
  camera turned once round him, the eye was within 0.9 of his head in 21 to 199 of 421 samples.
- **Port** (`camera_sight_test`, tc_viewer_camera.c): the crossings are taken per perso (its parts as one: where it starts
  and ends along a 30-unit ray). A perso is **passed** (the eye goes beyond it) when stopping in front of it would leave
  the eye nearer than `SIGHT_PASS` (1.2) to his head, when his head is inside it (an odd count, two more rays agreeing),
  or when the eye cannot sit clear of it (its radius off every perso surface) anywhere outside 1.2. Without room beyond
  (`SIGHT_ROOM`) before the next thing, the passed persos are left out: Ed stands in them and they may hide him, but the
  eye does not go into him. The near-plane nudge (in towards Ed while a surface is within its radius) stops at 1.2, and
  when no clear spot is found the eye stays where it was. What the camera's sweep meets (persos of collide priority
  74 or less, by the exe's rule) still stops it as a wall does. tc_viewer.mesh_ghost (the actors without collision) is
  gone, replaced by mesh_perso (which perso a part is).
- **Measured:** the talking orbit above: 0 samples in Ed beside all seven but Doc in his cell (157 -> 56: the cell's
  walls). Ed placed where the recording had him at the thermometer and in Suzy, the camera turned round: 163 and 161
  samples in Ed before, 0 after. The recording itself replays exactly up to 4.98 s and drifts from there (Ed's controls
  follow the camera), with no pull-in at 4.98. camcheck (the jitter and shaking numbers unchanged): the eye in Ed walking
  into Suzy and the tomato 1090 -> 493 frames (the rest: walls and the bonus rock HEG_PierreQuiBloqueLesBonus1 right
  behind him, the camera's sweep), cavedoc's walk 151 -> 36, bar's 499 -> 473; the near plane in a perso 2 -> 13 on the
  walk into Suzy and the tomato (10 of them one wedge: a wall 2.6 behind Ed, the tomato between, no clear spot at all),
  1 -> 0 in bar; a perso between Ed's head and the eye more often (61 -> 204: the eye beyond the one he stands in).
  camcheck's walk into them starts afresh when a portal takes Ed (backing from Suzy now reaches ZOR_ArcheTotalSki), and
  counts the frames with the eye in him (they were left out, as Ed is not drawn then).

### Walls right behind Ed: the climb and the search (2026-11-21, late; the user: "make it proper for all cases", "trace and fix all spots")
**Port** (tc_cam.c, tc_cam.h `TC_CAM_CLIMB_*`, `TC_CAM_SWING_FAST`, `TC_CAM_RELEASE_OUT`, `TC_CAM_URGENT_WATCH`):
- **The climb:** the follow's line blocked within 1.6 of Ed's head: the nearest elevation step (0.2 rad) up or down (up
  first; down as far as -0.35 under a low ceiling, up to 1.35) whose line clears 1.6, eased in (0.25 s) and back (0.8 s).
- **The watchdog's search, two-dimensional:** turns of k pi / 8 either way from the view and climbs / dips together, the
  cheapest first (turn + climb, a dip 1.5 x); the first open to 3 wins, else the most open. With the eye in Ed it looks
  at once, rest or not, every 0.1 s while nothing is found; any spot taking the eye out of him (1.2) counts; its swing is
  fast (0.15 s); the eye eases out of him in 0.12 s instead of 0.6; the climb its spot needs is held while it swings.
- **Measured** (core/tests/wallrig.c, a scratch rig kept for next time: `cc -O2 -Iinclude tests/wallrig.c
  build/libtoniccore.a -lm -o build/wallrig && build/wallrig ../files/out/ttlv sud0 pyramide cock01 ...`; Ed put on 80
  floor spots per level with a wall within 1 behind his head, no input, frames with the eye in him over 0.5 .. 2.5 s;
  `PER_SPOT=1`, `TRACE_SPOT=n`, `SURVEY=1` for detail): before all of this / now: sud0 18.6 % -> 1.2 %, pyramide 25.0 ->
  6.0, cock01 13.8 -> 4.4, north 7.0 -> 0.9, carota 7.0 -> 1.0, bar 37.8 -> 1.9, Land 2.1, LeCanyon 0.4, marmite 0.1,
  cavedoc and Transit 0 (with a 0.12 s swing the numbers were a little lower, but its steps broke camcheck's 0.1 rad a
  frame limit in bar: 0.15 s now, 0.081). Still stuck at the end: pyramide #12 (Ed dying in a pit: the dying shot) and cock01 #10 (Ed
  falling in a shaft, one thin opening). camcheck: no failures; viewcheck's recentre passes.
- **Next:** pyramide's and cock01's remaining 4 % (not traced yet: run the rig with PER_SPOT=1, then TRACE_SPOT); the rig
  places Ed on non-standing spots too (water, falls): filter or keep as is; a look at the climb on screen.

### Cameras the scripts drive (2026-12-11; the Special Edition's cast; `tc_cine.h`)

Two ways of directing. Retail's cast asks the fix camera's own script for a shot (its dsg39: "The directors' shots"). The
Special Edition's cast calls the exe's camera module itself; Retail's never does. The primitives are the same in both exes:
- **PROC 161** ChangeCamera gives the view to another camera standing in the level, or back to the main one.
- **PROC 177** the mode (0 follow, 2 locked, 3 stay where it is and turn, 5 a pair, 6 watch), **180** its target.
- **PROC 183** puts it at a place at once; **META 30 / 31** send it to a place / a waypoint and wait until it is there.
- **PROC 186 / 187** the second perso of a pair and its framing (`FUN_004a6b20`, `FUN_004a6d90`): Ed and the guard he fights.
- **COND 75 / 76 / 82, FUNC 75, PROC 103** read it back (who has the viewport, in which mode; sight of a perso).

`tc_cine` keeps what those calls leave; `tc_viewer_camera.c` shows it under the same rules as Retail's directors: the player
may take the camera back, transitions glide, the zoom is never blocked. Port choice: META 30's speed (0.5 to 1.6 s by the
distance; the exe's mechanics carry it). Not modelled, and counted as skipped: the module's fine settings (PROC 163, 165, 170-173, 182, 184,
192: distances, speeds, offsets, angles), as the follow camera is the port's own. Seen in the
app as pictures only (pyramide's switch, Land's opening), not played yet.

**The main camera on somebody else than Ed** (PROC 180 in follow mode; `follow_other`): Land's opening holds Ed for 5 s and points the
camera at a guard dropping in, 70 units away. It used to stay behind Ed; now it glides there, follows the guard and comes
back. Port choice: the exe's follow turns behind him, this one keeps the side it came from. Only on levels with cameras of
their own (`TC_CAST2_CAMERA`): Retail's Transit and cavedoc leave a target set for 12 to 16 s while the camera follows Ed.
Measured over a 6 minute walk of every level: never in Retail; in the SE only Land, 6.7 s at the longest, never stuck.
To judge: as the second guard walks up, he fills the picture for a moment before the cut back.

**The eye on Ed's head in a fight (fixed, both editions):** the port sweeps the camera's sphere from Ed outwards. A perso's own ZDR
zones stop every mover whatever its priority, so a guard's invisible body zone at Ed's head stopped the eye there at once (7
units in one frame). That sweep now leaves zones out (`tc_collision.self_skips_zones`); the sight test still keeps the eye
off the drawn perso. Measured over 20 s beside 8 SE guards: 6 snaps before, 0 after, 1 ordinary pull-in left; 3 retail
guards, camcheck's figures and 60 s on all 33 retail levels unchanged.
