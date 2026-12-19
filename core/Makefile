# Toolchain-agnostic build of TonicCore and its headless test with any C11 compiler.
#   make            -> build/libtoniccore.a, build/playcheck
#   make check      -> run playcheck against ../files/out/ttlv
#   make aicheck    -> run Ed's AI headless on bar (needs ../files/out/ttlv/bar.ttai)
#   make mechcheck  -> type 0/4 mechanics on hand-made geometry (no game data needed)
#   make crashcheck -> Totalski: the skier rides into a tree and crashes (needs ../files/out/ttlv/Totalski.*)
#   make skicheck   -> Totalski, skymap: random rides; how many stop against walls (needs their .ttlv / .ttai)
#   make viewcheck  -> the viewer module (tc_viewer) headless on bar: scripted keys, draw lists, title readout
#   make portalcheck -> Ed walks into portals on sud0, Land and north (docs/PORTALS.md)
#   make sectorcheck -> every level's sectors against the game's own data (tc_sector.h)
#   make camcheck   -> the play camera (tc_cam.h) on hand-made geometry, then a walk's line of sight on a few levels
#   make castcheck  -> the level persos' own AI (tc_cast.h) on sud0, north, Land: awake, skipped primitives, pickups
#   make forcecheck -> the cast's forces on the player, every level with a cast: each perso that takes Ed from in front
#                      of it must let him go (tests/forcecheck.c; tools/ttre/cast.py KEPT_OFF_MAIN)
#   make particlecheck -> particles (tc_particles.h): Totalski's snow, Land's rain, marmite's spray fill and stay in their fields
#   make movecheck  -> what each level perso does with Ed near it: rows to diff between builds (docs/ENGINE.md "Perso motion")
#   make tapecheck  -> the original game's demo tapes (tc_tape.h) played on their levels (needs ../files/out/demos)
#   make replaycheck -> sessions recorded and replayed headless, then any keepers in ../files/recordings, each held to
#                      exact on the segments its NAME.ttrec.keep lists (docs/RECORDING.md)
#   make hudcheck   -> the game's HUD (tc_hud.h): its data, Totalski's start text and clock, the standard HUD, the inventory
#   make debugcheck -> the debug menu (tc_debug.h) on sud0: its moves, a power switched off, reload, a replay
#   make soundcheck -> 3D sound (tc_sound.h): the exe's maths on hand-worked cases, sud0's SND3 data, a perso heard, the mixer (tc_mixer.h)
#   make menucheck  -> the main menu (tc_menu.h: menu.ttmn, its screens and layout) and saved games (tc_save.h) on sud0
#   make checkall   -> THE GATE: every check above in turn, one line each, logs in build/logs; fails if any does. Also the
#                      Special Edition's sectors when ../files/out/se/ttlv is there. Imported levels (out/Imported) are
#                      passed by (tests/testlevels.h). Run it before and after a change.
#   make perfcheck  -> where a frame's time goes (tc_prof.h) on sud0, LibertyCity2001 and an SSX course: informational, not
#                      in the gate (timings vary); compare runs on one machine before and after a change
#   make replay     -> build/replay: a recording's info, timeline, csv, check
#   make probe      -> build/probe: a level played headless under a script of commands (place Ed, press, watch persos);
#                      docs/OVERVIEW.md "The probe". make probecheck: its smoke run on sud0 (in the gate)
#   make storycheck -> the puzzles of tests/scenarios played to their end (North Plain's targets, Glacier Cocktail's
#                      boulder, a death's restart ...): probe scripts with `expect` lines. storycheck-se: the Special
#                      Edition's (tests/scenarios/se), when ../files/out/se/ttlv is there. Both in the gate
#   make CC=arm-vita-eabi-gcc AR=arm-vita-eabi-ar lib   (cross-compile just the library)
#   make CUSTOM=0 ...  -> the same without custom gameplay (src/custom: ours, not the game's; include/tonic/custom/tcx.h),
#                      into build-nocustom: `make CUSTOM=0 checkall` shows the game doesn't lean on any of it
CC ?= cc
AR ?= ar
CFLAGS ?= -O2
# -ffp-contract=off: no fused multiply-adds, so floats round as the exe's do (x87, single precision) on every platform;
# tools/exe/oracle.py checks the ports against the exe with it (and Package.swift has it too).
CFLAGS += -std=c11 -Wall -Wextra -Wpedantic -ffp-contract=off -Iinclude
LDLIBS += -lm
# Custom gameplay (src/custom, tcx_*): in by default; CUSTOM=0 leaves it out (tcx.h's calls become no-ops).
CUSTOM ?= 1
ifeq ($(CUSTOM),0)
BUILD := build-nocustom
CFLAGS += -DTC_NO_CUSTOM
SRC := $(wildcard src/*.c)
else
BUILD := build
SRC := $(wildcard src/*.c) $(wildcard src/custom/*.c)
endif
OBJ := $(SRC:src/%.c=$(BUILD)/%.o)

all: lib $(BUILD)/playcheck $(BUILD)/aicheck $(BUILD)/mechcheck $(BUILD)/crashcheck $(BUILD)/skicheck $(BUILD)/viewcheck $(BUILD)/portalcheck $(BUILD)/sectorcheck $(BUILD)/camcheck $(BUILD)/castcheck $(BUILD)/forcecheck $(BUILD)/movecheck $(BUILD)/replaycheck $(BUILD)/debugcheck $(BUILD)/hudcheck $(BUILD)/soundcheck $(BUILD)/menucheck $(BUILD)/perfcheck $(BUILD)/replay $(BUILD)/probe $(BUILD)/particlecheck $(BUILD)/tapecheck
lib: $(BUILD)/libtoniccore.a

# Makefile: a change of flags (as -ffp-contract) rebuilds everything.
$(BUILD)/%.o: src/%.c $(wildcard include/tonic/*.h) $(wildcard include/tonic/custom/*.h) $(wildcard src/*.h) $(wildcard src/custom/*.h) Makefile | $(BUILD)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/libtoniccore.a: $(OBJ)
	$(AR) rcs $@ $^

$(BUILD)/playcheck: tests/playcheck.c tests/testlevels.h $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/aicheck: tests/aicheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/mechcheck: tests/mechcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/crashcheck: tests/crashcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/skicheck: tests/skicheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/viewcheck: tests/viewcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/particlecheck: tests/particlecheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/portalcheck: tests/portalcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/sectorcheck: tests/sectorcheck.c tests/testlevels.h $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/camcheck: tests/camcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@
$(BUILD)/castcheck: tests/castcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/forcecheck: tests/forcecheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/movecheck: tests/movecheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/replaycheck: tests/replaycheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@
$(BUILD)/debugcheck: tests/debugcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@
$(BUILD)/menucheck: tests/menucheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/hudcheck: tests/hudcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@
$(BUILD)/soundcheck: tests/soundcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@
$(BUILD)/perfcheck: tests/perfcheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/tapecheck: tests/tapecheck.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/replay: tests/replay.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD)/probe: tests/probe.c $(BUILD)/libtoniccore.a
	$(CC) $(CFLAGS) $< $(BUILD)/libtoniccore.a $(LDLIBS) -o $@

$(BUILD):
	mkdir -p $(BUILD)

check: $(BUILD)/playcheck
	$(BUILD)/playcheck ../files/out/ttlv

aicheck: $(BUILD)/aicheck
	$(BUILD)/aicheck ../files/out/ttlv bar

mechcheck: $(BUILD)/mechcheck
	$(BUILD)/mechcheck

crashcheck: $(BUILD)/crashcheck
	$(BUILD)/crashcheck ../files/out/ttlv

skicheck: $(BUILD)/skicheck
	$(BUILD)/skicheck ../files/out/ttlv Totalski
	$(BUILD)/skicheck ../files/out/ttlv skymap

viewcheck: $(BUILD)/viewcheck
	$(BUILD)/viewcheck ../files/out/ttlv bar

particlecheck: $(BUILD)/particlecheck
	$(BUILD)/particlecheck ../files/out/ttlv

portalcheck: $(BUILD)/portalcheck
	$(BUILD)/portalcheck ../files/out/ttlv

sectorcheck: $(BUILD)/sectorcheck
	$(BUILD)/sectorcheck ../files/out/ttlv

camcheck: $(BUILD)/camcheck
	$(BUILD)/camcheck ../files/out/ttlv

castcheck: $(BUILD)/castcheck
	$(BUILD)/castcheck ../files/out/ttlv

movecheck: $(BUILD)/movecheck
	$(BUILD)/movecheck ../files/out/ttlv

# The cast's forces on the player (tests/forcecheck.c): every level with a cast (a LEVEL_cast.txt), 8 at a time.
forcecheck: $(BUILD)/forcecheck
	@mkdir -p $(BUILD)/logs/force; rm -f $(BUILD)/logs/force/*
	@ls ../files/out/ttlv | sed -n 's/_cast\.txt$$//p' | \
		xargs -P 8 -I{} sh -c '$(BUILD)/forcecheck ../files/out/ttlv {} > $(BUILD)/logs/force/{}.log 2>&1; echo "{} $$?"' \
		> $(BUILD)/logs/force/exits
	@cat $(BUILD)/logs/force/*.log
	@! grep -qv ' 0$$' $(BUILD)/logs/force/exits

perfcheck: $(BUILD)/perfcheck
	$(BUILD)/perfcheck ../files/out/ttlv

tapecheck: $(BUILD)/tapecheck
	$(BUILD)/tapecheck ../files/out/ttlv ../files/out/demos

replay: $(BUILD)/replay

probe: $(BUILD)/probe

# The probe's commands, once each, on sud0: it must get through them all (exit 0).
probecheck: $(BUILD)/probe
	$(BUILD)/probe -f tests/probecheck.probe -d ../files/out/ttlv

SE_TTLV := ../files/out/se/ttlv

# The game's puzzles played to their end (tests/scenarios, each a probe script whose `expect` lines must hold).
SCENARIOS := $(wildcard tests/scenarios/*.probe)
storycheck: $(BUILD)/probe
	@failed=0; for f in $(SCENARIOS); do echo "== $$f"; \
		$(BUILD)/probe -f $$f -d ../files/out/ttlv || failed=1; done; exit $$failed

# The Special Edition's, from its own story's start (-n); nothing to play where it is not exported.
SE_SCENARIOS := $(wildcard tests/scenarios/se/*.probe)
storycheck-se: $(BUILD)/probe
	@failed=0; [ -d $(SE_TTLV) ] || exit 0; for f in $(SE_SCENARIOS); do echo "== $$f"; \
		$(BUILD)/probe -n -f $$f -d $(SE_TTLV) || failed=1; done; exit $$failed

RECORDINGS := $(wildcard ../files/recordings/*.ttrec)
replaycheck: $(BUILD)/replaycheck $(BUILD)/replay
	$(BUILD)/replaycheck ../files/out/ttlv
ifneq ($(RECORDINGS),)
	$(BUILD)/replay check -d ../files/out/ttlv $(RECORDINGS)
endif

debugcheck: $(BUILD)/debugcheck
	$(BUILD)/debugcheck ../files/out/ttlv

hudcheck: $(BUILD)/hudcheck
	$(BUILD)/hudcheck ../files/out/ttlv

soundcheck: $(BUILD)/soundcheck
	$(BUILD)/soundcheck ../files/out/ttlv

menucheck: $(BUILD)/menucheck
	$(BUILD)/menucheck ../files/out/ttlv

# The gate. Each check runs whatever the others did; a red line names its log.
GATE := check probecheck storycheck storycheck-se mechcheck aicheck crashcheck skicheck viewcheck portalcheck sectorcheck camcheck castcheck forcecheck movecheck replaycheck debugcheck hudcheck soundcheck menucheck particlecheck tapecheck
checkall: all
	@mkdir -p $(BUILD)/logs; failed=""; \
	for t in $(GATE); do \
		if $(MAKE) --no-print-directory $$t > $(BUILD)/logs/$$t.log 2>&1; then echo "  ok    $$t"; \
		else echo "  FAIL  $$t   ($(BUILD)/logs/$$t.log)"; failed="$$failed $$t"; fi; \
	done; \
	if [ -d $(SE_TTLV) ]; then \
		if $(BUILD)/sectorcheck $(SE_TTLV) > $(BUILD)/logs/sectorcheck-se.log 2>&1; then echo "  ok    sectorcheck (Special Edition)"; \
		else echo "  FAIL  sectorcheck (Special Edition)   ($(BUILD)/logs/sectorcheck-se.log)"; failed="$$failed sectorcheck-se"; fi; \
	fi; \
	if [ -n "$$failed" ]; then echo "checkall: FAILED:$$failed"; exit 1; fi; echo "checkall: all ok"

clean:
	rm -rf $(BUILD)

.PHONY: all lib checkall check particlecheck aicheck mechcheck crashcheck skicheck viewcheck portalcheck sectorcheck camcheck castcheck forcecheck movecheck replaycheck debugcheck hudcheck soundcheck menucheck tapecheck perfcheck replay probe probecheck storycheck storycheck-se clean
