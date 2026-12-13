# Status: one row per system

Written 2026-11-11. Retail only (the Special Edition, taken up again on 2026-12-11: docs/SE.md, and what is open in
docs/BUGS.md "Special Edition scripts, open"). For how the parts fit together: docs/OVERVIEW.md.

**How to read it.**
- **Built:** the code is there and the headless checks run it.
- **Seen:** what the user has said about it in the app. The source is the playtest interview in docs/BUGS.md
  (2026-11-11) and later remarks. "Not known" means nobody has said: it is not a claim that it works or that it fails.
- Where another document still says "awaiting playtest", this file and the interview win.

The gate, `make -C core checkall`, passed on 2026-11-11 on the levels in files/out (all thirteen checks, and the Special
Edition's sectors).

## Seen and working

| system | seen | known problems |
|---|---|---|
| Levels drawn (geometry, textures, lighting, fog) | yes; the user parked rendering as "good enough" | Agent XYZ's poster flickers in one small corner. Parked polish: bright corners, motion blur on slides |
| Sectors: what is drawn, whose water, per-sector fog and light | yes, fine | a ledge that ends at a portal can leave Ed in the old sector (Land, the pit at (163, 26)) |
| Ed on foot and in the air (his own scripts and physics) | yes | the ledge hang, below |
| Portals and level changes | yes; no Ed clone any more | the walk-in passages in sud0 play the portals' transition, and should not |
| The follow camera | yes: "fine, faithful down to the original's quirks" | it showed the insides of characters (Suzy, the tomatoes, Grogh's henchmen). Changed 2026-11-11; the user has not said whether it helped. Headless it is better, not gone (40 -> 10 frames on the worst probe) |
| Lifts and platforms | most work | one sometimes disappears mid-path; Ed flying goes through moving platforms (changed 2026-11-14: flight collides with persos; not seen). 2026-11-16: the ones read fade by script (cavedoc's BEM_PFQuiSeDesagrege 0.75 s after Ed lands or when he is below them, the guide at its way's end, north's KEV_Plate_Forme_Bonheur on 28 / 30 / 5 s timers); they now detach Ed first, and the toasters set cavedoc's guide's speed (docs/ENGINE.md "InPersoContext and the procedures"). 2026-11-17, headless: carota's guided platform carries Ed to its end (it stalled: the carrier was keyed by object), its steered one takes him at the helm (docs/BUGS.md "Linux playtest up to Glacier Cocktail"); not seen |
| Levers | most work | the lever and machine turn to face Ed; Ed should take his place at them |
| Music, sounds of Ed, the intro, the menus | yes | some music tracks may be the wrong ones for their level (user, 2026-11-11): to check against the exe; not a priority |
| Recordings and replays | yes: "decent" | a replay being locked and one file per run were changed after that; not known if seen |
| The original game's demos | yes | on the ski demos the camera sits too far behind Ed; why is open |
| Levels imported from glTF, the portals between retail and Special south plains | yes (the user's own) | not test subjects |

## Seen and rough

| system | what the user saw |
|---|---|
| Water | jumping in is mostly fine. Ed clips through the bottom of water bodies. The underwater camera sits too high and is hard to steer |
| Ledge hang | Ed hangs at odd angles, or clips instead of grabbing |
| Pickups | some thermometers do not work (sud0, by the portal to the Special Edition's sud0). The antidotes play the wrong sound |
| Machines and puzzles | missing: the platforms on sud0's way to the north plain, pushing the boulders there, cavedoc's popcorn machine. 2026-11-11 later, headless: sud0's platforms move and cavedoc's crate snaps into place (docs/BUGS.md "cavedoc playtest"); not seen. 2026-11-17: the user found sud0's tower slabs unusable; they had no collision (the persos' ZDR zones, never exported): Ed stands on them now; not seen. 2026-12-11: the puzzles with targets played to their end on north, cock01, marmite, pyramide, Land and cavedoc, mostly headless (docs/BUGS.md "The night of 2026-12-10"); awaiting a playtest |
| Dying | in some pits Ed hits the bottom; some pits do nothing; after a respawn he is shown falling for half a second; lava kills since 2026-11-22 (COND 59, docs/DECOMP.md; headless: cavedoc's lava, B14 at once); deadly water (skymap's acid, identifier 0x14) not checked since. 2026-12-10: the level restarts as the original does, its puzzles put back, Ed at the level's own markers; awaiting a playtest |
| Pushed things | cavedoc's crate moves but does not start the machine (fixed headless 2026-11-11 later: its snap marker's reference to it was dead; docs/BUGS.md "cavedoc playtest"). marmite's boxes fly off one way without colliding |
| Enemies | they can be killed and they hurt Ed; no proper sounds or collision |
| Shooting | aiming in first person does not tilt the blowpipe (changed 2026-11-14: from the blowpipe, with the look's pitch; in flight along the flight path; not seen). "No shot leaves while one is in the air" (what the exe does there is not read). 2026-12-10: a shot goes to what the gunsight covers, and the port's first person is the game's aim, which some targets ask for; awaiting a playtest |
| Stick attacks | they hit, with no sound and no other feedback |
| Sounds of the cast | many unheard. A laugh loops in cavedoc (near the popcorn puzzle). 3D placement (the original's falloff, pan, sector muting) added 2026-11-14, not heard yet |
| Hint scenes and speech | only bar was reliable on Linux: the other five's dialogues were never exported (letter case; fixed 2026-11-16, docs/BUGS.md item 14), awaiting a playtest after the re-export |
| The ski camera | "still odd" |

## Built, and not known if seen

| system | state |
|---|---|
| Ski physics against walls (second pass, 2026-10-31) | checked headless (skicheck); no remark from the user since |
| How the cast moves (2026-11-06: walking to points, turning, lobbed and homing things) | headless: more characters move and turn than before (movecheck). Which of it the user has seen is not known |
| Powers as real state (2026-11-11) | they start all on, so nothing should look different, and the user's test said "basically nothing has changed". A game with a power missing has never been seen in the app |
| The debug menu (2026-11-11, F4, keyboard only; docs/ENGINE.md "The debug menu") | built the same day, checked headless (debugcheck: power 7 off, reload, the river wall then stands). 2026-12-11: every save value named, actions to complete Doc's things and fill the tings and spades. Never seen in the app; needs a reinstall (it also makes the survey the menu shows). The SDL build's part is type-checked only |
| Powers, lives and save values kept through a portal | checked headless (replaycheck) |
| Moving sectors, sud0's river wall (2026-11-11) | with all powers on Suzy drops the wall at the level's start, so the way is open as before; the user reported nothing wrong. The wall standing has never been seen. Not done: the characters inside a moved sector do not move with it; the turning sense is not verified |

## Stand-ins and gaps

These are not bugs: they are parts of the game that are faked or missing.

| what | today |
|---|---|
| Story progress | a level from the level select: powers all on, removals under a story test turned into frozen props at export, the removal guard's props, four of sud0's five gates left out at export. NEW GAME and what follows from it (its saves, its portals' levels; tc_ai_globals.real_story, the user's choice 2026-11-21): no props, the removals as the scripts make them; the gates are still left out (the export) |
| Inventory | real since 2026-11-12 (docs/ENGINE.md "The HUD"): pickups count on the save values, Ed's shots take bees, and he starts with none |
| The inventory screen (2026-12-11, F1 / the pad's Select; docs/ENGINE.md "The inventory") | built: the exe's three retail pages (Doc's things, the levels' tings and spades, the map with Ed's head in sud0) from fix.sna, a 2D port of the Special Edition's from its texts. Checked headless (menucheck, pictures from the core's quads); not seen in the app. The controls moved to F12 |
| Saving | 2026-11-15 (docs/ENGINE.md "Saved games"): one file per game, saved on arrival, SaveGame, save points, the way to the menu, quitting; loads into the level with the progress, checkpoint and level-saved values. Checked headless (menucheck); not seen in the app |
| Main menu | 2026-11-15 (docs/ENGINE.md "The menus"): the original's fonts, backgrounds and layout, our organisation; checked headless (menucheck, pictures); not seen in the app. EdMenu persos, credits, in-game menu not done |
| What the powers 7, 8, 0x70, 0x100 and 0x200 are | not read (0x80 is flying) |
| HUD: counters, boss bars, strings | built 2026-11-12, first pass seen by the user the same day; boss bars never seen; Ed's head is one still frame |
| Lip sync | read, not built |
| Card types 8 and 9 (some props' physics) | they only turn in place |
| The camera's "watch him fall" mode; fixed shots at a ski finish | not ported |
| Shadows | parked; a stand-in blob |
| Hotspots, the other light kind, surface waves | not ported |
| Backface culling by material (2026-11-20; docs/NOTES.md "Material flag bit 0x400") | ported; fixes two-sided signs and walls showing both textures (Totalski's finish banner). Seen by Claude on Metal; SDL type-checked only |
| Particles: Totalski's snow, Land's rain, marmite's spray, Ed's bubbles (2026-11-20) | ported (docs/ENGINE.md "Particles"); snow and rain seen by Claude in the app, not yet by the user |
| Portals, passages, Totalski's obstacles, light managers | data made by the converter, not characters running their scripts |

## What is next

1. The debug menu's first look in the app (built 2026-11-11). Then its second step: the settings now spread over the
   camera keys move into it, and the close-up key is remapped there.
2. Then sud0's other four gates, one at a time, and a "story start" with no powers.
3. The queue of rough things above, in the order the user picks.
