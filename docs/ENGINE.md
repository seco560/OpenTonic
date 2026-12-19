# The engine's entity loop: persos, the frame, the passes

How the original runs its characters ("persos") every frame, read from the exe, and how the port follows it. This is
the model the port's world is built after (docs/DIRECTION.md): one kind of entity, one loop, in the exe's order. Keep
this file rewritten, not appended: what is read, what the port does, what is open. Started 2026-11-04.

Marking: **read** = read from the exe or the data (function addresses given); **port** = the port's own choice;
**open** = not read yet.

## A perso
Every character, prop, trigger and manager is a perso: a SuperObject of type 4 in the dynamic world, whose data has
- **std game** (perso +4): active (+0x18), the frame mark (+0x19), dead (+0x17), hit points (+0x14 / +0x15), the
  re-init flag (+0x20), run mechanics (+0x2A), animate without mechanics (+0x2B), the squared activation radius
  (+0x2C, -1 always), "visit my children" (+0x31), the last frame it ran (+0x10, against the frame counter
  DAT_008bd088). **read**
- **brain**: its AI model (behaviours, reflexes, dsgvars), docs/NOTES.md "AI interpreter".
- **3D data** (+0): states, animations, the object list, the shadow (docs/NOTES.md "Level structure").
- **dynamics**: the mechanics by ID card type (docs/NOTES.md "MEC physics", docs/DECOMP.md).
- **collide set and zones**: ZDM (its own collision), ZDD / ZDE (detection), ZDR (what others collide with).
- **sector info**: the sector it is in (docs/NOTES.md "Sectors").

Ed is not special in the exe: he is the perso on the main-character list. Everything that acts on him (a lever, a pit,
the game flow) is another perso's script using these parts.

## The frame (main loop, unanalysed code around 0x428a69; disassembled from the dump with capstone)
In order, in normal play (`[0x4ec728]` not 0; else 0x434680 instead of the two passes) **read**:
1. 0x4832f0, 0x41cd30(DAT_008bd094), 0x41cc90: **open** (timers / input?).
2. **Always awake:** every perso on the list 0x8c172c (`FUN_0043bce0`) gets its frame mark, std game +0x19 := 1
   (`GAM_00423da0`, 0x428a8f), whatever sector the main character is in.
3. The main character (DAT_008c1720's first node): 0x449350, 0x452900 (his sector info: **open**), then
   **`GAM_00428490`(his sector)**: marks the persos of that sector (sector +0x1C) that are active and whose
   `GLIGLOU_Tex_00441070` byte is <= DAT_008c175a, and through `GAM_00428400` those of each sector on its activity
   list (+0x64). Unmarked ones get `GAM_0041ee20` (**open**: put to sleep?).
4. 0x425e80, 0x482d80 **open**; the frame's counters reset (0x8c1ca4, 0x8c1cbc, 0x8c1cc4, 0x8c1ccc).
5. **Run first: `GAM_004287b0`.** When the list 0x8c1738 is not empty (its count, 0x8c1740), each perso on it that is
   marked, active and not yet run this frame runs (`GAM_00428070`); one that is not gets `GAM_00416be0` (**open**).
6. **The dynamic world: `GAM_00428550`(DAT_008c1e38, 0, 1)**, recursive in tree order. A perso runs
   (`GAM_00428070`) when marked, active and not yet run this frame (+0x10 != the frame counter), so the run-first ones
   are not run twice; children are visited when the parent ran or has +0x31.
7. 0x424c10, 0x429d00, 0x429520 **open**; 0x445710(time x constant) **open**.
8. **The world perso:** 0x42ea30(DAT_008c1744), World's SuperObject. **open** (what it does with it).

The second path at 0x428bb0 (another engine mode) only marks (steps 3's `GAM_00428490`). **open**: which mode.

## One perso's frame: GAM_00428070 (read; the parts the port has are cross-referenced)
Skipped if already run this frame. Then, roughly: the "dead" handling (+0x26: `GAM_00428010`), `GAM_0041f2a0`,
`FUN_0043cc20` when +0x2B (animate) is set, the frame stamp; the main character takes a short path when
`DAT_008bc740` is set (a cutscene mode: animation only). Otherwise:
- without mechanics (+0x2A clear): `GAM_0042aaf0`, `GAM_00417810`, **the AI** (`GAM_PersoFrame_0042b520`: the
  brain, gated by the activation radius);
- with mechanics: `GAM_0042aaf0`, the animation (`GAM_PlayAnim_00415bb0`, `GAM_PlayAnim_Update_00415c00`: the
  animation events, root motion), the MS way (`GAM_00427830`), **the AI**, then the animation's advance
  (`GAM_PlayAnim_Advance_00415fb0`, `GAM_PlayAnim_004161b0`);
- then `GAM_0041df30` (with the console's display flags), `GAM_0042df50`, `GAM_004309a0`, `GAM_0042f3c0`, and **the
  sector walk** (`GAM_0042c810`: through the portal faces from the last position, docs/NOTES.md "Sectors") for persos
  with mechanics.
The mechanics themselves (the integrators, the collide-and-move) run inside the AI step's requests and
`GAM_PersoFrame_0042b520`: docs/DECOMP.md.

## The data: the engine's lists, from the level's .gpt (read)
One stream read in `GAM_Initeng_0040de70` (0x40e259) fills the engine globals 0x8c1714..0x8c175c; the fix-up loops
right after (0x40e30b, 0x40e358) link the nodes ({SuperObject, next, prev, list}). In every level the block's lists
sit at gpt + 0x4d90 (after the 3 perso-in-fix records): `LevelData.engine_lists` (tools/ttre/level.py) reads them.
| global | what | in the data |
|---|---|---|
| 0x8c1720 | the main character list (n = 1; read again right after the block) | Ed / the skier |
| 0x8c172c | **always awake** | the camera, World, the cheat-code reader, HEG_Inventaire, FRB_MoreBees, NBD_Feuque, the lightning / weather managers, a few level managers (north's drakkar, auto-guard; skymap's cloud hole) |
| 0x8c1738 | **run first** (count 0x8c1740) | what others stand on or push: platforms, lifts, bridges, the Saturn rings, sud0's arena blocks and the boss mushroom's platforms, the cavedoc crate BEM_Caisse1 |
| 0x8c1744 | the world perso (World) | handed to 0x42ea30 every frame |
Counts (always / first): bar 5 / 0, BigBoss 5 / 1, carota 6 / 4, cavedoc 6 / 6, cock01 8 / 13, death 4 / 0, Land 9 / 21,
LeCanyon 8 / 1, mammyon 3 / 0, marmite 7 / 6, north 12 / 13, outro 4 / 0, pharmmap 3 / 0, pyr_fou 3 / 0, pyramide 7 / 4,
skymap 8 / 0, SpyCarota 3 / 0, spynorth 3 / 0, sud0 9 / 11, Totalski 8 / 0, Transit 5 / 0. Some persos are listed twice
(the camera, World): harmless, the frame stamp runs each once.

**Why "run first":** the riders (Ed, the crate's pusher) collide with these persos' collision where they are this
frame, so their mechanics come before everyone else's. The port has no moving collision yet (below), but the order is
the hook for it.

## The port today
- **tc_cast (core/src/tc_cast.c)** is the loop for the level's persos: the always-awake list and the sector /
  activity marks decide who is awake (.ttlv CAST flags 4 and 8, tools/ttre/cast.py). Each tick (`tc_cast_tick`, from
  tc_main_tick) runs the run-first persos (its `step_first`), then the dynamic world's walk with Ed (the main
  character's step) at his own place in it, as the exe's frame does (**read**; the run-first pass in level perso order:
  **port**, the exe walks that list's own order). An actor's sector follows it through the portals when its mechanics
  move it (`tc_sector_move`, GAM_0042c810).
- **Ed** is stepped by tc_ed_ai, his own driver, at his place in the walk (since 2026-11-13; before, between the passes).
  Folding him into the same loop is the direction (docs/DIRECTION.md, point 2). Since 2026-11-13 he is the **main
  character** (tc_main.h: the exe's main-character list): his physics, scripts and the tick around him (run-first
  persos, Ed, the rest: `tc_main_tick`) left the viewer, unchanged (the gate's logs and replay hashes identical). Later
  that day: the cast steps him (`tc_cast_tick`: the run-first pass, the main character's own step through
  `tc_cast_main_ops`, since 2026-11-19 his actor's **brain**, tc_brain.h, the rest), and the main character is a
  **slot** another character can take (`tc_character_ops`, since 2026-11-19 the same brain table; `tc_main_take`): the
  toy car takes it when Ed gets in and gives it back when he lands (below, "Vehicles"). Proven
  unchanged too, the car ride included (viewcheck's car ride: a hash of Ed's drawing, the car and the camera on every
  frame of a hop in, a drive and a hop out). Then, the same day: **the game goes on while Ed drives** (the cast's passes
  round him riding the car, his scripts asleep, his AI record where the car carries him, the game's clock running: a
  scratch export of sud0 with a car showed the clock and the cast going on, the main actor within a tick of the car;
  before, everything held, the main actor 42 units behind); the ride's hop in, drive and hop out are drawn as before
  (viewcheck's stage hashes), only his clock after landing has moved on. And **the exe's tree order** (`tc_cast_tick`):
  he runs at his own place in the dynamic world's walk (his main_id), not before all the others. He is near the top of
  every level's tree (id 1-5; at most 2 rest-pass persos before him: marmite), so this changed nothing the gate sees.
  **Ed and the cast merged (2026-11-13, the user: "for real"; playtest pending):**
  - one dynamics record for every perso (`tc_mec_dyn`: walk, fly, swim, ski, lift, float, contacts), Ed's and the
    actors' alike; an actor's AI, dynamics and physics body are pointers, to its own or (Ed) his driver's;
  - **Ed is the cast's actor** `main_actor` (`actors[count]`, out of the cast's loops; `tc_cast_attach_main`): his id,
    always awake, his own collide set (PCOL main), his states, cards and bodies from his model;
  - **one mechanics dispatch**: his mechanics are the cast's (`tc_cast_main_mechanics` -> `card_step`, as every actor's):
    the walkers with a body (`walk_step`: with it Ed's turns are capped by his card's max turn, MoveLift's detach lets
    go of his carrier, his scripts' COND 51 sees water at last), 6, 7, 10, 12; the card types only Ed's code had (1 2 5 8
    11) and a state without a body or a card are the shared step (`tc_mec_perso.c`, moved out of his driver: his
    capsule), which the cast's persos use too (pyramide's type 8 states: the false teeth 335 and its family, which
    turned in place). The float integrator (7) takes the exe's root motion push (GAM_0042a8d0) when the scripts make no
    move, and a perso with a capsule collides through it;
  - his position is published by his mechanics (exe): the persos after him in the walk see where he is now (a pit
    marker catches his fall a tick earlier: castcheck).
  The gate passes as before (movecheck's pyramide paw failed before all this); camcheck's walks, castcheck's levers and
  pits, movecheck's rows moved with it. Still his own: his driver's step round the shared parts (the pad, the portals,
  triggers and mode zones the exporter reduced to data: docs/DIRECTION.md's fold-back), his drawing from EDPL. Not his
  to switch: Super Ed and the other transformations are Ed's own behaviours.
- **Perso collision (2026-11-05):** each perso's collision is its own (.ttlv PCOL, tc_obstacle.h), no longer baked
  into the static world. Cast actors pose theirs after each step (state animation, position, tilt); the others stand
  at their frame-0 pose. Ed's sweeps meet them by the exe's rules and tests (below); `FUNC 54` and riding work.
- **The cast's mechanics** (tc_cast_mec.c, .ttlv CMCS, CMEC before 2026-11-19): card types 6 (MoveLift), 7 (pushed and floating things), the
  walkers 0 / 4 / 12 (below, "Walkers") and the projectiles 10 ("Perso motion"); since 2026-11-13 also 1 2 5 8 11
  through the shared step (tc_mec_perso.c, above). Type 9, rolling stones, since
  2026-12-10 ("Rolling stones" below); 3 is the camera, outside the cast. **Only a perso with dynamics has mechanics**
  (Perso +8 and its first pointer: `GAM_MecFrame_0042b2b0`; AI_00492010 / AI_00491f80 don't place one without either):
  most fixtures have none (doors, hives, targets, fires, the bonuses, carota's springs) though other persos of their
  family do, so their states hold cards that mean nothing to them. CAST flags2 bit 4 (cast.py `_has_dynamics`,
  TC_CAST2_DYNAMICS), since 2026-12-10; before, the port moved and placed them by their family's cards.
- **Activity (read, ported):** a perso's AI runs only while the main actor is within its activation radius (std game
  +0x2C squared, -1 always: `GAM_PersoFrame_0042b520` compares it with DAT_008bc744, the squared distance
  `GAM_0042a680` sets), and only in an awake sector (the marks above). Its **mechanics run whatever the radius**
  (`GAM_MecFrame_0042b2b0` after the AI, gated by +0x2A only): a perso out of range keeps what its animation's root
  motion does. tc_cast step_actor: `think` = the radius test, mechanics after it.
- Left out of the cast (**port**): the fix camera (its shots are the viewer's: docs/CAMERA.md), the cheat-code reader, the persos the exporter reduced
  to data (Totalski's obstacles: TRIG; the light managers: LAIS; the skier's portals on Totalski and skymap; the hint
  scenes' "press Start"). Each is a stopgap to fold back into the cast, one subsystem at a time (docs/DIRECTION.md).
  **Folded back 2026-11-13:** the portals Ed takes (the arches, the zone teleports, sud0's walk-in passages:
  docs/PORTALS.md "The arches run themselves") and the other level changers (Doc, Land's passages and falls, the
  canyon's retry, ...: docs/PORTALS.md "Level changers"); the camera's fixed shot that they pick (docs/CAMERA.md "The
  fixed shot"); the camera directors and the shots they and the characters pick (docs/CAMERA.md "The directors'
  shots").
- **The game's requests from any perso (2026-11-13, read):** GameAction2 (the cover), ChangeLevel (PROC 7) and
  ChangeMapAtPosition (PROC 29: GAM_Basic_00410640, the level with an arrival place and camera place) from any actor go
  to the host (tc_cast game_cover / game_level / game_place / game_camera_place), and every actor reads GameState63
  (before, the hint scenes' speakers only). PROC 8 (0x488580 case 8: two persos, two positions, a fifth argument
  evaluated and unused) and PROC 27 SetPositionFrom place a perso through AI_00488010: it is put at the position (the
  exe's two calls, AI_00492010 then AI_00491f80, place it 0.5 higher, then there: DAT_004d2cc0 = -0.5, DAT_004d2cc8 =
  0.5), taken off what it rides (GAM_00428ea0), and activated (GAM_Objinit_004199f0, PROC 5's); one without dynamics
  is not moved. Port: this perso's own placement goes through its mechanics (the cast's place_actor; Ed's own keeps
  the driver's "more than 2" rule); another perso's is tc_ai_perso.place_requested: the cast places an actor before
  its next step, Ed's driver at his next step (then the reveal, as GAM_00410ca0's), the camera's host aims the camera
  from there. A perso kept off the main actor (keep_off_main) cannot place him. Before, a cast perso's own
  SetPositionFrom did nothing: Totalski's icicles fell once and stayed down (now they go back up after 3 s and fall
  again: checked, movecheck with MOVE_SECONDS=12). About 60 other cast persos call it (marmite's crates and pistons,
  pyramide's falling stones, north's coins and slabs, Transit's ducks ...): movecheck's rows moved, not checked one by
  one. Those that would place Ed (pyramide's sarcophagus teleports, YAS_Sarcoport) are not allowed to (keep_off_main):
  not yet.

## Moving collision, read (2026-11-05; all **read** unless marked)
The port's plan for it is at the end of this section.

**Who collides with whom: `MEC_SweepPass_0043c830`.** Both sweeps of the mover's ZDM (the flag-8 one and the rest)
first test the persos in its sector's character list and in those of every sector on its +0x58 list (not itself),
through `FUN_0043c640`, but only when the mover's own collide set byte **+0x35** is 1. Then the sector's static trees
(`FUN_0043c410`). Per other perso (`FUN_0043c640`):
- it must be active and not dead (`GAM_00423d20`: std game +0x18, not +0x17), and have no collide set or one with
  +0x35 set;
- a bounding-volume pretest (`FUN_00464650`, the SuperObjects' +0x34);
- **priority**: collide set byte **+0x34**, 0 without a collide set. The mover's ZDM meets the other's geometry only
  when the other's priority <= the mover's;
- the other's **geometry** = each channel object (p3d +0x164 list, type 0xB) whose physical object has a ZDR collide
  object (`FUN_0047a750(3, po)`), at the channel SuperObject's world matrix (+0x24) (`FUN_0043c770`). This is what the
  exporter has baked at frame 0 so far;
- **The other's own ZDR zones** (`FUN_0043c7d0`; corrected 2026-11-17, read in the unpacked dump's disassembly): this
  was read as "the mover's ZDR zones against the other's, when the mover has any; Ed has none". But
  `GAM_ZdxStuff_004207f0`, which builds the mover's list-3 set, returns the ZDM set it built just before (0x4208cc:
  `mov eax, [0x8bc3ec]`, not 0x8f3060). So every mover with a body (Ed included) meets **the other perso's ZDR zones**
  (collide set +0xC, the exe's list 3) with its ZDM spheres, at the other's own matrix (SuperObject +0x24), whenever
  the other has a collide set that meets persos, **before and whatever the priority test**. The zones are those
  active in the other's playing state (collide set +0x1C: per state {zone index list (+0xC), state index (+0x10)};
  `GAM_ActiveZones_004316d0`), filtered as the mover's are (`GAM_ZdxStuff_00420700`'s mask): the hand-point pass meets
  only zones whose collide material has flag 8, the body pass only the others; flag 0x10 never. The hit's SuperObject
  is the perso itself. 71 retail persos have such zones (64 boxes, 10 spheres), most of them no channel ZDR at all:
  sud0's tower slabs (the way to the north plain) and its rising slab, the dungeon's bone door, Doc's tank, the frozen
  lake over the Pyrex pool; pyramide's sarcophagi; the targets; levers and popcorn machines;
- hits on a perso are recorded with obstacle type 1 and the hit SuperObject (the channel); `MEC_SweepZones_0043bff0`
  turns them into contact kind 2 with the perso's dynamics.
- The flag-8 sweep (the hand point) throws away its hit when the nearest is a perso whose collide set has
  **+0x37 floor_ok** = 0 (`GAM_CollSetFloorOk_00431730`).

**In the obstacle's axes: `FUN_00464240`.** The mover's start and end matrices go into the obstacle's axes (the
inverse of its matrix; a uniform scale only, `FUN_0047c8d0`: radii are divided by it), the tests run there, and hit
point and normal come back through the obstacle's matrix. Tests by obstacle element type (`FUN_004656d0`; points
`FUN_00470a40`):
- 1 triangles: as the static world (`FUN_00465b60`, `FUN_0046ff70`; docs/DECOMP.md).
- 7 **spheres** (`FUN_0046d600`): the mover's sphere centre swept against the obstacle sphere's centre with radius
  R + r (`FUN_00469500`, the same test as a triangle corner). Normal = (centre - C) / (R + r); point = centre +
  (C - centre) r / (R + r). Kind 3. A point (r = 0) the same (`FUN_004704c0`), own shape 0.
- 8 **boxes** (axis-aligned in the obstacle's axes; `FUN_0046d8a0` -> `FUN_004679d0`): the box grown by r on every
  side (so its corners are square, not rounded). The start must be outside it (region code `FUN_004663e0`: bits
  1 / 2 x below / above, 4 / 8 y, 0x10 / 0x20 z), and the start's and end's codes must share no bit. Then, for each
  face the start is outside of (x-, x+, y-, y+, z-, z+), the crossing t and point, inside the face's rectangle
  (`FUN_004664c0` / `00466520` / `00466460`, bounds inclusive): the first one found is the hit. Normal = the face's
  axis (constants 0x4e1ca0). The point is the centre at t minus r n. Kind 4. A point the same without growing
  (`FUN_00466600`).

**Contacts with a perso: `MEC_004bd689`** (from `MEC_CollideMove_004be1bd` when the contact kind is 2; the sphere
mover's twin is `MEC_004bdac7`):
- obstacle == the current carrier: classified as usual, plus report **0x30000**. In the carrier-follow collide (flags 0,
  first pass) such a contact ends the move at once with no contact: the carried move is taken whole.
- else, when the mover's walk card byte **+0x3C** is set, the obstacle **carries** (std game **+0x31** of its first
  perso ancestor, `GAM_0042bc67`), the normal is within the card's steep slope (n . up >= +0x20) and the touching
  part's zone type is 1 or 2: the ground response (`MEC_RespondGround_004bb904`), the record kept as ground and as
  "other" (+0x1C4), report **0x30001** (ground) or **0x30002** (steep), target pushed out by 0.01 n.
- else classified as usual; a step-up (0x40) onto a carrier adds 0x30000.

**Riding is reparenting** (`DNM_IntegrateWalk_004aa6af`, the type 0 / 4 integrator; type 11 and 12 do the same):
- The parent is the **channel** SuperObject hit (or the perso, for its ZDR zones), not the object it shows: a perso
  whose states show different objects on one channel (carota's guided platform: 0 in state 1, 2 in state 0) keeps its
  rider. (The port keyed the carrier by object until 2026-11-17 and dropped Ed at each state change: the platform,
  which moves only while he stands on it, stalled.)
- A state with **no card** runs no integrator and no card-type init (`GAM_MecFrame_0042b2b0`,
  `GAM_MecIntegrate_0042b0e0`): the parent link stays (the port let go of the carrier there before 2026-11-17).
- After the collide-and-move, report & 0x30000 == 0x30000 and the obstacle is not the carrier:
  `SPO_SetParent_00483430(so, obstacle)`. The perso becomes a child of the channel SuperObject it stands on.
- At the end of the integrator, with a carrier, the local matrix is recomputed from the world one (local =
  carrier world^-1 x world).
- **Every frame first** (`DNM_FollowCarrier_004a83d2` -> `FUN_004a7c25`): the world matrix = the carrier chain's
  product x the local one; the position follows (`FUN_004a7899`). The move from last frame's position is collided
  (flags 0; a 0x20 "blocked" result puts him back and carries nothing; no contact restores the reports). The carried
  motion is kept for the leaving.
- **Leaving** (`DNM_LeftCarrier_004a8388`): when neither this frame's nor last frame's report has 0x30000, a sweep
  0.2 down along up (`FUN_004c2ba0`) must still find the carrier, else he is detached (`FUN_004c2ac1`: back to the
  dynamic world) and **velocity += carried x 0.666666** (`DAT_004d3034`), unless the carrier's std game +0x26 is 3.
- Standing still (no velocity, no turn) skips the collide: the report becomes 0 (keep_reports clear) or & 3 (set).
  So 0x30000 is lost while standing, but the parent link stays and he keeps moving with the carrier.
- **FUNC 54** (`Func_GetFather`, the port's StandingOnPerso): with report_seen & 0x30000 == 0x30000, the first perso
  ancestor of the perso's parent. Else none.

**Card type 6, the lift** (`DNM_RequestType6_004b11ea`; its integrator only shifts the snapshots). Driven by
**META 28 `Action_MoveLift`(from, to, time)** (`META_28_004a0990` / `META_28Cont_004a09c0`): ProposalVecA = from,
ProposalVecD = to, proposal [0] = T. The first frame queues mode **14**, then mode **15** until velocity_snap is zero.
- Mode 14: s = 0, x = 0, the lag rate 0, the position = A, "moving" (velocity_snap.x = 1).
- Mode 15, L = |B - A|: the lag `FUN_004c9afb`({x, rate, T/2, L}, dt): x += (L - x) / (T/2) dt. While s < 0.6321 L
  (1 - 1/e): s = x, elapsed = T/2. After: s = ((elapsed - T/2) / (T/2 e) + 0.6321) L, elapsed += dt. So the lift
  covers 63 % of the way in T/2, slowing exponentially, then the rest at that speed, arriving at T. Position = A +
  (B - A) / L x s. At s >= L: at B, stopped (velocity_snap = 0: the meta-action ends).
- The position goes straight into the perso's matrix. Velocity = dt x the step (stored, not used for riding).
- State (dynamics +0x2B0 s, +0x2B4 elapsed, +0x2BC x, +0x2C8 rate). Constants 0.5, 0.6321, 2.718 (0x4d2f38..40).

**Card type 7, floating and pushed things** (`DNM_RequestType7_004b17d1`, `DNM_IntegrateType7_004acb49`, forces
`DNM_Type7Forces_004c831a`). Card: +4 mass, +0xC min speed, +0x10 min turn, +0x14 max speed, +0x18 max turn,
+0x1C gravity factor g7, +0x20 damping, +0x24 stiffness.
- Requests: 3 / 4 turn by [0xD] (clamped to min / max turn), 5 / 0x12 turn to an angle; **12** wanted = the move
  direction x speed (clamped) in the perso's axes, **0x14** the same in world axes plus a turn towards it, 0x15 a spring
  towards ProposalVecA (only with g7 = 0), 0x17 an orbit. Each move request sets dynamics +0x70 = -1.
- Forces: a pending velocity (PROC 35) replaces the velocity (z := 0). With g7 = 0: no motion of its own (the plane
  spring when +0x70 >= 0). With g7 != 0, **a damped vertical spring under the load**: load = the masses of the persos
  riding it (`FUN_004c32f6`, its children), M = mass + load, g' = g7 x g. When +0x70 < 0 the rest height latches:
  rest = z + M g' / k, +0x70 = 0, dynamics flag 0x20000. Then vz += (k (rest - z) - M g' - damping vz) dt / M. A
  rider sinks it to a new rest and it rises when he leaves.
- **Tilt**, only above mass 125 (`DAT_004e77fc`): when the first rider is more than 0.5 off centre (squared distance
  > 0.25), a torque -(200 + load) g' (dy, -dx, 0) tilts it towards him, against a restoring -25000 x its tilt and a
  damping -3250 x its tilt rate (rotation vectors added as vectors, `FUN_004b73db`; `FUN_004b7c6f` takes their x, y).
  The exe also adds the angular velocity itself to the torque before scaling by dt / mass (kept as read).
- With flag 0x20000 the integrator steps in **0.005 s** substeps. Then a collide-and-move of its own ZDM (flags 4;
  most have none), and the full rotation from its axis-angle.
- **That rotation replaces the matrix's** (2026-12-15): once it turns (or substeps), `MTH_SetRotation_0047bc80` writes
  the position's axis-angle (FUN_004a9588) over the SuperObject's rotation, so the placement's own axes are gone.
  carota's rotor FRB_Pale_airbonus (schedule `TurnBy(30)`) is placed on its edge (local y up) but its dynamics' snapshot
  angle is -1.559 about z: it spins flat. Port: `tc_mec_dyn.rot_set`, tc_cast_pose draws such a perso by its turn alone;
  probe key `upz`, scenario carota_rotor. Gap: the port starts its turn from the placement's heading (tc_heading_of,
  0 for the rotor), not the snapshot's axis-angle (not exported); only the rotor's phase differs.

**Data, measured (2026-11-05, all 12 playable levels with perso collision):** about 300 persos carry collision; the
card types of their states are mostly 6 (146 states) and 7 (142), then 0 (69), 4, 10, 9. Only about 50 move their
collision by animation; the platforms, lifts and the crate move by mechanics. 74 are on the run-first list. 231 are
in the cast.
- **Port bug found:** cast.py leaves out every perso calling PROC 6 (meant for the skier's start, which deactivates
  the fix Ed). That drops cavedoc's 11 BEM_PFQuiSeDesagrege ("the platform that falls apart") platforms, whose B3
  deactivates themselves and whose B0 / B2 test `InPersoContext(MainActor, StandingOnPerso) == Me`.

**Built (2026-11-05), headless only; nothing seen in the app yet.**
- **Data** (tools/ttre/ttlv.py `perso_collision`, cast.py `mech_chunk`): .ttlv **PCOL** holds every perso's own
  collision in its objects' axes (triangles, spheres, boxes, each with its material), with the collide set's +0x34 /
  +0x35 / +0x37 and std game +0x31. COLL holds the static world only. .ttlv **CMEC** holds the cast families' state
  cards and each actor's own sweep sphere (+0x36 / +0x30). Old exports without PCOL keep their baked collision.
- **Core:** `tc_obstacle.c` poses each obstacle (cast actors after every step, the others once). `tc_mec_sweep`
  tests the obstacles in their axes before the static world, with the rules above. The perso contact classification
  and riding live in tc_mec_walk.c (`respond_perso`, `tc_mec_walk_carry`, `ride`). FUNC 54, COND 37, META 28 and the
  NormSpeed field are in tc_ai.c. Card types 6 and 7 for the cast are in tc_cast_mec.c.
- **Also read and ported on the way:** the **ground press** (`DNM_WalkForces_004c41c5`, DAT_004d3084 = -0.04): grounded
  by the step before but not the last, the wanted motion gets 0.04 into the ground. Standing still shifts the report
  (Ed's dynamics +0x38C, keep_reports, is 0 in the data). So a grounded perso touches its ground every other step,
  and on a perso report_seen keeps 0x30000. Before, the port froze the contacts while standing. All checks pass with it.
  mechcheck's 0.45 step is no longer slowed (the step-up wants last step's ground, which the press keeps). Also ported:
  FUNC 88 / 100 / 101 run as OP 24's perso (they used the asker's axes).
- **Checks:** `tools/exe/oracle.py point_sphere sphere_box`: `FUN_00469500` and `FUN_004679d0` against the core, 100,000
  of 100,000 random cases agree each. viewcheck `ride_scenario` (cavedoc, needs PCOL): Ed dropped on SDO_PFCaveDoc1
  lands on it, rides it (437 of 480 frames), FUNC 54 names it, MoveLift takes it 45 units with him on it. castcheck on
  all 21 levels (254 ok) with the larger cast. A scratch probe pushes the cavedoc crate from its four sides: it slides
  with Ed and stops (at the ledge, at a wall).
- **Port choices and gaps** (marked in the code):
  - The pretest per obstacle part is a bounding sphere (the exe's `FUN_00464650` is not read).
  - Persos outside the cast stay at their frame-0 pose, in their snapshot sector.
  - Riding is the type 0 / 4 integrator's. The exe's types 11 and 12 ride too. Any other card lets go of the carrier.
  - Leaving keeps 2/3 of the carried velocity always (the exe skips that when the carrier's std game +0x26 is 3;
    not exported).
  - The type 7 forces take g = 9.81 (every level's air) instead of looking the environment up.
  - Type 7 mode 0x17 (orbit) is not ported.
  - The type 7 sweep body is the collide set's single sphere only (the crate). Its contacts push it out 0.01 each
    and nothing pulls it down (gravity factor 0), so it creeps up a little where the floor is uneven: the exe's own
    algorithm, kept. Since 2026-12-11 it is swept from where it is (`tc_mec_sphere_move`), without the push out of
    overlaps the port gives bodies that change size with their state, which the exe doesn't have: north's flying coin
    (ARG_Piece01, radius 4), docked against the rock, was thrown 2.4 units in one frame by it as it left. No other retail
    perso moved differently (every level's cast listed at 5 and 20 s, before and after).
  - **Special Edition** data: its collide-set and std-game bytes past +0x2A are not read, so every SE perso obstacle is
    met by all (priority 0, floor_ok, carries), and the borrowed retail Ed keeps retail Ed's collide set (127, meets).
  - The static world's raycasts (camera, footsteps lookup, FUNC 162, tc_player) no longer see perso geometry.
    Footsteps on a perso take the ground contact's floor sound instead.
  - `MEC_004bd689`'s inverted steep flag (above) is kept as read.
- **The persos' ZDR zones (2026-11-17):** .ttlv PCOL carries them as objects `0x8000 | zone` in the perso's axes
  (tools/ttre/ttlv.py, `LevelData.zdr_zones`), the new chunk **PZDR** their activation mask per state;
  `tc_obstacle_pose` adds the active ones at the perso's own matrix (`tc_obstacle.zone_mask`, set by the cast from the
  actor's state), each its own "channel" for a rider; the sweep meets them past the priority test and by the pass's
  flag 8 (tc_mec_walk.c `sweep_obstacle`). **Port, temporary:** story-gate persos' zones stay out while
  `level.GATES_OPEN` (`STORY_GATE_PERSOS`: sud0's bone door before the north plain's arch, until its Super Ed opening
  is seen to work). Checked: viewcheck `platforms_scenario`.
- **Next:** the cast's walkers (types 0 / 4 with their ZDM sets and root motion), types 9 / 10 (the rolling rocks),
  the ZDE zones (COND 18-29), the ZDR-against-ZDR test, persos' obstacles for the camera's sight.

## Ways and waypoints (2026-11-05 evening; all **read** unless marked)
**Data.** A waypoint is 0x1C bytes: u32, f32 position[3] (in its father's axes when it has one), f32 radius (+0x10: where
the GoTo meta-actions arrive), u32, ptr father SuperObject (+0x14) (`AI_0048dcf0` gives its world position). Scripts
hold them as node type 29 and dsgvars of type 8. A perso's ways hang off perso **+0x1C** (the MS_Way): a list of nodes
{next, prev, list, way, u8 at (+0x10), u8 link step (+0x11), u8 from (+0x12, 0xFF none), u8 saved step (+0x13)}; the
scripts' way number (node type 23) is the n-th node (`GAM_004257f0`). A way = {ptr waypoints[n], ptr links[n - 1], u8 n,
u8 at, u8 from}. A link (0x50) has its type at +0x38 (0 straight, 1, 2 Bezier, 3 circle arc) and speed type +0x3C;
**every link of the 21 retail levels is type 0**, so the port exports no links.
**Primitives** (PROC 251-253 `PROC_251Etc_0048c0b0`, META 21-26, FUNC 3 / 11 / 12, COND 66):
- Proc_ReInitWay (`AI_0048d540`): at 0, from none, step 0, saved none. ReInitWayBack (`AI_0048d5a0`): at n - 1.
  InitWayWithWp(way, wp) (`AI_0048d620`): at the first match among waypoints 0 .. n - 2 (the last is never matched).
- **The go-to core** (`FUN_0049f580` via `FUN_0049f4e0`): this frame's mode 12 requests are dropped (`FUN_0047a4a0`);
  within the radius (`FUN_0049f530`, <=) it is there (4); else the unit direction goes into proposal [7..9] and mode
  0x14 is queued (the speed [10] stays the script's: SetSpeed / SetMoveDirection).
- Action_GoToWP (META 21, `0x49fc50`): to the waypoint, its own radius. Action_GoOverWay (22) / GoOverWayBack (24) /
  GoToNextWPOfWay (25, 26 back) (`0x49fd40(perso, go_on, back)`): to the way's current waypoint; there, `AI_0048d390`
  (on: from = at, at + 1; at the end back to the start and done) or `AI_0048d460` (back: down to 0, then to the end
  and done); 22 / 24 go on, 25 / 26 stop at the next waypoint. GoOverWay3D (23, `0x49fe90`) is not read and unused.
- Func_GetWPAbsolutePosition = FUNC 3 (the port had it as a perso's position before), Func_DistanceToWP = FUNC 11
  (from OP 24's perso), Func_CloserWP = FUNC 12 (the nearest of waypoints 0 .. n - 2), Cond_IsValidWayPoint = COND 66.
- **Mode 0x14** for types 0 / 12 (`DNM_RequestWalk_004ae392`): the direction's horizontal part times its own length
  (as read: the sqrt multiplies) times the capped speed, and a turn towards it (`FUN_004ae280`) within the card's
  min / max turn. Type 7's (`DNM_RequestType7_004b17d1`) was already ported.
**Port:** .ttlv **WAYS** (tools/ttre/ai.py `ways_chunk`, `waypoints`: one table per level, numbered from 1 in a fixed
order so the .ttlv and the .ttai agree; dsgvars of type 8 hold the number); tc_level.h `tc_ways`; tc_ai.c (`go_to`,
`go_over_way`, the cursor in tc_ai_perso.way_cursor). A father-relative waypoint uses its live father's position and
heading (**port**: the exe's straight link keeps a copy of its end point; 4 such waypoints in the 21 levels).
Check: viewcheck `guide_scenario` (cavedoc's ruby BNE_PFGuide: all 10 waypoints in order, Ed riding; since 2026-11-16
the toasters set its speed, "InPersoContext and the procedures" below: 12 at the start, 3 while a toaster shoots, 10
after, the whole way in 79 s; it was 37 s at a constant 12 while their writes did nothing).
Uses: 1143 waypoint nodes, 273 GoToWP, 59 GoOverWay (the rubies, north's boat and drakkar, the see-saw platforms, the
guards' patrols, Suzy, the mummies, the haricot).

## Walkers: card types 0, 4, 12 for the cast (2026-11-05 evening)
- **Data:** CMEC's last part (tools/ttre/cast.py `walk_block`): per family, from its first cast perso, its root motion
  and ZDM bodies, as Ed's .ttai BODY + ZDMF. *Since 2026-11-19 (.ttlv CMCS): root motion per family (`roots_block`),
  the bodies each perso's own (`collide_block`; docs/ARCHITECTURE.md stage 4).* A collide set with +0x36 and radius 0 (north's guards) sweeps **a point**
  at its origin (`MEC_SweepSphere_0043d480` with r = 0: **read**); ai.zdm_sets exported nothing for those before.
- **Types 0 / 4** (tc_cast_mec.c `walk_step`) run as Ed's walk (tc_ed_ai.c `walk`): riding, the requests (mode 12, mode
  0x14, the air modes) or the animation's root motion, then `tc_mec_walk_step`.
- **Type 12** (`DNM_IntegrateType12_004a9d20`, **read**): it collides only while its report has no ground, and its forces
  (`FUN_004c3e50`) cancel gravity and the old velocity on a grippy ground: a grounded type 12 perso goes where its
  requests take it, at its height, through walls. **A perf shortcut of the original** (NPCs walking without collision
  tests). Port: `glide_step`: it falls with collision until it has ground, then goes by its requests with none. Until
  2026-12-10 it started grounded and never fell, so cock01's skaters, which are placed 0.84 above the ice, hung there out
  of reach of their waypoints and stood still. `drift_step` (no collision at all) stays the stand-in for a walker's state
  without a body. Suzy and the skating fridge guards (cock01) are type 12.
  SetPositionFrom (PROC 27, AI_00488010) keeps its contact report (FUN_004a7a2b / FUN_004a82ac set the position and its
  snapshots only), so a grounded one glides on at its height (carota's red carrots, put back into their pen: 2026-12-15).
- **Never posed: its state's last frame** (read 2026-12-15, corrected 2026-12-17): GAM_00428070 with mechanics and
  animation both off runs only the AI and GAM_00417810, which plays the current state at its **last frame**
  (GAM_PlayAnim_00415500 at n_frames - 1); 00415500 then skips GAM_00416ee0, which only refreshes the parts' world
  matrices from the perso's (std game +0x2B off, and +0x31 off or the anim's +0x30 null). A perso whose first script
  turns both off before it was ever posed shows its state's last frame (tc_cast_at_rest): carota's carrots their state
  0's buried end. The 2026-12-15 reading (not drawn at all) hid sud0's arches and tomatoes and every other such perso.
  Unread: where the parts sit before their world matrices are first refreshed (the snapshot has no channel list).
- Measured (a scratch probe: Ed put 4 away from each walker, 4 s): north's guard walks 9, sud0's boxing mushrooms 4-11,
  pyramide's dentures chase (53 in 4 s), cock01's skaters skate 30-54, Totalski's stalactite traps fall and shatter.
  Not yet seen in the app.

## Shooting (2026-11-05 night; all **read** unless marked)
**Ed's shot: META 11 `Action_ExecuteActionAndGenerateObject`(perso P, state S, vector V)** (`META_SpawnInState_0049f190`,
continuation 0x49ef70 = ChangeStateAndWait's). Ed fires in B29 (stick mode), B45 (flying), B69 (the blowgun out: Action
sets his dsg27), B74, B105, while Shoot is held, his inventory counts some P, and FUNC 162's wall ahead is further than
3.2 (FUNC 13 > 10). When Ed may go to S (`GAM_00437600`), P's model is instanced from the engine's **spawnable list**
(gpt after num_always: {head, tail, n} of {next, prev, list, u32 count, ptr template perso}; `GAM_Always_004259a0`) at
Ed's matrix; while the last instance is out it is reused (Ed's perso +0x30); Ed goes to S; the instance's
ProposalVecA := V (`AI_00488070`). Ed's projectile is `LOL_Actor1` (gen_abeille, the bees): V = (0, -dsg32, 0), 60 u/s.
- **The bee:** card type 10 (+8 gravity factor 0; `DNM_IntegrateType10_004adfc3`: no request -> the forces
  `FUN_004c709a` keep the velocity). B2 probes the wall along its velocity (FUNC 162), B0 ends it at that wall, after
  dsg0 ms, or on a ZDE hit (COND 28: its zone 1, type 2, meets a type 1 zone that is not Ed's, COND 24); state 1, gone
  300 ms later. PROC 287-289 are empty in retail.
- **The hits are ZDE zones** (COND 18-29 `COND_18Etc_00497ef0`; `GAM_CollectNearby_0041fa70`): a perso's collide set
  +4 (list 2), active per state (+0x14); a zone's type = its elements' collide material flags (`GAM_0041f060`,
  `CPA_004493d0`: flags & mask == mask). Ed: zone 5 his body (type 1) in nearly every state, type 2 attack boxes in front
  of him in his stick swings. The guards (R0): `CollectNearby(list, 1, type 2)`, `Proc_ListSortByFamily` (a filter:
  `AI_0048fe40`), then hurt (FUNC 36 `Func_SubAndGetHitPoints`) or downed (B6).
- **FUNC 162 / FUNC 13** (`FUNC_162_0049c690`, `FUNC_GetPositionEtc_0049a140` case 0xd): the probe starts at the perso's
  origin + the offset (world axes), goes along the direction in its axes, and returns the hit **in world axes**; FUNC 13
  is the **squared** distance from the perso to a point. The port had both wrong (a local point, a length), which hid
  each other in Ed's uses (B29 fired with the wall further than 10 instead of 3.2, B82 climbed within 2.25 instead of 1.5)
  and broke the bee's wall test. Fixed; north / cavedoc / Land's hang runs are unchanged.
  **2026-11-19, the ray read** (`0x49c690`, not a Ghidra function: disassembled): `FUN_00484130` along origin + offset ->
  + direction against the perso's own sector's SuperObject tree (`FUN_00483dc0`; any hit there wins), else the nearest
  over its sector's collide list; per object `FUN_0047a8f0` -> `FUN_004611b0` (elements 1, 2, 7, 8, 9) -> `FUN_004687a0`
  (plane, t >= 0, the side noted) -> `FUN_00460350`, which keeps **front faces only**, nearest first. The geometry: each
  object's LOD 0 (`FUN_004427d0` -> +0xC), its drawn mesh. **Port:** tc_game.sight, the static meshes' triangles as
  drawn, front faces (tc_collision_raycast_front), nearest overall, reach 1000; not ported: the own-sector-first rule,
  the persos' parts, the objects' bounds gating against the segment.
**Port** (tools/ttre: `LevelData.spawnables`, `perso_ids`, ai.py `zde_block`; core: tc_ai.c ZDE section, tc_cast.c
`cast_spawn` / `cast_each`, tc_cast_mec.c `projectile_step`):
- The templates are cast entries with flag SPAWN (64), ids after the level's persos (the scripts' perso nodes name them:
  Ed's PERSO@0x9379a was unresolved before), out until instanced, never drawn where the data places them.
- **One instance per template** (**port**; the list's count, e.g. 16 for the pink balls, is not used): Ed reuses his bee
  as the exe does; other generators share it.
- Ed's shots start at his mouth, (0, -0.5, 1.7) in his axes (**port**, the user saw them leave his feet: the exe
  instances at his matrix, whose origin is his feet, and the template's own matrix is the identity; the offset the
  original uses, if any, is not found).
- The launch vector becomes the instance's velocity at once (**inferred**: its scripts read Velocity right away;
  `GAM_Always` is not read). Type 10 itself: "Perso motion" below. The bee (gravity factor 0) has no sweep of its own:
  its scripts end it at its probed wall.
- ZDE tests (**port**: the exe's `FUN_004631c0` is not read): spheres exact, sphere / box by the nearest point of the box
  in its axes, box / box by their bounds in each other's axes; zones on animated channels ("modules", COND 19-21 / 23 /
  29, PROC 85) are taken as the perso's own; PROC 86: "Lists of persos by zone". A list dsgvar keeps up to 8 persos (tc_ai_list).
- **The inventory is a stub** (the user's choice): Ed always has one of everything (FUNC 95 1, FUNC 96 / 97 give it
  without taking it), so he shoots as often as his scripts let him; others hold nothing, as before. The exe's inventory is
  the save values by the object model's slot (perso +0x34 -> u16 +2: the bee's is slot 0; FRB_MoreBees refills it).
- Checks: viewcheck `shoot_scenario` (north: the blowgun out, two bees, guard 46 downed, B6). Scratch probes: Ed fires
  every 0.67 s holding Shoot, the bee bursts at the wall 8 ahead. Not checked: the stick's hits (a probe at a guard: the
  guard struck first and knocked Ed back, B102), the bees' damage to other enemies, how the bee looks.

## Ed's damage and life (2026-11-17; **read** unless marked)
The user's request: enemies hurt Ed, the thermometer works (a life point more every 10 thermometers), he dies at 0, the
floating mercury heals. Nearly all of it is Ed's own scripts and the level's; the port had three gaps.
- **How Ed is hurt.** Passive: his R0 collects, every frame, the persos whose ZDE zones of a damage type meet his body
  zone 6 (`CollectNearby(dsg92..96, 6, mask)`: 0x10 hit, 0x4 deadly, 0x20 knocked down, 0x40 thrown, 0x80 burnt) and reads
  touched materials (COND 59 TouchingObject, the obstacle's collide identifier: 0x10 deadly, 0x100 thrown, 0x400
  lava; a stub returning false until 2026-11-22, docs/DECOMP.md). Every dsg51 ms (the blink after a hit, dsg47) a hit sets
  dsg0 (5 / 21 / 23 / 26) and forces his hurt behaviour B1, which takes a point (`SubHitPoints(Me, 1)`) and plays the
  matching fall (state 302, 246, 292 ...); at 0 his R0 sends him to B14, his death (B73 cover, B99: `TakeLife` while
  lives are left, else `ChangeLevel('death')`: the port's restart, docs/NOTES.md "Dying and respawning"). Some enemies
  hurt him by forcing B1 themselves (the mines, carrots, tomatoes), B101 (knocked back) or B34. A fall that took over
  255 (Report234) sets his points 0. The enemies' zones and Ed's lists already worked (a scratch probe: sud0's boxing
  mushroom filled dsg92 and put Ed in B1); what did not: **PROC 70 / 71 were no-ops** (`AI_00489790` ->
  `FUN_004cecb0`: points -= n, 0 when n is as many or more; `AI_004896d0` -> `GAM_00423ac0`: := n, kept for a re-init by
  `SAI_00481120(+0x14, 0x31)`; port: the keeping is not modelled). Ported (tc_ai.c). Ed's stick hits on enemies and their
  sounds already worked (probe: the boxer 3 -> 2 -> 1, event 1024 on each hit).
- **His starting points.** The fix Ed's std game holds 5, 5 and the ceiling 17 (+0x14 / +0x15 / +0x16); the port started
  him at its own 4 / 4 / 255. A new game fills them from the data (`GAM_StdGame_004237e0` case 1 only with
  `DAT_008c1767`, set on the new-game path `GAM_Objinit_00419c70`); a level change keeps them (the fix persos outlive the
  level). Export: .ttai STDG (ai.py); core `tc_ai_model.std_*`. The HUD's 17 graduations are that ceiling.
- **The thermometers' reward** is `HEG_Inventaire` (genplainesud, always awake), not World: when the sum of every level's
  thermometer save value (8, 10 ... 28; a level's thermometers, gen_icon_argen, add to its World's slot + 1, the
  antidotes, Bonus, to its slot) equals the cheat-code reader's dsg26 (a fix perso, starting at 10), it gives
  `AddHitPointsMax(Ed, 1)` (PROC 75: the max + 1, filled), dsg26 += 10, text 0x230 and Ed's cheer B41. World's own
  "dsg1 >= dsg0" reward (B5 / B1) is never reached in retail (no script writes its dsg1). Port gaps fixed: the reader's
  dsg26 restarted at 10 on every level (the cast's ghost of it) and the sum then passed it for good: the CAST ghost
  record now names its place on the fix's list (`fix_role`), and the host carries role 2's dsgvars from level to level
  (`tc_viewer_carry.fix_dsg`, `tcv_carry_fix`) and into a saved game (.ttsv FIXD; its dsg26 is player-saved in the exe).
  Ed's points and maximum go through a portal too now (they were reset to the level's).
- **The mercury** (gen_icon3) gives `AddHitPoints(Ed, 1)` when he is hurt: it worked, but nothing ever hurt him.
- **Who may force Ed (port, cast.py).** *Superseded 2026-11-19: every perso may (cast.py KEPT_OFF_MAIN, forcecheck;
  docs/ARCHITECTURE.md stage 5).* The allow-list stays, plus a rule read from each perso's scripts: every force on
  Ed is one that hands him back (`SAFE_MAIN_FORCES`: the hold B15 + R4 with its release B103, the cheer B41, the button
  B51 / B80, the damage B1 / B101 / B34). It lets in the signposts, the text explainers, the typo spies, the buttons,
  the puzzles' pieces, the damaging enemies and the levels' opening shots (Land's entrance camera, north's flying
  guards, cock01's guard, pyramide's projector), and keeps out the talk reflex R21 (the spies, Suzy) and holds without
  a release. A sweep (scratch probe: every allowed perso of 11 levels, Ed beside it, Action, then Jump every 2 s for
  40 s, after the level's opening shot) left none held at the end; the long holds it met were the probe's own (Ed
  teleported out of a level's opening shot, whose perso then slept). castcheck's pit markers are now told by their force
  into B60, and its lever visits wait for a level's opening shot to end.
  **A release alone is allowed too (2026-11-17).** The rule first wanted a release B103 only beside a hold, and that
  softlocked carota's first vegetable HQ puzzle: the button's camera perso JFR_Activecam_platform1 (hold B15 + R4, its
  own B103 in another branch: allowed) holds Ed while the guided platform IVP_plate_forme1 rides its way, and the
  *platform's* arrival forces his B103. The platform was kept off Ed, so its release was dropped (forces_blocked) and
  Ed stayed in his state 102 for good (found by replaying the user's recording: Ed forced_by 51 at f11866, the platform
  in B2 from f12882). B103 hands Ed back by his mode whatever he was doing, so a lone release cannot strand him. Also
  let in by it (retail sweep): BigBoss's HEG_Bloc, Land's SDO_TourGrogLand, pyramide's mummies (Gun_MomieCR x4) and
  Gun_NoeudNoeil; their holds' persos (FRB_EmpireStateBuilding, HEG_ActiveEdCombatFinal, SDO_GenCamAllerPont,
  SDO_GenMontreTour, Gun_Actor3) are lone holds and stay off, so those releases meet a free Ed (B103 then resets his
  behaviour by his mode: not seen in play yet).
- **ChangeStateByDirection (META 12)** (`META_ChangeStateByDirection_0049f310`, continuation `0x49f420`): the point at
  the offset in the perso's axes; in front of Ed (its y in his axes <= 0) he walks there in the forward state, behind him
  in the backward one, by the go-to core (`FUN_0049f580`, mode 0x14: turned at his card's rate; backwards `0x49f6c0`
  swaps the points and turns the speed round: he faces away and steps back), there within 0.1, at most 5 s, then put on
  the point (`AI_00491f80`). The speed is the playing state's root motion (`root_speed`). The port's own version only
  knew the portals' frames, so at a lever, a machine or a button (B11, B34, B35, B47, B51, B76) Ed never walked into
  place and the following `TurnTowardPoint` (mode 5: at once, as read) swung him round on the spot.
- **Text prompts (port, the user):** the two thermometer explainers (model HEG_ExpliqueBonusThermo) wait for Jump alone;
  every other prompt of the game takes Jump, Action or Shoot, so theirs is rewritten so at export (cast.py
  `PROMPT_ANY_BUTTON`). A signpost reads only with Ed within 1 of its trigger (`MainActorWithin(1)`, read: r^2 against
  the squared distance of the origins, `GAM_0042a680`); further away his Action takes his blowgun out, as the exe's.
- **The removal guard** now also lets SetPositionFrom (PROC 27) wake a perso it froze for a DeactivatePerso, as PROC 5
  does: sud0's tomato HEG_TomLut hides its thermometer and drops it where it dies; it stood frozen in view (BUGS.md
  "Pickups").
- **Second round, same day (the user: "Ed does take damage in some situations but not from all enemies").** A sweep
  (scratch probe: every cast perso of 11 levels with a ZDE zone of a type Ed collects, Ed 2 in front of it for 8 s)
  found the hit -> damage step sound everywhere (every hit that reached his lists cost a point); the misses were the
  enemies never getting there. Fixed:
  - **PROC 241** (`PROC_241_0048b960`: ChangeBehaviour, as PROC 239, when the main actor is nearer than the root of its
    first argument; DAT_008bc744): unknown before, so sud0's tree mushrooms (HEG_ChampiArbre) chased Ed and never
    punched (B5's `PROC_241(49, B1)`).
  - **Mode 12 by a request alone** (tc_cast_mec.c `ground_wanted`): the proposal's direction and speed keep their
    values (dynamics +0x314); a walker that asks for mode 12 every frame (SetMechMode12) moves by them, not only in the
    frame of a SetMoveDirection. carota's spinning carrots (FRB_toupie_fosse, FRB_zappa_fosse: SetMoveDirection once,
    SetMechMode12 each frame, speed 8) stood still; now they bounce round their box (about 70 in 8 s) and hurt Ed.
    cavedoc's corn (BUGS.md "The corn does not move") calls its slide the same way: not re-probed.
  - **Operators .X:= .Y:= .Z:= (OP 21-23), ModelCast (25), Array (26)**: names from the SE exe's tables
    (tools/exe/se_ai_map.tsv); unknown before (the component assignments did nothing: Ed's own splash height uses .Z:=).
    An array dsgvar (type 17: u32 element type, u32 count, the elements) now exports its persos as ids (ai.py
    `perso_dsg_block`): cock01's skating fridges force their platforms through one.
  - **PROC 67 SetHitPointsToInit** (`GAM_00423c00`: SAI restores +0x14): as the perso started, or PROC 71's kept value
    (`tc_ai_perso.hit_points_init`); pyramide's false teeth, cock01's guards.
  - **B78 in SAFE_MAIN_FORCES**: what the armoured guards and north's KEV_MechantEdJeVaisTeManger do to Ed when they
    catch him (states 285 / 284, then B0). That let sud0's mushroom boss in too, whose first hint holds Ed until a spy
    has talked, and the spy talks only with Ed within 5 (spies stay off): castcheck found Ed held for good, so
    HEG_BossMush is kept off by name (cast.py MAY_NOT_FORCE_MAIN), as before.
  Seen and left: barriers (Barrierre: a 0.4-thick slab; Ed is hurt crossing it, not beside it), Tesla coils and the
  gas vents (contact only: they hurt at 0.8), the flies and many guards switched off until a trigger or their hive
  releases them (the probe's teleport skips that), Land's cook guard (its attack states 105 / 107 / 152 arm no attack
  zone in the data and its scripts name no thrown object: open). Not ported, found on the way: COND 41
  Cond_CollideWithEdge (Ed's slide off a slope near an edge), the camera's own primitives (the fix camera is not in the
  cast), the perso lights (PROC 126-128).
- **Checks:** castcheck's damage section (sud0: 5 of 5 at the start, the boxer's punches, the mercury, the 10th
  thermometer and the saved game, the explainer held and dismissed, the death and the life lost).
- **Open:** the boxing mushrooms' punch lunges at 20-33 u/s (their state 7's root motion), and off a slope it leaves
  the ground and slides on in the air (the walker's air step keeps the velocity, as `DNM_WalkForces_004c41c5` does):
  they can fly 40 away; whether the exe's lunge stays grounded there is not known. sud0's HEG_TomLut has no card in its
  fall state, so its `OnGround` may never hold (its drop is checked only by forcing the contact). The game over screen
  (the 'death' level) is still the port's restart. Seen only headless.

**carota's corridor jaw and its guided platform (2026-11-21; the user: "Ed just dies when he passes through it").**
Headless: the guided platform IVP_plate_forme1 takes Ed down (button YAS_InterrupteurDebut1), on through a lightning
gate and up to the jaw JFR_Machoire_corridor, which starts its open / shut cycle (B0) once he stands on the platform; the
second button YAS_interrupteurDebut2 opens it for good (states 3, 7, 6) and sends the platform on (B3 -> B4). Two port
faults, both fixed:
- **The platform never knew Ed was on it** (its B2 / B3 wait for `InPersoContext(Ed, StandingOnPerso) == Me`): on its
  deck the only sphere of his that touches is a body sphere (collide flag 2, zone type 4), and MEC_004bd689 mounts a
  rider by his feet (zone type 1 or 2). The exe takes every contact of a move (up to 5) where the port takes the
  earliest only. **Port:** a body contact on a carrier's top (within the ground slope) rides too (tc_mec_walk.c
  `respond_perso`). Before, in the user's runs it moved only from where it stood (B1, started by the button).
- **The jaw's teeth killed him wide open:** its own ZDE zone is active in no state; the deadly box (type 0x4) is part
  geometry (FUN_0041fd00's second path), which the export posed once, at frame 0 of the initial animation (the jaw
  shut), and the core kept live in every state. **Now** each part zone is exported in its object's axes with its object
  (ai.py `part_zones`, ZDES's zone word: 1 + the object), and the cast poses it each tick where the channel showing that
  object is, and not at all while none does (tc_cast.c `pose_part_zones`, tc_ai_perso.part_pose / part_shown). Checked:
  the probe's ride with both buttons pressed: Ed passes the open jaw at 4 of 5 points (the lightning's hit), where he
  died before.
- **Read, not changed:** the platform's dsg5 is level-saved (0x800): an earlier visit's ride leaves it at its arrival
  (its B0 puts it there when dsg5 is 1). The exe writes `<level>.sav` on every level change (GAM_Engine_0040f200 ->
  GAM_00421500, unless DAT_004ec728 is 1 or 2: a demo tape playing or recording) and reads it as the next level loads
  (GAM_Initeng_0040de70 -> GAM_004219e0). So the original keeps it too.

## The chameleons (2026-11-18; **read** unless marked)
The user's report: "the tomatoes and beans, Ed currently can't interact with them". Some of sud0's tomatoes are the
**chameleon disguise**, an Ed behaviour the port never had: with power 512, Action at a generator turns Ed into a
tomato (sud0's marsh), a Pyrex jar, a mummy (sud0), a mine (cavedoc), a rock (Land), a crate or Grogh (marmite), a scarab
or a column (pyramide), and the player plays that perso.
- **The flow.** The generator (model HEG_GenCameleonPyrex's: B0, Ed within its dsg1 and Action) writes Ed's dsg57 = the
  chameleon, dsg85 = where it appears, and forces his R4 + B31. Ed's B31: without power 512 back to R0 / B0; with it
  B57: state 253 (the change), dsg0 = 200, `Proc_ActivateObjectOnPosition(dsg57, his position + dsg85)`, state 328,
  `DeactivatePerso(Me)`. The generator's B2 sees Ed's dsg0 = 200: `Proc_SetMainActor(chameleon)`,
  `SetCameraTarget(camera, chameleon)`. The chameleon (HEG_TomateCameleonMarais: B1 `Proc_SetMainActor(Me)`, B0 reads
  the pad: `ButtonAnalog` angle and magnitude, the direction keys, TurnBy, its walk / run states) plays until Action
  (B3) or a boundary waypoint: `Proc_ActivateObjectOnPosition(Ed, where it is)`, forces Ed's B33 + R4. Ed's B33:
  `Proc_SetMainActor(Me)`, the camera back on him, `DeactivatePerso(dsg57)`, B58 (state 254) -> B0. The marsh tomato's
  B6 (near a waypoint) has the turnip bat it across (mode 19 at a perso).
- **PROC 4 `Proc_SetMainActor`** (SE name; retail index 4) sets the main-character list (DAT_008c1720) to the perso.
  It was not handled: the scripts went on and nothing changed hands. Ported: `tc_ai_globals.main_character` (a perso id,
  0 = the level's main actor). It moves (core): `MainActor` (KW 5), `MainActorWithin` and the activity radii
  (tc_cast.c main_place), the awake sectors, the camera's follow target and the drawn sector (tc_cast_character,
  tcv_main_drawn). Not from a perso kept off the main actor.
- **Input.** The exe's input entries are global; the chameleon reads Ed's button counters (as every cast perso does)
  and now his stick too (`ButtonAnalog` through the button owner). Ed deactivated keeps his counters going
  (tc_ai_step_asleep: the clock and the buttons, no thinking, no mechanics, no portals) and is not drawn.
- **Ed woken by a placement.** `Proc_ActivateObjectOnPosition` on Ed activates him as on any perso (it did not: "the
  player stays").
- **Who may force Ed (cast.py).** B31, B33 and R0 (his play reflex: carota's talking beans give it back after their
  hold) joined SAFE_MAIN_FORCES; before, every generator, chameleon and both beans were kept off Ed.
- **Checked** (scratch probe, sud0's marsh): Action at the generator, Ed's change (3 s), the tomato main (camera target
  on it), the stick walks and turns it, Action: Ed back where it stood, B58 then play. Not checked: the other seven
  chameleons, the marsh tomato's bat across, enemies ignoring a disguised Ed, carota's beans' whole scene (Harry Cover
  drops off its ledge into Ed's start room in its state 50 before and after this change; its scene then waits for Ed
  above z 4: not walked headless).

## The main actor's scripted walks (2026-11-19)
The GoTo meta-actions (META 2, 3, 20-27: GoToWaypoint, GoOverWay ...) write a direction into the perso's request
(proposal [7..9]) and ask for mode 0x14; the speed [10] is not theirs (`FUN_0049f580`): it is the script's, or what
`GAM_0042a8d0` feeds before the AI from the playing state's root motion (`DNM_RequestWalk_004ae392` mode 0x14 moves at
that speed). The port fed it to the cast's actors (`root_to_proposal`) and, for the main actor, only in META 12. Ed's
B108 (`GoToWaypoint?(dsg98)` after B75, forced on him by sud0's walk-in director SRU_ForceToWalk1, pyramide's
sarcophagi YAS_Sarcoport*, and as the skier's finish on skymap) asked for speed 0: he turned towards the point and
stood for good. Now (tc_ai.c `go_along`): the main actor's request takes the state's root speed where no script set one
(a script's SetSpeed stands: the arches' walk-ins, carota's helm, the tower lever, the ruby guide). **Port**, in
effect: the exe's feed runs every tick for everyone; the port's for Ed only where a GoTo needs it. Found by forcecheck.

## Collide sets are each perso's (2026-11-18; **read** unless marked)
A perso's collide set (+0x14) is its own; the cast exported a family's mechanics bodies (ZDM) and ZDE hit zones from the
family's **first** perso. sud0's tomato family's first is ZOR_CoulisDeTomate, with neither: no tomato had a body (every
walker state fell back to the port's glide: no collision, always "on the ground") nor a hit zone (Ed's bees and stick
could not hit them, their touch could not hurt him). Fixed (cast.py; core tc_cast_mec.c, tc_cast.c):
- a collide set with +0x36 sweeps one sphere at its origin in every state (radius +0x30 / 2; **0: a point**,
  FUN_004717d0), whatever the family: CMEC own row radius >= 0 (it was "0 = none"; now -1 is none). The cannon,
  kamikaze, baseball tomatoes and TomLut sweep a point;
- the type 7 float now reports its own sweep's contacts (MEC_CollideMoveNoTurn: they were never reported, so the cannon
  tomato's roll, `If Not NoContact`, never ended);
- the family's per-state ZDM bodies come from a perso of it that has them (the marsh chameleon's sphere r 1 at 0.9);
- an entry whose own ZDE zones differ from its family's carries them (CMEC's last tail).
- *2026-11-19 (stage 4):* all of a collide set is each perso's by construction: .ttlv CMCS holds the distinct collide
  sets (sphere, +0x34 / +0x35, ZDM bodies per state, ZDE zones) and each entry names its own; no perso stands for its
  family. The exe's sweep reads the perso's own set (`MEC_SweepZones_0043bff0`: `so->perso->collset`). It moved 31
  walkers off a borrowed body (they glide: no ZDM of their own) and one of Land's stones onto its own sphere.
How far it reached (the re-export): 104 cast persos of 11 retail levels have ZDE zones other than their family's
first perso's (sud0 20, pyramide 27, carota 11, cock01 11, Land 10, BigBoss 10 ...); every one of them was hit-tested
with someone else's zones before. Beyond the tomatoes none was probed one by one: enemies that "could not be hit" or
"never hurt Ed" elsewhere may have changed too (playtest).
Probes (sud0): the cannon tomato rolls at Ed, hurts him (5 -> 4) and splats; the kamikaze stops at its wall; TomLut takes
the bees (state 17) and is knocked back towards the water; the marsh chameleon walks on the ground (it floated).

## Perso motion (2026-11-06; all **read** unless marked)
What moves a perso, top down. A script does not move anything itself: it fills the **proposal** and queues **requests**,
and the state's card type turns those into motion.

**Before the AI, the animation (`GAM_0042a8d0`, from `GAM_PlayAnim_Update_00415c00`).** A playing animation with root
motion this frame writes the proposal's direction [7..9] (unit) and speed [10] (its length, units per second:
`GAM_004170d0` scales the frame's displacement by 1 / (ms x 0.001)) and queues mode 12. **The displacement is the frames
passed this tick** (re-read 2026-11-20): `GAM_004170d0` sums the A3D frame vectors from the last tick's frame (3dData
+0x7C) to this one's (+0x74), the partial frames at either end weighted by their fraction. An animation held at its end
(no repeat, no next state: `state_ended`) passes no frame and moves nothing. **Port:** the current frame's vector x the
frame rate (the same while it plays); until 2026-11-20 a held animation kept that row every tick and walked on for as
long as a rule waited: carota's Harry Cover (B0's rule: `ChangeStateAndWait(state 2)`, then a 10-frame turn and 750 ms
with the patrol's schedule skipped, AI_0048eb20) went 3.7 units on along his heading and off his ledge, and the scene
that holds Ed never came back up (the user's recording 2026-11-19_235319, 10.75 s into carota: a softlock). Now none
while held (tc_mec_root_motion, root_speed, root_to_proposal, ground_wanted); the same recording plays the scene out. That is the default way a perso
walks. A zero row writes nothing and queues nothing, so the old speed stays.

**The go-to core (`FUN_0049f580`) keeps that speed.** It drops this frame's mode 12, overwrites only the direction, and
queues 0x14. So a chaser goes at its run cycle's pace and **the scripts set no speed** (sud0's boxer: no SetSpeed anywhere).
The port had never fed [10] for the cast: every Pursuit had speed 0, and turned on the spot. `root_to_proposal` (tc_cast.c,
before `tc_ai_step_parts`); Ed keeps his own path.

**Meta-actions** (`META_2Etc_0048f4c0` evaluates the arguments once into per-slot storage by the packed signature; the
continuation then runs every frame). Until now these fell to `default:` and finished at once, so the scripts ran on as if
the action had happened: a perso "pursued" and stood still.
| META | name (SE exe) | start | every frame |
|---|---|---|---|
| 0 | IncrementalTurn2(deg, ms) | rate = deg x pi / 180 / (\|ms\| x 0.001) | until elapsed >= ms: mode 3 at the rate |
| 1 | IncrementalTurn(deg, frames) | rate = deg / frames x pi / 180 (as read: per frame, used as rad/s) | frames left: mode 3 |
| 2 / 3 | Pursuit(perso, r), DeltaPursuit(perso, r, x, y, z) | | go-to the perso / the point in its axes |
| 14 / 20 | RunAway(perso, r), RunAwayWP(wp, r) | | go-to reversed (`0x49fac0`), done at distance >= r (`0x49fa10`) |
| 27 | GoToPosition(point, r) | | go-to |
| 5 / 6 | WaitEndOfAction / WaitEndOfAnim | | until 3dData +0x161 (ended: last repeat, no next state) / +0x162 (end reached this advance, cleared each advance) |
| 15-17 | IncrementalTurnPosition / DeltaTurnPerso2 / TurnPerso2 (.., ms) | delta = the short way to the target; rate = delta / \|ms\| | ms left: angle += rate x ms, mode 5 |
| 18 / 19 | IncrementalDeltaTurnPerso / TurnPerso (.., frames) | rate = delta / frames | frames left: angle += rate, mode 5 |
Mode 3 is a turn rate through the card's max turn (`DNM_RequestWalk_004ae392`; type 4's air request takes it as it is); mode
5 is an absolute angle at once, unclamped ((angle - position's angle) / dt). PROC 247 / 248 (`PROC_TurnTowardPointEtc_0048be20`)
are mode 5 to a point in a perso's axes / to a perso; FUNC 1 the signed degrees from its front to a perso.
**Bugs on the way:** `heading_set` was never applied on any card with mechanics (a walker told to face something did
not), and `perso_frame` knows only portals, so META 19 and PROC 247 did nothing against a cast perso (`perso_point`:
portals first, as a ghost's heading says nothing, then the live perso).

**Lists of persos by zone** (PROC 80-86, `PROC_CollectInZone80Etc_00489a70`; 2026-12-11): 80 (list, k) the persos whose origin
is in my ZDD zone k; 82 (list, k) whose ZDE meets my zone k; 84 (list, k, type) the same, of that type; **86 (list, type A,
type B)** whose zones of type B meet any of my active zones of type A (`0041fff0` over `GAM_ZdxStuff_00420170`). Retail's cast
uses only 84; retail Ed uses 86 for his impact stars. `PROC 94` then keeps one family of the list, and that is how the
scripts tell a bee (family 0) from Ed (family 1). **Port bug until 2026-12-11:** Ed's number was left 0, so his stick counted
as a bee: it felled a retail guard in one blow and worked buttons and targets made for bees.

**Also:** COND 15 (`GAM_AnyZoneHolds_004202c0`: any ZDD zone of a holds b's origin; the most-skipped primitive, 43,000
in 5 s across the levels; **port**: all exported zones count, active or not, and zones on channel objects are not exported),
COND 51 (`COND_50Etc_00498820`, walkers only), FUNC 44 (`FUNC_GetTimeEtc_0049b040`), PROC 16 (`GAM_00428ea0`: back to the
dynamic world; the port clears the carrier, so a contact can take it again next frame, as in the exe).

**Type 10** (`DNM_RequestType10_004b252e`, `FUN_004c709a`). The port read modes 0x13 / 0x16 as a velocity. They are not:
ProposalVecA is a **target point**, [0] the apex height of 0x13 and the speed of 0x16. pyramide's cat paw lobbed by its
position flew 776 units in 5 s.
- **0x13, the lob** (handler 3): g = card +8 x the environment's; x, y = the target along the ground and up; h = max([0], y).
  h > 0: vy = sqrt(2 g h), t = 1 - y / h, vx = g x / vy (t <= 0) or g x / ((sqrt t + 1) vy). h <= 0, y < 0: vy = 0,
  vx = sqrt(g) x / sqrt(-2 y). g = 0 or [0] < 0: no velocity.
- **0x15** (0xb): the velocity = ProposalVecA in its axes, with one frame's gravity.
- **0x16, homing** (0xc): straight at the target the first frame, then the velocity turns 0.2 of the angle a frame, at speed [0].
- **None:** the velocity kept, with gravity when the factor is set.
- **Port:** g = 9.81 x the factor (every level's air). With a gravity factor it sweeps its own sphere (`own_sweep`) and stops
  on the ground; no factor (the bee) no sweep. **Not ported:** card +0xC (turning it to its velocity), +0x10 (the velocity
  turning towards gravity over time), `FUN_004c8860`.

**Measured** (`make movecheck`: Ed 3 away from each of about 520 drawn persos with mechanics, 5 s, 12 levels; before ->
after): moved 37 -> 52, turned 10 -> 47. Most of the rest are meant to stand (pickups, spikes, crates) or are behind an
activation radius or a trigger: this counts motion, not correctness. Scenarios in movecheck: sud0's boxer (perso 7) runs Ed
down at top speed 8.6 and strikes, then goes home by its way; pyramide's paw lobs onto him (within 1.5) and stays within 16 of
its start. Special Edition levels: castcheck passes on all 11, but movecheck visits none there (their persos do not run
mechanics), so this barely reaches them. **Nothing here has been seen in the app.** viewcheck's shoot_scenario: guard 46
used to walk away from Ed with its back turned; it now turns and closes 6 -> 2.8 in 0.5 s, so the test fires after 0.1 s
(a change in the test's timing; the assertions are the same).

**Next for motion:** card types 8 (pyr_dentier, patcat2; `DNM_RequestType8_004af04e` read, forces not) and 9 (the rolling
stones, gen_pierres), PROC 12-15 (a perso parented to a perso), PROC 116 / 117 / 109 (**moved sectors** over time: read as far
as `GAM_0042a350` / `GAM_0042a270`; these are probably what opens the story gates that `GATES_OPEN` removes at export).

## Random sound picks (2026-11-18; **read** from the banks)
A bank resource of type 10 is a weighted random pick, not a waveform: its record's +0x0C is the size of its entries
(12 bytes: u32 resource key = bank << 16 | index, u32 weight / 65536, u32 0), +0x10 their offset in the table after the
resource records, +0x18 their count, +0x1C the weight of silence. Bnk_0: event 55 = one of Ed's four cries (ed06b,
vEd_he, vEd_aie, ed19), 64 = one of four cheers (vEdyoupi, vEd_joy, ed20, ed15a), 72 = Super Ed's shout (vSu_att) one
time in two, 28 = a rumble one time in five; bank 70: the swamp's frogs, crickets, snakes, birds. They played nothing
(the exporter took type 10 for raw samples): Ed's states fire 55 in 7 states (hurt, effort), 64 in 7, 72 in 3 (his
attacks). Now: each clip is an events.tsv row (sfx.RANDOM_SOUND + rank), the .ttlv SPIK chunk holds the picks, and the
viewer picks once per play with its own seeded stream (tc_viewer.c pick_sounds: replays hear the same). The exe's own
random numbers are not read. Type 11 resources (about 20 level banks; 24-byte entries) are another kind, not read.

## InPersoContext and the procedures (2026-11-16; **read** unless marked)
OP 24 `InPersoContext(perso, expression)` (`OP_24_004913d0`) evaluates its expression with `DAT_004ffcf4` = the perso
(`AI_00491380`: 0 when it is Me). The primitives' tables carry a flag per entry (`g_ai_procedures` 0x4E5A48,
`g_ai_conditions` 0x4E63A0, `g_ai_functions` 0x4E6718: {fn, u32 flag}); a flagged primitive calls `AI_004913a0(flag, me,
&target)`, which takes `DAT_004ffcf4` for its target **and clears it**, then evaluates its arguments as Me. Read from
the dump's tables:
- **procedures, 92 flagged:** 12-16 (16 DetachFromCarrier), 32-65 (DynamicsOn/Off, StopMotion, every proposal and speed
  write: SetSpeed, SetMoveDirection, ProposalVecA ...; every SetMechMode), 120 / 121 (the channels), 126-136, 145 / 146
  (the 3D sounds), 203-233 (display, transparency, particles), 245-248 (the turns), 254, 291 / 292.
- **conditions, 45 flagged:** 31-52 (the contact and material tests: OnGround, AgainstWall, ..., InEnvironmentWater),
  63 / 64, 69-76, 91-103, 110.
- **functions, 34 flagged:** 0-2, 4-20 (positions, distances, the waypoint distance), 54 StandingOnPerso, 88-92, 100-104,
  116, 162, 163.

**Port (until 2026-11-16 a gap):** a procedure as OP 24's expression never ran (`eval` returned a reference for PROC
nodes), and conditions always tested the perso running the script. Every level has such statements (cavedoc 36 by the
level persos, sud0 74; the fix camera's channel ones are not run by the cast). Seen broken by it: **Transit's flight
training** (SDO_PF1-6: `If InPersoContext(main actor, OnGround)` asked whether the platform stood on the ground, so no
face platform ever counted and the tutorial never ended: the user's softlock); **cavedoc's toasters** (JET_CaveDocToaster
B1 / B4: `InPersoContext(BNE_PFGuide, SetMoveDirection(0, -3, 0))` slows the ride while each shoots, -10 after);
**Ed never detached** by the platforms that fade with him on them (BEM_PFQuiSeDesagrege, the guide, north's
KEV_Plate_Forme_Bonheur: `InPersoContext(main actor, DetachFromCarrier)`); sud0's passages' `SetTransparency` on Ed
(he now vanishes during the move and comes back on landing, as scripted). Now (tc_ai.c `proc_on_context`,
`cond_on_context`): a PROC node in an expression runs; the flagged procedures and conditions act on OP 24's perso,
their arguments read as Me, the context cleared after (as `AI_004913a0`); PlaySound3D / Other keep their own handling.
Functions already read the context one by one (the ones the scripts use); not changed. **Port:** PROC 16 / 34 asked
by another perso are kept until that perso's next step (`tc_ai_motion.detach_by_other`, `stop_by_other`: its
step_begin would drop them before its mechanics saw them); Ed's mechanics now honour PROC 16 (tc_mec_perso.c `walk`),
as the cast's walkers did.
Checks: viewcheck's guide (the toasters' speeds), portalcheck's sud0 passage (Ed hidden, then seen again), a scratch
probe of Transit (the six platforms count; SDO_ContentVol1 reaches its B2; before: none did).
**cavedoc's toasts burn Ed (2026-11-19, the user's request; read unless marked).** The toast (JET_ToastMortelle, card
type 10: gravity factor 0, mode 0x15 sets its velocity once, it flies straight, as the port had it) aims at Ed's x y at
the guide's height + 6, the guide's deck being 5.36 above its origin (its collision): Ed's middle. It has no ZDE zone of
its own; its mesh object's physical object holds one at collide set +8 (a 2.5 box, material 0x80, burnt). Ed's R0
`CollectNearby(dsg96, 6, 0x80)` finds it through `FUN_0041fd00`'s second path: when none of a perso's own ZDE zones
met, the ZDE geometry of each of its channel objects (child SuperObjects of type 0xB / 0x14, physical object +4 -> +8;
`FUN_0041f060` picks the element whose material passes the mask), at the child's matrix. Two port gaps hid it: that
path was not exported (now ai.py `part_zones`: zones flagged 1 in the ZDES block, posed at frame 0 of the initial
animation (**port**), met only as the other perso's, tc_ai.c `zde_zone_of`), and the port kept 4 perso lists per perso
(TC_AI_MAX_LISTS) while Ed's R0 fills 6 (dsg92-97): his burn list never ran, nothing could burn him anywhere. Probe
(Ed on the guide's deck, 60 s): one toast burns him (B1, state 292, 5 -> 4 points). **Second pass, same day (the
user: the toasts must reach him):** most toasts burst at their launch point, on the shelf under their toaster. Two causes:
(1) the launch channel (the toaster's channel 9, hidden) carries the toast up to the slot over frames 0-5 of state 1 and
is parked at the toaster's origin from frame 6, the event's frame; the port posed it after the tick's clock (frame 6,
inside the shelf), the exe reads the channel SuperObject's global matrix (`FUN_0047c950`), which the engine's hierarchy
pass computes after AI and animation: the last tick's pose (**inferred** from the frame order, not traced in the exe).
tc_cast.c `launch` now poses at the tick before (frame 5: the slot, ~3 above the base). (2) FUNC 162 (read, below and
tc_ai.c): front faces only, against the objects' drawn geometry; the port had both faces on the collision. Probe (Ed on
the deck, 60 s, standing still): 5 toasts launched, 5 burns, the last one his death. The rest of the old note: the port
keeps one instance per spawnable template (the exe takes a free slot of the level's num_always pool for every launch,
`GAM_Always_004259a0`: cavedoc 15, north 25), so a toast still in flight (up to 5 s) blocks the next toaster's.

## Transparency and display (2026-11-16; **read** unless marked)
- PROC 205 SetTransparency(n) (`PROC_ShowEtc_0048c1c0` case 0xcd): the SuperObject's +0x3C := n held in 0..255
  (`GAM_cineinfo_00426b20`). PROC 203 (`Proc_TransparentDisplay`; tc_ai.h's old name "Show?") clears the display flag 8
  (SuperObject +0x2C, copied to the 3D data's +0x198 by `GAM_0041ede0`); PROC 204 (`Proc_DefautDisplay`, "Hide?") sets
  it **and** puts the transparency back to 255. The renderer's material-alpha presets (docs/DECOMP.md: TMD / TMA,
  SRCALPHA / INVSRCALPHA) draw an object below 1 blended. Where the +0x3C value meets the material alpha is **open**
  (not traced in GLI); the port takes alpha = transparency / 255 while flag 8 is clear.
- **Port (until 2026-11-16 not drawn at all):** tc_view_draw.alpha (core), DrawParams.ambient.w (Shaders.metal,
  sdl/shaders/level.vert / .frag), drawn in the blended pass, alpha 0 not drawn; cast actors and Ed (his hurt blink at
  127, the passages' 0). Scripts that fade: cavedoc's crumbling rubies (BEM_PFQuiSeDesagrege: hidden at the start,
  faded in one by one as Ed lands on the one before, faded out 0.75 s after), the guide at its end, north's swings, Ed's
  passages. The SDL shaders were edited by hand: glslangValidator is not installed here, not compiled.
- **The removal guard** (`kept_as_prop`) no longer keeps a perso that made itself wholly transparent before
  deactivating itself (the crumbling rubies' B3: hidden until an ActivatePerso fades them in): as a prop it was an
  invisible platform Ed could stand on.
- **A prop does not move (2026-11-20; port).** The guard's frozen prop stands in for a perso the exe has deactivated or
  removed, which the exe steps not at all; the cast still ran its mechanics (tc_cast.c step_actor: no root motion, no
  tc_cast_mechanics while frozen, checked again after the AI step that froze it). cock01's skaters
  (PAT_FrigoPatineur01-03) deactivate themselves in their first schedule, after which it sets them going (GoToWaypoint,
  B0's GoOverWay): kept as props, they slid along that move through the walls for good (y -890 by the end of the user's
  recording 2026-11-20_023738), so when the fridge opened (JEZ_GenFrig: ActivatePerso 2 s, 1.5 s, 1.5 s apart) nobody
  came out. Now they wait at their placement and skate out as the cock01 demo tape shows (first on show at those very
  places, 29.1 / 31.1 / 32.7 s of it). Also changed: sud0's HEG_MushQuiSeSauve (frozen by a story check on the first
  tick) glided some 75 units while drawn; it stands. The props are still drawn (the exe draws neither).
- **Drawn by the sector it is in now** (tc_viewer_draw.c): cast actors are culled, lit and water-tested by their live
  sector (`tc_sector_move` carries them through the portals they cross, GAM_0042c810), not the snapshot's. cavedoc's
  guide vanished 40 s into its ride, crossing from sector 61 into 90 (the user's "disappears halfway through").

## GameState63 and the water surfaces (2026-11-16; **read** unless marked)
- **GameState63** (COND 63, `GAM_004290a0`) reads a latch, `DAT_004ec748`: GameAction2 (`GAM_00429070`) clears it as
  the cover starts (sets it at once when there is no transition to run), the cover's end (`GAM_004290b0`) sets it, the
  reveal (`GAM_00429010`) sets it too, and nothing clears it after: **true in play, false only while a cover runs.**
  The port read it as "a cover has just finished" (false in play), so a script that forces Ed straight into his B99
  (refill, then GameAction0: the restart) without a cover waited for good: Transit's XYZ at the rings' end
  (SDO_EspionTrainingVol2Fin) talked to him again every tick (the user's softlock). **Port:**
  `tc_ai_globals.cover_pending` from any GameAction2 until a perso sees the screen covered (its step_begin); COND 63 =
  screen covered or none pending. The host's own "the screen is black" (tc_ed_ai.screen_covered) is unchanged.
- **Water surfaces' heights** (the exe's SrfMove table: `GAM_SrfMove_004294a0`, entries of 0x14 at DAT_005212fc,
  `GAM_00429610` sets one: target, rate per ms = (target - now) / ms, the whole change in one frame without a time;
  `GAM_00429520` steps them each frame and holds each at its target; a surface's height is the z of its matrix at
  +0x5C, `FUN_0045d8b0` / `0045d8d0`). Scripts (`PROC_137Etc_0048ab00`; the SE names are off by two here): **137** adds
  at once (`FUN_0045d960`), **138** moves to a height over ms (`GAM_004296f0`), **141** Proc_MoveSurfaceHeight by an
  amount over ms (`GAM_00429720`); 139 / 140 set flags on the matrix (0x800; 0x30, 0x200: not modelled). FUNC 53 reads
  a height (`GAM_00429710`). Used by Transit's sheep training (its pool lowered 20 once four sheep are hit: without it
  Ed could never land, the user's lock), cock01 (13 calls: the switches, the ice), marmite, pyramide (the sub-maps).
  **Port:** the exporter writes a script's surface (node type 28) as its index in the .ttlv SECT heights (ai.py
  `resolve`: a re-export); tc_ai queues `tc_ai_surface_order`s; the cast moves the level's `tc_sectors.surface_z` in
  place each tick (`move_surfaces`: the swim physics and the viewer's water planes read them there; the heights as
  loaded are put back when the cast is freed); the viewer draws each water mesh (matched to its surface by height at
  the load) moved by the change. Checks: viewcheck `transit_scenario` (the face platforms, XYZ's restart, the sheep's
  pool down 20 and the training's cover). Not checked: cock01's, marmite's, pyramide's.

## Speech (2026-11-06; all **read** unless marked)
The exe's `GAM_LipsSync.c`. A character's line is one object carrying its voice, its mouth shapes, its text and cues.
**Data.** Per level, encrypted as the snapshots: `.lsy` {name[255], u32 address}: a dialogue's name and the **param of the
script's type 21 node** that names it (`SNA_snasyn_0045c910` writes the object's pointer there); `.bls` the objects
(`SNA_snasyn_0045ca20`): frames, rate, sound, channels (+0x18, n +0x22), phonemes (3 bytes a frame, +8), flags text (+0x4C) and
voice (+0x4D), lines (+0x24 / +0x28 / +0x2C), the window (+0x30..+0x3C, percent: top, bottom, left, right; 75, 95, 5, 95), the
backdrop (LIPSYNC.TGA, 8x8, blue at 53 %), events {frame, state} (+0x5C / +0x60). 246 objects in 21 levels, each file read to
its last byte. `game.dsb` holds the text ("NewString" records, 539 strings); 245 of 246 are found (`grogh001` has a voice only).
**Font.** FontLips in fix.sna (the record 0x2C before its name): +0x14 flags, +0x18 n (126), +0x1C the list of {u16 code, f32
baseline shift, ptr glyph}, +0x20 spacing 0.015; a glyph {ptr quad, f32 step, f32 advance}, the quad's UVs in
`MotorTxt/typo2DCnz.tga`. Tools: tools/ttre/speech.py, .ttlv SPCH.
**Voices.** The value's high half is the bank (0x540000 = English/Bnk_84). The low half no longer matches the bank's order in 96
dialogues; the resource's file name carries the dialogue's number (TXTDIA139 = A_G0139.apm), which decides (`voice_of`). All 246
resolve, 163 files: events.tsv kind `voice`, VOICE_SOUND (8192) + rank. The frontends decode one when it is said (**port**:
everything else is decoded at load) and stop it on TC_AI_VOICE_STOP (8191).
**Running.** META 7 (`META_7_0049efc0`): not speaking, `GAM_004180a0` sets 3dData +0x1A0, the speaker (`DAT_004ec6bc`), game mode 2
(`DAT_008bd079`); the continuation waits for +0x1A0 to clear. Mode 2 (`GAM_0042cce0`) only swaps the debug and pause keys for the
line's. **The game runs on meanwhile.** With text on, **only the key ends a line** (`DAT_008bc3bc`); it stays when voice and text
are done. Held `DAT_008bc3b4` / `b8` scroll, once the text is out (`DAT_004ec6c0`). PROC 104 Proc_StopSpeech ends one.
**Text.** `GAM_00417e90`: every `^` to a space, greedy lines of width <= 8.2 (`FON_004ce110`) broken at spaces, the first at 0.8, 0.3
apart. More than five lines start at -0.75 and rise 0.007 a frame to -0.7 + 0.3 n: a credit roll. `FON_004cdd10`: centred.
**Port** (core/src/tc_speech.c, tc_viewer.c `update_speech`): the core lays the text out and draws it on the CPU, the game's font
at 1152 x 192 (`tc_viewer_speech_panel`), which the frontends show as one quad; so the panel can be checked headless as a picture.
- The window is the 4:3 frame's, centred on wider screens. The window's scale (2 font units high, isotropic) is **inferred**: five
  lines fit it; `FON_004cd680`'s camera is not read.
- Dismiss: a fresh Jump, Action or Shoot; scroll: held Back / Forward. A line with no text ends with its voice. The exe's key's binding
  is not read.
- **Ed is held while a line is on** (`speech_held`, until the key is let go). The exe's scripts hold him (`ForceBehaviour(Ed, B15)`), which
  the cast may not do (MAY_FORCE_MAIN: he could be parked for good), so he stands, without the scripts' listening pose.
- A line waits for the one on show (the exe would leave the first speaker waiting for ever).
- **A race in cock01's opening, in the port (2026-11-19, the user's recording 2026-11-19_201356):** the armour room's
  camera SLY_CamOriente_SalleGardeArmure (B1: 13.2 s of shots) ends by freeing Ed if the guard SDO_GNPSauve's line is
  done (guard dsg12), then Wait(100), then B0; the guard, its line dismissed, frees him only if the camera is not in B1.
  A line dismissed in between (8 frames at 60, 13.42..13.53 s into the level; a sweep of every frame 4.3..21.7 s found
  those 8) left Ed in his B102 for good. **Port fix** (tools/ttre/cast.py SCRIPT_FIXES, `_wait_then_check`): the Wait
  before the check, so the check and the B0 come in one tick; the sweep then frees him at all 1041. **Not shown to be the
  exe's:** the user (2026-11-19) has never seen the original lock here, so the port more likely reaches this gap where the
  exe cannot (how the exe orders the two scripts, Wait's continuation, when a line can be dismissed: none read). The fix
  is a workaround for playability; when the real difference is found, it goes and SCRIPT_FIXES with it.
- Lines heard unprompted (40 s standing, no story flags): BigBoss's taunt, cavedoc's Agent, cock01's guard, Transit's flight lesson, the
  outro. **Not done:** the mouth shapes (`GAM_00417a10`, called from `GAM_PlayAnim_00415500`: the phonemes pick the nearest entry of
  the 3D data's table, `GAM_cineinfo_00426f10`, by their three bytes, for the listed channels; needs that table exported and a channel's
  object swapped in the draw). Special Edition speech (its levels have no SPCH: lines end at once).

## Walkable scenes (2026-11-06; the user's plan of 2026-11-02, part built; **port** unless marked)
Six levels are hint scenes ("Astuce"): bar, mammyon, pharmmap, pyr_fou, SpyCarota, spynorth. **Read:** a speaker (PAT_Barman_Astuce01 ...)
drives it: camera shots, one line (Speak, chosen by its dsg2), GameAction2, then `ChangeLevel`; PAT_Ed_Map_Astuce is **the scene's own Ed**,
acted on by forces, and the real Ed is switched off (the "double Ed"); NBD_Appui...Start skips it on Start.
- **The double Ed is gone:** cast.py SCENE_ED: neither drawn (PRSO) nor met (PCOL). The speaker's references to it fall on a ghost.
- **Arrival:** where the scene's Ed stood, facing the speaker (SPCH `arrival`), and back there after a death. Ed's own place in the data
  is not meant for it (mammyon: 70 from the speaker). It holds him in all six.
- **The speaker** joins the cast (cast.py SCENE_SPEAKERS, TC_CAST_TALK) and sleeps until a fresh Action within TC_CAST_TALK_REACH (7, along
  the ground: the bar's counter keeps Ed 5.8 off, the mammoth stands 23 above him). Its META 29 waits are cut to 250 ms (`brisk`):
  they pace camera shots the port does not play. Its cover and level change go through Ed's events.
- **The arches now lead into the scene** (tc_viewer.c; an export without SPCH passes them by, as before). The Start selector stays out.
- A speaker left in an empty behaviour after its line waits for the scene's Ed to force it on (SpyCarota's B9): `update_scene` covers and goes
  to the level it would have (tc_level_after_cutscene).
- **Checks:** viewcheck scene_scenario (bar, whole flow). A scratch steering probe took all six through it: walk to within reach, Action, the
  line and voice, Jump, the next level; Ed lost no hit points (in mammyon he drops to z -25 on the way). mammyon's first line comes 18 s after
  Action: the mammoth walks in along its waypoint, then turns to where the scene's Ed stood.
- **The prompt** "Press Action to talk" (`tc_viewer_talk_prompt`, `tc_speech_render_prompt`): the game's font in a small box in the text window's
  place, within TC_CAST_TALK_REACH of a waiting speaker. It is the same panel, so the frontends needed nothing. The text is English and names the
  action, not the key.
- **2026-11-18, the user: the mammoth's prompt was "up where the elephant is"; Ed should walk off, the scene not end at
  the line.** (1) The talk place is also where the scene's Ed stands (the arrival, where Ed starts; the speaker's own
  place too, now within TC_CAST_TALK_RISE in height): the mammoth stands 51 away and 23 up and comes over itself.
  (2) **Read:** every speaker sends its scene's Ed walking with a force (ForceReflex R2 + ForceBehaviour B8 before the
  line: up to it; R3 + B9 / B10 after it: off to a waypoint), waits, covers, changes level. Exported as SCNX (speech.py
  Table.exits: the speaker behaviour and the waypoint its forced behaviour's GoToWaypoint heads for); when the speaker
  enters it, the host walks Ed there (tc_game.c scene_walk: the stick towards it, the player held). (3) After the
  line the speaker's waits run at full length (`brisk` off), so its shots and Ed's walk play before the cover.
  viewcheck checks all six: the prompt at the arrival, the line, Ed walking off (6-16 units), the right next level.
- **Open:** the scenes' camera
  shots (`SetCameraTarget`, dsg writes: refused by read_only_for_cast), Ed's own side of the conversation. `dsg2` restarts each visit: the same
  hint every time. The arrival is against a wall in pyr_fou and spynorth, so the camera swings to the open side and faces Ed.

## Audio and UI triggers met in the scripts (2026-11-06)
Counts over the cast's scripts, all retail levels. **Works:** the sound requests (PROC 145-148: 1,585 uses, 64 families;
placed in 3D since 2026-11-14, "3D sound" below), animation sound events, DisplayVignetteDuring (PROC 210), transparency
(PROC 203-205), speech (META 7, above).
| primitive | uses | what it is | status |
|---|---|---|---|
| PROC 142 AddObjectInInventory | 344 | the inventory (`0x419310`) | **works** since 2026-11-12 ("The HUD") |
| PROC 153 / 154 / 155 Display / Show / EraseString | 133 / 0 / 72 | HUD text slots (20, `DAT_008a36c0`), font text | **works** since 2026-11-12 ("The HUD") |
| PROC 149-152 DisplayChrono etc. | 47 | boss life bars (`GAM_00418c00`: "FixHitPoints"), the chrono | **works** since 2026-11-12; boss bars never seen |
| PROC 201 / 202 (and COND 90 TestPower, 82 uses, which the interpreter has) | 21 | Ed's powers | PROC 201 / 202 **skipped** |
| PROC 118 SaveGame | 21 | | **skipped** |
| PROC 126-128 PersoLight | 77 | a light carried by a perso (lightning, glows) | **skipped**, purely visual |
| PROC 212-214 particles | 8 | particle sources (snow, rain, spray, bubbles) | **works** since 2026-11-20 ("Particles") |
| PROC 165 / 173 / 182 / 192 / 199 | 134 | camera speed, angle, shake, orientation | **skipped** (the camera is the port's own) |
| PROC 241 (c2boxer) | 2 | under a distance, something on a channel (`0x48b7d0`, not read): 750 hits in 5 s | **skipped**, not understood |

## Unported primitives sweep (2026-11-19)
Found two ways: statically, every primitive the retail cast's and Ed's scripts hold (core `.ttlv` CAST + `.ttai` nodes)
against the interpreter's case labels (tc_ai.c `condition` / `function` / `operation` / `procedure` / `meta_action`);
dynamically, each retail level run 60 s headless (`probe LEVEL stick 0.3 1 pulse jump 3 pulse action 2 run 60 skipped
skipped ed`). Handlers from the exe's tables (COND 0x4e63a0, FUNC 0x4e6718, PROC 0x4e5a48: 8-byte entries), names from
the Special Edition exe's exports (tools/exe/se_ai_map.tsv: what ai.load_names shows). **Read** unless marked.
- **Ported 2026-11-19:**
  - COND 39-43 `Cond_CollideWithPoint / Triangle / Edge / Sphere / AlignedBox` (`COND_39Etc_004984a0`): the dynamics
    report's first record by its bits (1 / 2: the ground record, +0x1C; 4 / 8 / 0x10: the wall record, +0x98; 0x10000:
    the perso record, +0x114; none: false), and its +0x7A (what was touched: 0 vertex .. 4 box) == c - 39. Ed asks
    `Not(Cond_CollideWithEdge)` before sliding (on a slope material, not a ground one: his reflex 0); the port read
    false, so on an edge he slid where the exe keeps him. tc_mec_walk keeps `ground_kind` / `wall_kind` / `other_kind`
    beside the materials; the hosts feed `tc_ai_perso.ground_kind` ... (tc_ed_ai.c, tc_cast_mec.c).
  - The perso lists: PROC 15 `Proc_FillListWithSons` (`PROC_12Etc_00488340` case 0xF: the list emptied, then the
    persos among the SuperObject's children down the hierarchy, to the capacity; **port**: the children are the persos
    riding it, `standing_on`, then theirs), COND 53 `Cond_IsPersoInList` (`0x48fd50`: membership; tools/exe called it
    "ModelNameIs?"), FUNC 47 (the count) / FUNC 48 `Func_GivePersoInList` (`0x4902d0`: the n-th, 255 the last, past
    the count none). Land's and north's boats (POC_PfBato, ARG_TheBato1) wait at a dock while Ed is near and *not
    aboard*; the skier (skymap, Totalski) reads his dsg20 list.
  - PROC 3 (`PROC_GameAction0Etc_00488530` case 3 -> `GAM_00429010`, the reveal): GameState63's latch set
    (`cover_pending` cleared); the host already reveals after the moves that cover (the skier's B10 respawn).
- **No-ops in the exe too:** PROC 281 / 282 (`0x48c990`, empty), PROC 287-289 and 236 (`0x495df0`, `Nop`).
- **Visual, left out:** PROC 290 (Ed's look modes: a 4-vertex sprite, `PTR_DAT_004e0b68` built by `FUN_004567d0`, from
  his channel 0x27 towards the camera, 100 long; shown by `GAM_00411fb0`); PROC 291 / 292 `Mode291 / 292`
  (`0x48cc20`: the perso into or out of three 4-slot effect tables, `GAM_004145f0` (position and velocity: a splash),
  `GAM_00414980`, `GAM_004142b0`; drawn as particles and quads by `GAM_00414170` / `GAM_00414330`); PROC 126-128
  (perso lights), FUNC 111 `Func_ColorRGB` (carota's lightning, north's torches).
  - **Mode291 / 292, read 2026-12-19** (not ported; docs/BUGS.md "Audit and water"). The argument picks the table
    (291 adds the perso, 292 takes it out). All are drawn by the frame right after the world (0x428e4d: `GAM_004149f0`,
    `0x414910`, `GAM_00414330`, `GAM_00414170`, then `GAM_00413fc0`'s trail and `0x415020`).
    - **1, the afterimage** (`DAT_008b99b0`, 4 slots; `GAM_004149f0`, stepped from the frame draw at 0x428e4d next to
      the ripples; **ported 2026-12-19**, core/src/tc_viewer_afterimage.c): each frame, a copy of each of the perso's
      channel objects (p3d +0x164 list, kinds 0xB / 0x14) as posed now goes into a pool of 200, at the object's
      transparency x 0.769 (`DAT_004d2090`), halved each frame (`DAT_004d2084`), kept 6 frames (`DAT_004d9f88` 6, counted
      down to -1; a copy is drawn 6 times: 0.769 .. 0.024 of the part's), the free entry searched downwards from 199
      each frame and entry 0 never taken (`0 < i`); drawn with the LOD distance scale `DAT_004de1b4` at 0 (the farthest
      LOD). Ed turns it on in about 20 behaviours and the falling reflex R33, and off in many more (dsg11 keeps whether
      it is on). GAM_00433d80 also adds and removes table entries, from a recorded stream (the demos).
    - **2, the ripples** (`DAT_008a39e0`, 4 slots of {perso, timer ms}; `GAM_00414330`; **ported 2026-12-19**,
      core/src/tc_viewer_ripples.c, drawn as one more particle batch): when a slot's timer runs out
      and `GAM_0041df90` finds the perso's state's water sample point 6 (the feet) in water and point 1 (the head) out,
      a mark goes into a pool of 30 (`DAT_008b99e0`, 0x10 each) at the perso's x, y and the water's surface (origin z
      + its depth - `DAT_004d2188`) + 0.05, life 1500 ms. The next one comes after 700 ms below an average speed (0.5 s,
      `GAM_0042b5b0`) of 0.6, 100 ms above 4, else 200. A mark is a flat square (the geometric object `DAT_008ba080`,
      read at level load by `SNA_0045ab10` from the level's .gpt, 23,568 bytes in on sud0: the reads after it fill the
      file to its end; a 4-vertex square of half size 1 with uvs 0..1 and the texture `EFFECTS/TIRBULLE_ANU.TGA`, a faint
      white ring; the next pointer, `DAT_008ba07c`, is a sprite of SFX_BULLE_ANU and `DAT_008b99c0` the flight trail's
      SFX_FLYBEHIND_ANU) of half size 1.5 - 1.25 f and
      alpha 255 f, f = life x 0.000666, so it grows from 0.25 to 1.5 as it fades; drawn by `FUN_00446050` (mask
      0xF7FBFFF7). Ed's B63 (every level start) turns it on, and no script of his turns it off. Port: stepped with the
      game's ticks (the exe: per drawn frame by its milliseconds); the speed is the distance over the last 0.5 s of his
      places (the exe averages the dynamics' velocities); the texture is added to every level's list at load
      (tc_level.ripple_texture), as no .ttlv lists it.
    - 0 (`GAM_004145f0`, "position and velocity: a splash") and 3 (`GAM_00414050`): Ed never uses them.
- **Open, read as far as here:**
  - PROC 12 / 13 `SetParent`: **ported 2026-12-10** ("Hanging a perso under another" below). PROC 14: no retail user.
  - PROC 23 (`GAM_00424320`: std game +0x26 := n): how a moving perso is collided with: not 0, others meet it at last
    frame's matrix too (`GAM_00428010` keeps it at +0x38, `FUN_0043c9e0`); 3 also changes how a rider leaves it. Only sud0's
    HEG_BossMushPf: 0 while it is put back, then 2. The port places a perso without sweeping anyone, so nothing to do.
  - PROC 37 `Proc_ResetOrientation(x)` (case 0x25 -> `GAM_cineinfo_00426af0`: the perso's cine info +0x30 := x; its
    reader not traced): the skier, 1.3 and 0.01.
  - COND 91 `Cond_IsActivable` (active, not removed): **ported 2026-12-10** (`GAM_00423d20`: std game +0x18, the active flag, and not +0x17, removed; asleep by distance
    still counts). pyramide's mummy hall waits by it until the mummy (Gun_MomieEntree) has gone; read as false, Ed was
    let go at once. She wakes within 36 of Ed: a test that puts him beside the hall's supervisor, 60 from her, holds him
    for good (forcecheck's `approaches`).
  - FUNC 133-136 (`0x49c220`, the World persos, once each; what they store is read by no retail script): FUNC 133 a save value's low byte, the one World's
    std game +0x34's material index picks (`FUN_0043bc00`: 0xFF none); 136 the sum of save values 7, 9 .. 25.
  - PROC 206 `Proc_SetDisplayFixFlag` (since 2026-12-16 only flags 0, all off: the outros; the hint scenes' 0x40 is not followed), PROC 209 (game over,
    outro), PROC 115 `Proc_PlayerSaveRotationSector`, PROC 157 `Procedure_Camera_Reset`, FUNC 56 / 70 / 87 (camera: the main camera, its speed, its target point), PROC 165 / 173 / 182 / 184 / 192 / 199
    (the camera is the port's own).
- Stubs that stay (tc_ai.c's "no-ops for now"): PROC 25 / 26 (the SuperObject's display flag 0x10000, +0x198 /
  +0x2C; its reader not traced), 32 / 33, 80, 105-108 (channel overrides), 278 / 279.

## Particles (2026-11-20; **read** unless marked)
The user (2026-11-20): "On Ski Slope we should have falling snow." The exe's particle module (0x47EF00..0x480FB0, no
names) and the per-perso source (`GAM\Actions\MSPrtSrc.c`, 0x42DB00..0x42E9C0), read whole; ported as `tc_particles`
(core/src/tc_particles.c), `tc_viewer_particles` (core/src/tc_viewer_particles.c), the frontends' particle pipelines
(Shaders.metal `particle_*`, sdl/shaders/particle.*). docs/DECOMP.md "Particles" had the pieces' names swapped
(its "system" is the generator, its "generator" the particle system); corrected here.
- **Who has one.** Scanning every retail level's scripts for PROC 212-214 (`PROC_212Etc_0048b0f0`): Ed (Bubbles, two
  records, 18 behaviours), **Totalski's `YBA_DeclencheNeige`** (once: `InPersoContext(camera, SetParticleGenerator)`, on:
  the snow), **Land's `WLand`** (World: the same on the camera: the rain), **marmite's `JET_Tiboutte`** (a nozzle's
  spray). No other perso, no SE check yet. sud0's snow field has none (docs/DECOMP.md: so what sud0 shows there, if
  anything, is something else).
- **The source record** (REF37, script node type 37 = the .ttlv PRTC index): +0 generator G, +4 particle system S,
  +8 field E, +0xC environment mask (0xFFFFFFFF none; bit 0 water allowed, bit 1 air), +0x10 / +0x1C the field's offsets
  (box min / max from the perso's place, or the sphere's centre in its axes), +0x28 offsets set, +0x29 follow, +0x2A the
  ceiling test, +0x2C its distance. **PROC 214** (`GAM_0042de80`) sets the perso's source (+0x3C's +0) and, the first
  time (+0x28 clear), copies E's box or centre into the offsets (`GAM_0042e1a0`); **212 / 213** (`GAM_0042deb0`) set +8
  on / off; 212 also clears G +0x69 (the pre-warm runs again). 215-223 change parameters: no retail script uses them.
- **G, the generator** (`FUN_0047f360`, `FUN_0047f3d0`, spawn `FUN_0047f430` / `0047fb10` / `00480300` by S's type): +0
  emit mode (0 never, 1 every frame, 2 when a random number < +4, 3 counted: +0xC counts up to +8, then +0xC = (+0xC + 1)
  % +0xA); +0xE count mode (0 the fixed +0x10, 1 random in [+0x12, +0x14]); new ones capped at S's max x the detail
  (`DAT_004e275c`, the options' 0.15 / 0.25 / 0.5 / 1: `GAM_00411ce0`). Velocity = +0x3C x +0x54 + a random vector in
  [-+0x58, +0x58]^3, rotated by the perso's matrix when +0x17 is 0 or 2. Position by +0x16: 0 the corner +0x18; 1
  `P0 (1-a-b) + P1 a + P2 b` (corners +0x18, +0x24, +0x30: a parallelogram); 2 the same with +0x48 (a box); sprites with
  +0x68 then drop by a random 0..30 (z, before the transform); then by +0x17: 2 the full matrix, 1 its translation only, 0
  its rotation only. Life (+0x5C): 0 forever, 1 now + +0x60, 2 now + random in [+0x60, +0x64].
- **S, the particle system**: +0 max, +2 count, +4 velocities, +8 a geometric object whose vertices are the particles
  (sprites: element type 3, one per vertex; lines: element type 6, two vertices a particle, `FUN_00448bf0` gives the first
  (now) alpha 0xFF and the second (last frame's place) 0: a streak), +0xC type (2 points, 3 lines, 4 sprites), +0x10 the
  per-particle records (death time first). Type 4 pre-warms: the first pass after switching on runs the generator 70
  times at once, the clock +0.02 s each (`FUN_0047f260`, `DAT_004d2c6c`).
- **E, the field** (moves them, `FUN_0047f750` / `0047feb0` / `00480680` / `004809a0`): v += (E +0x2C + jitter) dt, p +=
  v dt, where the jitter is one random vector in [-+0x38, +0x38]^3 per 48 particles, each particle taking a permutation
  of (x, y, z, -x, -y, -z) from the table at 0x4E2780. Out when its life is over, or outside the field: E +0 = 0 a box
  (+4 / +0x10), else a sphere (+0x1C, radius +0x28). Kills swap the last particle in. The deflector (E +0x3C, its box +0x40
  / +0x4C placed by the perso once): inside it a particle slides along the ground away from the box's middle at its own
  speed (marmite's spray splashing).
- **Each frame** (`GAM_00428070` -> `GAM_0042df50`, the perso's frame): with follow, the generator's three corners must
  be where the mask allows, then the field goes where the perso is (`GAM_0042e200`: a box by the offsets, cut at a water
  surface between its corners with `MEC_EnvLookup`'s depth; a sphere's centre through the matrix); then, if on and placed,
  the generator. Later the world walk moves every source's pool (`GAM_0042e7e0` -> `GAM_0042e570`) and draws it
  (`GAM_0042e870` -> `GAM_0042e5e0` -> `FUN_00446050`, as any object: lit, Z-tested), unless the ceiling test (`GAM_0042e680`)
  finds the static world within +0x2C straight above the perso.
- **The data:** Totalski's snow: 15 a frame, `EFFECTS/FLOCON_ANU.TGA` sprites 0.2 x 0.2, pool 1000 (pre-warmed full),
  spawned 0..100 ahead of the camera, 25 to each side, 10 above to 20 below, falling at 1 u/s plus -5 u/s^2 with a jitter
  of 3, out beyond 50 from a point 30 below the camera, hidden under a ceiling nearer than 110. Land's rain: 4 a frame,
  lines, falling at 20 u/s, accelerated (0, -9, -9.81) (a wind), spawned 30 above the camera over a 60 x 53 patch, out
  beyond 50, the same ceiling test; its material is untextured, ambient 0.7 (white under the formula). marmite's spray:
  `BULLE_AD` sprites, 10 a frame round the nozzle, falling at 7 u/s^2, deflected on the ground 17.3 below. Ed's bubbles:
  `BULLE_AD` (additive: texture flag 0x20), 1 with chance 0.05 a frame, rising at 1 u/s^2, in a box -6..6 x -6..6 x -2..8
  round him cut at the water's surface, only where his origin is in water (mask 0xFFFFFFFD).
- **The camera perso** is front = -Y, pan axis = -X (see "3D sound"): its matrix is built from the play camera.
- **Port:**
  - stepped at the game's tick (30 a second, `tc_game.tick_serial`), drawn between the last two ticks; generation and
    the move run in one pass per tick over the emitters (the camera, the main character, the cast in its order), each
    pool moved once even when two persos share a source (the exe would move it twice);
  - the camera's source: in the cast the camera is a ghost (fix role 1), whose AI record takes the PROC; without a cast,
    `tc_ai_globals.camera_particle_*`;
  - the random numbers are an LCG (the exe's generator not read); the detail factor is the highest (1);
  - drawn as camera-facing quads built on the CPU (sprites: the sprite's size; lines: one pixel at 600 lines wide,
    `tc_particles_build`), depth-tested without writing, alpha-blended or added, fogged by view depth, the material's
    ambient as the colour (sprites are not lit otherwise, as the level's billboards);
  - the ceiling ray is the port's collision raycast through the static world (`tc_game.world`), any face.
- **Seen (Claude, 2026-11-20, the app run with OPENTONIC_SHOT; the user allowed running it for that session):**
  Totalski's snow falls at the start gate; Land's rain streaks slant in the wind once Ed walks out of the overhang at his
  start, and are hidden under it. Most of Totalski's flakes end under the snow (the slab follows the camera's pitch and
  nothing collides): as the data says. Ed's bubbles and marmite's spray: headless only (particlecheck; a forced dive).
- **Checks:** `make particlecheck` (in the gate): the sources set, pools filled, every particle inside its field, the
  triangles sane, on Totalski, Land and marmite.
- **Next of the same kind** (read in the sweep above, not ported): PROC 291 / 292 `Mode291 / 292`, the splash tables
  drawn by `GAM_00414170` / `GAM_00414330`; the 250-entry trail pool of `GAM_0042df50`'s second half (Ed's flight
  trail?); PROC 126-128 perso lights.

## 3D sound (2026-11-14; **read** unless marked)
How the original places a sound: read from the exe's sound3d.c (`SND_sound3d_00404db0` the request,
`SND_sound3d_00404c40` every frame), the game's callbacks (unlabelled code at 0x4225a0-0x422b50, 0x421e50-0x4222d0,
0x42dad0, disassembled), the exe's exported maths (0x40c200-0x40c6c0) and the sound driver DLLs (`WAVMWSVR.DLL`, the
software mixer, decompiled with REA from the install's DLL folder; `SND_CPA.INI` picks `WAVd3` (DirectSound3D) when the
card is "optimum", else `WAVMW` (MMX) or `WAVPW`). Port: `tc_sound.h` / `tc_sound.c` (the maths), `tc_cast_sound_place`
(an emitter heard from a listener), `tc_viewer_sound_gains` (the frontends' entry), `Sfx.swift` / `sdl/src/sfx.c`.
- **Objects and types.** A request is (object, type, event). The game registers four object types (`GAM_00422b70`):
  **A** and **B** take the object's position from its SuperObject's world matrix (callbacks 0..2: translation x 65536,
  truncated) and its speed from its dynamics (+0x25c..); **C** and **D** have none (menus, global). Type A alone has
  the rolloff callback (`0x42dad0`: perso +0x40 -> {min, max}, 16.16). Who uses which:
  | request | object | type | port kind |
  |---|---|---|---|
  | animation sound event (`GAM_00436910` case 0) | the perso | A | `TC_SOUND_OWN` |
  | PROC 145 PlaySound3D | Me, or OP 24's perso (proc flag 1: `AI_004913a0`) | A | `TC_SOUND_OWN` |
  | PROC 146 PlaySound3DOther | the same | B | `TC_SOUND_OTHER` |
  | PROC 147 PlaySoundGlobal | none (-1) | C | `TC_SOUND_FLAT` |
  | PROC 148 PlaySoundGlobal2 | none (-1) | A | `TC_SOUND_FLAT` |
  An object of -1 is flat (`SND_004044e0`: flags 3, pan 64, the event's volume). DeactivatePerso (PROC 6,
  `GAM_Objinit_00419a10`) and RemovePerso (PROC 257, `GAM_Objinit_00419b60`) stop the perso's **type A** sounds
  (`SND_sound3d_004050e0(perso, A)`); a level change stops types A and B (`SND_sound3d_00405170`). So a pickup's own
  PlaySound3D dies with it; its designers used 146 or 147 for what must outlive it.
- **The listener** is a "micro": a perso's MS_Micro (perso +0x28: { matrix, u8 active }); the micro sits at the perso and
  its axes are the perso's world rotation times the micro's own matrix. In every retail level only the fix
  camera (`StdCamer`, family 2) has an active one, its matrix mapping front = -Y, pan axis = -X of the camera; the
  camera's look-at (`FUN_004b533c`) builds Y = eye - target and X from it and the up, so front is the sight and the pan
  axis the camera's right. (cavedoc's `FRB_DocCave` carries an inactive micro: no script was seen switching it on; the
  driver averages two micros when there are two.) The micros are read at the start of the frame (0x4289d3, before the
  camera moves): the port's cast uses last frame's camera for its throttle, the frontends this frame's.
- **Heard or not** (type A / B callback `0x422860`): the main actor always; an object without a sector never; one in the
  micro's sector always; else unless its sector is on the micro sector's **sound list** (sector +0x70: {ptr sector,
  u32 value, ptr next}) with value 0. Unheard: the driver skips the micro: volume 0, the voice runs on. Only sud0 (7
  sectors, 14 entries), marmite (1) and pyramide (10) have such lists, all with value 0 (`.ttlv SND3`). A perso whose
  sector the port does not know is not heard either (the user's choice, 2026-11-14: as the exe's "no sector"), in a
  level with sectors; the ghosts (persos that do not run, as the camera) have none.
- **Volume and pan** (`_SND_fn_vParam3Dto2D`, all 16.16): distance = `_SND_fn_rPseudoNormeVectorSnd`, f(f(|x|, |y|), |z|)
  with f(a, b) = the larger + half the smaller (up to ~12 % over the true length). Volume 0..127:
  `_SND_fn_ucDistanceToVolume` for the default rolloff (min 8 (`SXD_DIST_SATUR=8`, also the built-in 0x80000): 127
  below it, straight down to 0 at 8 min = 64; no floor), or `_SND_fn_ucDistanceToVolumeEx` for a perso's own: 127
  below min, straight down to 0 at 8 min, and beyond max held at max's value (max < min: none). 45 of sud0's persos have
  one (min 2..30, max 16..100: some of them, as min 30 max 100, are heard all over the level, at 84); Ed has none.
  min 0 divides 0 by 0 in the exe, whose byte comes out 0: silent (sud0's 7 family-39 persos). Pan 0..127
  (`_SND_fn_ucPositionToPan`): 64 + 127 (offset . right) / (2 distance), clamped (0 left, 127 right); the Dolby rear
  value (`_SND_fn_ucPositionToDolby`, along the micro's front): 63 - 127 (offset . front) / (2 distance), clamped (0
  ahead, 63 at the side, 127 behind). Doppler is off (`GAM_fn_vLoadFix`: `SND_sound3d_00404b70(0)`), so the speeds go
  unused.
- **The mixer** (`WAVMWSVR.DLL` 0x10008e90 / 0x1000c910, ported as it is since the user's word, 2026-11-14): a voice's
  volume v = resource volume x volume >> 7; under 3 it is not mixed but runs on (a loop comes back when its emitter does);
  its 16-bit gains go through `pmulhw` (x >> 16): left = v (128 - pan) 2, right = v pan 2, so a centred full-volume
  sound is 0.246 of full scale on each side and one hard to a side 0.49 there (the headroom of 64 voices; the sum
  saturates at 16 bits). Every sound effect, speech included, is about 12 dB quieter against the music than the port
  played them before (whether the MPEG music driver scales its stream is not read). 64 voices, all busy: no new one. The
  mixer takes the sample its pitch step lands on (no interpolation), as the port's. **Port:** `tc_mixer.h` (the core's,
  what the SDL build renders into one stream at 44100 Hz; soundcheck runs it headless) and the same in Swift
  (`Sfx.swift`'s Mixer, which could take the core's). A voice ends when the mixer has rendered its last sample: the SDL
  build's first cut had a stream per voice and asked SDL whether each had drained, which a resampling stream never
  says (BUGS.md, 2026-11-15).
- **Pitch.** `SND_004048e0`: an event's +0x0C spread s gives the voice the pitch 1 + rand() / 0x7fff x 2s - s (16.16
  steps), fixed for its life (2 exported events; `tc_sound_pitch`). The port: the mixers step their voices at that
  rate.
- **Dolby Surround** (the sound menu's option, `MnuSNDmw.dll` InitDolby / ChangeDolby -> `_SND_fn_vSetDolbySample`; the
  driver's flag 0x1007b440 is 0 until then: **off by default**; port: J, the Mac app keeps it, the SDL build takes
  `TONIC_DOLBY=1`). The voice loop (0x1000d4f7) then makes the front gains v (128 - pan) (128 - dolby) >> 5 (twice the
  stereo ones ahead, as much at the side, nothing behind) and adds v dolby 2 x the sample into a mono rear signal. The
  encoder (0x1000d823, FUN_10007b90 type 5 for 32 taps at the mixer's 22050 Hz, coefficients h x 32768 / sum |h|): a
  100-7000 Hz band-pass with a Hilbert transform; y[n] = sum c[k] rear[n - 32 + k] >> 13 is added to the left and taken
  from the right (`paddsw` / `psubsw`): a Pro Logic decoder sends it to the rear speakers. **Port:** both mixers filter
  the summed rear at 44100 Hz with the filter made for that rate (64 taps: the same span). **Not ported:** that loop hands the pan's lanes over the other way round from the stereo loop (left and
  right swapped): taken as a slip in the original. **Read 2026-11-15** (disassembly, 0x1000d4b8 and 0x1000d5eb): the
  driver has two Dolby voice loops. The one for voices at the mixer's own rate (0x1000d4f7, nearly every sound) is the
  one above; its front gain words pass 32767 for a loud sound off the middle and ahead and `pmulhw` reads them as
  negative (that side's phase turns): the port's `tc_sound_gains` holds them at 32767 instead (DECOMP.md, not the
  exe 13). The one for resampled voices
  (0x1000d608: the pitch spread's, the 11025 and 44100 Hz files) shifts the front gains by 6, not 5 (no overflow, half
  the level) and makes the rear gain v (128 - dolby) 2, the wrong way round (ahead goes to the rear). Not ported: the
  port uses the first loop's sums for every voice.
- **Following.** Every frame `SND_sound3d_00404c40` places again the voices whose event has +0x1C set (141 of the
  exported events; the others stay where they started: 173). `events.tsv` carries it (follow) and the pitch spread.
- **Effects, not used here:** the mixer's post-mix routines (0x1000d181 / d314 / d3e0, `_SND_fn_vSetEffectSxd`) are
  reverb and echo delay lines, picked per voice by the reverb byte the game's type callback gives: 0 for all of TT's
  object types (`SND_00404930`), so none run.
- **cavedoc's looping "laugh"** (BUGS.md 13). **The cause: the level banks' events were looked up wrongly.** The exe
  names an event bank << 16 | index (`_SND_fn_pGetBinEvent`: bank id >> 16, event id & 0xFFFF), and a play event's third
  word names its resource the same way; tools/ttre/sfx.py matched the ids against the event records' first word, another
  numbering. `FRB_PopcornAnim`'s animation names 0x320000 (Bnk_50's event 0, `xclap101`, a pop: six a loop, dropped as
  unknown) and 0x310000 (Bnk_49's event 0, `xclic401`, a click: played as Bnk_20's `rv05`, an evil laugh, because that
  record's first word is 0x310000). The user (2026-11-14): in the original that shot of the popcorn starts the popping.
  All 156 level-bank ids the levels' .snd files name resolve now (137 matched nothing before: those sounds were silent).
  Also fixed on the way: the removal guard's frozen prop stands in for an inactive perso, so its own sounds stop
  (`sound_serial`) and it starts none (tc_cast.c report_sound): the popcorn deactivates itself at the level's start
  and after its 3-second scene (`FRB_PopCinema`), and the prop went on animating.
- **sud0's new noise** (the same recording): the tomato `HEG_TomLut` (75), wandering in its states 5, 6 and 8 (`tolim101`,
  resource volume 0.55), heard from 27-37 units. Its own rolloff is min 20 / max 40, so `_SND_fn_ucDistanceToVolumeEx`
  gives it 108 beyond 40 units, for ever (read again from the assembly, 0x40c2a0; the DirectSound3D driver imports the
  same function, so every player's game computed it). The old 30-unit cut hid it. Whether the original tomato wandered
  and walked as often is not known.
- **Port, not the exe's:** the cast's throttle (TC_CAST_SOUNDS_PER_TICK audible sounds a tick, TC_CAST_SOUND_GAP_MS) stays,
  counting only the sounds heard from the camera; the 30-unit hearing cut (TC_CAST_HEARING) is gone. A loop has one voice
  per (event, emitter); a stop event stops its loop from the same emitter (any emitter when the stop is flat). A recorded
  demo's persos sound from where they were when the sound started.
- **Left and right:** the mix loop (0x1000c9e2..c9f1) multiplies the samples by v (128 - pan) and by v pan and
  interleaves them with `punpcklwd` in that order, so the (128 - pan) product is the first sample of each stereo frame:
  left, as WAV frames go. (The driver's "reverse stereo" option, `_SND_fn_vSetReverseStereoSxd`, would flip it: 127 - pan.)
- **Not heard yet**, never run here: the SDL build was syntax-checked only.

## Launching generated objects (2026-11-14; **read** unless marked)
`Action_ExecuteActionAndGenerateObject` (META 11) makes the instance at the generator's matrix (its feet) and links it
(perso +0x30), but **inactive**: `GAM_Always_004259a0` ends with `GAM_00423d40(.., 0)`, DeactivatePerso's call. The
generator's state animation then carries an event of **type 2** (`GAM_00436910` case 2), value = channel id << 8: at
that frame the linked instance is put on the channel (`FUN_0047c950`: the generator's world matrix times the channel's),
activated (`GAM_Objinit_004199f0`), its mechanics started (`DNM_CardTypeInit`, request 0x15) and the link cleared.
cavedoc's corn: state 2, frame 17, channel id 4, at its mouth (0.65 in front, 2.09 up); Ed: states 126 / 187 / 325 /
326, channel id 88, his blowpipe (0.79 in front, 1.30 up). **Port:** the events ride in the SNDS / CAST sound rows as
`TC_AI_LAUNCH_EVENT` | the channel's index (tools/ttre/ai.py launch_row); the cast holds a spawned instance inactive
and launches it from the channel (tc_cast.c launch); its heading is the channel's front about Z. Since 2026-11-19 the
channel is posed at the tick before the event's (the matrix the exe's hierarchy pass last computed; cavedoc's toaster
parks its launch channel at its origin on the event's frame: "cavedoc's toasts burn Ed"). The corn's kernels
started at its feet before, so on their way back from a target they flew under its ZDE box (0.79-3.01 above its
origin) and never hurt it (BUGS.md (d)); now a returning kernel bursts on it and takes 2 hit points (headless probe).
The launch may come in a later state of the chain (sud0's navets: state 19 -> 20; the magic mushroom: 7 -> 8 -> 9); north's
`SDO_Garde_NoeudPapillon` spawns in state 37, whose chain has none: its instance stays held, as in the exe (the port
launched it at once from the guard's feet before).
**Ed as a generator (2026-11-14):** his bee waits too, and leaves at his animation's launch event (state 126 frame 8,
flight 187 / 325 / 326 frame 2) from his blowpipe channel: his drawn model matrix (tc_ed_ai_model_matrix, tilted in
flight) times the channel's matrix in his state animation at that frame (tc_main.c launch_main ->
tc_cast_launch_main), its META 11 vector in the channel's axes (**inferred**: the type 10 request 0x15 is not read; the
cast's other generators get it in their heading's axes, as before). Read from the animations: standing (s126) the
channel is 0.79 in front, 1.30 up, pointing ahead (1.2 deg down); in flight (s187) it points along the model's +Z, his
head, so his shots follow the flight path (the vector adds his speed: B45's `-dsg32 - GetSpeed`). Before, the bee left
at once, level along his heading, from a guessed mouth (1.7 up, 0.5 in front). **Port:** first person's look pitch
(tc_main_input.aim_pitch) turns the launch about his right axis, at the channel: the original's stick mode B29 pitches
his channel 3 by dsg30 (-70 .. 80 deg, eased) and the blowpipe follows; the port's first person does not run B29.
Probe (sud0, 20 bees): looking 30 deg up the bee leaves at 28.7 deg; diving at -57 deg it leaves at -56.6 deg (level
before both).

## Flight: collision, the tornados, LeCanyon's wings (2026-11-14; **read** unless marked)
- **The flight's body.** `DNM_IntegrateFly_004ac0da` moves Ed with `MEC_CollideMove_004be1bd` (no card, flags 0x10,
  which no response reads): the state's ZDM spheres (Ed's flight set: r 1.2 at his origin, 0.25 at 1.4 along his head,
  a hand point) posed as he is drawn, head first, against the static world **and the persos** (`MEC_SweepZones_0043bff0`,
  as on foot). After a contact `FUN_004c3dc3`: the response's velocity if it still goes his way (before . after >
  DAT_004d3070 = 0), else the one from before; R15 then lands him (B62) or bumps him (state 268). Port (tc_mec_perso.c
  fly_move): the same through tc_mec_collide_move, the spheres posed with this frame's flight axes. Before, tc_player's
  upright capsule against the static world only: he flew through moving platforms (BUGS.md queue 8). Probe (sud0's arena
  block HEG_BlocArene01): before, he glided through it; now he stops at its face and lands.
- **The tornados** (`Tornado`, model FRB_tornadodudes: LeCanyon 15, Transit 5, north, sud0, BigBoss). B1, every frame:
  while Ed's origin is in its ZDD zone (COND 15, `GAM_AnyZoneHolds_004202c0`; a box 15.3 x 16.3 x 42 about its origin),
  dsg5 = his height over its origin (InPersoContext(Ed, DistanceZ(Me))); within +-dsg3 (21) it sets Ed's dsg33 = 1 and
  dsg84 = its push dsg0 ((0, 0, 2) in LeCanyon), scaled by 1 - dsg4 (0.1) x (dsg5 - dsg1) above dsg1 (15), and by 1 +
  dsg4 x (dsg5 + dsg2) below -dsg2. Ed's flight B45 (script 8) goes to B74 (state 346) when dsg113's time + dsg114 has
  passed (else it drops the flag); B74 (script 4) turns dsg33 into ProposalVecA(dsg84) + SetMechMode21: the fly
  request's velocity change, every frame he is inside (capped by the card's top speed, 20); outside, PROC_35 (0, 0, 11)
  in his axes and back to B45. Two port gaps had it dead: COND 15's zones were never exported (only COND 13's numbered
  ones; tools/ttre/cast.py zones now exports all of a perso's zones for COND 15, and for COND 15 naming it), and the
  cast may not write Ed's dsgvars unless allowed (cast.py MAY_FORCE_MAIN: `Tornado` added; it writes only dsg33 / 84).
- **COND 15's other users, woken by the same export (not seen in the app):** marmite's pressure plates (JET_SwSallePoteau:
  a box's origin on the plate) and strobe room (JET_SalleStrobo), pyramide's breaking platforms (MAD_PFTombeCasse: Ed on
  one, its sound, 700 ms, it falls) and the chameleon columns' camera shot (MAD_GenCamelColo). **Held back until 2026-12-16** (the
  SE's works now, docs/SE.md "Story"; retail's sud0 takes it at its next export): sud0's catapult (IVP_la_catapultapette_du_doc): Ed on it 1 s -> it holds him (B15 + R4), sets a fixed
  camera shot, starts Doc's tank and the inventory, then launches him (his B56: a (0, -20, 20) kick, the cover, B59). Its
  forces on Ed are not allowed, so with its zone alone it would do all but the launch: to be looked at as a whole.
- **LeCanyon's wings.** The fall into the canyon: `J2P_CutTrou1` sets the camera's fixed shot on the hole and takes power
  0x80 (flying), so Jump cannot open his wings while he falls. `YAS_RemoveWings` (model YAS_EnleveAilePasSM, 136 below
  the start ledge): once he has been above it, when he drops below it without 0x80: Ed's dsg136 = 265, dsg142 = 1, his
  B67 (-> B63: with dsg142 = 1, state 44, falling, R34, B102), 300 ms, power 0x80, his R15 + B26 (the flight start), and
  the camera's dsg44 = 1, dsg39 = 0. `SDO_ActiveLesAiles` (SDO_AA*, four of them): within dsg2 (30) of it, power 0x80 and
  7, R15 + B26 at once (with dsg1 = 1 first B67 with his heading dsg0; all four have 0). Both were kept off Ed (not on
  the allow list): the power came back, the flight never started, and he fell to the bottom. Now allowed
  (MAY_FORCE_MAIN_MODELS). Probe before the change (Ed dropped in the air beside the start ledge, z 470): the power goes
  at once (0xff7f), comes back below the marker, Jump does nothing, he lands 187 below at 100 u/s.
- **Leaving a tornado, the aim hover (2026-11-14, after the user's first look: "Ed faces upwards after he is lifted";
  sidestepping "makes Ed point downwards and lose some of his altitude").** Two port gaps: PROC 35 (Proc_ResetSpeed, the
  velocity) was ignored in flight, and FUNC 100 / 101 (LocalToGlobalVec / GlobalToLocalVec, `0x49ab10`: the perso's
  matrix) turned by the heading alone. B74's way out sets (0, 0, 11) in its axes; its cards (34, 36) have the roll byte 0,
  the level pose, so that is 11 straight ahead: he left climbing at 40 instead, head up. B45, after the in-flight aim
  hover (Lateral: dsg35, state 268 / 269, card 31: top speed 3, wing area 80, attack 2.94-2.95, his upper body turned
  upright by RotateChannelToward on channel 3), sets 9 level along his path for 500 ms: dropped before. Both now taken
  (tc_mec_perso.c, tc_ai.c axes_to_global). **Port:** the hover floats (tc_mec_fly.hold_height while his dsg35 = 1): by
  the exe's maths its lift at 3 u/s is 92 % of his weight, so he sinks about 1 u/s, drawn 23 deg nose down (the exe draws
  his upper body upright; the port does not run channel module control). The user wants him floating.
- **Checks:** viewcheck's flight scenario: the LeCanyon tornado carries flying Ed 42 above its middle (B74); dropped
  beside the start ledge he loses the power and flies below the marker; at sud0's arena block he stops (y 46, its middle
  29.6; the old core: through to 3.1); the bee leaves at 28.7 deg looking 30 up and at his dive's own angle in flight (the
  old core: 0 both). castcheck's lever scenario visits only allowed persos whose scripts force Ed (PROC 237 / 238).

## Game progress (2026-11-11; **read** unless marked)
What the scripts read and write as progress, surveyed over every AI model of the 21 retail levels (a scratch survey of
the primitives below; 525 distinct uses). The state is small:
- **Powers:** the u16 at `*DAT_004ec6d4`. `Cond_TestPower(m)` (COND 90, `0x419680`) = (powers & m) == m;
  `Proc_AddPower` (PROC 202, `GAM_00419650`) |= m; `Proc_SubPower` (PROC 201, `0x419660`) &= ~m; PROC 200
  (`GAM_00419670`) := m. `GAM_004196a0`(0..3) adds 0x7F / 0x80 / 0x100 / 0x200. The scripts use the masks 7, 8, 0x70,
  0x80, 0x100, 0x200. **0x80 is flying** (cavedoc's J2P_GelePouvoirVoler takes it inside a zone and gives it back;
  LeCanyon's gencanyon gives and takes the wings). What 7, 8, 0x70, 0x100 and 0x200 are: **open** (Ed's scripts test
  each).
- **Who gives them:** cavedoc's robot (rob-val FRB_RoboBne B11) gives **7**; sud0's Doc (docfou) gives 8, 0x70, 0x80,
  0x100 and 0x200; the cheat-code reader gives any.
- **Save values:** 31 i16 (FUNC 93 / PROC 143 / 144). Slot 0: the bees (docfou, gen_IncreaseBees). Slots 1-6: read by
  sud0's Doc and by Suzy, written by no script with a constant slot (the inventory writes save values by the object's
  slot, perso +0x34: Doc's six things, **inferred**). Odd slots 7-23: read by sud0's gen_arche (HEG_ArcheMagicMush adds
  them up), written only by the cheat codes in script. Even slots 8-28: read by genplainesud. Who writes those two
  rows in normal play is **open** (not a script with a constant slot).
- **sud0's gates** (the sectors `GATES_OPEN` removes at export): `sctporte`, the wall across the river, drops 50 by
  `Proc_TranslateLocalSector` (PROC 117) in Suzy's (HEG_LaBelleSuzy) first schedule **when Ed has power 7**; without
  it she moves `sctfeuillage3` instead and stays. `sctporte1` / `sctporte2`: the tomato cannon (HEG_TomateCanon), PROC
  117 over 1000 ms. `sctportedroite` / `sctportegauche`: the mummies and ZOR_GenDemoPyramide, `Proc_RotateSector`
  (PROC 109) by 80 degrees.
- Uses, all levels: TestPower 607 rows (before merging the same model across levels), LevelIs 393, SaveValue 348,
  AddPower 264, SetSaveValue 197, GameAction2 156, SubPower 135, ChangeLevel 112, RotateSector 98, TranslateLocalSector
  79, IncSaveValue 74, AddObjectInInventory 40, SaveGame 24, TranslateSector 24.

**Port today.** Three stand-ins fake progress, and they depend on each other: the powers start all on
(TC_AI_POWERS_ALL; tc_ai.h), cast.py `freeze_story_removals` turns the removals under a power or save-value test into
freezes, and level.py `GATES_OPEN` leaves the gate sectors out (all but the river wall, below). Since 2026-11-11 the powers are real state in
tc_ai_globals (the exe's test, PROC 200-202), and the powers, the lives and the save values go through a level change
(tc_viewer_carry.has_progress; from a menu a level starts afresh; replaycheck's portal run checks it). The powers are
not in the recordings' hash. The inventory is a stub. Since 2026-11-15 (the user) a level opened from the levels grid
starts with every power, Totalski too (until then a run starting at retail Totalski was a new game whatever opened it);
the main menu's NEW GAME brings a new game's progress as its own carry (`tc_save_start_new_game`, recorded with the
run), so the game's flow and Tonic Viewer's are apart.
**The game's own story (2026-11-21, the user: "can we get rid of the show persos in their final animation rule?";
asked which start the level select should have, they chose to keep its stand-ins).** A new game sets
`tc_ai_globals.real_story`, and the carry takes it through portals, reloads and saved games (`tc_game_carry.real_story`,
the last byte of a save's CARY; older saves end before it and play as before). With it the removal guard is off
(DeactivatePerso and RemovePerso take a perso out as in the exe, wherever Ed is) and the export's PORT_FREEZE is the
RemovePerso it replaced (tc_ai.c `remove_perso`). Without it (the level select, every power on) nothing changes. Seen
headless (`probe -n sud0`): sud0's thermometer HEG_PiqueArgentTomate is inactive, hidden until the tomato drops it, where
the level select draws it frozen; HEG_SuzieTotalski thinks instead of standing as a prop. Not done: the gate sectors
(level.py `GATES_OPEN`) are still left out of the export for both, as their opening scripts are not seen working.

**Odd in the data (2026-11-11, from the survey below):** LeCanyon's YAS_GestionDuChrono and NBD_TransRetry call
IncSaveValue(33), past the 31 values the port keeps (it ignores the call; FUNC 93 gives -1 out of range, as read). What the
exe's `GAM_00419620` does with 33 is **open**. LeCanyon's SDO_ActiveLesAiles gives 7 as well as 0x80, and FRB_Gen_ArcheCanyon
(BigBoss, cock01, LeCanyon) takes both.

**Moving sectors (2026-11-11; read unless marked).** The exe keeps a table of the sectors its scripts move (`DAT_005212f4`,
0x48 a record, made on a sector's first order: `GAM_0042a000`). `Proc_TranslateSector`(sector, to, ms) (PROC 116,
`GAM_0042a350`) and `Proc_TranslateLocalSector`(sector, by, ms) (117, `GAM_0042a270`) set a target and a velocity
(`GAM_0042a1c0`: the way / ms, per ms; no time: the whole way as the velocity). Each frame after the persos
(`GAM_00429d00`): while the target is ahead along the velocity the sector moves ms x velocity, then it is put on the target
(so with no time it is far past for one frame, then there). `Proc_RotateSector`(sector, axis, pivot, degrees, ms) (109,
`GAM_0042a100`, `GAM_00429e80`): the angle / ms a frame until the angle is reached, x -> R (x - pivot) + pivot
(`GAM_00429b40`, `GAM_004298d0`). Both move the sector's SuperObject and its children, and the persos of its character
list that are flagged or stand on it (`GAM_004299e0`, `GAM_004297a0`).
**Port:** script nodes of type 27 are the sector's index in the .ttlv SECT (ai.py `resolve`); the orders go through
tc_ai_globals.sector_orders to tc_cast's moving sectors (tc_cast.c `move_sectors`, 16 at most), stepped each tick as the
exe's frame; the sector's collision triangles leave the static grid and follow its matrix (`tc_collision_move_sector`); the
viewer draws its ranges at that matrix (tc_viewer.c `add_mesh`). **Not done / not verified:** the persos in a moved sector
do not move with it; the turn's sense (`FUN_004a9588`'s axis-angle is not read: taken as right-handed); nothing is drawn
between ticks (30 steps a second); the sector's own floors and portals (tc_sector) stay where they were; the camera's and
the other raycasts see the moved triangles (they are the static world's).
**sud0's river wall** is exported again (level.py STORY_GATES keeps the other four out): castcheck `river_wall`: without
power 7 it stands, with it Suzy drops it 50 at the level's start and the way is open. Headless, on a scratch export; an
export from before prints an info line instead.

## The debug menu (2026-11-11; **port**)
F4 (keyboard only; Triangle on a pad is the close-up camera since 2026-11-11): the game's progress at a glance, and switches for it (tc_debug.h; the user's wish: "see flags at a
glance, what they affect, being able to trigger them on/off"). The game holds while it is open, as under a scripted picture.
- **Two pages.** Powers: a row per mask the scripts use (7, 8, 0x70, 0x80, 0x100, 0x200), ON / off / part, then "all on",
  "story start" (no powers, every save value 0), whose uses to show, and "reload the level". Save values: the 31 slots.
- **Moves.** Forward / back, the look keys or the left stick choose; left / right change (a power off / on, a value - / +,
  by 10 with Fast); Jump or Action switch (a value: 0 <-> 1). A held direction repeats.
- **A switch is live:** it writes tc_ai_globals at once (flying goes the moment 0x80 is off). Most scripts test once, at
  the level's start, so "reload the level" starts this level again at Ed's start with the progress as set: a level change
  into the same level (tc_viewer_pending_level), the portals' path, so the frontends and the recordings need nothing new.
- **What uses a flag:** the pane beside the rows lists the characters whose scripts hold a call with that mask or slot, in
  this level (with the fix's persos: Ed, the cheat-code reader) or in every level. It is the progress survey as data:
  `python3 -m tools.ttre.progress files/out` (a step of tools/convert_files.sh) reads every perso's scripts in the 21
  retail levels and writes files/out/ttlv/progress.ttpg (337 rows) and progress.tsv, the same as text. A row says a script
  holds the call, not that it runs. Calls with a computed slot are listed under every save value ("any slot").
- **All in the core:** the state, the moves and the picture (800 x 480, an 8x8 public-domain font: font8x8). A frontend
  loads progress.ttpg from the levels' folder (tc_viewer_set_survey), toggles (tc_viewer_toggle_debug), and draws
  tc_viewer_debug_panel as it draws the speech panel. While open, only the held actions and F4 reach the viewer.
- **Recordings:** opening and closing is a door (TC_RD_DEBUG); the moves are the frames' held actions. The rows do not
  depend on the survey, so a replay is the same without it. The powers are still not in the recordings' hash.
- **Checked** by `make debugcheck` (in the gate): the moves, power 7 off, the reload with the river wall standing, a recorded
  session replayed exact. **Not seen in the app.** The SDL build's part type-checks against SDL3 here, no more (its shaders
  do not compile on this machine).
- **2026-12-11:** every save value named (`tc_debug_value_name`: the bees, Doc's six things, each level's tings and
  spades by the World slots in "The inventory"); two actions on the values' page: Doc's six things all complete (6
  each) and every inventory level's tings and spades full (20 / 10), to check the inventory and what tests them. The
  actions are one table (`action_of`) instead of number remaps.
- **Not done:** what 7, 0x70, 0x100, 0x200 are (8 is likely the blowpipe: Ed's B86 / B87 test it before Action takes it
  out); the lives; the camera-key settings and the close-up key's remap (the user's step 2).

## The HUD (2026-11-12; **read** unless marked)
Everything the exe shows over the picture is a "text": a string of game.dsb in one of the fonts of fix.sna, drawn by
`FON_004cdd10` through a camera. A font's glyph is a small object: a textured quad (FixFont, FixHitPoints, FontLips), a
sprite, or a 3D model (FontPC, the counters' extruded digits; FontFix3D, the spade, the bee and Doc's six objects).
**Texts.** game.dsb's records in file order, all three kinds: "NewString", "NewUpperString", and "NewStringLenght" (an
empty buffer the game prints numbers into). A script's text node (type 30) is that index (0x250 = TXTTOTALSKI; 5 / 6 =
IA_CHRONOVALUE / 2); a font node (type 31) points at a font of the list `FON_fonfont_004cd410` walks.
**The slots.** Twenty records at `DAT_008a36c0` (0x24 each: kind, shown, where, frames left, text, perso, box), drawn
each frame by `GAM_00418d70`. PROC 153 Proc_DisplayString(slot, where, text, font) (with the text window's box, 5-95 %
by 75-95 % of the screen, until PROC 149 takes it off), 151 a number, 152 Proc_DisplayChrono (milliseconds as
mm:ss:hh), 150 a boss's life bar (a head's letter, then 'P' per point left and 'V' per point lost, font FixHitPoints),
154 shows a slot again, 155 clears it. A line wider than 8.2 breaks at its last space that fits. Texts are centred on
their place.
**The standard HUD** is engine code, not scripts: `GAM_0041a720`, its texts named in fix.gpt's block (+0x5E0, the
exe's `DAT_008bc820`). Life: the thermometer, a drop of mercury every 0.04 up to the step of each life point
(0x4da350), a graduation per point of the maximum; Ed's head (the HUD perso's channel 0x38 object, else channel 3,
turned 35 degrees and scaled 0.73) and "x" lives; the level's two counters (the World perso's save value and the one
after it: `FUN_0043bc00`, `GAM_00419490`); the bees (save value 0); and the latest of Doc's six objects with its
count, when one changes (`0x41c010`: slots 1-6). Each element slides in (x 0.5 a frame) and out (x 2; 2 out: gone)
and, in the hiding mode, is asked for five seconds after its value changes.
**The inventory.** A perso's object (perso +0x34 -> { u16 amount, i16 slot }) names a save value. PROC 142
Proc_AddObjectInInventory(perso) (`0x419310`) adds the amount, 255 at most; FUNC 95 reads the value, 96 / 97 take
one / n. A level's bonuses share the slot of its World perso; the bee Ed shoots is slot 0, and each shot takes one.
A new game (`GAM_00419290`): no powers, slot 0 = 0, slots 1-6 = -1, the rest 0.
**Port** (tools/ttre/hud.py -> hud.tthd; .ttlv INVT; core tc_hud.c; `make hudcheck`):
- The converter renders every glyph once, front-on, into one atlas (the 3D ones lit from the upper left: the exe's
  own light for texts is not read), and Ed's head from his first state's first frame. The core lays the texts out in
  the exe's units and gives the frontends flat quads (tc_viewer_hud).
- **Any screen shape.** The layout stays 7 units high. An element by the left or right edge of the 4:3 frame keeps its
  distance to that edge of the real screen; the standard HUD's by which side they are on, a slot's text when it is
  more than 1.5 from the middle.
- **Inferred, not read:** the texts' camera. It stands 5 away with half the screen 3.5 high: three icon and number
  pairs (depths 12, 5 and 6 against 0) then line up at x = 4.0, and a string at y = -2.5 sits in the middle of its box.
- **The HUD stays on screen** (the user: the game's default; hiding was on one of its F keys). tc_hud.auto_hide is
  the other mode, with nothing setting it yet. Which key, and where the exe keeps the choice (`DAT_008bd07a`), is open.
- **Three lives** at a fresh start (the user); the exe's start value is not read.
- **The sliding stages' start.** With the HUD, Totalski and skymap wait behind "Press 'Jump' to start"
  (tc_viewer_hud_waits; a recording keeps it as door TC_RD_HUD); without it, and where the level asks (.ttai AUTO: the
  Special Edition's Totalski, imported courses), the driver still presses Jump itself. **Stand-in:** waiting, the
  skier is held where he stands. His waiting state is a walker's (card type 0) on snow of grip 0, which
  `DNM_WalkForces_004c41c5` as read makes frictionless, so he crept downhill; he also drops 0.78 onto the snow at the
  start. Why the exe's stands still is **open** (a start platform the port lacks would explain both).
- **The race clock** never ran: Totalski's start gate (PAT_DEPARTESSAI) tests its own zone by naming itself, not Me,
  and only Me's zones were exported (cast.py named_zones). The finish's bonus compared against a time of 0.
- **Not done:** the head as his animation has it each frame; the letters' effects (`FUN_004cbf50`: the counters
  bounce and are lit when they change); the mercury's rise and fall over time (`GAM_0041a360`); slot kind 3
  (`GAM_004189e0`, drawn by `GAM_00419070`); saving; what gives the first life count. Seen in sud0: a scarab hive
  (HEG_RucheScarab01) starts by itself a few seconds in and gives a bee; its ZDE test against Ed is the suspect.

## The menus (2026-11-15; **read** where marked, the rest **port**)
**Read** (fix.sna / fix.gpt, game.dsb, the exe's MNU module): the menus are binary records in fix.sna. fix.gpt +0x0C holds
100 menu pointers (`GAM_Initeng_0040d700` reads them into `DAT_0093e460`; 53 set, found by name with
`MNU_mnubase_0044ea50`). A menu: +0 its name, +0x34 u8 item count, +0x35 the selection, +0x38 the items, +0x100 / +0x104
its backgrounds. An item: +0 a text (or a record of texts), +4 type (0 label, 1 choice, 0x201 / 0x202 a name field,
0x204 / 0x208 a choice with a value or arrows, 0x402 an animated perso), +9 selected, +0xA enabled, +0xB shown, +0xC x,
y, z in the HUD's units. Actions are bound by name (`GAM_00412a40`: LaunchIntro, QuitGame, ReturnMainMenu ...;
`GAM_004334d0`: MenuForLoadGame ...). The main menu, "StartUp": the title MNU_TITLEMAINMENU in TitleEd at y 3; START GAME,
OPTIONS, TONIC ON-LINE, SHOW CREDITS, QUIT in FontPC at y 1.0, 0.2, -0.6, -1.4, -2.2; two EdMenu persos (EdMenu1 / 2,
played with PlayAnim) at (+-8, -6.5, depth 5). "StartGame": NEW GAME at 0.5, LOAD GAME at -0.5. "NewGame": ENTER THE GAME
NAME at 0.5, the name field at -1.0 with MNU_CURSOR ('§': FontPC's 3D Ed head) after it. "NewGameDeleteSavedGame": the
name as title at 2.8, the erase question at 0.5, YES / NO at (-1, -1) / (1, -1). "LoadGame": CHOOSE YOUR GAME, one game
at a time between arrows (type 0x204). Backgrounds (`MNU_0044df60`): MENU\TTSPACE_BKGRND.TGA then MENU\TTSPACE_STARS.TGA
over the whole screen; with flag 1 the four corners' uv circle a drifting centre at 135, 45, 225, 315 degrees, the
half size breathing and the whole turning, stepped once a frame (the float constants at 0x4d2718 ... 0x4d2734). The
picture shown while the game loads, before the menu: game.bpg (decrypted) names TT_Pak.bmp, loaded by `SNA_0045bd30`
as the vignette (UbiSoft.bmp, game.dsb's, comes earlier).
**Partly read:** the texts' effects (fix.gpt +0x220, `DAT_0051b8c0`: four 0x24 records for an item's states, applied per
letter by `FUN_004cc100`): bytes x 0.02 give ranges (0.7 - 1.3 in both states; the selected state's other range is 1.2x
the unselected one's); which property each drives is not read. **Not done:** the EdMenu persos, the credits, the sound
and video menus, the in-game menu ("InGame": RESUME GAME, OPTIONS, MAIN MENU).
**Port** (tools/ttre/menu.py -> files/out/ttlv/menu.ttmn; core tc_menu.c; Swift MenuScreen.swift; SDL menu.c; `make
menucheck`): the core keeps the screens and lays them out; the frontends draw two layers and tinted quads.
- Our organisation (the user): START GAME (NEW GAME, LOAD GAME, DELETE GAME), EXTRAS (2026-11-16, the user:
  CUSTOMIZATION, TONIC VIEWER the levels grid, REPLAYS; laid out as START GAME; above OPTIONS since 11-17), OPTIONS, EXIT GAME; the title "Open Tonic" in TitleEd, a size up.
  LOAD and DELETE GAME are lists (the user), with each game's
  level by the inventory's names (MNU_INV_*NAME). Ed's head turns beside the selected choice (ours: the exe has no
  selection marker) and at the end of the name (the exe's, a 3D model there: here the atlas picture narrowed to fake
  the turn). A selected choice is 1.12x larger, its letters bob; the others are dimmed (not the exe's effects).
- FontPC's '<' and '/' come out mirrored from their models: the left arrow is a flipped '>', no slashes are printed.
  Its line step (the space's) is shorter than its capitals: lines are at least a capital apart.
- A wider screen sees more of the backgrounds across (the uv spread x aspect / (4/3)) instead of a stretched picture.
- OPTIONS (the list reordered and grown 2026-11-15, the user): music volume, sound volume, Dolby Surround, field of
  view, gamma, lighting (original / port), fog, HUD auto-hide, look speed, invert look, animation speed; 8 in view,
  the list scrolling under the selection (the wheel, a scroll bar), BACK below it. The volumes, the field of view,
  gamma and the look speed are sliders (a click on the bar or a drag puts the value there, `tc_menu_drag`; left /
  right step it); the bars are the gold of FontPC's 'I' stretched, the atlas having no plain texel. The field of view
  is the , . keys' own (`tc_viewer_set_fov`, door TC_RD_SET_FOV; the keys write it back to the options); the sound
  volume is the mixer's gain (`tc_mixer.gain`), the music volume its player's, the intro movie's too. All in
  `tc_options`, given to every level's viewer (`tc_viewer_set_view`, recorded as door TC_RD_SET_VIEW) and kept
  across launches (Swift: UserDefaults; SDL: options.cfg in its pref path); the keys that change them in a level keep
  them too.
- At launch: TT_pak.png three seconds (a key, a click or the pad skips), then the menu. Esc / Circle on the grid, or its
  "‹ Main Menu" button (top left, opposite Controls): the menu.
- **The game menu** (the user, 2026-11-15; the exe's "InGame" has RESUME GAME, OPTIONS, MAIN MENU): Esc or Start in a
  level. GAME MENU: RESUME GAME, OPTIONS, PHOTO MODE (the old P: paused, the camera free round Ed; Esc back to the game),
  MAIN MENU (saved); quitting is the main menu's EXIT GAME alone (the user). Esc there resumes. Port: drawn over the game, dimmed (black at 0.55) under two
  translucent swirls of sud0's rainbow pool (Sud0/o_zarbi_auntxy) turning apart; the game holds and the camera drifts
  round Ed through the play camera, so against the level's surfaces (`tc_viewer_set_game_menu`, door TC_RD_GAME_MENU:
  0.11 rad/s one way or the other, rising and falling, a zoom of 3-9 picked from a hash of the clock, not the viewer's
  rng), everything back as it was on closing. The SDL build bakes the swirls' translucency into the picture (its overlay
  pipeline has no blend factor; no shader change).
  The HUD shows under the dim and the swirls, as the original's pause shows it (the user, 2026-11-19): behind the game
  menu its standard elements slide in at the game's tick even when auto-hide has them out (`tc_hud_slide`, tc_viewer.c
  `game_menu_hud`), and back in the game auto-hide slides them out again. Both frontends draw the menu over the HUD, so
  the dim dims it. Photo mode (P) still has none. Checked in hudcheck.
- **Photos** (the user, 2026-11-20): in photo mode Space or the pad's Cross / A (the jump button, idle while the game
  holds; it does not reach the game there) takes the next frame as shown, at the window's pixels (the screen's native
  resolution: the drawable on macOS, the swapchain on Linux), to the Pictures folder as
  `OpenTonicScreenshot<yyyy-MM-dd_HH-mm-ss>.jpeg` (quality 92; `_2`, `_3` ... within one second), then flashes white
  over 0.3 s (not in the photo). macOS: Renderer.swift `requestPhoto` / `takePhoto` (ImageIO, ~/Pictures). SDL:
  `gpu_frame_capture` draws that frame into a texture of its own (the swapchain can't be read) and shows it from there,
  reading it back after a fence wait (one frame's hitch); `sdl/src/photo.c` writes it on a thread with stb_image_write
  (sdl/third_party, public domain / MIT) into SDL_GetUserFolder(SDL_FOLDER_PICTURES) (XDG on Linux), else ~/Pictures.
- REPLAYS (the recordings, the original demos) is in EXTRAS, below TONIC VIEWER (the user; the levels grid's button
  is gone); its Back is the main menu (the frontends open the menu afresh). Cmd-L / Ctrl+L are Tonic Viewer's alone: a level of the grid back to the grid,
  the grid to the main menu; nothing in a game, on the menus or in a playback.
- **The pointer** (the user: clickable everywhere): each screen's choices, list rows and option rows are hit-tested from
  the last layout (`tc_menu_pointer` / `tc_menu_click`): over one selects it, a click takes it, an option's value steps
  back left of its middle and on right of it (its name: on); a right click is Back.
- **CUSTOMIZATION** (the user, 2026-11-16; the first of EXTRAS, its Back returns there): Ed's skin. Its screen shows Ed turning
  in the skin chosen (eight pictures, each fading into the next), its name between arrows (left / right, a click on
  an arrow or on Ed steps it; "N OF 7" under it), BACK. Six skins besides his own (VISOR, DAPPER, FENCER, MECHANIC,
  AVIATOR, NINJA), after a small picture of six Ed looks the user gave, made by `tools/ttre/skins.py` from Ed's own
  textures by code (nothing of the picture is read: the install needs only the game): each texel recoloured by its kind
  (his lilac, his cyan and blue clothes, white, the bow tie's warm colours), keeping its shading, and visors, masks,
  goggles, a leather cap, a necktie, a zip painted in the textures' uv (where those fall on Ed: the module's notes).
  The bow tie has no alpha to hide it, so the looks without one wear a collar or a scarf of their colours (port).
  Files: `Skins/<skin>/<path under Textures>` beside Textures (step 5f of tools/convert_files.sh; the install scripts
  bundle Skins); the previews are drawn by the same module from bar's Ed (software, 2x supersampled) and packed into
  menu.ttmn's atlas with an optional SKIN chunk (a menu.ttmn without it offers Ed's own only). The skin is an option
  (`tc_options.skin`, "skin=" in the options file, Swift's UserDefaults "skin"); a frontend loading a level asks
  `tc_skin_texture_path` (".../Textures/x" -> ".../Skins/<skin>/x") and takes that file when there is one, so a skin
  changes only the textures it has, in every level and edition, cutscene Eds included. Taken by the next level loaded
  (it is on the main menu only). Recordings and replays are unaffected (the draw list keeps its texture indices).
- **The keys the menus took over are gone** (the user): - = gamma, [ ] speed, G fog, J Dolby, ; ' Y look, the pad's
  D-pad right (the HUD); L (lighting), H (the HUD's auto-hide) and P (photo mode) stay as well, kept in the options
  (the user, the same day). Esc no longer just frees the mouse (the game menu does). docs/controls.png re-rendered
  (tools/render_controls.sh).

## The inventory (2026-12-11; **read** where marked, the rest **port**)
**Read** (the retail exe and fix.sna; scratch Ghidra decompiles of the callbacks): `GAM_00410e40` opens the menu
"Inventor" and selects the level's own of Doc's things (carota +0x38, north +0x40, LeCanyon +0x48, cock01 +0x50,
pyramide +0x58, marmite +0x60), `DAT_004ec670` = 1. The same action again (`GAM_00412e60`) turns the page: Inventor ->
Inventor2 -> Inventor, then in sud0 alone Inventor_MapSud0. The callbacks are bound by name (`GAM_004334d0`):
- `InitTingsAndSpades` (0x432d80, its argument the slot as a string): slot <= 6 "%d /6" (negative: 0); slot 25 (Land) tings
  "-"; else tings "%d/20" from the slot and spades "%d /10" from the next. `InitTotal` (0x432e70): slots 7 - 25 step 2,
  tings "%d/180" and spades "%d".
- `InitPosEdOnSud0Map` (0x432f00): Ed's sector's name as "-%s-" looked for (strstr) in 22 groups of sud0's sectors, each
  with a place x, y in the HUD's units written into the item; none: (-4, 3). sctsolmush's place is off the picture.
- The pages (fix.sna; tools/ttre/menu.py `_inventory`): **Inventor**: MENU\INVENTORY.TGA (moving, flag 1) and
  MENU\GREENCIRCLE.TGA, six 0x402 items (a turning 3D perso, Doc's thing) each with a 0x201 text record (MNU_INV_SPRINGVALUE
  ... PIGVALUE, FontLips); **Inventor2**: INVENTORY.TGA, the ting and spade icons (FontFix3D 'S', 'C' at depth 5 and 6),
  the ten levels' names (MNU_INV_SKINAME ... LANDNAME, x -3, y 2 to -2.5), their records (VALUE1 / VALUE2) at x 2.5 and the
  total's at y -3; **Inventor_MapSud0**: the vignette Sud0Inv (a kind 1 background: +4 points at its file name) and Ed's
  head (MNU_INV_EDONSUD0MAP, FontEd's '§'). game.dsb also has MNU_INV_<thing>ICON texts: the HUD's letters (domino I,
  helicon K, stone G, pig H, feather N, spring O), the bee FIX_BEE 'E'.
- **Keys** (the input table in bar's level sna): F1's entry sits where TestInventoryMode comes in the order, so F1 is
  the inventory's key (**inferred**, not traced); InventorySelect is Enter (Left Alt released) or a pad button, Exit Esc.
  The Special Edition's (OPTIONS/INVENTOR.IPT, plain text, **read**): Tab (Left Alt released), Enter / PadButton0, Esc /
  PadButton1, the arrows.
- The slots (the exports' World persos and Doc's things, **read**): each level's World slot k holds its tings, k + 1 its
  spades: Totalski 7, sud0 9, cavedoc 11, carota 13, north 15, LeCanyon 17, cock01 19, pyramide 21, marmite 23, Land 25
  (skymap 27, BigBoss 29). Doc's things: carota's spring 6, north's helicon 2, LeCanyon's stone 3, cock01's feather 5,
  pyramide's domino 1, marmite's pig 4.
- **The Special Edition's** is its own 3D system (the INV_ module, GAMEDATA/INVENTOR: a cabinet of 24 items with
  descriptions and a globe of 11 worlds, scene graphs and ASCII geometry, TEXT.INV's strings). **Not ported.**
**Port** (menu.ttmn INVP / INVS; core `tc_menu` TC_MS_INVENTORY, `tc_viewer_inventory`; both frontends; `make menucheck`):
- F1 in a level, in both editions (the SE's Tab stays the port's free-fly), or the pad's Select: the inventory over the
  held game (as the game menu: `tc_viewer_set_game_menu`). F1 again, Left / Right or Select turn the page, Esc (Circle,
  Enter) goes back. The controls moved to F12 (Cmd-/ as before).
- **Retail:** the exe's three pages as laid out in fix.sna, one after the other (the exe's Inventor, Inventor2, Inventor,
  map in sud0 is simplified), the map on every level, Ed's head on it in sud0 only, placed by the exe's table. Doc's things
  are their FontFix3D icons (the exe turns 3D persos) where the persos' middles fall (x, y at 5 / (5 + z)); the level's
  own one turns, ones not found are dimmed. The tally's two numbers stand in columns under the icons (the exe's depths
  put the icons off this camera), the level being played brighter. Text items are placed at their x, y as they are (their
  depth ignored: the map's sector places only fit the picture that way).
- **The Special Edition** (port, from its texts; INVS carries TEXT.INV and Inventor/inventaire_fond): its items as a list
  with the selected one's description and turning icon, then its 11 worlds with Ed's head at his, the selected world's
  spades (TEXT.INV 52 / 53, 10 of 10 as retail's) and tings (54). Items shown: the stick for power 7, the blowpipe for 8
  (**guesses**: what 7 is has not been read; 8 is Ed's blowpipe test), the glider for 0x80 (**read**), the bees (save
  value 0, with power 8) and Doc's things by their slots; the others' powers are open, so they are left out. The worlds'
  levels are inferred from the globe's objects (Moats taken as sud0, Crazy Town as the port's CrazyTown).
- Layers can lie over the middle 4:3 of the screen (`tc_menu_layer.rect`): the circle and the map don't stretch.
- **Checked:** menucheck (the pages' data, the keys, the head in sud0 alone, the SE pages); the pages drawn headless from
  the core's quads (a scratch rasterizer). **Not seen in the app.** The SDL build type-checks only (its shaders don't
  compile here).

## Saved games (2026-11-15; **port**, its triggers **read**)
**Read:** the original saves per game in GameData/SaveGame/<game>/ (encrypted): General.sav (the list), General%03d.sav,
Level%03d.sav (the player's state, where he is) and <Level>.sav per level visited (its actors' level-saved dsgvars, flag
0x800; "Saved variables" below). It saves when the scripts call PROC 118 SaveGame and at the save points, and on a
level change. The player's save holds Ed's dsgvars with flag 0x200 only.
**Port** (core tc_save.c; `make menucheck` saves on sud0 and loads into a new viewer):
- One file per game, <NAME>.ttsv (Swift: ~/Library/Application Support/OpenTonic/Saves; SDL: its pref path's Saves;
  TONIC_SAVES elsewhere), the chunk container (tc_reader.h) with magic TTSV: INFO (name, level, edition, time, lives,
  powers), CARY (the arrival place and camera place, Ed's dsgvars, the progress: lives, powers, the 31 save values; the
  checkpoint; Ed's hit points and their maximum; the camera's field of view, zoom and close-up), LSAV (the whole table
  of level-saved values: level hash, perso id, dsgvar index, bytes), STRY (since 2026-12-16: whose story the progress is,
  and the other game's; docs/SE.md "Two stories").
- A save is a `tc_viewer_carry`: loading opens the level as a portal's arrival does, then puts Ed at the checkpoint
  (the carry's new tail: has_checkpoint, checkpoint, hit points; `tc_game_arrive`). A recording keeps the carry but not
  the LSAV table loading installs, so a recording of a loaded game does not replay exact yet (docs/BUGS.md "Flaky
  Replays"). Ed's dsgvars: the player-saved ones (0x200) as they are, the rest the model's initial values (a portal carries
  them all, mid-behaviour state included). While a level change is under way, the save is the next level's arrival.
- When: a game's arrival in a level (its start after the intro, each portal, a load), PROC 118 SaveGame and the save
  points (`tc_ai_globals.save_serial`, `tc_viewer_save_serial`; 118 was skipped before), the way back to the menu, and
  quitting. A new game of an existing name erases it (the exe's question).
- **Open:** the level-saved table is keyed by the cast's perso ids and dsgvar indices: a re-export that renumbers a
  level's persos (an edited level, Tonic Tooling's cook) would mismatch old saves; keying by instance name would not.
  Hit points still don't go through a portal (as before); a load restores them.

## Saved variables, the skier's start, restarts (2026-11-13; **read** unless marked)
- **A dsgvar's info says how it is saved** (third word: the save module's flags; `SAI_SAI_Save_00481b90` tests 0xA00 =
  "the current value"): 0x200 with the player's save (the fix Ed's dsg133, 135-151), 0x800 with the level's own file,
  written on the way out of a level (`GAM_00421500`, "<level>.sav") and read on the way in (`GAM_004219e0`). Fourth word:
  when it is initialised again (4 nearly all; 1 the level-saved ones). A bonus's dsg0 is level-saved: 0 once taken, and
  its first rule takes it out when it starts at 0. PROC 281 is an empty stub. sud0's story characters (Suzy, Doc, the
  bridges, doors) have such flags too.
  **Port:** .ttai / CAST dsgvar blocks carry the flags (ai.py `dsg_save_flags`); tc_cast.c keeps the level-saved values
  of the actors in memory for the run (`tc_cast_level_save` on a level change and the debug reload; an actor's start
  takes them back; a viewer without a carry clears them). An actor whose saved value came back changed may take itself
  out past the removal guard. Not kept: the ghosts' values; nothing is written to disk. castcheck `taken_stays_taken`.
- **The skier's start.** The start trigger runs ForceBehaviour(skier, B4), Proc9(1), ForceReflex, ForceBehaviour(skier,
  B2): Proc9 ends its frame, so the skier thinks once in B4 (state 119, sitting on the board) before B2 waits for Jump.
  States 118 / 119 have a card of type 6, whose integrator does nothing: he does not move. **Port:** .ttai STRT
  (`start_chain`), tc_ed_ai `start_step`, card type 6 holds still (also Ed's states 142 / 143); the viewer's hold of
  2026-11-12 is gone, and with it the open question of why he crept and dropped.
- **Retry.** The scripts' own (B18 walks to the arch, B7 steps in and covers, B22 calls GameAction0). The stand-in
  portal on the Retry arch (ai.py `ski_portals`) cut into it and is gone. **Since 2026-11-18 Totalski's arch to sud0
  too** (the user: at the finish he went through the stand-in, not his script): the main actor's own PROC 29 now goes to
  the host (tc_ed_ai.c), so B22 picks the arrival itself (dsg40 2 with SaveValue(4) < 6: heg_positionedskymap, else
  heg_positionedtotalski; the stand-in always took the latter). Checked headless by forcing B22 (both places), not by a
  whole run. skymap's arch keeps its stand-in (not checked); his plain ChangeLevel calls other than 'death' stay unhandled.
- **A restart (GameAction0):** read in full on 2026-12-10, "Restarts" below. **Port, on the ski levels only:** the fix
  Ed's player-saved dsgvars go back to the level's start (the exe keeps them: init word 0; so the original keeps the best
  time, dsg149, across a retry, and what puts the stage, dsg148, back there is **open**).
- **HUD.** Nothing is drawn behind a covered screen or the loading screen; the elements slide in with the reveal. The
  bee counter shows with power 8 (**port rule**; power 8 is what Ed's B86 / B87 test before Action takes the blowgun
  out). The exe's `GAM_0041a720` has no power test: it leaves the counter out at -1, shows it for 5 s when the count
  changes, or always under display options 2 / 3 (`GAM_00411c50`: masks 0x42, 0x43, 0x5b, 0xdf; fix default 0x1b).
  **Open (the user: the original hides it until Doc gives the peashooter; Transit has the tutorial):** the real gate.
  Seen so far: sud0's Doc sets save value 0 to 255 and back to his dsg4 around the training.

## Restarts (2026-12-10; **read** unless marked)
What puts a level back after a death, and on a change of sub-map. Until 2026-12-10 the port left the level as the death
found it, with a few persos started again: north's platform, gone for good once it had faded, and cock01's puzzles.
- **Two engine states.** GameAction0 (PROC 0, `0x419e50`) sets state 9; PROC 11 (`0x419e80`) and 30 (`0x419ec0`) do too,
  no retail level uses them. PROC 8, the change of sub-map (`AI_00488010`'s caller, `0x410630`), sets 0x1B. Both run
  `GAM_Initeng_0040ec50` (the always-objects back to their pool, every perso to the inactive world), then
  `GAM_Initeng_0040ea30`: every registered value with flag 0x20 put back (`SAI_004812b0`: the persos' starting matrices and
  hit points), every perso of the dynamic world initialised with reason 4 (`GAM_Objinit_00419f00` -> `00419f20`), the
  sectors the scripts moved back at their origin (`0042a0b0`, `0042a410`), the cinematic camera's state cleared. State
  0x1B keeps the main character's hit points, puts him and the camera where PROC 8 said, then saves ("Auto save submap").
- **Which persos start again** (std game +0x20, CAST `init_type`): 0-2 always; 3 and 4 only if not removed (+0x17); 1 also
  starts again, inactive, at its RemovePerso; 4's taken / active flags go into the level's own file, so it stays out on
  later visits. ActivatePerso is refused on a removed perso.
- **Their dsgvars** (`AI_004875a0(mind, why)`): a variable goes back where `why <= init word` (the info's 4th word). With
  why = 4, words 0 and 1 are kept: the level-saved ones, and Ed's 133-151. Lists are emptied. The normal and reflex
  behaviours go back to their initial ones.
- **Where Ed starts: the level's markers** (std game +0x24: 1 Ed's spot, 2 the camera's). `GAM_00423e80` takes the nearest
  of each kind in Ed's sector, then, if either is missing, also in the sectors on that sector's activity list (+0x64), and
  replaces the checkpoint only when **both** are found. It runs at every player save (PROC 118, arriving in a level, after
  a change of sub-map), at PROC 1 and at PROC 11, not at PROC 0. North has 9 pairs (ESH_EdPos_n / ESH_CamPos_n), cock01 8,
  and sud0, Land, LeCanyon, Transit, carota, cavedoc, marmite, pyramide, BigBoss some.
- **Port:** tc_cast_restart, tc_ed_ai_restart (tc_main.c `end_frame`: at the tick's end, as the engine's states run after
  the persos), .ttai's kept flag (TC_AI_DSG_KEPT), CAST `init_type`, the SPOT chunk, tc_cast_pick_checkpoint. A level
  without markers (the Special Edition's, imported ones) keeps the old rule: where Ed stood at the save. An arrival by
  place is the first checkpoint. The removal guard's props come back as themselves.
- **Checked headless:** tests/scenarios/north_restart.probe. Not seen in the app.

## Rolling stones: card type 9 (2026-12-10; **read** unless marked)
`DNM_IntegrateType9_004ad386`, its requests `004b239c`, forces `004c5aa0` and `004c96c8`, the rest test `004c3c61` /
`004c386a`. cock01's boulders (47, 98), Land's (45, 50, 60, 62, 77), pyramide's (181-183, 225), cavedoc's (106, 107, 254),
BigBoss's (100, 101), sud0's 82.
- Card (0x1C bytes): +4 the mass, +8 the diameter, +0x18 the longest substep (1/60 s).
- In the air it falls and keeps its spin. On a surface the part of gravity along the normal goes, and the spin becomes
  grip x (n x v) / R, whatever it was. **Nothing brakes it**: on flat ground it rolls on until it meets something.
- It rests (no speed) when the ground is flat within 0.98481 and its energy is below mass / 4.
- The move takes the mean of the old and the new velocity; the old spin is cleared on a surface, so a stone is drawn
  turning at half its spin. As read.
- Requests: 0x13 steers it towards ProposalVecA, always the same way round; 0x15 a force, in the first substep only.
- **Port:** tc_cast_mec.c `roll_step`; its turn is a rotation vector (tc_v3_rotate), drawn by tc_cast_pose.

## Hanging a perso under another: PROC 12 / 13 (2026-12-10; **read** unless marked)
`PROC_12Etc_00488340` cases 0xC (Me under that perso) and 0xD (that perso under Me) call `SPO_SetParent_00483430`: the
SuperObject changes parent and its local matrix is remade from where it is, so from then on it goes along. PROC 16 puts it
back in the dynamic world. Users: carota's IVP_plate_forme1 (the spring on it), sud0's HEG_Shield (the boss mushroom's),
every level's snow splash (Ed's). PROC 14 (under a channel) has no retail user.
- **Port:** tc_ai_perso.parent, tc_cast.c `follow_parents`: once a tick, after everyone's step, each one is moved and
  turned about Z as its parent was. FUNC 54 and PROC 15 count these as the exe's tree does.

## Custom gameplay (2026-11-12)

Gameplay Tonic Trouble never had is kept apart from the game's, so it can't be mistaken for it (the user's rule). In the
core: `core/src/custom/` and `core/include/tonic/custom/`, everything named `tcx_*`; the rest of the core calls in only
through `custom/tcx.h` (a handful of hooks in tc_viewer*.c and tc_level.c: grep `tcx_`, `TCX_`), and the level's custom data
hangs off one pointer (`tc_level.custom`). `make CUSTOM=0` builds the core without any of it (the hooks become no-ops,
the custom layer's chunks are skipped) into `core/build-nocustom`; `make -C core CUSTOM=0 checkall` passing shows the
game doesn't lean on it (2026-11-12: both builds pass, camcheck the same). Without it a level the custom layer gave a
car still loads, the car standing as a plain perso. On the tools side the custom layer is `tools/ttre/custom.py` and its
helpers (`vehicle.py`, `dff2gltf.py`, `rw.py`), and the SSX Tricky import (`ssx.py`, below). Not yet sorted (another session): what the port added on top of the game
elsewhere (the walkable hint scenes, the arches between editions, the camera's own passes) against what is the game's.

## Vehicles (custom gameplay, 2026-11-12)

Tonic Trouble has no vehicles: this is a toy for the imported levels, the first piece of gameplay of our own. Ed's car in
LibertyCity2001 is a GTA III car mod (files/sources/Vehicles/manana: the Mazda MX-5 that replaces the Manana).

- **Model:** `python3 -m tools.ttre.dff2gltf MODEL.dff OUT.glb [--paint R,G,B]` turns a GTA III-era .dff + .txd (PC
  RenderWare, tools/ttre/rw.py) into a self-contained .glb: the undamaged parts, the four wheels, the paint baked into the
  textures (per material as the game splits them: the BinMesh PLG; the triangles' own material field is 0 in GTA's
  files). It also opens in Blender or goes through import_gltf.py as a level of its own.
- **Into a level:** tools/ttre/custom.py VEHICLES (level, model under files/sources, paint, place, heading) ->
  tools/ttre/vehicle.py: a PRSO perso (body on channel 0, a channel per wheel), a PCOL box (Ed bumps into it, stands on it)
  and a VEHI record. The .glb and the PNGs go to files/out/Vehicles/<car> (the install scripts copy the PNGs). The custom
  layer skips a level whose edits are already in it (CUST holds their digest), so a re-run doesn't rewrite Liberty City.
- **Core:** core/include/tonic/custom/tcx_vehicle.h, core/src/custom/tcx_vehicle.c (the car, the ride), tcx_play.c (its
  part of the play session: the viewer's hooks; since 2026-11-13 the car Ed is in is the main character, tc_main.h's
  slot: `tcx_update` moves the cars and boards one, the car's brain (tc_brain.h; `tc_character_ops` until 2026-11-19)
  hops him in, drives, hops him out and gives the slot back), tcx_level.c (VEHI) (second pass 2026-11-12, "tighter, more engaging and realistic"). Fixed
  1/60 s ticks: a rear-wheel-drive engine whose push falls off with speed against aero drag (0-100 km/h in 5 s, about
  150 km/h top), brakes into reverse; two axles whose tyres push sideways with their slip angle up to a grip limit (about
  15 u/s^2; 12 felt too slippery to the user), the yaw from the two about the centre of mass: it runs wide at the limit (the front's limit a little under
  the rear's, the rear tyres stiffer), the drive uses up some of the rear's grip (power oversteer out of slow corners), the
  handbrake (Jump / Space) leaves the rear 40 % of its grip, eased in over 0.1 s and back over 0.35 s (the user found the first
  version's drift "dodgy": it snapped both ways), and the steering lock opens up again while it slides, to catch it; below
  3 u/s and in reverse the plain bicycle model, blended into the tyres' up to 7 u/s. Fast (Shift) hops it (9.4 u/s up, about
  2.2 high, one per press; 7.2 and 1.3 until 2026-12-14, when the user "cannot drive off bridges": Liberty City's
  parapets are 1.2 to 1.8 high); it keeps turning in the air. The body is drawn on
  springs: nose up under power, down braking, leaning out of turns, bouncing on landing (Ed in the seat rides with it).
  On the ground it follows the static collision under its wheels (a ray each, steps up to 0.7, tilts with the ground,
  falls off ledges). Pitch and roll follow the plane of the wheels' hits, and its speed runs along that plane (2026-12-14,
  the user: "the car is still always parallel to the ground", which rode level up and down slopes): each wheel's ray
  starts over where the wheel is with the car tilted and reaches 1.6 under it (TCX_VEHICLE_REACH; from over the
  middle with the snap's 0.45 reach, the low wheels on a slope found nothing and the front ones' rays began inside a
  flight of steps); a slope pulls it back at 9 u/s^2 per unit of grade (TCX_VEHICLE_GRADE, below the hops' gravity, or
  it could not pull away up the park's steps by (-123, 777)). Headless (scratch harness): those steps climbed at 22
  degrees from a standstill, the tunnel ramp driven down, the earlier vault and wall cases as before; spheres fitted to the body's box against walls, two columns of them as high as the body is wide or
  tall (a knock takes some of its spin; until 2026-12-14 three spheres of radius about 1 reaching a metre over its roof,
  which caught every parapet and the truss girders above it); a face the spheres touch no higher than the wheels step
  (0.7 over the ground under it; the spheres sit in the tilted body, and the ground under each is the higher of the
  wheels' plane there and a ray's floor, as a stair's tread rises faster than the car tilts) is not a wall: the wheels drive up onto it, so kerbs and the ramps' low barriers can be
  driven over (since 2026-12-14; the user's second recording of that day stalled against one). A face up to 1.1
  over the wheels' ground (TCX_VEHICLE_VAULT) that the car drives into is vaulted (tcx_vehicle.c vault; the user,
  2026-12-14: "you should be able to drive off ledges like that without hopping"): rays at the face every 0.1 from the
  step up find how high it reaches (Liberty City's rails and parapets are single faces with no top for a ray from
  above to find), and the car is thrown just over it; a face still hit at 1.1 is a wall, which stops it as before.
  Headless (scratch harness, 2026-12-14): the interchange ramp's 0.9 rails are driven over from 12 u/s at 100-128
  degrees to them, the bridges' approach spans at 60 degrees and 20 u/s (at 30 degrees it is pushed along them), the
  buildings' walls stop it dead at 25 u/s; at 100 degrees and 20 u/s on the ramp it stayed on the ramp's side (not
  looked into). In the air it lands only falling (rising, the wheels' rays
  caught a parapet's sloped inner face and stood it on it); back to its start after 4 s in the air, and back on the last
  dry ground it stood on (tcx_dry: a second or two back, never the edge it just went over) when it sinks 0.8 under a
  level's sea (below). Liberty City's truss bridges have a 2.2 girder over their parapets: no hop clears those (nor in
  GTA III); their approach spans and the others can be hopped off at an angle with a run-up (scratch harness,
  2026-12-14). Measured headless on a flat test square (scratch probe); not tuned by feel yet. The ride: Action within 1.6 of the body hops Ed into the driver's seat (0.55 s, his "jump"
  clip stretched over the arc, kept under a ceiling), shrinking to the car's rider scale (0.42: the user asked for a
  shrunken Ed inside), where he stands in his idle, tilting with the car (the seat: GTA's ped_frontseat dummy mirrored to
  the driver's side); W / S throttle and brake, A / D steer, Space (Jump) the handbrake,
  Shift (Fast) a hop (swapped on the user's word, 2026-11-12; the left stick too); Action hops him out beside the driver's door (else the other side, the back, the front), where
  his control comes back. Meanwhile his AI and mechanics hold, and so does the cast (it steps on his clock: no level with
  a cast has a car yet). The camera: the follow with the ski preset (pulled back with speed) and a chase that turns in
  behind the car (tc_cam_target.chase, critically damped, 0.35 s); the cars don't block the camera and aren't in its sight
  test. Title bar: "driving N km/h".
- **Paints (2026-12-14, the user: the Mazda was green, should be red, and "randomize the colors"):** dff2gltf
  `palette=` writes each material whose original colour is the primary one once per palette colour (`extras.paints`:
  the textures); vehicle.py's VEHI record lists the car's painted parts and per paint one texture each, plus the
  car's paint (custom.py VEHICLES: the first car red, the others `None`: TCX_VEHICLE_RANDOM_PAINT). The play session
  picks each random car's paint from vehicle.PALETTE's 16 colours by a variety number (tcx_play_create: the game's
  seed mixed with the carry's clock, so each play from a portal differs; the level opened fresh from the picker gets the
  same ones each time) and the drawing swaps the part's texture (tcx_part_texture). Until then every car shared one
  .glb, painted by whichever car was converted last (green).
- **Seas (2026-12-14):** an import's `--sea` (import_gltf.py) draws a see-through plane with no collision and writes
  WATR (its height; tcx_level.water). It is drawn only where the open sea reaches (import_gltf sea_holes: a flood over a
  2-unit grid from the cells with no geometry at all, stopped by the faces crossing the water's height and by land; a
  quadtree of cells down to 2 over the holes): the GTA map's tunnel trenches and pits below its height were flooded
  (the user, 2026-12-14). Under it by 1.2, with no roof within 12 over him (tunnels, piers: GTA III's tunnels run under
  its sea) nor a floor within 40 under him (TCX_WATER_FLOOR: the trenches, the underpasses; the sea has no bed;
  tcx_sunk), Ed is put back on the last dry ground he stood on (tcx_dry), from tcx_update;
  the cars the same by themselves, 0.8 under and with the same roof test (above). The plane is a few big cells (512):
  the viewer cuts each blended mesh into a piece per 16-unit cell (TC_VIEW_PIECE_SIZE), and 64-unit cells made some
  12000 pieces, 240 ms a frame building the draw list. Without the custom layer the plane still draws and nothing happens under it.
- **City life (2026-12-14, the user: "make it feel a bit less dead"; tcx_life.c, tcx_peds.c, custom.py):** on a level
  with cars or a sea, custom gameplay keeps:
  - **Sounds** (events.tsv rows from 0xF000, custom.py CITY_SOUNDS, borrowed from the retail and SE banks; the horn
    synthesised): an engine loop pitched by a five-gear rev model, tyre screech from sideways slip and the handbrake,
    landing, knock and splash one-shots, the horn on Q (Shoot) while driving. They come from custom emitters
    (TC_SOUND_EMITTER_CUSTOM - k, placed by tcx_sound_place; tc_viewer_sound_pitch gives the frontends the engine's
    pitch) and are pushed after the frame's tick (tc_game_custom_sounds: Ed's step starts the frame's list over).
    Probe: PROBE_SOUNDS=1 prints them; PROBE_TRACK=S, replaying, where Ed, the eye and the moving cars are.
  - **Ambience:** the sea's wash where open water lies around Ed (36 rays down), birds by day, crickets at dusk.
  - **The radio** (C, Lateral, while driving): eleven retail music tracks as stations ("Radio North Plain", "Grogh
    FM", ...), then off; the station's name shown. The notices need a font, which an import has none of: custom.py
    copies the retail game's SPCH into the level (the user saw no text before 2026-12-14); tc_speech keeps a copy of
    the prompt it drew (it held the pointer, and a notice rewritten in place kept its old picture).
  - **Pedestrians** (.ttlv PEDS): retail cast records copied in (custom.py PED_KINDS: eight kinds, 24 in all; the clay
    sheep and the duck were left out, their first poses come apart, and the spy, who has no walk), stood on their feet
    and shrunk to 2.6 at most (custom.py ped_fit), each playing its family's own walk: a looping state with steady
    root motion, read from the donor's CAST and its parts renumbered to that animation's channels by object
    (custom.py cast_family_state, with_animation), walking as fast as that root motion at its drawn size, so its feet
    keep to the ground (the records' first animations were mostly idles and cutscenes, Suzy's a 13 s scene: the user,
    2026-12-14, "some don't have proper walk cycles"); a pause holds the pose, fleeing plays the walk faster. Placed 22-65 from Ed on pavement-like ground (flat, under open
    sky, a kerb nearby), walking and pausing, fleeing a car that comes at them, knocked flying by one; taken away beyond
    90 and placed again.
  - **Stunts:** 1.2 s in the air or 15 m: "Stunt!" with the time, distance and turns.
  - **A checkpoint race** (.ttlv RACE: custom.py RACES): retail sud0's plain blue arch on the checkpoint to reach, its
    opening along the route, its foot on the ground there (RACE carries its fit; it floated: the user, 2026-12-14),
    and larger far off (as far over 60 as it is, up to 6 times: a beacon, since the next checkpoint was out of sight
    once the start was passed); near the start a notice says what it is; driven through the start at 4 u/s or more
    (a car stands there; getting in is not a start), seven checkpoints along a loop the user drove and a finish by the first car, the next one's distance and side
    shown, a clock and the best time on the HUD; out of the car abandons it.
  - **Dusk** (N, both frontends; tc_viewer_next_daylight, recorded as TC_RD_DAYLIGHT): fog, sky, baked light and the
    sky's light fade to an evening look over 3 s (tcx_frame_look).
  The shots (2026-12-14) showed the pedestrians (their walks in a lineup), the arch on the road with its notice and
  from 100 away, the notice text and dusk; the race was driven headless only to its first checkpoint's notice, the
  stunts and the splash not at all; nothing of it was tuned by feel.
- **Not done:** collisions with other cars, damage, lights, a sitting pose for Ed, traffic (the user, 2026-12-14:
  "a lot of work"), the cast running while he drives.

## SSX Tricky courses (custom layer, 2026-11-12)

The user's wish: ride SSX Tricky's courses (PS2, 2001) as the retail skier. `tools/ttre/ssx.py` reads their own disc
image (an .iso under files/sources) and writes each course as an imported level, SSX_<Course>.ttlv + .ttai, its textures
in files/out/Imported/SSX_<Course>/ (the pickers file it under "Extras"; the checks pass it by). tools/convert_files.sh
step 6b runs it after the levels (it needs Totalski: the skier is borrowed from there). About two minutes for all 11.
Format notes come from the SSX modding community (GlitcherOG's SSX-Library, SsxMapper's map extractor, both GPL or
unlicensed: read, not copied); the details are in the module's docstrings.

- **Read:** the ISO 9660 volume, the C0FB archives (RefPack); the .pbd's patches (bicubic, stored as polynomial
  coefficients, front = dS/dt x dS/ds), models (PS2 packets: strips, uv, normals, positions; per object matrices) and
  instances (row-vector matrices: checked, 1985 of 1997 Aloha instances land in their own stored box); the .ssf's
  per-instance properties (visible, solid, surface, collision mode) and triangle-proxy collision models; textures
  (8-bit + a palette in plain order, colours stored 0..127), lightmaps, the sky (<course>_sky.pbd / .ssh), the start
  gates. The palette: until 2026-11-12 it went through the PS2's CSM1 shuffle, which these files don't use: every
  texture came out speckled (the user's "rough" screenshot; on all 11 courses neighbouring pixels are closer in colour
  unshuffled on every texture but two near-flat ones).
- **Lighting:** the PS2 draws a patch as (texture - L.rgb) x L.a / 128 (L its lightmap texel; SSX-Library's
  TrickyLightmapConverter). The first pass multiplied by L.rgb (~0.1): everything black (user, 11-12). Now the textures
  are doubled to full range and each vertex gets (1 - L / texture mean) x L.a / 256: exact on flat textures (port
  choice; SSX-Library least-squares fits per texel instead). Models: ambient + their instance's three directional
  lights, whose vectors are in the model's own space (turned by the instance's matrix, Alaska's 1390 sunlit instances
  give one sun; until 2026-11-12 they were used as world vectors), light / 256 on the doubled textures (PS2: texture x
  light / 128; it was / 128 here, twice too bright: props flat white). The shader stops at 1.0, so the brightest
  ~40 % of a sunlit face over the texture's own colour is lost. Textures with no opaque texel are blended (glass).
- **Collision:** patches (type 17 not solid; wall patches, type 10, slick: without a material they had grip 1, which
  stops the skier dead, and a third of Alaska's lie flatter than 60 degrees); instances by the .ssf: solid = flag 0x80
  ("Player Bounce" in SSX-Library's notes), mode 1 its triangle proxy, 2 the model's box, 0 / 3 (moving props, left
  static) none; invisible solid ones = the course's walls. Flag 0x20 alone ("Player Collision Detect") is not solid:
  flags and banners he rides through, invisible boxes that fire effects (boosts, sounds, resets; not read). Until
  2026-11-12 0x20 counted as solid and such a box across Alaska's racing line stopped him; on the 11 courses the AI
  paths run through the box of 261 of the 2863 mode 2 instances without 0x80, and of 1 of the 2467 with it (for mode
  1 the same rule is applied on thinner evidence: the paths cross 13 of 658 proxies without 0x80, 48 of 11271 with). Floors (ssx.FLOORS): snow, ice,
  wood, metal grip 0; off-track, powder, rock, sand 0.04-0.08; props' tops 0.1, their steep faces 0 (friction acts on
  every contact: at 0.1 the skier stalled against walls). The start gates' barriers (instances round the gate) are
  drawn but not solid: SSX opens them at the race start, which there isn't.
- **Start:** down the middle gate's path to the first place with ground just under it whose own normal slopes down
  the path (>= ~5 deg). The .ttai carries AUTO (tc_ai.h `auto_start`): the driver presses Jump until the skier leaves
  his starting behaviour B2, so he sets off by himself (Totalski / skymap had that by level name already). Since
  2026-11-16 (user: "this would also enable Press Jump to Start ... to appear") AUTO 2: by himself only without the
  HUD (headless checks); with it he waits behind the start text, which custom gameplay shows (tcx_hud_slots: the
  courses have no cast for the game's scripts to show it): game.dsb's 0x250 "Press 'Jump' to start" in FontLips, in
  the text window, at y -2.4, blinking 0.3 s on / 0.3 s off, as Totalski's scripts show it; gone on Jump. hudcheck.
- **Clock (2026-12-12, the user: a timer, the previous record shown from the second run on):** custom gameplay's
  course clock runs from the Jump at the start (the start's wait goes on a moment after it) until Ed first reaches the
  finish field; held back or paused it stops. Shown as the game shows the wild canyon's (skymap's WSki,
  Proc_DisplayChrono slots 0 and 1): two HUD clocks "mm:ss:hh", this run's at y -2.8 (text 5, IA_CHRONOVALUE) and the
  record under it at y -3.2 (text 6, IA_CHRONOVALUE2), no label, as there. The record is the app's to keep
  (tc_viewer_set_course_record after tc_viewer_init; tc_viewer_take_course_record when a run beats it or is the first):
  the Swift app in UserDefaults "courseRecord.<level>", the SDL app in records.txt ("LEVEL MS" lines) in its
  preferences folder. Only shown: recordings don't carry it. hudcheck (SSX_Trick).
- **Text (2026-11-16):** the .ttlv carries an SPCH chunk with the game's font (FontLips, typo2DCnz.tga, the
  LipSync.tga backdrop: ssx.font_chunk, the same bytes as sud0's) and no line, so the core draws its prompts on
  the courses as on the game's levels (the speech panel; a level without lines takes the window 75-95 % by 5-95 %).
- **Sky:** one model, the same on every course: a cylinder 14 m in radius, a panorama from 5 m under the eye to 5 m
  over it, nearer ground under that down to a floor at -10 m, open at the top. Drawn round the camera as SSX draws it:
  surface flag TCX_FLAG_ROUND_CAMERA (tcx.h; tcx_mesh_model gives the draw its matrix, tc_level_bounds leaves the mesh
  out), vertices relative to the eye, scaled to 1.1 x the course's diagonal so nothing of the course is behind it,
  unlit at the doubled textures' full brightness (vertex alpha TC_SKY_ALPHA), clamped, the open top closed by a cone
  that carries each panel's top row of texels on (port choices; SSX's clear colour and sky tint are not read). Until
  2026-11-12 a static copy round the course: its top lay under the upper third of the tall courses (no sky at
  Alaska's start).
- **Cruise push (custom gameplay, port choice):** .ttlv SKIA (cruise 14 u/s, push 6 u/s^2: ssx.CRUISE / PUSH) ->
  tcx_ski_tick before each tick of the skier's mechanics: on the ground and slower than the cruise speed along the
  board, a push along its front, fading out over the upper half of that speed. SSX's riders propel themselves over
  the flats and dips; the skier has gravity only and sat still on them (Untracked's start is a plateau).
  The user asked twice for "a bit faster": 17 / 6, then (2026-11-14 late) 19 / 7; then (2026-11-16) "juuust a smidge
  slower": 18 / 6.5 and a drag on the snow (SKIA's fourth and fifth values, DRAG_FROM 50 u/s, DRAG 1.2 a second on the
  excess: he hit the card's 70 u/s cap down every steep stretch; now ~60 down 25 degrees, the cap on the steepest).
- **Riding steep faces (custom gameplay, 2026-11-16; the user: "allow him to stick to walls that are perpendicular
  ... ramps and pipes"):** tc_mec_ski.wall_ride, set by tcx_ski_tick on a level with SKIA: the exe's flattening against
  faces steeper than 60 / 70 / 80 degrees (no rising, no push into them: FUN_004c1686's three uses) is left out, and a
  face steeper than 45 degrees that the board lies on (its up axis within 45 degrees of the face's normal: he rode into
  it, curving up a pipe or a ramp's lip) holds him on with the card's +0x30 (6000 on mass 150: his weight), in contact
  and through the probe, as the exe holds an upside-down board. Head-on into a wall (the board upright) he does not
  stick. The game's levels keep the exe's rule (wall_ride off unless SKIA: skicheck, mechcheck).
- **The course's end (custom layer, 2026-11-16):** docs/PORTALS.md "The way back from a course": a finish field with
  "Press Shoot to Go Back", invisible walls round it, Alaska's boost out of its dip.
- **Lighter in the air (custom gameplay, 2026-11-14; the user: "he can't fly over some pits that he really should"):**
  SKIA's third value, AIR_GRAVITY 0.8. The skier's card makes him fall at 10 g off the snow (+0x34 4 x +0x40 2.5; 4 g
  while the probe finds ground near); tcx_ski_tick lifts (1 - 0.8) of that while he had no contact last tick. Older
  SKIA chunks (two values) read as 1.
- **Port choices:** 1 SSX unit = 1 cm (Eddie's bone chain is ~182), scaled 1.25x so a rider would be ~2.28 to Ed's
  2.17 (user: size felt fine); 8 x 8 quads a patch. Music: Totalski's track for now (tools/music.tsv).
- **Headless (aicheck AI_SCRIPT=ski, all 11):** he sets off by himself, 5-41 u/s at 2 s, 0 frames into the snow on
  every course. The script's timed hard turns run him into the course walls on four (Aloha, Elysium, Mesablanca,
  Snowdream), where he ends slow or stopped: needs a playtest with real steering.
- **Headless, 2026-11-12 (a scratch autopilot: the stick steers his travel direction at a point 25 units on along
  the AI paths chained from the middle gate; the chain is my own guess, 250-5500 m of each course):** nine courses
  ride to the end of the chain or keep moving, 28-49 u/s on average (about 80-140 km/h at 1 unit = 80 cm), at the
  card's 70 u/s cap at times, 18-31 % of the frames in the air, the board's up axis turning 1-3 degrees a frame (the
  8 x 8 facets and the props; not smoothed). Untracked: 4.9 km in 167 s with the cruise push, stuck at the start
  without. Alaska and Tokyo Megaplex: the autopilot leaves the racing line and he ends at rest wedged between a slope
  and a wall facing it (ground + wall contact, no speed, the collide loop not blocked: the skier's own mechanics);
  a push three times his gravity down the crease frees him in the probe, not built in. None of it played yet.
- **Not done:** the wall ride and the drag are not seen in the app yet; SSX music; out-of-bounds (Reset, type 0) surfaces don't respawn (falling out of the world does, 20
  below the lowest geometry), and nothing puts a wedged or stopped skier back on the track (SSX does); the .ssf's
  effects (boost boxes, resets); animated / moving props stand still; LODs, flipbooks, UV scrolling, particles; rails
  (splines, no grinding); no tricks / boost. The 2026-11-12 fixes above (palette, model light, sky, collision rules,
  cruise push) are not seen in the app yet.
