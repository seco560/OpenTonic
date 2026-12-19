# Recording and replaying play runs

A **run** is one `.ttrec`: it starts when a level is opened from a menu, goes on through the portals, and ends on the way
back to a menu (Cmd-L, Ctrl+L, Start) or on quitting. The next level opened from a menu is a new run. Nothing to switch on: a bug you only notice afterwards is already
recorded. Code: `core/include/tonic/tc_rec.h`, `core/src/tc_rec.c`, `sdl/src/record.c`, `Sources/OpenTonic/Recording.swift`.
Why it exists: docs/FINDINGS.md item 4.

## Using it

| | |
|---|---|
| Where | `~/Library/Application Support/OpenTonic/Recordings` (macOS, both builds), `~/.local/share/OpenTonic/Recordings` (Linux) |
| Turn it on | **Record runs** in the Replays menu (R; Triangle on SDL's pad). **Off by default**: the files add up. Kept across launches; counts from the next run |
| Other folder, or off | `TONIC_RECORDINGS=/some/folder`, `TONIC_RECORDINGS=off` (no toggle then) |
| Mark a moment | **F9**, or the pad's touchpad: "look at this". The title counts them |
| Watch or delete one | **Replays** on the level select (R, or Square): the list, newest first, with Play and Delete |
| Delete them all | **Delete all** in the Replays menu's header (Shift + Delete; Select on SDL's pad): one question, then every listed recording goes (the original demos stay) |
| Watching one | locked: the game's keys, the mouse and the pad do nothing. **P** or Cross pauses: mouse, arrows, right stick and wheel move the camera round Ed, and resuming puts it back (a level's scripted shot, as in the outro, keeps its camera). Esc or Start goes back to the list, as its end does; Cmd-L / Ctrl+L to the level select |
| Straight from the command line | `OpenTonic --replay [file]` (the newest without a file) |
| What's in one | `core/build/replay info FILE` |
| What happened | `core/build/replay timeline FILE`: levels, marks, settings, behaviours, hit points, deaths, sectors, story values |
| The trail as a table | `core/build/replay csv FILE`, for plots |
| Does it still play the same | `core/build/replay check [-d DIR] FILE...` |
| Look closer at a moment | `core/build/probe -r FILE SECONDS COMMAND...`: plays it to that time of the session, then takes over (watch persos, press, place Ed: docs/OVERVIEW.md "The probe") |
| Keep one as a regression test | copy it to `files/recordings/`: `make -C core replaycheck` (the gate) runs them all. A `NAME.ttrec.keep` beside it lists the segments held to exact (`0-6 8`, `#` comments: say why the others are out; `custom: 9` for one that needs custom gameplay, not held by `make CUSTOM=0`); the rest are listed as not held. The `.ttrec` files are git-ignored (tens of MB each) |

`make -C core replay` builds the tool, and it runs from `core/`. Size: about 37 MB an hour, measured on a 60 s demo run
at 60 frames a second. Nothing deletes old recordings. A file holds inputs and numbers, nothing of the game's data.

## The Replays menu

It took the place of the old Demo (Ed's autopilot, removed 2026-11-06: the user found him poor, stumbling into walls).
`sdl/src/replays.c`, `Sources/OpenTonic/ReplaysScreen.swift`; the row text is the core's, `tc_replay_summarize`.

- A row: its levels, then date, length, marks, and "did not end cleanly" for a crash or a kill.
- **Delete is permanent** (not the Trash) and asks first: in the row in the SDL build, a dialog in the Swift one.
- A run ends on the way to a menu, so nothing in the list is being written.
- Record runs: `Recording.enabled` (UserDefaults "recordRuns") in the Swift build, the file `record-runs` beside the
  Recordings folder in SDL's (`record_enabled`). Off, a run makes no recorder at all, so F9 marks nothing.
- Keys: up / down, Return plays, Delete or Backspace deletes, R flips Record runs, Esc back. SDL's pad: Cross plays,
  Square deletes, Triangle flips Record runs, Circle back. The Swift build's level select and this menu have no pad control, as before.
- Rows are read from the whole of every file, so a very large folder will open slowly (not measured).
- Files of another format version (all made before 2026-11-21) are listed, deletable, not playable.

## The original demos

The **Original demos** button in the Replays menu (D; L1 on SDL's pad) plays the disc's own demo tapes, in a shuffled round
until Esc or Start, watched like a recording (locked, no recorder). Code: `core/src/tc_tape.c` (the file),
`tc_viewer_play_tape` in `core/src/tc_viewer_tape.c` (playing it on a level), `tools/ttre/demos.py` (out/demos). This took the place of
the old autopilot (removed 2026-11-06).

Retail only: 8 distinct tapes on 6 levels (cock01, LeCanyon x2, pyramide x2, sud0, Totalski, Transit), about 8.3 minutes; the
install's three TotalSki tapes are one and are kept once. The Special Edition has none, and they don't fit its levels.
They sit beside GAMEDATA in the install, not in it: copy `Demos` to `files/sources/Demos`, then `tools/convert_files.sh`.

What a tape is (`tc_tape.h` has the format; the exe's Demos.c: writer GAM_0042d2f0, player GAM_00434680 / 00434440): per frame,
every perso on show with place, rotation, state and animation frame. Not inputs: it plays with Ed's AI, the cast's and the
mechanics stopped, so no engine change can make it drift, unlike a `.ttrec`.

Measured (`make -C core tapecheck`, headless, all 8): reads to its end; on sud0, pyramide, LeCanyon and TotalSki the tape's
animation frames fit our Ed's states with no shift (100 %, TotalSki 98.9 %), the camera looks at Ed (mean cosine 0.88 to 0.99).

- **A perso is drawn only while it is in the frame.** The exe records what it drew, so a perso away from the camera is off the
  tape. Ed is off it for 17-37 % of three tapes, on fly-throughs and cutaways: the camera is looking elsewhere then.
- **Which perso is which:** tape object = cast id + a shift per level (the exe's list has other persos first), taken from
  what first shows up at its level placement. Ed follows from it. Persos that aren't in the cast aren't moved by a tape.
- **The camera** is the tape's own, looking along its -Y as any perso faces (measured; the roll is dropped). Rotations are filed as
  the inverse: checked against Ed's start placement and the way he travels on the walking tapes (mean cosine 0.98-0.99).
- **Port, not the exe's:** frames are interpolated for display rates above the tape's; the sounds are the state animations'
  (crossing their frames), and the tape's own sound and effect events are read past.

Not done: spawned objects (the tape's 0x1400 / 0x1000 records: shots, sparks, what the tape's slots below the shift hold), its
sound, particle and module-visibility events, per-perso transparency. Not seen on a screen by Claude.

## What is recorded

**To run it again:**
- per frame, tc_viewer_update's dt and the inputs it read: held actions, mouse, both sticks (after the dead zones);
- the settings doors, in the order they were called (`tc_rec_door_id`);
- when the frame was drawn: the camera's sight test reads the last draw list and the camera feeds Ed's AI, so a replay
  draws where the run drew, and frames without a draw (minimised) stay that way;
- per level: its name, edition, seed and portal carry, and the level-saved table as the level found it
  (tc_cast_level_saves_*: global, filled by the levels left before, a loaded game, cleared by a new one). A playback
  puts it back before making the segment's viewer (`tc_replay_prepare`), so a segment replays the same whatever the
  app played before it; until 2026-11-21 it didn't, and every run from NEW GAME or LOAD GAME replayed on the app's
  leftover table.

**To tell how a later build differs:**
- a trail about 30 times a second (`tc_rec_sample`): Ed, the camera, his behaviour, state, clip, hit points, lives,
  sectors, clocks, random streams, hashes of his dsgvars, the cast and the globals;
- every actor's place, behaviour, state, hit points and activity every 2 s and at marks;
- sounds, and the story values and lives when they change;
- every 30th draw, hashes of the draw list and of the frame's values, kept apart so a rendering change reads as one;
  the draw list without the afterimage's copies (TC_FLAG_AFTERIMAGE, 2026-12-19): an effect like the particles, made by
  whichever draws a frontend asks for, and recordings from before it still check;
- the data's identity: converter stamps, and hashes of the files without their stamp and paths, so re-exporting an
  unchanged level doesn't look like new data.

**To explain it:** notes (frontend, build, start time, os, cpu), marks, and how the run ended.

## How it behaves

- **A crash leaves a usable file.** Records are only appended, and a frame's input is flushed before the frame runs, so
  the frame that crashed is in the file and `replay check` runs into the same crash under a debugger. `replay info` tells a
  crash ("ended inside a level") from quitting ("closed").
- **Levels are segments.** A portal makes a new viewer and a new segment in the same file. Each segment starts from its recorded
  seed, carry and level-saved table, so drift in one level doesn't spoil the next, and `check` compares the level change a run ended with
  against the next segment's carry.
- **A level change in a playback is the recording's.** The replayed level asks for its next level as in the run
  (tc_viewer_pending_level); the frontends never answer that in a playback: at the segment's end they open the next
  segment's level from the file. Until 2026-11-21 the Swift build's renderer dropped its playback at a segment's end
  and, in the same draw, opened the pending level as a normal one: control went to the player at every level change.
- **The frontend's own draws don't reach the run.** The camera's sight reads the last draw list. A replay step stops
  short of the doors the run's frontend called after its draw, so this frontend's draw comes where the run's did; a
  frame the run didn't draw (and a paused playback's look round) keeps the run's list in the replay and puts it back
  before the next frame. A paused playback also puts back what its camera told the game (the scripts' eye, the camera
  record the scripts read, the game menu's drift clock).
- **One door, one record.** The replay applies every door it reads, so a door is recorded only from a frontend's call,
  never from inside another (the game menu opened from photo mode used to record a nested pause too: applied twice).
- **Drift is reported, not just failed.** `check` gives the first difference (frame, time, field, both values), how many
  records differ, and how far Ed got from the recorded trail. Some drift is an intended fix. A change of data is said
  separately. Exit 0 exact, 1 drifted, 2 couldn't run.
- **Missing level:** `check` skips that segment; a playback goes back to the list and says so.
- A playback isn't recorded. Its inputs are locked in the frontends, and the core's replay puts each frame's own inputs in
  place of anything else that reaches the viewer (`replaycheck` tests that with stray input between every frame).
- Files from before runs (2026-11-06): one per app launch, so unrelated levels can share a file. They play straight through.

## Verified, and not

Headless (`make -C core replaycheck`, plus one-off runs):
- bit-exact on retail sud0, Land, north and SE sud0, outro, with uneven dts, hitches, doors, pause, undrawn frames;
- a real portal, sud0 -> cock01 (Ed placed in front of it at a fixed frame, in the run and in its replay), then 300 frames
  of the next level from the recorded carry;
- a file cut in half opens and replays exact up to the cut; a changed dt is caught within a few frames;
- a recording made with the Swift build's core objects replays exact in the `make` build's tool (sud0, Land; 3,600
  frames each, headless harness);
- with no recorder attached, and with the autopilot gone, portalcheck and castcheck print what the build before them
  printed but for a timing line; viewcheck and camcheck too, less the autopilot's own lines;
- the SDL menu's list, hit tests, confirm and delete, as code: `replays.c` with only its drawing stubbed, on a scratch
  folder: order, junk files, nothing deleted without the yes, only the chosen file deleted;
- one file per run, as code: `record.c` headless on a scratch folder: a portal stays in the file, each run from a menu gets
  its own, two in the same second don't overwrite (`_2`), a run without a level leaves nothing.

**Not verified:**
- The user has run the Swift build's menu and playback ("look decent", 2026-11-06), which found the two faults fixed that day
  (input ended a replay, one file held everything until quitting). The fixes themselves have not run in an app. The SDL
  build has never run here: syntax-checked only, as this Mac has no glslangValidator to link it. Whether the user's own
  runs replay exact has not been checked with `replay check`.
- **Mac against Linux:** unmeasured. sinf and friends come from each system's libm.
- **Build against build (measured 2026-12-19):** a replay is exact only on a core compiled alike. The keeper replays
  exactly at -O1 and -O2, but drifts on every held segment with `-fno-builtin` or under AddressSanitizer: clang merges
  a sinf and a cosf of one angle into Apple's `__sincosf_stret`, which rounds differently, and which pairs it merges
  depends on the code around them. docs/BUGS.md "Audit and water" has the fix (the core's own trig).
- Recordings made before a format change: `TC_REC_VERSION` refuses them (listed, deletable, not playable). Nothing
  converts old runs: the format is the build's (version 2 since 2026-11-21: the level-saved table, the whole carry,
  the autopilot's doors gone).
- The 2026-11-21 fixes (level change, table, doors, draws, pause) are verified headless (`make -C core replaycheck`,
  each fix also shown to be caught when taken out again); not yet in either app.

## Open

- Nothing prunes the folder but the menu's Delete.
- Marks have no text yet: tc_recorder_mark takes one, the frontends pass none.
