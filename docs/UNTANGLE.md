# core/ in December 2026: what it is, where it knots, what is left

Written 2026-12-19 by Claude, at the user's request: "modifications have become more like patches, causing surprising
changes ... I've become ever less familiar with it." This is the re-entry guide: read it first, then
docs/ARCHITECTURE.md (2026-11-18, the first untangling, whose stages 1-5 are done) for the long version.

Everything here was measured on the working tree of 2026-12-19 (commit 3b1dffd plus the uncommitted 12-18 work).
Nothing in core/ was changed to write it.

## 1. The shape, in one picture

```
your game files --> tools/ttre (Python converter) --> .ttlv / .ttai --> core/ (C11, no platform code) --> Swift/Metal app
                                                                                                    --> SDL3 app
```

Inside core/, from the bottom up (an arrow means "uses"):

```
  tc_viewer*  (presentation: camera, draw list, menus, debug menu, tapes)          11 files, ~4,600 lines
      |
  tc_game*    (one level being played: the tick, speech and scenes, HUD state,     3 files + tc_save.c
      |        level changes, the two stories, sounds)
      |
  tc_main     (the main character's slot: Ed's brain, or the car's)               tc_main.c, tc_brain.h
      |
  tc_cast     (every perso: who is awake, the walk in the exe's order, spawning,   tc_cast.c, tc_cast_mec.c
      |        moving sectors, lights, level-saved values)
      |
  tc_ai       (the script interpreter: one perso's behaviours, all primitives,     tc_ai.c (3,500 lines)
      |        and the game's shared state, tc_ai_globals)
      |
  tc_mec*, tc_collision, tc_obstacle, tc_sector   (physics, world, sectors)
      |
  tc_level    (reads the converter's files)
```

The game runs in 30 Hz ticks (the original's), and everything you see is blended between ticks at the screen's rate.
That split is sound. docs/ARCHITECTURE.md §1 has the full frame, and it is still accurate.

## 2. What changed in the architecture, and when

**2026-11-19: the first untangling, stages 1-5 of docs/ARCHITECTURE.md §4 (commit bf00a5a).**
1. **The probe** (core/tests/probe.c): a headless player you script ("place Ed here, press Action, watch this perso").
   Every investigation since has used it.
2. **The game left the viewer.** `tc_game` holds the rules (the tick, speech, scenes, level changes, saves), and
   `tc_viewer` only shows them. Before this, a rule like "who may talk" lived in a drawing file.
3. **One main character.** "Who is the player" had four answers: Ed's driver, the car, the skier's alias, and a
   chameleon. Now there is one place to ask (`tc_game_main`), and Ed and the car are both a *brain* (`tc_brain.h`).
   Not done: the car as a real cast perso.
4. **Each perso's own collision**, exported per perso instead of borrowed from the first of its family (the old bug
   where no tomato could be hit).
5. **No more allow-lists.** The converter used to keep 86 persos from touching Ed, to hide gaps. Now every perso may
   force him, as in the exe, and **forcecheck** fails the gate if one strands him.

**2026-11-20 to 12-18: features on top, no new architecture stage.** Fifteen commits, +6,400 lines in core/ (26,300 to
31,900) and +4,400 in the converter. The pieces that are new *kinds* of thing:

| what | where | in short |
|---|---|---|
| Restarts | tc_cast_restart, docs/ENGINE.md "Restarts" | a death or a sub-map change restarts the level from its markers, as the exe does, instead of only respawning Ed |
| Two stories | tc_game_story (tc_game.h) | Retail and SE progress kept side by side, each with its own powers, carried through portals |
| The scripts' cameras | tc_cine.c / .h | the exe's camera module (PROC 156-199). SE persos drive cameras directly; Retail asks the camera perso |
| Particles | tc_particles.c, tc_viewer_particles.c | snow, rain, spray, bubbles |
| Script-to-world orders | tc_ai_globals: sector_orders, surface_orders, activation_orders, light_calls | a primitive that changes the world leaves an order, and the cast carries it out later in the tick |
| Menus, inventory, saves, credits for both editions | tc_menu.c (+480 lines), tc_save.c | |
| Puzzles played to the end | core/tests/scenarios (14 Retail, 15 SE), `storycheck` | probe scripts with `expect` lines, in the gate |

## 3. Why it feels like patches: six knots

The knots are not random. Most fixes since 11-20 came the same way: a playtest recording, a headless reproduction, then
the smallest change that fixes it *without moving anything already played and accepted* (the user's 12-12 rule, after
two "fixes" broke working scenes). That rule is right, but its cheapest form is a narrow exception: one edition, one
flag, one perso kind. Each exception is harmless alone. Together they mean the same mechanism behaves differently
depending on a switch set somewhere else, and that is where the surprises come from.

### K1. Edition forks crept into the game rules
On 11-19 the core had **no** Special Edition game rules: edition checks lived only in saves, recordings, the debug
HUD, the demo tape and drawing. Now `tc_cast.c` has four:

| line | rule | Retail | SE |
|---|---|---|---|
| tc_cast.c:545 | removal guard (a story removal becomes a frozen prop) | on | off |
| tc_cast.c:546 | zone tests see Ed's origin 2 cm higher (`main_zone_rise`) | 0 | `TC_AI_SE_ZONE_RISE` |
| tc_cast.c:1069 | pushable walkers have a mass | never | by card |
| tc_cast.c:1373 | a rider runs right after its carrier (uncommitted, 12-18) | no | yes |

The fourth is a clear case. It is the exe's order, and it fixed SE cavedoc's cage lift, but on Retail it changed rides
you had already played, so it was fenced to SE "for the user to decide". Retail and SE now step riders differently,
and the next lift fix will land on one side only.

*Since U1 (2026-12-19):* these four, and three per-perso switches, are one table, `tc_cast_rules` (tc_cast.h), filled
once per level. No game code in the cast or the interpreter asks for the edition any more. What each row waits on is
in §7.

### K2. The perso record is everyone's notebook
`tc_ai_perso` (tc_ai.h) has **122 fields**. They mix the interpreter's own state, inputs the host fills every tick,
requests the host must collect, diagnostics, and about fifteen **port-policy switches** that are not in the original at
all: `removal_guard`, `level_restored`, `near_main_ms`, `frozen`, `frozen_inactive`, `keep_off_main`,
`read_only_for_cast`, `brisk`, `shown_position` (the "scripts' eye"), `main_zone_rise`, `zone_state`, and others. A
perso's behaviour therefore depends on flags set in `tc_cast.c` init_actor (lines 530-550), not only on its scripts.
Also, "this perso is Ed" is spelled `main_actor == 0` in 11 places in tc_ai.c.

### K3. Script-to-world requests grow one mailbox at a time
`tc_ai_globals` has 50 fields. Each world-changing primitive added its own array, count and consumer:
sector orders, surface orders, light calls, sounds, a level change, a cover, a placement, a restart and, on 12-18,
activation orders. When each order is carried out is decided by where its consumer happens to be called in
`tc_cast_tick`. Nothing states that order as a rule, so a new order can silently run before or after one it depends on.

### K4. A dead second walk that still gets patched
`tc_cast_step` and `tc_cast_step_rest` (tc_cast.c:1331, 1402) have **no callers** anywhere: not in core/, the tests,
Swift or SDL. They are the pre-11-19 walk, and they differ from the live one (`tc_cast_tick`): Ed is not stepped at his
place, and the new rider rule is missing. Yet the 12-18 change added `take_activations` to both. That is a fix made
twice in a path that never runs. *Deleted in U0 (2026-12-19);* the run-first pass is a private part of `tc_cast_tick`.

### K5. Layers that point the wrong way
- `tc_ai.h` (the interpreter) includes `tc_level.h` and `tc_cine.h`, and the perso record points at the cast's entries
  (`zones_of`). The VM knows the level format and the camera module.
- `tc_mec.h` (physics) includes `tc_ai.h`: the physics depends on the interpreter.
- `tc_save.h` and `tc_rec.h` include `tc_viewer.h`: saving a game and recording a run depend on the presentation.
- The viewer still reads the game's insides 93 times (`v->game->main` 25 times, `->cast` 20, `->has_cast` 14 ...).
  These are reads, not rule changes (stage 2 held), but they tie the two halves together.

### K6. Very long functions
`procedure` (every PROC primitive) is 628 lines; `tc_level_load` is 376, `tc_ai_model_load` 343, `function` 247,
`meta_action` 237 and `tc_viewer_init` 207. A switch over primitives is natural for an interpreter. The problem is that
policy (K1, K2) is mixed into the cases, e.g. tc_ai.c:2575 "port: the player stays".

### What is in good shape (still)
- The core has no platform code, and the frontends talk to it only through `include/tonic`.
- Custom gameplay (the car, Crazy Town's life) stays behind `tcx.h`, and `make CUSTOM=0 checkall` proves it.
- Name checks in game code are almost gone: the only string compare on a script's data is "StartCredits".
- Global mutable state is down to the allocator, the profiler and one table: the level-saved values in tc_cast.c:353.
- The exe-first method: almost every rule cites the exe address it was read from.

## 4. Coverage: what the gate checks

**The gate:** `make -C core checkall` passed on 2026-12-19 on the current tree: 22 checks, all ok, in 86 s.

**Line coverage** (a copy of the tree built with `--coverage` in a scratch folder, the full gate run once, gcov):
**91.4 % of 20,248 executable lines**. Least covered:

| file | lines run | why |
|---|---|---|
| tc_tape.c, tc_viewer_tape.c | 0 %, 1.5 % | the original game's demo tapes: `tapecheck` existed but was not in the gate (in it since U0) |
| tc_prof.c | 0 % | profiling: `perfcheck` is informational, not in the gate |
| tc_transition.c | 59 % | the screen wipes: only some kinds run |
| custom/tcx_life.c | 61 % | Crazy Town / Liberty City life |
| tc_mec_perso.c | 79 % | the shared mechanics for persos with bodies: some card types are never met |
| everything else | 82-100 % | tc_ai.c 95.5 %, tc_cast.c 93 %, tc_menu.c 90 % |

**Script primitives** (case labels in tc_ai.c that the gate reaches; approximate, because shared case lines count as
reached): COND 66 of 72, FUNC 107 of 118, PROC 150 of 159, META 49 of 57.

**How to read that.** Line coverage says the code *ran*, not that its result was *checked*. Most checks compare
against values measured before, or test that nothing gets stuck. They prove "unchanged", not "right". The real
coverage of behaviour is narrower:

- **forcecheck** (Retail only, 21 levels): 401 persos force Ed. 171 of them take him when he stands in front, and all
  171 let him go. 230 need a story step, a zone or a timer first, so they are **not judged**.
- **storycheck:** 14 Retail puzzles and 15 SE ones, played to their end headless.
- **castcheck:** Retail sud0, north and Land only. There is **no forcecheck or castcheck for the SE levels**.
- **replaycheck** replayed synthetic runs only: `files/recordings/` was empty, so **none of your own recordings was in
  the gate**, even though recordings that replay exactly are the best regression test the project has. *Since U0:*
  your 2026-12-18 run is a keeper (13 of its 17 segments, ~50 minutes of play, held to exact; §7).
- **Not checkable here:** feel, the picture, sound, and the SDL shaders (no glslangValidator on this Mac).

The pattern behind the 12-11 Suzy lock and the 12-15 carrot fix that hid the arches: an interpreter-wide change with a
green gate, because no check covered a talk scene or a never-posed perso. Each has a scenario now. The general gap is
still there: the gate catches what it already watches.

## 5. What is left before both games are playable

"Playable" here means from NEW GAME to the credits, in the app, without a softlock. Neither edition has been played
that way. The list comes from docs/BUGS.md, docs/STATUS.md and docs/SE.md. **docs/STATUS.md is dated 2026-11-11 and is
stale**, and many "awaiting playtest" notes may already have been seen by you.

### Both
1. **The playtest backlog.** Most fixes since 11-17 are headless only: north's and cock01's puzzles to the end, the
   restarts, the shooting aim, lava, the inventory screen, saves, the main menu, particles, both editions' music.
   This is the largest unknown.
2. **Your call:** riders after their carrier on Retail too (K1, row 4)? It is the exe's order, but it moves rides you
   have accepted.
3. Story progress: four of sud0's five gates and the bone door before the north arch are still left open at export.
   A "story start" with no powers has never been played. Powers 7, 8, 0x70, 0x100 and 0x200 are unread.
4. SDL build: its shader changes are type-checked only.

### Retail
- **Open, reported by you:** ledge hang (odd angles, clipping); water (Ed clips through the bottom, the underwater
  camera); some pits do nothing; marmite's boxes fly off; Doc holds Ed for about 16 s in sud0 after cavedoc (12-18
  mark 1); the see-through Ed talking to XYZ; the camera stuck in walls after moving it during transitions (needs a
  recording with a mark); the ski camera "still odd".
- **Open, found headless:** BigBoss followed only as far as Grogh's tower (the final fight's stages and its four
  targets are unchecked); LeCanyon's target 11 (no spot found to shoot it from); north's coin stops short by two
  targets; a perso riding another does not turn with it; sud0's library lever walk (META 12) runs into a wall; Ed's
  COND 30 (36 uses: "is the way clear") always answers no; castcheck's "Ed dies and comes back" fails on cock01
  outside the default gate.
- **Not ported:** the camera's "watch him fall" mode, lip sync, real shadows (parked), card types 8/9 beyond turning,
  EdMenu persos and the in-game menu.

### Special Edition (after Retail, by your 12-16 rule)
- **Not fixed:** SE cavedoc's arrival, where Ed slides 13 m with no control (12-18 mark 2). Marks 6-13 of that
  recording (SE sud0, SE carota, SpyCarota) are not looked at yet.
- **No regression test yet:** the cage lift and an SE guard fight.
- **Not ported:** PROC 100 (the object in the barge Doc's hand), PROC 37, META 38 (cavedoc's shake), the camera's fine
  settings (PROC 163, 165, 170-173, 182, 184, 192), SE water splash particles, the SE Ed behaviours and dsgvars its
  scripts ask of Ed (B5; dsg12/23/36/39/42).
- **SE Totalski:** its persos are kept off Ed (`SE_HANDS_OFF`). SE Ed skis himself and Retail Ed does not ski: this
  waits for the skier as a playable character.
- **To play in the app first:** Land's opening, the guard fights, the barge Doc's sequence, the level changers, the
  bath switch, the SE's sounds and music.
- **Workarounds that stay while Retail's Ed plays SE levels:** the 2 cm zone rise, the SE sector rules, the donor Ed's
  data per level (docs/SE.md).

## 6. A plan to untangle it (U0 and U1 done 2026-12-19, §7)

Each step is one change set with no change to what you see unless marked. Proof is the same as stage 2's: the gate,
`CUSTOM=0` gate, your latest recordings replaying exactly, and probe scripts printing identical lines before and after.

| step | what | size | changes play? |
|---|---|---|---|
| U0 (done) | Cheap wins: delete the dead walk (K4); put `tapecheck` in the gate; copy two or three recordings you accept into `files/recordings/` so the gate replays them every time | small | no |
| U1 (done) | **One rules table.** A `tc_cast_rules` filled once per level, holding the four edition forks (K1) and the policy switches set in init_actor (K2), each row with a reason and its exe reference. The cast and the interpreter read the table, never the edition. Then you get a short decision list: for each row, should Retail take the faithful rule? | medium | no (the decisions afterwards would) |
| U2 | **Split the perso record** into `in` (host-fed), `out` (requests), `port` (policy) and `diag`, plus `tc_ai_is_main(p)` for `main_actor == 0` (K2). Mechanical | medium | no |
| U3 | **One order queue** for script-to-world requests, emptied at one documented point of the tick (K3), replacing the mailboxes one at a time | medium | no, if the order is kept; the replays prove it |
| U4 | **Layers:** saves and recordings off `tc_viewer.h`; physics off `tc_ai.h`; the interpreter reaches the cast's zones through the `find`/`each` interface it already has (K5) | medium | no |
| U5 | **Checks for the SE:** forcecheck and castcheck over the SE levels, scenarios for the cage lift and a guard fight | medium | no |
| U6 | Split `procedure` by family (cast, camera, HUD, sound, story) into a few files. Pure moves, best after U1-U2 have pulled the policy out of the cases | large but mechanical | no |

**Suggested order:** U0 first (an hour, and it protects everything after it), then U1, which is the knot most of your
"surprising changes" come from. U2-U4 can go in any order. U5 before any more SE work. U6 last.

**Left from the first plan:** the car as a cast perso (ARCHITECTURE §4 stage 3) and thinner frontends (stage 7).
Both are behaviour or frontend work rather than core tidying, and are not part of this plan.

## 7. Done: U0 and U1 (2026-12-19)

**U0.**
- The dead walk is gone: `tc_cast_step` and `tc_cast_step_rest` are deleted, and `tc_cast_step_first` became the
  private `step_first` inside `tc_cast_tick`. `tc_cast_tick` is now the only way to step the cast.
- `tapecheck` is in the gate (all 8 demo tapes play; 0.6 s).
- **Your recording is a keeper.** `files/recordings/2026-12-18_071652_metal.ttrec` (a copy; your original stays in the
  app's folder) with `....ttrec.keep` beside it. `replay check` now reads that file: it lists the segments to hold to
  exact, and prints the others as "not held" so none is skipped silently. Held: 0-6, 8, 9, 12, 13, 15, 16 (all Retail
  segments, Liberty City, and the SE segments that replay exactly). Out: 7, 10, 11, 14 (SE cavedoc, SE sud0 twice, SE
  carota), each changed by the 12-18 fixes made from this recording and not yet played. About 44 s of the gate.
  Liberty City (9) is marked `custom:`: held with custom gameplay, listed as not held by `make CUSTOM=0`, where its
  cars are left out. Every other held segment replays exactly without custom gameplay too.
  `.ttrec` files are git-ignored (this one is 33 MB); the `.keep` file is not.

**U1.** `tc_cast_rules` (tc_cast.h), filled by `tc_cast_rules_for(edition)` in `tc_cast_init`:

| rule | Retail | SE | the exe's | waits on |
|---|---|---|---|---|
| `removal_guard`: a story removal becomes a frozen prop (level-select play only; never in a NEW GAME story) | on | off | off | you: is the level-select convenience still wanted? It only matters for levels opened from the level select with every power |
| `main_zone_rise`: zone tests see Ed 2 cm higher | 0 | 2 cm | 0 | nothing: a workaround for Retail's Ed on SE geometry, goes when the SE has its own Ed |
| `pushing`: walkers can be pushed | off | on | Retail off, SE on | nothing: each edition already does what its own exe does |
| `riders_after_carrier`: Ed runs right after what he rides | off | on | on | **you**, see below |
| `keep_off_main`: honour KEPT_OFF_MAIN (marmite's magnet switch) | on | on | n/a | the magnet's leaning being ported |
| `brisk_speakers`: hint-scene speakers skip camera waits | on | on | n/a | nothing |
| `camera_read_only`: the cast doesn't write the camera copy Ed reads | on | on | n/a | nothing |

**The riders decision, measured.** The same build with the rule on for Retail too, replaying your recording: Retail
Totalski, sud0 [3], Liberty City and SpyCarota stay exact. Retail sud0 [1] drifts at 57.9 s, cavedoc at 44.8 s (the eye
first, by half a millimetre) and sud0 [15] at 36.3 s. So: three of your accepted Retail runs would play differently from
some ride onwards, the way SE cavedoc's cage now does (Ed level with the floor instead of a tick behind it). Turning it
on is one line in `tc_cast_rules_for`, after a playtest of Retail's lifts.

**Proof that nothing changed** (the 12-19 tree before U0, built in a scratch folder, against the tree after U1):
- the gate (now 23 checks) and the `CUSTOM=0` gate (after the `custom:` mark above); the gate now takes about 2 min 10 s (the recording is most of the extra);
- your recording, all 17 segments: every segment's report identical before and after, the four drifting segments'
  drift frames, counts and distances included;
- 38 probe runs (the 29 scenarios, probecheck, and nine others: a tomato fight, sud0 into bar, SE cavedoc's cage, both
  sud0 NEW GAME starts, north, carota, SE LeCanyon): byte-identical output.

