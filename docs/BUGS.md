## Outstanding Bugs

Originally created by me (i.e. technically author of this repo, not Claude) to report bugs I found during playtesting; will be updated over time to reflect their status and may be updated with other bugs me or Claude find.

* Vegetable HQ rotor on its side (the user, 2026-12-15, screenshot): the spinning platform for the antidotes (FRB_Pale_airbonus) drew at 90 degrees.
  * **Fixed 2026-12-15 (Claude), headless only, awaiting a playtest.** The exe's type 7 integrator replaces the matrix's rotation with its dynamics' turn once it turns; the rotor's placement is on its edge, its dynamics flat. docs/ENGINE.md "Card type 7". Scenario carota_rotor.
* Vegetable HQ carrots (the user, 2026-12-15, recording 2026-12-15_152853, sector 58: the red family JET_DieuKRot1-3): standing above ground from the start instead of buried; once gone under they never came back: a softlock.
  * **Fixed 2026-12-15 (Claude), headless (replay + scenario carota_red_carrots), awaiting a playtest.** (1) Their B0 turns mechanics and animation off (SetActivity(0, 0, always)) before anything posed them; the exe poses a perso's channels only through GAM_PlayAnim_00415500 -> GAM_00416ee0, which it skips while both are off, so they are not drawn until B1's SetActivity(1, 1) and state 6 (coming out). Port: tc_cast_actor.posed, tc_cast_drawn. (2) They wander their pen on a type 12 glide and PROC 27 puts them back 1.5 inside its edges; the port's placement cleared the ground contact the exe's (FUN_004a7a2b / FUN_004a82ac) keeps, so at the first edge each one fell through the floor (z -2000 by 50 s) and stopped. Now place_actor keeps the report. Any perso whose first script turns both flags off before it is posed is now hidden until turned back on (carota's blue carrots too: their buried leaves no longer show).
  * **2026-12-17, the user: "a lot of persos not properly rendering" (Tonic Viewer mode, recording 2026-12-17_193656).** Part (1) above hid every perso that turns both flags off before its first pose, and many do: sud0's arches (Totalski, Cave Doc, Pyramide warps, FRB_Section1), its kamikaze tomatoes, BigBoss's 17, pyramide's 7 ... (sud0 at 6 s: 35 perso draws gone). Read again: with both flags off GAM_00428070 calls GAM_00417810, which plays the current state's **last frame** (GAM_PlayAnim_00415500 at n_frames - 1); the skipped GAM_00416ee0 only refreshes the parts' world matrices. Port now (tc_cast_at_rest, tc_cast_pose): never posed with both off, it shows its state's last frame, nothing hidden. The red carrots' state 0 ends buried (2 of 5 parts shown, low; it starts standing, 5 parts up to 3 m); an arch has one frame; a tomato's last frame is a full pose. Not read: where the exe's parts sit before their world matrices are first refreshed (the snapshot holds no channel list); not seen in the app: the carrots' buried look (their blue cousins' leaves show again). Headless: every retail level draws as before 2026-12-15 apart from these poses; scenario carota_red_carrots updated (probe key `rest`).
  * Earlier the same day (recording 2026-12-15_000633, the blue ones in sector 49): they followed their scripts; their deaths were the pepper (Ed's dsg0 >= 100 kills them on touch).
* Portal Ed Clone: after disappearing through a portal, a "clone" Ed is left behind. This may be a regression as it didn't happen before the previous update; possibly something to do with how "simple Ed" is still tied up in the physics engine. Fixing may uncover other pain points.
  * **Fixed 2026-10-29 (Claude), awaiting a playtest.** A regression from the 30 Hz tick blending (`step_ai`, tc_viewer.c), not simple Ed: the step-in (state 228) ends with all of Ed's parts hidden and holds that last frame (phase = the clip's length), and the blend wrapped the phase round the clip even for clips that don't loop, back to frame 0: Ed whole again where the step-in began. Only loops wrap now. viewcheck checks that none of Ed is drawn under the sud0 arch's cover. Any other state that ends holding its last frame had the same one-frame-to-start snap.

* Dodgy Edge Collision: jumping at some platforms causes Ed to repel off them and fall through, even though he should have grabbed on. May also have to do with his angle of approach. A few other related things feel off: the angle at which he grabs not being normalized to the edge itself can make him end up in weird angles which treat movement strangely.

* Ghost Water Bodies: namely under Doc's house, in the entrance to Pressure Cooker, but may also be present in other areas. Possibly level-export related.
  * **Root cause (user, 2026-10-29): misreading which sector of the level Ed is in.** The game looks water up in Ed's current sector; the port has no sectors and guesses from sector bounding boxes, which overlap. Today's rules are workarounds; the real fix is "Level Sectors" below.
  * **Mostly fixed 2026-10-29 (Claude), awaiting a playtest; needs the re-export your next build does by itself.** Under Doc's house (and the way towards the Pressure Cooker arch), the caves under the river and the well, the frozen pond in sud0, and pyramide's lower chambers are dry now (docs/NOTES.md "Ghost water"). Left: marmite's sctV01a area, the pit under sud0's falls, BigBoss.
  * **Fixed the faithful way 2026-10-30 (Claude), awaiting a playtest (re-export: your next build does it).** The port has real sectors now ("Level Sectors" below): Ed's water is looked up in his own sector, as the exe does, and the box rules above are gone. A sector that lists no water surface is dry, whatever lies above it: Doc's tunnel (sctsud17), the caves (sctsud16, 16a, 20) checked headless. Where a sector lists a surface over a dry floor (marmite's sctV01a), that is the original's data.

* Glacier Cocktail Lake (regression, 2026-10-29): the lake in sud0's snow area that leads to Glacier Cocktail (surface 0.32, around (-153, 130)) is no longer swimmable. Cause: the ghost-water ceiling rule (`open_above` in core/src/tc_mec.c) counts a point as dry when a collision face turned down lies between it and the surface, and a solid slab sits just over that lake's water (0.06..1.39), so the rule took it for ice. Water contact in general feels janky since the ghost-water changes; the underlying problem is the port having no sectors (docs/NOTES.md "Ghost water"); see "Level Sectors" below. Parked.
  * **Fixed 2026-10-30 (Claude), awaiting a playtest:** the ceiling rule is gone with the sectors; headless, Ed dropped at (-153, 130) enters sctsud10bottom01 and treads water (his water reflex, state 7).

* Water Jump Buoyancy: when Ed jumps into the water, he sinks way too low. This sometimes triggers his swimming movement too early.
  * **Partly fixed 2026-10-29 (Claude), awaiting a playtest.** Sitting on the bottom and the early (surface) swimming came from the port's water lookup: near a pool's floor the swim forces' probe fell out of the water sector's box, so Ed had no buoyancy and his scripts read "at the surface" (docs/NOTES.md "Water at a pool's floor"). The plunge depth itself (about 2.7 below the surface after a running jump) follows the original's scripts and mechanics as read, so cavedoc's 2.9-deep pool still brings him close to the floor. If the original stops him clearly higher, that's the next thing to trace.
  * **2026-10-30:** the box slack is gone too: a sector's water is an unbounded plane within it, so it no longer ends above a pool's or river's floor. sud0's river dive (aicheck swim) reaches the bed (-11.3) and swims along it again, which the boxes had broken (it surfaced at -9.6); cavedoc's pool jump is unchanged (state 5 at the surface).

* Camera Stuck Top-Down after cavedoc's Ruby Lifts (the user, 2026-11-13, playtesting the camera directors): when Ed
  steps on the moving rubies of the first lava room the camera takes over as usual, but when it lets go it stays in a
  top-down state.
  * **Fixed 2026-11-13 (Claude), awaiting a playtest.** The lift (SDO_PFDeplaceAscenseur) picks the camera's shot 7 with
    its distance and elevation from Function_Camera_GetDistMax / GetTeta (FUNC 60 / 65), which the port did not model:
    they gave a number that is not one, and the follow camera kept it for good. Now read from the exe (the camera's
    record; with 0, the default: 8 units, 0.6 rad), and the camera never keeps such a value (docs/CAMERA.md "The
    directors' shots"). camcheck rides the lift.

* Playtest 2026-11-19 (the user, recording 2026-11-19_235319_metal.ttrec): carota's green bean falls off his ledge
  and the game softlocks; Ed faces away from the corn before its fight; Ed see-through talking to XYZ in cavedoc;
  camera clipping through persos (entry "Camera Inside Persos" above).
  * **2026-11-20 (Claude), headless; re-exported.** (1) The bean (Gun_HarryCover): the port kept a held animation's
    root motion (docs/ENGINE.md "Perso motion"): he walked off while his rule waited; fixed, the recording now plays his
    scene out and frees Ed. (2) SetHeading (PROC 242) had its pi / 2 the wrong way round (docs/PORTALS.md): every
    arrival, portals included, turned 180 degrees; the corn's arch now faces Ed at the corn. (3) Ed's clock restarted
    at each level while his dsgvars' timestamps came along: a blink after a hit (and its invulnerability) could last
    over a minute past a portal; carried now. **Not fixed:** the see-through at XYZ: the portal walk-in B66 turns the
    blink on (dsg47 = 1), XYZ takes Ed 0.1 s after the arrival and his talk hold (R21, B42) keeps it on and shows it;
    by the scripts as read the exe would do the same unless R0 runs a tick first, and no reason for that is found.

* Camera Inside Persos (the user, 2026-11-13; written down by Claude from the user's report): whenever Ed collides with another perso, the camera clips through it and shows its inside. Try walking into Suzy or the tomato in sud0. An earlier fix (2026-11-11: the sight test puts the eye beyond a character Ed overlaps, `tc_cam_sight_fn`'s `inside`, core/src/tc_viewer_camera.c) did not cover it fully.
  * **Partly fixed 2026-11-13 (Claude), awaiting a playtest.** Measured (camcheck "walking into Suzy and the tomato": Ed
    walks into each from 8 sides, and backs into it, 3 s each): Suzy and the tomato have no collision of their own (no
    ZDR geometry: by the exe's rules, docs/ENGINE.md "Moving collision", Ed walks into them, 30 of 80 walks went right
    through), and the camera's sight ray stopped the eye where it met them but beside a slanted surface (a shoulder),
    within the near plane: 11 frames of 12772 showed a perso's surface at the eye. The sight test now also keeps the
    eye's radius clear of every drawn perso's surface round it (it comes in towards Ed until clear): 4 frames left,
    the one seen a scripted shot's eye. Left: while Ed stands inside one of them the camera puts itself beyond it,
    as before (51 frames with the character between his head and the eye). Making Ed collide with characters that have
    no collision of their own would be a port choice (by the exe's rules as read he walks into them): not done, ask the user.
  * **2026-11-20 (Claude), headless; re-exported.** The user: still seen in recording 2026-11-19_235319, "when we go
    through other persos, even the blades of grass that have some sort of collision". Found and fixed: the camera's
    sweep met persos with Ed's collide set (priority 127) instead of the camera's own (StdCamer, 74; docs/CAMERA.md).
    Measured on the recording replayed exactly (a scratch build; probe `PROBE_CLIP=1` / `PROBE_CAMCUT=1`, new): the
    eye inside an opaque perso 13 frames in 20 minutes (a turnip and a mushroom tree in sud0, the close-up beside
    them), the near plane in one 66 frames (Doc, a tree, a door, the kamikaze tomato), 79 sudden pull-ins of the eye
    (most a director handing back or level geometry). No grass perso in these levels: **which moments the user means
    is not known yet** (ask for the recording's times).

* North Plain Zone Teleport Loop (the user, 2026-11-18, recording 2026-11-18_103949_metal.ttrec, at 81 s and 124 s):
  after a zone teleport (the "walk-in arches" between the north plain's parts) Ed is put back at the arrival point
  every few ticks, for good.
  * **Fixed 2026-11-18 (Claude), awaiting a playtest; core only, no re-export.** Not the portals' old stand-in: the
    teleport persos (KEV_ChangementSousMap: B0 holds Ed and covers, B1 = `If GameState63` then PROC_8, radius 4) run
    their own scripts as read. After the teleport Ed's own B63 puts him in B102 (dsg142 == 1; R34 frees him 1.5 s
    later), and the 2026-11-17 port rule for north's lift ("the perso that holds Ed stays awake and *thinking*",
    tc_cast.c step_actor) took that for the teleport perso's hold: 70 units away, past its radius, it thought on, saw
    GameState63 true and teleported him again. The rule now only keeps such a perso awake; whether it thinks is the
    exe's radius test again (`GAM_PersoFrame_0042b520`; the lift holds with radius "always"). The recording replayed
    headless: one teleport, Ed free 1.6 s after it. Swept (portalcheck `TELEPORT_SWEEP=1`): north's five zone teleports
    and marmite's one looped before (121 arrivals in 12 s), arrive once now; every other teleport of north, LeCanyon,
    marmite, cock01, BigBoss, Land and sud0 unchanged. Seen there, not looked into: after cock01's two, a hold of
    cock01's own keeps Ed. The second spot (124 s) could not be replayed past the first fix: the run takes
    another course from there.

* Vegetable HQ Button Softlock (the user, 2026-11-17, recording 2026-11-17_174144_metal.ttrec; a regression): pressing
  the button that brings the guided platform holds Ed for good, and the shot shows the platform's sector without drawing it.
  * **Fixed 2026-11-17 (Claude), awaiting a playtest; the levels are re-exported.** The button's camera perso
    JFR_Activecam_platform1 holds Ed, and the *platform* (IVP_plate_forme1) releases him when it arrives. That morning's
    "who may force Ed" rule let the hold in but dropped the platform's lone release. A lone release is allowed now
    (docs/ENGINE.md "Who may force Ed"). The recording replayed headless: Ed is released about 8 s after the press, when the platform
    arrives. The void: the shot's eye is 41 units from Ed, in sector 21, which isn't on Ed's sector's list. During a
    reveal the frame now also draws the camera's sector, found by the floor below the eye (docs/CAMERA.md "A reveal's
    sector"). Not looked into: the user's hunch that the exe has sector-loading procedures the port ignores, and the
    camera "getting stuck in the sector" outside reveals.

* Jittery Chase Cams on Persos (the user, 2026-11-17): carota's green bean, cavedoc's boulder from the robot suitcase
  (before the toaster room) and Doc's giddy run once freed.
  * **Fixed 2026-11-17 (Claude), awaiting a playtest.** Those shots aimed at the perso's last game tick (30 Hz) while
    it is drawn between ticks (120 fps): it shook on screen. They aim at its drawn place now (docs/CAMERA.md "Shots on a
    moving perso shook"). Measured on the bean in the user's recording; cavedoc's two take the same path but no
    recording of them was there to measure.

* Shot Camera Zoom Clips, Turning Sticks (the user, 2026-11-17): zooming put the camera through walls, turning it got it
  stuck; wanted: never clip, slide along walls, zoom in as needed and back out after.
  * **Fixed 2026-11-17 (Claude), awaiting a playtest.** It was the scripted shots' turn and zoom (look_from), not the
    follow camera (no follow frame of the recording had a wall between Ed's head and the eye). They now work as the
    follow does (docs/CAMERA.md "Turning and zooming a shot against walls"). Left: a shot whose own framing stands
    beyond a wall keeps the eye 2 out of the perso until the turn finds room, so its wall can still show.

* Tomatoes and Beans Do Nothing (the user, 2026-11-18): "some persos have their own scripts that aren't running ...
  the tomatoes and beans, Ed currently can't interact with them".
  * **Fixed 2026-11-18 (Claude), headless only; the levels are re-exported.** Three causes (docs/ENGINE.md "The
    chameleons", "Collide sets are each perso's"): (1) some tomatoes are the chameleon disguise: `Proc_SetMainActor`
    (PROC 4) was not handled and the generators / chameleons were kept off Ed: now the player plays the tomato (sud0's
    marsh: Action at the generator), and seven other chameleons on five levels use the same path (unseen); (2) the
    tomato family's bodies and hit zones were exported from a perso that has none: no tomato could be hit, hurt Ed or
    meet a wall (the corridor's cannon tomatoes rolled on for ever); now each perso's own; (3) carota's talking beans
    (Gun_HarryCover, JFR_Harry_le_malin) were kept off Ed (their R0): allowed. Not seen: Harry Cover's whole scene (the
    bean drops off its ledge towards Ed's start room, as before, and its scene waits for Ed back up above it).

* Interactive Cutscenes End at the Line; the Mammoth's Talk Zone up on its Ledge (the user, 2026-11-18).
  * **Fixed 2026-11-18 (Claude), headless; re-exported.** The talk place is also where the scene's Ed stands (Ed's
    arrival); after the line the speakers' scripts play at their own pace and send Ed off to the scene's exit waypoint
    before the cover (docs/ENGINE.md "Walkable scenes"). viewcheck walks all six.

* Camera Goes Haywire when Ed Clips through Something (the user, 2026-11-21, recording 2026-11-21_133144 with two
  marks: "possibly the worst bug Open Tonic currently has"; also "free-cam when he's talking to other characters").
  * **Fixed 2026-11-21 (Claude), headless; not seen in an app.** In sud0, Ed walked into a bush (sctfeuille3: a
    virtual sector nothing collides with, so he walks through it, as in the exe). The camera tested every surface from
    his head, so the eye sat on his head and the watchdog swung the view round. The camera now leaves out the sectors
    nothing collides with (`tc_sectors_camera_solid`; docs/CAMERA.md "What the camera collides with"). The eye in the
    bush, the camera turned round him: within 0.9 of his head in 243 of 421 samples before, 0 after. The recording
    drifts on this build from 2.2 s (Ed's controls follow the camera), so it can't replay the later moments.
  * **Left:** (1) its 9.79 s pull-in is a different cause: Ed stood inside HEG_SuzieTotalski, who has no collision, and
    the sight test against the drawn persos put the eye on his head (fixed later the same day, below). (2) Special
    Edition levels: unchanged (no virtual flag there). (3) Carota's sctrepair rooms: the camera can now rise through
    their ceiling and look down into the room (one-sided, so it doesn't hide Ed); not seen on screen.
  * **Persos at Ed: fixed 2026-11-21 (Claude), headless; not seen in an app.** The user's recording 2026-11-21_140656
    ("the bug on both Suzie and the thermometer"; and the talking case): the sight test stopped the eye at the first
    perso surface on its line, so a perso at Ed's head (one he talks to, walks into, or a pickup he stands at) put the
    eye in his head. Now such a perso is passed (docs/CAMERA.md "Persos at Ed"). Measured: at the recording's two
    spots, the eye in Ed 163 and 161 of 421 samples -> 0; beside seven sud0 characters 0 but Doc's cell (its walls).
    **Left:** a wall or a solid perso (the bonus rock) right behind Ed still takes the eye into him (the camera's sweep:
    no room there at all), until the watchdog swings round; the near plane in a perso in a wedge with no clear spot.

* Camera Stuck in Walls after Moving it during Portal Transitions and Interactive Cutscenes (the user, 2026-11-18).
  * **Not done (Claude, 2026-11-18).** Seen in the code only: while a level loads the look input turns the view without
    the follow's update; nothing found that explains "stuck in the wall" without a recording. A recording with an F9
    mark at the moment would let it be replayed.

* Ed's Missing Vocals (the user, 2026-11-18: "he's supposed to be more lively when he's attacking enemies").
  * **Fixed 2026-11-18 (Claude); needs the install (the sound step re-runs).** His cries, cheers and Super Ed's shout
    were random picks the exporter did not read (docs/ENGINE.md "Random sound picks"). Not heard here.

* Flaky Replays (the user, 2026-11-19: "the replays are flaky from what I've noticed, we'll have to address it at some
  point").
  * **Found, not fixed (Claude, 2026-11-19).** Of the three recordings made that day on build b3235e6, two replay exact
    (`replay check`: four segments, about 70,000 frames). The third (2026-11-19_124302) drifts from frame 0 (the cast's
    hash). It starts in sud0 at heg_positionedtotalski with no powers, which is where the saved game GTA6.ttsv
    starts, so it was very likely opened from that save. A recording keeps the save's carry but not its table of
    level-saved values (LSAV, tc_cast_level_saves_*), which loading a save installs; replayed, the cast starts without
    them. Installing GTA6.ttsv's table before replaying brings Ed's largest error down from 29.7 to 12.2 units but
    doesn't make it exact (the save was likely written again later in that run), so this is the likely cause, not a
    proven one. A fix: record the level-saved table with each segment, and replay with it. Other causes of the flakiness
    the user noticed are not looked into yet.
  * **Fixed (Claude, 2026-11-21), headless-verified, not yet seen in an app.** The user: "When Ed goes into a different
    level the replay breaks; control is handed back to the player ... Sometimes they drift." Found and fixed
    (docs/RECORDING.md "How it behaves"): (1) the Swift build's renderer cleared its playback at a segment's end and the
    same draw opened the replayed level's pending level as a normal one, under the player; (2) the level-saved table
    is now recorded per segment and put back before its viewer (tc_replay_prepare): in the app, runs from NEW GAME or a
    save replayed on whatever table the app held; (3) the game menu opened from photo mode recorded a nested pause
    door, applied twice; (4) doors were applied before the frontend's draw instead of after it, and frames the run
    didn't draw got the frontend's list: both reach the camera's sight; (5) a paused playback's camera wrote the
    scripts' eye, the camera record and the game menu's drift clock into the game. Dialogues and pictures are ended by
    the recorded presses only (fresh Jump / Action / Shoot), so they end where the run's did once the above hold.
    Format version 2: older recordings are refused (listed, deletable). Of the user's 2026-11-21 runs, the cock01 one
    that drifted at frame 0 (it started from TESTER.ttsv) had Ed exact throughout with that save's table installed by
    hand; new recordings carry their own.

* Audit, late 2026-11-21 (Claude, a fresh session with no memory of the work; headless only, nothing changed in code).
  * **Gate:** `make -C core checkall` all ok on 7afcd15 (72 s).
  * **Your two recordings of the day on this build:** 2026-11-21_140656 (sud0) drifts at 0.2 s, expected: its level
    data was re-exported after it. 2026-11-21_145138 (north; no notes mention it) drifts at 4.4 s on the eye with
    unchanged data. Recorded on f1d695f-dirty, before the camera commit 7afcd15, so an expected drift, not a proven
    determinism bug. To make sure, record one short run on this build and `replay check` it.
  * **What that north run did:** free-fly, Ed dropped at (438.9, 55.9, -60.7), off the edge, killed at z -105 by the
    World perso WNorth2 (B60), cover, respawn, then held 3.7 s in B79 (a get-up, st283 -> st286) before control.
    Reproduced with the probe (`probe north place 438.93 55.85 -60.71 ... stick 0 1`). It is the World's own
    scripts, so not called a bug. Seen on the way: (a) during the cover Ed keeps falling and lands on the pit floor
    at z -278 (hidden, alpha 0): harmless but wasted; (b) he is invisible (alpha 0) for the reveal's first second;
    (c) the probe's `forced_by` keeps the last forcer after a release (WNorth2 here, perso 107 after cavedoc's
    flame): probably the field's meaning, not a bug, but it makes "is Ed held?" hard to read.
  * **Damage that works headless:** cavedoc's flame jet DAV_CracheFeu2 hurts Ed once (5 -> 4), knocks him back,
    blinks, and its next burst does not hit him again. Death zones kill (north above). docs/STATUS.md's "Dying" row
    ("lava and deadly water do not kill") predates the material handling in docs/ENGINE.md (0x10 deadly, 0x400
    lava) and is probably stale: lava itself not tested this time.
  * **Skipped primitives after 6 s of NEW GAME** (`probe -n LEVEL run 6 skipped`): sud0, north, cavedoc, marmite:
    FUNC 133, PROC 282 once each; cock01 + PROC 165; pyramide + PROC 165, PROC 182. carota: PROC 126/127/128 (perso
    lights, docs/ENGINE.md: skipped, visual only) ~1800 times in 6 s. Its glowing persos show no light; cheap to
    keep skipping but the most-hit gap in the scripts. FUNC 133, PROC 165/182/282 not looked up.

* 2026-11-22 (Claude; headless only, nothing seen in the app):
  * **Lava kills now (COND 59, TouchingObject).** It was a stub returning false: Ed's scripts test the touched
    obstacle's collide identifier with it 55 times (0x400 lava, 0x10 deadly, 0x20 special ground, 0x100 thrown ...).
    Ported with the static triangles' identifiers (.ttai FCID) and the perso primitives' (docs/DECOMP.md). Headless:
    dropped on cavedoc's lava, Ed dies at once (B14, state 294, hp 0), as his R0 / R15 say (SetHitPoints(Me, 0)).
    Not checked: marmite's special ground (0x20, 64 triangles; ~20 of his behaviours use it), thrown (0x100), skymap's
    acid (0x14). Re-export needed (done in place on this machine: the install will skip the levels).
  * **forcecheck FAIL (new, expected): BigBoss perso 66 (HEG_ActiveEdCombatFinal)** "keeps" Ed: set down in front
    of it with none of the final fight set up, he drops ~160 onto the arena's lava (0x480) and now burns; the port's
    restart (keeps the level, the exe reloads it) puts him back in front of 66, which takes him again to the level
    start in B102, waiting for a start sequence that already ran. A gap of the restart model reached by the check's
    artificial approach; left red, not hidden. Was passing only because lava did nothing.
  * **Crazy City** (the user: "a bunch of neighbourhoods", more flair, persos messing about): crazycity.py, four
    districts round Crazy Town (docs/SE.md "Crazy City"). Headless: 1,748 drops across them land on their floors;
    walks from the town into each; the lighthouse (to 25.4), the fire tower (32.8) and the building site climbed by
    a camera-steered probe. The bar's barman borrowed for it plays one frame (a statue).

* Audit and water, 2026-12-19 (Claude; headless and code reading only, nothing seen in the app).
  * **Fixed: a NaN stored as an integer** (`as_int`, core/src/tc_ai.c). A primitive the port does not model returns NaN
    (FUNC's default), and every level's World stores FUNC 133's into an integer dsgvar at 60 s of play. In C that
    conversion is undefined: ARM gave 0, x86 gives INT32_MIN. Now NaN is 0 and floats beyond int32 saturate, which is
    what ARM gave, so the recordings still replay (the keeper: all held segments exact). FUNC 133 itself is still
    skipped (docs/ENGINE.md has what it stores; no script reads it). Port it just before the next keeper is chosen: the
    replay's cast hash covers dsgvars, so the value would drift every existing recording.
  * **Fixed: viewcheck read an uninitialised recorder** (core/tests/viewcheck.c: two viewer descriptions never set
    `recorder`; the normal build passed by luck, AddressSanitizer crashed in tc_rec_begin). Every description there is
    zero-initialised now. The whole gate under ASan + UBSan finds nothing else in the core.
  * **Open: replays are exact only between builds compiled alike.** The keeper drifts on every held segment (last
    float digits first) when the compiler's libm call rewriting is off (`-fno-builtin`), and under ASan: clang pairs a
    sinf and a cosf of one angle into Apple's `__sincosf_stret`, which rounds differently. Which pairs it merges depends
    on inlining, so an unrelated edit can shift results, and Mac against Linux cannot match (docs/RECORDING.md). The
    fix is the core's own trig (sinf, cosf, atan2f, acosf, asinf, atanf, tanf, expf, logf, powf; vendored float
    versions), called so the compiler cannot rewrite them. It changes every float result: do it right before a new
    keeper is chosen, with FUNC 133.
  * **Fixed (the user asked, 2026-12-19): the ripples round Ed in water** (the user: "the particles he should be leaving
    with his feet after he gets out of the water don't appear"). Ed's level-start behaviour (B63) calls `Mode291(2)`,
    and nothing in his scripts turns it off; the port left PROC 291 / 292 out as "visual". Now ported
    (core/src/tc_viewer_ripples.c; docs/ENGINE.md "Mode291 / 292"): while his feet's water point is in and his head's
    out, a ring is put on the surface every 700 ms when still, 200 ms swimming, 100 ms fast; each grows and fades over
    1.5 s, drawn with the fix's own ring texture (Effects/TirBulle_anu, read from the level's .gpt). Not game state:
    replays unchanged. Seen in the app (shots, 2026-12-19): sud0's river and cavedoc's pool, round him at rest and in a
    trail behind him; on the Special Edition's bright yellow river the faint white ring hardly shows. The afterimage
    came next (the entry below).
  * **Fixed (the user asked, 2026-12-19): the afterimage** (Mode291(1), GAM_004149f0; docs/ENGINE.md "Mode291 /
    292"): copies of Ed's parts as posed, left behind him and fading, 0.769 of his alpha halved each tick over 6
    ticks (core/src/tc_viewer_afterimage.c). His scripts turn it on for the side-step (B86, 0.5 s), jumps and attacks
    and his falling reflex R33, about 20 behaviours and 2 reflexes, and off on leaving them (dsg11 keeps whether it is
    on). Seen in the app: the side-step's trail in sud0. Port choices: stepped with the game's ticks (the exe: per
    drawn frame), its fade eased across the tick; no 4-perso cap; one LOD (the exe draws the copies at the farthest);
    copies only of what is drawn (none in first person). Not game state: the camera's sight and the recordings' draw
    hash leave the copies out (TC_FLAG_AFTERIMAGE). The user saw a faded Ed in the chat with XYZ at cavedoc's start
    (retail): the falling reflex R33 turns it on and the behaviour XYZ forces him into (B42) never turns it off, so it
    stays on through the walk the chat makes him do; not reproduced headless (a fresh cavedoc start never turns it on).
    If the original shows no trail there, that is the next thing to look at.
  * **Fixed (2026-12-19, my own regression of the same day): PROC 25, 26, 32, 33 and 105-108 fell into the 291 / 292
    case** once the ripples gave it a body, so any of them called with 1 or 2 turned the afterimage or the ripples off.
    Their no-op case stands apart again (tc_ai.c).
  * **Fixed (the user asked, 2026-12-19): Ed swims with his swim states' body.** Underwater swimming (card type 1,
    core/src/tc_mec_perso.c swim_move) moved him with tc_player's upright capsule, its bottom at his origin. The exe's
    type 1 integrator collides and moves with the state's ZDM spheres, as flight does (docs/NOTES.md "Swimming and
    water, decoded with types": MEC_004be1bd, flags 0x10). Ed's swim states (6, 7, 8, 21, 24; not the surface ones,
    5 / 18 / 19, card type 7) carry the standing spheres 0.69 lower: his origin is at his hips. Now they are posed with
    the swim frame (tc_mec_swim_model_axes) and swept as the flight's. Headless: in sud0's river, diving head first
    (pitch 160 deg), the origin stops 1.4 above the bed instead of on it, where his head went about 1.5 into the bed.
    Resting in cavedoc's pool he stays 0.78 higher. Eight walks and dives in cavedoc's pool give the same behaviours
    as before. The posed move also respawns him 20 below the level, as every other mover does (tc_player's
    did it for him before; a first version of this fix let him fall forever through the void outside cavedoc's cave). Not read:
    whether the exe keeps the response's velocity after a hit underwater (the flight's FUN_004c3dc3 rule), and
    FUN_004a98a0 re-reading the swim angles after one. Replays: the keeper's two held segments where Ed swims (2, 5)
    drift at his first frame in the water; they are out of the .keep, with the reason, until a new keeper. Not seen in
    the app: how a turn or a dive looks against a wall (the rotating spheres push him off it, as flight's do).
  * **Fixed (the user asked, 2026-12-19): the water effect under LIGHTING = PORT.** The wobble (GLIGLOU_00442ae0) ran
    inside `if (u.lighting == 0)` and the underwater tint only in game_light, so under PORT only the depth lift
    remained. Both shaders (Sources/OpenTonic/Shaders.metal, sdl/shaders/level.vert/.frag) now wobble under either
    option, and PORT gets the same tints on its light factor (port_water_tint: the default one added at the
    original's scale, the Special Edition's multiplied). Metal compiled (makeLibrary); the GLSL is read-checked only
    (no glslang on this Mac). Seen in the app (shots of a dive in sud0's river under both options, 2026-12-19): under
    PORT Ed and the river now take the depth's tint, a little brighter than under ORIGINAL, as PORT's light is; the
    wobble moves, so a still shot cannot show it.

## Bigger Areas of Improvement

These might not necessarily be called bugs, but rather more overarching issues with certain parts of the game. Also not including obvious ones, like implementing actual game mechanics, story progression, item collection etc. There's a lot to go still.

* Level Export Amendments: noticed some teleports not walking in sud0; walking into the cave that connects Doc's House, walking into his house... **(Teleports done 2026-10-29 (Claude), awaiting a playtest; needs a re-export: the sud0 walk-in passages, HEG_GenTransitionFade, into and around Doc's house, the tower and the ice; docs/PORTALS.md.)** There are also some moving / disappearing textures that are rendered and with collision, we can take these one by one; the first one is in sud0 right outside the Ski Slope portal to the left. Before rescuing Doc in the actual game the area is blocked off; it opens up afterwards. Would be good to keep it open for now as we're quite a ways off with implementing full game flow and mechanics.
  * **Done 2026-10-29 (Claude), awaiting a playtest; needs a re-export.** The wall across the river is static geometry, the sector `sctporte` (one object: 4 triangles, x -104..-101, y 39..51, z -6..9.3). `tools/ttre/level.py` leaves story-gate sectors out of the geometry and collision while `GATES_OPEN = True` (temporary; `STORY_GATES` lists them per level). Set it False and re-export to have the wall back. sud0's other gates (`sctporte1`, `sctporte2` by the dungeon door; `sctportedroite` / `sctportegauche`, the double door at (-161, -28)) are in the list too (user's request).

* Level Sectors (user, 2026-10-29; keep the game faithful): the original splits every level into sectors and always knows which one Ed (each perso) is in. The port has none: it stands in with sector bounding boxes, and that is what makes the ghost water, the Glacier Cocktail lake regression and the general water jank (water is looked up in the perso's current sector). The user's hunch: the game also only renders parts of a level, sector by sector, from each sector's lists of sectors to draw; that would be the game's own culling (docs/VITA.md step 2). To read: how the engine picks a perso's current sector (who sets SectorInfo +4) and which of the sector data's lists the renderer walks; then export sectors to the .ttlv / .ttai and track the current sector in the core. Unlocks faithful water, faithful visibility (fewer draws for the Celeron, the EEE PC and the Vita), and per-sector lights and fog later. **Constraint (user, 2026-10-29): keep a "Tonic Viewer" mode in the menu for exploring; it renders ALL sectors (with a disclaimer that swimming and water may be buggy there, unless that gets fixed anyway). So the sector split must not be baked into the .ttlv: export the sectors as data (membership and visibility lists) and let the core choose per mode; game mode draws by sector, Tonic Viewer draws everything.**
  * **Done 2026-10-30 (Claude), awaiting a playtest; needs the re-export (your next build does it).** Read from the exe (docs/NOTES.md "Sectors"): every frame a perso walks from its last position to its new one through the portal faces of its sector (FUN_00451670); after a teleport, the sector whose floor is straight below (FUN_00451240); the frame is drawn from the **camera's** sector with the sectors of its list (+0x4C, FUN_00451d80). Exported as data (.ttlv SECT: sectors, portals, lists, water, which triangles and persos belong where), the core chooses per mode. **K** in both builds cycles, all from Ed's sector: his sector and the sectors it sees, sky included (the default; the user's choice 2026-10-30: draw by Ed, not by the camera) / all sectors (the Tonic Viewer's view) / his sector alone (debug); the title bar names it. Water now goes through Ed's sector. Checked against the game's own data: every exported level perso's snapshot sector is found again by the lookup, Ed's tracked sector agrees with a fresh lookup on all but about one frame per crossing. Known edge case, faithful to the rule as read: a ledge whose floor ends at a portal (Land, into the pit at (163, 26)) can be walked off under the portal's lower edge, and Ed keeps the old sector until a teleport or respawn. The exe draws from its camera's sector (they differ on 0-9 % of frames, headless); the port from Ed's. Per-sector fog and lights: done 2026-10-30 (docs/NOTES.md "Lighting: the original's formula"; L compares with the old look).

* Integrating Cutscenes: this would be a fun bit of work that would involve some custom spawn-locations (we'll eventually need to add Tooling!! see next item)

* Tonic Tooling: we're building a game engine here. So a full editing suite for it would enable freedom in doing things such as: making the lake at the bottom of the Vegetable HQ teleport location swimmable (and adding some way to get back up, too!) In the original game you die by falling there, but it'd be cool to actually swim in it and climb back up. Many other such situations, but also giving way to creating whole new levels. I still want to see Tonic Trouble 2, and am also envisioning my own interactive action-adventure ideas in this engine. This admittedly big piece of work could make or break the project, so be very careful. But still...
  * **Design considerations written down 2026-11-01 (Claude), from our discussion:** docs/TOOLING.md (source -> cook -> runtime, glTF for assets + a JSON level file, scripts in a text form, a `.ttlv` -> glTF exporter first). Not started; the camera comes first (docs/NOTES.md "Next session: start here").

## Playtest interview (2026-11-11)

The user's answers on what the notes still called unseen ("awaiting playtest"). Anything marked so elsewhere in docs/ and
listed here as fine is seen: this section wins. Special Edition items were left out (parked).

**Seen and fine:** no Ed clone after a portal; ghost water gone; the Glacier Cocktail lake swims; drawing by sector with
its fog and lights; the story walls are open (to be handled as the game does once progress exists); cock01's ice.

**The queue** (the user's words, shortened; order is not priority):
1. **Water:** jumping in is mostly fine, wants polish. Ed still clips through the bottom of water bodies. The underwater
   camera sits too high and is hard to steer with.
2. **Walk-in passages (sud0):** work, but must not play the portals' transition animation: that is for portals only.
3. **Ledge hang:** rough: Ed hangs at odd angles, or clips instead of grabbing. Later.
4. **Decals:** Agent XYZ's poster still flickers in one small corner.
5. **Pickups:** some thermometers do not work (sud0, by the portal to the SE's sud0, where the tomato enemy is). The
   antidotes (the swirly ones) play the wrong sound. **(2026-11-17, Claude, headless):** that thermometer is the tomato
   HEG_TomLut's reward: it hides it and drops it where it dies (PROC 27); the removal guard kept it frozen in view.
   Fixed (docs/ENGINE.md "Ed's damage and life"); whether the tomato reaches the ground in play is not checked.
6. **Levers and machines:** most levers work. **The lever and machine persos turn to face Ed, instead of Ed taking his
   place at them.** **(2026-11-17, Claude, headless):** no lever, machine, button or grille turns itself in its scripts:
   Ed's walk into place (ChangeStateByDirection, META 12) only knew the arches, so he stood still and then swung round
   at once (TurnTowardPoint), the camera with him. Ported as read; Ed now walks (or steps back) into place first. Missing: the platforms on sud0's way to the north plain, pushing the boulders there, cavedoc's
   popcorn machine (its puzzle).
7. **Dying:** in some pits Ed still hits the bottom; some pits do not work; after a respawn he is shown falling for about
   half a second; lava and deadly water do not kill him.
8. **Lifts and platforms:** most work. Sometimes one disappears mid-path. Ed flying clips through moving platforms.
   **(2026-11-16, Claude, headless):** the disappearing ones read so far do it by script: cavedoc's BEM_PFQuiSeDesagrege
   ("the platform that falls apart") fade 0.75 s after Ed lands, and at once whenever his origin is below theirs (reflex
   0); the guide BNE_PFGuide fades at its way's end; north's KEV_Plate_Forme_Bonheur fade 30 s after he stands on one at
   its end, 28 s in its B4, and 5 s into the second one's last run (B3). What was broken: InPersoContext procedures
   never ran (docs/ENGINE.md "InPersoContext and the procedures"): they now detach Ed before fading, and cavedoc's
   toasters slow the guide (3 while one shoots, 10 after). If one still vanishes mid-path, a recording (F9 at the
   moment) would say which. **Later that day:** the mid-path vanishing found: the draw culled a moving perso by its
   snapshot sector (cavedoc's guide gone after 40 s, crossing into sector 90); now its live sector. And scripted fades
   are drawn now (docs/ENGINE.md "Transparency and display").
   * **2026-11-14 (Claude), awaiting a playtest:** flight now collides as the exe's does, with his flight body's spheres
     against the persos too (docs/ENGINE.md "Flight: collision, the tornados, LeCanyon's wings"). Headless: he stops at
     sud0's arena block instead of gliding through it. His body in flight is bigger than the old capsule (r 1.2 at his
     origin): tight gaps he flew through before may stop him now, as in the original.
9. **Pushed things:** cavedoc's crate moves but does not start the machine (a story gate?). marmite's boxes fly off one
   way when hit, without colliding.
10. **Enemies:** bare: no proper sounds or collision. They can be killed and they hurt Ed.
11. **Shooting:** rough. Aiming in first person does not tilt the blowpipe up or down. No shot leaves while one is in
    the air (what the exe does there is to be read).
    * **2026-11-14 (Claude), awaiting a playtest:** the bee leaves from Ed's blowpipe at his animation's launch frame (about
      a quarter second into the shot, as the exe; before: at once, from a guessed mouth), along the blowpipe: in flight
      along his flight path. In first person the look's pitch tilts it (port: the original's stick mode pitches his upper
      body). docs/ENGINE.md "Launching generated objects".
12. **Stick attacks:** hit, with no sound from Ed or the enemy and no other feedback.
13. **Cast sounds:** many still unheard. A script sometimes loops a laugh (cavedoc: fighting the corn, near the popcorn
    puzzle; probably Doc's robot's).
    * **2026-11-14 (Claude), awaiting a playtest; needs the re-export your next build does:** every sound is now placed in
      3D as the original's engine does (docs/ENGINE.md "3D sound"): distance falloff with the exe's own rolloffs, stereo
      pan from the camera, sector muting, and a perso's own sounds stopping when it is deactivated. The 30-unit cut is
      gone, so far-off persos with long rolloffs are heard now; the laugh is either placed and quieter, or still loops (then
      it is the script, not the mixer). Later the same day: the mixer's own levels (sounds about 12 dB quieter against the
      music), the pitch spread, Dolby Surround (J), and persos with no known sector muted. The likely laugh: the popcorn
      persos' idle loop plays `20_rv05` three times a cycle, in the game's own data (docs/ENGINE.md "3D sound"); not heard.
    * **The user, the same day: still there (recording 2026-11-14_125856), and sud0 louder.** The real cause, found in that
      recording: `FRB_PopcornAnim` is a 3-second scene (FRB_PopCinema activates it, then deactivates it); the removal
      guard kept it as a frozen prop that went on laughing. Fixed: a guard prop makes no sound of its own (docs/ENGINE.md
      "3D sound"). The recording replayed headless: its 13 laughs as a prop are gone, the 5 during the scene stay.
    * **The user again: the laugh must not play at all; in the original the popcorn's shot starts the popping.** The real
      cause: the level banks' events were mapped by the wrong id (docs/ENGINE.md "3D sound"): the popcorn's click played
      Bnk_20's rv05 (the laugh) and its pops were dropped. Fixed in tools/ttre/sfx.py; needs the re-export.
14. **Hint scenes:** only bar is reliable. spynorth sometimes. pharmmap, pyr_fou and mammyon can be started with effort
    but skip to the level without the line. SpyCarota can leave Ed stuck: Agent XYZ is up on the ledge, out of reach
    (once it started from below).
    * **Traced and fixed 2026-11-16 (Claude), awaiting a playtest; needs the re-export your next build does.** One cause
      for all five: on Linux the exporter never found their dialogues. tools/ttre/speech.py looked for
      `<level>/<level>.bls`, and the install spells them `SpyCarota/Spycarota.bls`, `pharmmap/Pharmmap.bls`,
      `mammyon/Mammyon.bls`, `pyr_fou/Pyr_fou.bls`, `spynorth/Spynorth.bls`; only `bar/bar.bls` matched (macOS doesn't
      mind case). Without their SPCH: no prompt (the panel needs a dialogue), no line, no arrival (Ed began at his own
      data place: mammyon 66 off the mammoth, pharmmap 15.5 off the pharmacist, SpyCarota under XYZ's ledge), and the
      speaker's scripts still ran on a blind Action within reach, so "sometimes" it went to the next level without the
      line. In SpyCarota XYZ then waits in his empty B9 for the scene's Ed, and the port's way out of that waits for the
      line that never came: the softlock. Now found in any case (sna.find_file). Checked headless on a fresh export:
      viewcheck `hint_scenes_scenario` walks Ed from his arrival to each speaker (mammyon 5.5 s, the rest under 1 s), the
      prompt shows, Action, the line, Jump, and the right next level, in all five.
15. **The follow camera** (answered later the same day): fine, faithful down to the original's quirks (stuck behind walls
    in caves, centring behind Ed oddly). **It clipped into characters and showed their insides** (Suzy, the tomatoes,
    Grogh's henchmen). **Changed 2026-11-11 (Claude), not seen in the app:** the characters Ed does not collide with can
    stand in him, and the sight ray then started inside them; the eye now goes beyond such a character, at once
    (tc_viewer.c `camera_sight`, tc_cam.c). A scratch probe on sud0's boxers: the eye inside a character on 40 of 600
    frames before, 10 after (one boxer), 1 -> 0 (the other). The bar's walk in camcheck changes too (Ed hidden on 518
    frames, was 963). Recordings made before will not replay the same.
16. **The ski camera:** still odd. The original demos' camera looked more faithful, but sat too far behind Ed (why is
    open: the field of view, the aspect, the physics).

## cavedoc playtest (2026-11-11, later; the user on Linux, no powers set in the debug menu)

**2026-11-13, the user:** cavedoc can be played to its end, but the cutscene that should follow beating the robot
(FRB_RoBneus) never starts. Open: not traced yet (its B11 gives power 7 through Ed's B76, below; what should start the
cutscene after that is not read).
  * **Traced and fixed 2026-11-13 (Claude), awaiting a playtest; needs the re-export your next build does.** The cutscene
    is cavedoc's Doc (BEM_Doc, FRB_DocCave, 105). The last door (BEM_PorteDeFinDoc, 25) starts it once the lever by the
    cage (SDO_OuvrePorte, 186) is pulled: it holds Ed, opens, and forces Doc out (B5, then B3). Doc walks out under the
    fixed shot, his cage fades, he comes to Ed, says his line, then the cover and sud0 before his house
    (ChangeMapAtPosition: heg_positionedcavedocdevantdoc). Doc was never in the port's cast: his script changes level
    (PROC 29), and the exporter left every such perso out. He runs now (docs/PORTALS.md "Level changers"); the door may
    hold Ed. Checked headless from the lever on (portalcheck: sud0 at 20.3 s); not checked: the robot fight leading to
    the lever.

The debug menu works. With it the user played cavedoc from no powers: Suzy's line, through the level, the robot fight.
Reported: (a) Ed does not get the power at the end of the boss fight; (b) the crate puzzle does not trigger; (c) the
popcorn machine never starts; (d) the corn cob's shots never rebound from the targets, they go through.

**Changed the same day (Claude), headless only, needs a reinstall (the levels re-export):**
- **Perso references in dsgvars were dead in every level.** A level designer's perso dsgvar (type 10) holds the
  perso's SuperObject in the snapshot; the exporter wrote that pointer raw and the core reads a perso id there, so it
  named no one (tc_ai.c dsg_get says as much). Now ai.perso_dsg_block writes the id the scripts' perso nodes use
  (the SuperObject's +4 is the perso). cavedoc alone has 42: the crate's snap marker BEM_RecaleCaisse and its
  reset BEM_RemetCaissePositionOrigine (their crate), the falling platforms' chain (BEM_PFDes1-8), the toaster
  cameras' toasters, the rock generators, the chameleon mine. **(b), and so (c):** the crate pushed within 2 of the
  marker is now snapped into place (crate B0 -> B2); JET_AReparer, on Action, gives Super Ed only while the crate is
  in its B2 (scratch probe: before, the marker stayed in B1 for good). Other levels: same kind of fix, unseen.
- **(a)** cavedoc's robot FRB_RoBneus gives power 7 in its B11, after it ends Ed's Super Ed (his dsg15 := 0), sends him
  to take it (forces his B76, which sets his dsg58 = 1) and waits for that. cast.py kept it off Ed (MAY_FORCE_MAIN),
  so it waited for good. Now allowed (MAY_FORCE_MAIN_MODELS). Probe, from powers 0, the robot beaten: Ed's B76,
  dsg58 = 1, **powers 0x7** 6.75 s later, Ed back in his play behaviour (B87).
- Also allowed: `grille` (the popcorn grille: Super Ed holding Action in its zone works it) and `mais` (the corn cob:
  its intro and end hold Ed and let him go, as the robot's). Not seen working: no probe for either.

- **Elsewhere, from the same dsgvar fix (headless, unseen):** sud0's HEG_PlateFormeTour01-03 (the platforms on the way
  to the north plain: queue item 6, "missing") now move in movecheck (99 / 7 / 82 % of frames; were still). The
  `grille` persos are on Land (SDO_GrilleDebut, SDO_GrilleGrotteD1 / D2) and north (ARG_GrilleTour) too: they now may
  take Ed, with Super Ed. **Unexplained:** pyramide's walker 335 (YAS_Actor2, the false teeth) walked 35 in movecheck
  and now stands; movecheck visits 4 more pyramide persos first (318-321) in the same run, so it may be the order. Watch it.
- **Gate:** `make -C core checkall`'s checks, run on a full re-export (scratch) and on a clean export of the commit
  before, all pass on both; viewcheck, camcheck, replaycheck and debugcheck print the same. castcheck now starts each
  lever / machine visit from a fresh level: a grille visited first left Ed in B69, and Land's popcorn machine (54) then
  never took him, so its Super Ed check silently dropped out.

**Open:**
- **(d) The corn's rebound: prototype fix, same day (Claude), headless.** The targets (glac_cible, JET_CibleSalleMais) carry
  the 0x8000 zone; Ed, the corn, the robot and the duck carry 0x1 (the kernel bursts on them). The cause: the target's
  own R0 notices the kernel first and goes to its hit state (B1, state 4), whose zones are off, and the port applied
  that at once, so the kernel's test the same tick found no zone and it flew on. The exe applies a script's state
  change after every AI of the frame has run, so all of them see the zones of the state the frame began in. Port:
  tc_ai_perso.zone_state, set by the cast for every actor and Ed at the start of each tick (tc_cast.c begin_step);
  tc_ai.c zde_zone reads it. Probe: Ed 1.8 behind target 63, a kernel from the corn: before, it passed 0.27 from the
  zone's centre and flew through; now it turns back at 1.66 and flies past the corn. **Not shown:** the corn losing a
  hit point (the probe could not stage the fight: the corn never moves sideways to line up with Ed, its B1
  SetMoveDirection under mode 12 leaves it in place, and teleported Ed lands at z -3, so most shots aim into the floor).
  The general rule holds for every ZDE test (shots, stick hits, pickups): the whole gate prints the same.
- **(d) again, 2026-11-14 (the user: "the kernels clip through the corn after ricocheting off the targets").** Staged
  headless (scratch probe: Ed on the ledge before target 64, stepping back along the line of fire when the kernel
  leaves; the corn held where it fired from): the kernel hits the target, turns back along its path and flies through
  the corn's origin, 0.00 away, without bursting, and the corn keeps its 6 hit points. Why: the corn's only ZDE zone
  (type 0x1) is a box 0.79-3.01 above its origin (its body is drawn 0.42-3.5 above it), and the kernel (a 0.31 sphere)
  starts at the corn's origin (`META_SpawnInState_0049f190` -> `GAM_Always_004259a0` at the corn's world matrix), so
  its way back runs under the box. The exe's ZDE test poses zones with the perso's world matrix too (`GAM_ZdxStuff_0041fe60`,
  not the module path), and the distances the kernel aims with are signed, as ported (`AI_00491ba0` / `AI_00491ab0`).
  So the exe must start or move the instance somewhere not read yet: the same gap as Ed's own shots, which the port
  starts at his mouth (tc_cast.c TC_CAST_SHOT_HEIGHT: "offset not found"). Next: find where the exe puts a spawned
  instance (`GAM_Objinit_004197c0` mode 6 and the 3dData init it calls; or under the emulator). **Found and fixed the
  same day:** the instance waits inactive and the corn's shooting animation launches it from its mouth channel
  (docs/ENGINE.md "Launching generated objects"); probe: the returning kernel bursts on the corn, 6 -> 4 hit points.
  Also seen:
  with Ed one step aside the corn slides to line up with him again before the kernel is back, so the kernel misses it
  by 2-4 units whatever the zones (as the exe would: the corn's B1 runs while the kernel flies).
- **The corn does not move** (found on the way, open): B1 slides it along x to line up with Ed (SetMoveDirection,
  SetMechMode12, its card) and it stays put; then it never shoots unless Ed walks into its line himself.
- **Was (d):** the rebound is the kernel's (BNE_GrainMais, STH_tir_mais, spawned by the corn): its R0 sends it back
  along its path (B1) when its ZDE zone 1 meets a ZDE zone of type mask 0x8000
  (Cond_CollidePersoZDENoWithTypeZDE); the corn's R0 takes 1 hit point when a kernel's family touches it. To read:
  which persos carry 0x8000 zones (the targets? Ed's stick?) and why the port's test never fires.
- **The allow list itself.** cavedoc has 17 kinds of persos that force Ed; 7 may (after today). Allowing them all
  (tried on a scratch export) holds Ed for good at the spies (espion, MAD_EspionCanard: the hint conversations), as
  feared when the list was made. Still kept off: the cage lift (ascens), Doc's end door (doc_porte), Doc (docfou), the
  mines (glac_mine), the popcorn cutscene (FRB_PopCine), MAD_GenEdContent, the inventory and thermometer explainers
  (genplainesud). Each needs its own look; castcheck finds pit markers and levers by the same flag, so it must learn
  another way before the list grows much. **2026-11-17:** a rule read from the scripts lets in every perso whose forces
  on Ed all hand him back (cast.py SAFE_MAIN_FORCES; docs/ENGINE.md "Ed's damage and life"): the explainers, the
  signposts, the buttons, the mines, MAD_GenEdContent, the cage lift and the popcorn cutscene among them; the spies and
  Suzy (their talk reflex R21) stay off. castcheck now tells the pit markers by their force into B60.

## Totalski (2026-11-11, late; the user: start text, the finish animations; begin with no powers)

**Changed (Claude), headless only; needs a reinstall (Totalski and skymap re-export):**
- **No powers at the game's start.** A fresh run that starts at retail Totalski (picked, or after the intro movie)
  starts with powers 0 (tc_viewer.c, after `arrive`); every other fresh start keeps them all on, and a level change
  carries them. Checked: Totalski 0, sud0 / cavedoc 0xFFFF, SE Totalski 0xFFFF.
- **The finish runs as in the game.** The chain, read from the scripts: the finish gates (genski: SYM_Gen_Arrivee
  "next", NBD_Arrivee_Et_Retry "retry", box zones across the run) set the fix Ed's dsg148 = 3 and the skier's
  arrival waypoints (dsg35 / 36) and next / retry (dsg40); Totalski's World (WSki) R0, while its dsg25 = 1 (set by
  "press Jump to start"), runs the race clock and on dsg148 = 3 forces the skier's B19. Two port faults broke it:
  `genski` was kept off the player (cast.py MAY_FORCE_MAIN: now allowed), and the fix Ed was a pure alias of the
  skier, so his dsgvars (148 the stage, 149 the best time, 150) went to the skier, who has fewer, and were lost. Now
  the fix Ed is exported as a ghost with his own dsgvars and the alias sends dsgvar access there (tc_ai.h
  alias_dsg; hit points and position still the skier's). Probe, the skier slid through the retry gate: B19 at 11.6 s,
  **B13 state 321 (stepping off), B14 state 298 for 5.6 s (likely the animation the demo shows near its end)**, B18
  state 319, B7 the walk-in (228) to the arch, back at the top. Through the "next" gate it should go on to sud0: not
  probed. The gate's checks print the same.

**Open:**
- **The start text and the clock.** "Press 'Jump' to start" is game.dsb's TXTTOTALSKI; NBD_PRESSZTOSTART blinks two
  strings (Proc_DisplayString, T30 0x31 and 0x250, every 300 ms) and World draws the run time and best time
  (Proc_DisplayChrono, T30 0x5 / 0x6). T30's numbers do not index game.dsb's strings in file order: the table is to
  read. Then the core keeps HUD text slots (ClearText clears one) and both frontends draw them in the game's font.
- skymap has the same genski persos: unprobed.

## Sound effects gone silent, music playing on (2026-11-15; the user on Linux)

**Fixed (Claude), headless only; awaiting a playtest.**
- **Cause.** The SDL build's first 3D sound mixer (f823c36) gave each voice its own SDL stream and freed a finished
  one-shot once SDL said the stream held nothing more. A resampling stream that is never flushed keeps its last few
  frames (56 bytes here), and every sound resamples (22050 Hz files, a 48000 Hz device), so no one-shot ever gave its
  voice back: the 65th sound of a level, and all after it, speech included, was not played. A level change freed
  them, for 64 more. The Mac build was not affected (its own mixer).
- **Fix.** The mixer is the core's now (`tc_mixer.h`: the 64 voices, gains, pitch steps, saturation, the Dolby encoder
  on the summed rear), rendered into one stream; a voice ends when its last sample is rendered. soundcheck runs it
  (a thousand one-shots in turn, the 65th at once, loops and their stops, pitch, Dolby). Also: all voices busy is
  logged once a level; a device or an events.tsv that could not be opened is tried again at the next level.

**Open:**
- **Dolby on, a loud sound a little to one side and ahead (fixed 2026-11-15, Claude; the user's choice; headless
  only).** The original's own fault, read at `WAVMWSVR.DLL` 0x1000d4f7 (docs/ENGINE.md "Dolby Surround"): the front
  gains are 16-bit words for a signed `pmulhw`, and v x (pan or 128 - pan) x (128 - dolby) >> 5 passes 32767 once the
  two factors' product is over 8322 at full volume (centred and dead ahead is 8192: just under). The word then reads
  negative: that side plays at up to full level with its phase turned. The port did the same sum; it now holds the
  word at 32767 (DECOMP.md "Where the port is not the exe", 13).
- **Loops that kept a voice for nothing (fixed 2026-11-15, Claude; headless only).** (a) Ed had two emitter names: his
  own sounds said "the main actor", another perso's script naming him said his id (and his own script naming the fix
  Ed's alias said that), so a loop started under one name was neither found again nor stopped under the other. One
  name now (`tc_cast_sound_emitter`). (b) A sound from no perso of the level, or from a ghost in a level with sectors,
  has volume 0 for good: `tc_viewer_sound_mix` now says not to start it (`tc_cast_sound_lost`). A loop on a perso
  that is merely out of earshot or behind a muted sector still runs on unheard and comes back, as the exe's.
- **"Still silent after closing and loading the game again"**: not reproduced as a fault of its own. Headless, with Ed
  standing still, the old build's 64 voices were gone after 115 s in cavedoc, 40 s in sud0, 25 s in Land (355 of
  Land's 402 sounds in two minutes are out of earshot and took a voice all the same); walking adds two or three
  footsteps a second. Each load gave 64 more, so the sounds would come back for under a minute and go again. Nothing
  about sound is kept between runs but the Dolby option (off in the user's options.cfg).
- **Sfx.swift** still has its own Mixer (the same design); it could take the core's.

## The night of 2026-12-10: north and Glacier Cocktail to the end (Claude)

The user: "some targets that don't work, some puzzles that get stuck". All of it awaits a playtest; "app" means looked at in
pictures of the running macOS app, the rest is headless. The scenarios are in core/tests/scenarios (`make storycheck`).

**Fixed:**
- **North's two far targets took no shot** (the ceiling's and the platform's): they count a hit only while Ed is in his own
  aim (B29), which the port's first person never put him in. docs/CAMERA.md. Ceiling target: app.
- **Shots went under the gunsight** by up to a unit; they go to what it covers now (**port**). App.
- **After a death, or between sub-maps, puzzles stayed as they were left** (north's platform gone for good, cock01's
  puzzles half done): the level restarts as the exe's does, from its own markers. docs/ENGINE.md "Restarts". A death and
  its restart: app.
- **cock01's boulder, and the others, did not roll** (card type 9). docs/ENGINE.md "Rolling stones". cock01's and
  cavedoc's: app.
- **cock01's skating guards stood still above the ice**: they fall to it and skate. App.
- **carota's spring stayed behind when its platform moved** (PROC 12 / 13). Headless only.
- **Fixtures were moved and placed by their family's cards** (doors, hives, targets): only persos with dynamics are now.
- **pyramide's mummy hall let Ed go at once** (COND 91). Headless only.
- **North's flying coin jumped 2.4 units as it set off** (docs/ENGINE.md, the type 7 sweep). App.

**Played to their end:** cock01's guard room (switch, guard, skaters, boulder, Ed free: app); north's ceiling target, far
platform with its restart, and the last stretch: the coin steered by eleven targets (85, 86, 88, 87, 89, 90, 91, 92, 94, 93,
95) and up the ledge at its end (the first hops: app); marmite's and pyramide's shooting galleries; Land's turntable; cavedoc's
corn fight and the arch behind it; carota's spring. sud0's two drawbridge targets move their bridge.

**Open:**
- **The coin stops short of its goal by targets 94 and 93** (1.3 and about 1.9 units; its script wants 1): its sphere rests on
  the rock, so its flying state never ends. The next target still moves it on. Whether the original does the same is not
  known: the sweep is the exe's as read.
- **LeCanyon's target 11** (158.8, 397.6, 113.8): no place found where Ed can stand with a clear line to it within 190
  units. 10, 12, 15 and 17 are hit from his platforms or ledges. How it is meant to be shot is not known.
- **BigBoss** was followed only as far as Grogh's tower chasing Ed; its four targets wait for the fight's stages.
- A cast perso riding another does not turn with it (`card_step` loses the carrier's turn).
- forcecheck's BigBoss 66, red since 2026-11-22, passes now, probably by the new restart; which change did it was not traced.

## Linux playtest up to Glacier Cocktail (2026-11-17; the user on the Celeron box)

The user: "a cromulent gameplay experience, most of the time"; all the way to Glacier Cocktail with very few noclips.
Reported: (a) the camera "sometimes clips weirdly or gets stuck behind walls"; (b) Vegetable HQ's (carota) moving
platforms "completely borked", especially going vertical ("look at scripts checking where Ed is"); (c) sud0's moving
platforms on the way to the north plain.

**Changed the same day (Claude), headless only, needs the re-export your next build does (done in place here):**
- **(b) the guided platform** (IVP_plate_forme1): it moves only while `StandingOnPerso(Ed)` is itself and Ed is within
  1.3 of its centre (`DistanceXY`, its R0). Its states show different collision objects on one channel (0 in state 1,
  2 in state 0) and the port keyed Ed's carrier by object: each state change (it changes state as soon as it sees him)
  dropped him, he slid off its centre as it went down, and it stalled for good. The carrier is the channel now, as the
  exe's reparenting (docs/ENGINE.md "Moving collision, read"). Also: Ed's hurt state (246, no card: the electric arcs
  on its way hit him) let go of the carrier; the exe keeps the parent through a cardless state. Probe: it carries him
  58 units to its end, z +5.7 down to -23.3 and the climbs between.
- **(b) the steered platform** (IVP_Plate_forme_nourrie1): its Action forces Ed's B47 / B48 (he takes the helm, Left /
  Right turn it, Action / Jump / Shoot get off); its family was not allowed to force Ed, so Action walked him into the
  pit. Allowed (cast.py `leg_PFnouri`).
- **(c) sud0's tower slabs** (HEG_PlateFormeTour01-03, moved by the three levers HEG_BatonLevierTour01-03 with Super Ed:
  holding Left / Right slides the lever's slab): the levers and slabs worked, but **the slabs had no collision**: Ed
  fell through. Their only collision is a ZDR zone of their collide set, which the exe meets with Ed's body and the port
  never exported (docs/ENGINE.md "Moving collision, read": a misread of the exe, corrected). All 71 such persos have it
  now: also sud0's rising slab ZOR_LaDalle, Doc's tank, the frozen lake over the Pyrex pool (Ed walks on it until the
  Pyrex chameleon breaks it, as in the original), pyramide's sarcophagi, the targets, levers and popcorn machines.
  **Kept open (story gate):** the dungeon's bone door before the north plain's arch (ZOR_LaPorteEnOsDuDonjon: Super Ed
  from the bone popcorn machine beside it opens it); it stays walk-through until that is seen working
  (level.py `STORY_GATE_PERSOS`).
- **(a) the camera:** measured with camcheck's clipping audit (level geometry between Ed's head and the eye). The follow
  camera itself: 0 frames on every level walked. All of it came from **fixed shots**: (1) the fall's death shot (north's
  World, WNorth2 R0: a shot above the fall spot looking down) **stayed after the respawn**: the original reloads the
  level, the port respawns Ed and kept the shot, so the camera sat at the pit behind the walls (north walk: 490 frames).
  Fixed: a respawn puts the camera's variables back to the level's. (2) **cutscene reveals** while Ed walks off: north's
  flying guard taking off (KEV_ActiveGardeVolantEtCamera, 9 s), cock01's armour room (SLY_CamOriente_SalleGardeArmure).
  They hold Ed in the original (ForceBehaviour B15 + R4, released after); the port refuses most persos' holds (cast.py
  MAY_FORCE_MAIN), so Ed can walk away behind walls while the camera shows the scene. **Not changed: ask the user**
  whether these cutscenes should hold Ed (with a time-out so none can strand him). *2026-11-19: they hold him now (every
  perso may force Ed, docs/ARCHITECTURE.md stage 5), with no time-out; forcecheck reports any that keeps him.* Not found: any "weird clipping" of
  the follow camera; an F9 mark in a recording at the moment would say which.
- **Checks:** viewcheck `platforms_scenario` (both carota platforms, the slab and its lever, north's death camera): 4 of
  its 5 checks fail on the code before this change. Not seen in the app: all of it.

## Special Edition scripts, open (2026-12-11)

What works since the second day: docs/SE.md "The second day's work" and "Sounds"; docs/CAMERA.md "Cameras the scripts drive".
Checked headless; in the app only as pictures (a guard fight in LeCanyon and marmite, pyramide's switch, Land's opening; sud0's barge
Doc is drawn right, but his sequence never started there).
1. **To play in the app:** Land's opening (the camera on the guards dropping in), the guards (LeCanyon, marmite, Land, cock01: does the fight feel fair, are the pair camera and its
   transitions right), the SE's sounds, the barge Doc's whole sequence, the level changers (Land's end -> outro, the barge
   Doc -> sud0, cavedoc's Doc), pyramide's bath switch (`Gun_SwitchBaignoire`, never triggered in a check).
2. **Castcheck, known:** (2026-12-17: its sound count no longer counts persos that did not run that tick; SE Land's
   "replays sounds" was that miscount.) retail cock01 "Ed dies and comes back, and runs" fails outside the default gate.
   SE LeCanyon "no perso replays sounds" fails too (47 in 10 s, the limit 40): `CHR_Garde2emePilone`, a machine gun, one
   shot per firing state. His B59 fires whenever Ed is within 30 degrees of his front, at any distance (84 units at the
   start): the script's own. Not a replay; the limit left as it is.
3. **Not ported:** PROC 100 (the object in the barge Doc's hand), 37, META 38
   (cavedoc's shake), the camera's fine settings (PROC 163, 165, 170-173, 182 (read 2026-12-17: a 2 cm one-frame shake,
   docs/SE.md "Perso lights"), 184, 192), speech, SE Ed's B5 and
   dsg12 / 23 / 36 / 39 / 42, water splash particles. (The SE's music: done 2026-12-12, docs/SE.md "Music"; fonts:
   2026-12-11.) Persos' lights (126-128): ported 2026-12-17, docs/SE.md "Perso lights", not seen on screen.
4. **Totalski:** the persos may not touch Ed (`SE_HANDS_OFF`). Its run clock (`Proc_DisplayChrono`) ran all along but
   drew retail's strings 95 / 96; since 2026-12-11 the SE's text and font nodes are retail's by name (docs/SE.md "Texts and
   fonts"). Every text an SE script uses (95, 96, 97, 348) has a retail namesake (surveyed 2026-12-12): the 234 without
   one are its menus' and credits', which the port replaces. Still to do: a clock for the SSX courses.
7. **The inventory (F1, 2026-12-11):** not seen in the app. To check there: the Retail pages against the original (the
   icons' sizes and places stand in for its turning 3D persos), the SE's pages (a port: its 3D cabinet and globe are not
   ported), and that F12 for the controls suits (F1 was theirs). Which power is the stick (7?) is a guess.
5. **Retail Ed's COND 30** (36 uses: is the way clear) still answers no for him; it would change how he moves.
6. The SDL shader changes are uncompiled here (no glslangValidator).
8. **The SE's music (2026-12-12), not heard in the app.** To check there: themes change as Ed crosses rooms (carota from
   sctrepair03 on, LeCanyon, sud0), the seams between a theme's parts and between its intro and its loop, the ambiences
   under the music. Port choices to revisit: one crossing a frame (the exe walks every sector one move crossed), a teleport
   counts as a crossing, the level's Retail track plays until the first crossing (the original: silence), an ambience's
   level is its theme's (the volume event's own value unread). SDL's music.c / sfx.c changes are type-checked only.
9. **sud0's library lever (`ZOR_LevierBibliotek`, found 2026-12-17 by forcecheck, outside the gate):** grabbed from the
   south, Ed's META 12 walk to the stick point (the lever's north side) runs into a wall for 5 s; the port's 5 s cap then
   puts him there, but the lever's B3 has given up (TimeElapsed 5000) and gone back to B1, so his leaning is not read the
   first time. A second grab works, and Jump lets go. The port's META 12 picks forward / backward by side, as retail
   0x49f310 does (the SE's 0x4dbb90 picks by distance, but Ed's script is retail's). Not changed: the walk itself (a path
   round the lever) is the gap, and META 12 is playtested elsewhere. To check in the app first.
10. **sud0's lift to Doc's cave (`ZOR_LaDalle`), fixed headless 2026-12-17:** it started but Ed stayed up top (the
   user's recording 2026-12-17_173333: z -3.0 from 104 to 108 s while the camera sank). A still copy of the plate in an
   unlisted sector, made solid by the port's SE sector rule, held him; the shaft's light column then walled him in; and
   without the copy he rests 1-3 mm under the lift's zone. Fixes: docs/SE.md "Sectors" (lift shafts) and "Zones and the
   retail Ed". SE sud0 re-exported. Not seen in the app.
11. **cavedoc's cage lift (`BEM_CageQuiMonteEtDescend`, 8197), found headless 2026-12-17, not fixed:** Ed in its zone 1
   starts it (MoveLift z 17.7 -> 55.75 over 5 s; it forces Ed into a hold, B102), but it rises without him: he stays at
   z 14.57 and is back in play at 10 s. The cage's own floor (its PCOL, local z -3.12) is at 14.58, 2 cm over the
   shaft's static floor (tri 1120, z 14.56, wider than the cage: a real floor, not a still copy as in sud0), and the port
   keeps Ed on the static one instead of carrying him with the cage. Repro: `probe -d ../files/out/se/ttlv cavedoc run 2
   place 145.45 -63.79 18.2 run 4 show ed`. To read: how the exe picks the carrier when a moving perso's floor and a
   static one coincide, and whether a rising perso pushes Ed up (docs/ENGINE.md carriers). **The user's playtest
   (2026-12-17, the installed build): the cage did carry Ed, but near the top he fell through it.** So the headless
   placement above is not how he boards it; start from a recording of the real boarding.
   **2026-12-18, from the user's playtest recording (2026-12-18_071652, mark 3): two causes, both fixed headless.**
   (a) Ed rode 18 cm sunk in the cage floor: the port stepped him before his carrier (the cast in id order; the exe walks
   the tree, where the rider is the cage's child): riders now run right after their carrier (tc_cast_tick, `carried_by`), on SE levels only (on Retail's it moved
   accepted rides: the replay's retail sud0 and cavedoc drifted; the user's call).
   (b) Near the top his head met the hatch plates (`BEM_PlaquesAscen`, 8198): the cage's B0 turns them off
   (DeactivatePerso) on the way up and on again coming down, but they have no AI, are not in the cast, and the call did
   nothing. Now such a call reaches the perso's collision and drawing (`tc_ai_globals.activation_orders`). On the
   replay he rides level to the top (dz 3.11 throughout). No scenario yet; not seen in the app.
12. **cavedoc's robot (`BEM_RobotTheEnd`, 8213), the user's 12-18 playtest ("completely broken"), fixed headless:** its
   ZDD zones stayed where it was placed (the port inverted the placement once; the exe tests a zone in the perso's live
   matrix, GAM_ZoneContains_0041f210). Trapped on the slab (DalleCage's zone 1, B1) it never saw Super Ed in its zone 2,
   so it never ran (B3) and stayed in states that refuse its fall. Every perso's ZDD zones follow it now (Retail's too).
   Scenarios: se/cavedoc_robot_trapped.probe (fails on the old zones), se/cavedoc_robot.probe (the blow, the fall, the
   stick). Also, the SE's part zones (ZDE zones on moving parts: the robot's arm, carota's jaw, flame throwers, spikes,
   fans) were left out of the SE export: exported now (on a scratch export the robot's arm took a hit point from Ed;
   the other hazards not checked). Not seen in the app.
13. **Not fixed, from the same recording:** mark 2, SE cavedoc's arrival: Ed's B63 (dsg134 == 2) plays state 229 with
   flag 0x10000 and he slides 13 m down the slope for 5 s with no control (retail's perso 189 lets him go at once). Mark 1,
   retail sud0 after cavedoc: Doc (HEG_Doc) holds Ed in speech 7 for about 16 s on arrival. Marks 6-13 (SE sud0, SE
   carota, SpyCarota) not looked at yet.

**2026-12-11 change to Ed's family number (0 -> 1): reverted 2026-12-12.** It "fixed" something never playtested as broken,
and with it SE guards took two blows and then fell off their arch alive (SE LeCanyon: family 1 is its save points). Ed is
family 0 again, as he always was in the port. His impact stars (PROC 86) stay.

**2026-12-12, found in the user's playtest and fixed:** sud0's Suzy looped on her greeting for ever and held Ed (the game
locked). Cause: the 2026-12-11 Proc9 change (a resumed action keeps the value Proc9 left) applied that value on the frame
the action ends too; `Proc9(1)` before her second turn made its end a stop, and the script started over. Now the kept value
stands while the action runs only (tc_ai.c run_script, a port choice: the exe's handling of that frame is unread). The
guards' `Proc9(0)` is unaffected. Regression scenario: core/tests/scenarios/sud0_suzy.probe (storycheck). The gates had
passed with both bugs: nothing checked a talk scene nor a stick blow on a guard. An SE guard scenario is still missing
(storycheck reads retail levels only).

**Totalski's spring stars (2026-12-12): aimed, not seen in the app.** They land Ed on the ledge, on the speed-up
arrow, and (the last) on the arrow of the raised corridor over the hole (headless, docs/NOTES.md "Slope props"). Not
checked: a run at full speed into each star (probe places him on it).

**SSX course clock (2026-12-12): not seen in the app.** hudcheck runs it headless (SSX_Trick); the Swift and SDL records
are type-checked only (the SDL app does not build here: no glslangValidator).

**Crazy Town textures (user, 2026-12-12):** "a bunch still don't look proper". All 373 texture files resolve; what is wrong
is unknown: needs a screenshot.

**2026-12-11, fixed:** SE levels came out with no textures: exported to a scratch folder, then copied in; a level names its textures
relative to the folder it was written to. Always export to the final folder. custom.py now redoes an edit whose textures are missing.
