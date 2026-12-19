/* Recording and replaying headless (docs/RECORDING.md), without anyone's recordings: plays scripted sessions into a
 * recorder held in memory, then checks that
 *   - replaying them comes out exact: every sample, hash, sound and cast record, on retail and Special Edition levels;
 *   - doors, pauses, frames without a draw and uneven dts all replay;
 *   - a real portal: a second segment, and the level change the first run ended with;
 *   - a recording cut off at any point still opens, and replays up to the cut (a crash's file);
 *   - a changed input is caught, at the frame it changed things;
 *   - input arriving between the frames of a replay changes nothing;
 *   - pausing a replay and turning the camera round Ed changes nothing either, and the camera comes back;
 *   - a frontend's own draw after every replayed frame (as both frontends do, drawn or not in the run) changes nothing;
 *   - the game menu opened from photo mode (one door that does two things) replays once;
 *   - a segment starts from the level-saved table it was recorded with, whatever the table holds when it is replayed;
 *   - pausing in play: the camera turns round Ed and only that, and comes back.
 * Usage: replaycheck [out/ttlv]. Test-only stdio. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tonic/tonic.h"

static int failures;

static void check(int ok, const char *what) {
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

static uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    uint8_t *data;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = (uint8_t *)malloc(n > 0 ? (size_t)n : 1);
    if (data && fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); data = NULL; }
    fclose(f);
    *size = (size_t)n;
    return data;
}

typedef struct memfile { uint8_t *data; size_t size, cap; uint32_t writes; } memfile;

static void sink(void *user, const void *data, size_t size) {
    memfile *m = (memfile *)user;
    if (m->size + size > m->cap) {
        m->cap = (m->size + size) * 2;
        m->data = (uint8_t *)realloc(m->data, m->cap);
    }
    memcpy(m->data + m->size, data, size);
    m->size += size;
    m->writes++;
}

typedef struct world { tc_level level; uint8_t *ai; size_t ai_size; } world;

static bool load(world *w, const char *folder, const char *name) {
    char path[512];
    size_t size;
    uint8_t *data;
    tc_result e;
    memset(w, 0, sizeof *w);
    snprintf(path, sizeof path, "%s/%s.ttlv", folder, name);
    if (!(data = read_file(path, &size))) return false;
    e = tc_level_load(&w->level, data, size);
    free(data);
    if (e != TC_OK) return false;
    snprintf(path, sizeof path, "%s/%s.ttai", folder, name);
    w->ai = read_file(path, &w->ai_size);
    return true;
}

static void unload(world *w) {
    free(w->ai);
    tc_level_free(&w->level);
}

static void describe(tc_viewer_desc *d, world *w, const char *name, uint32_t seed, tc_recorder *r, const tc_viewer_carry *c) {
    memset(d, 0, sizeof *d);
    d->level = &w->level;
    d->ai_data = w->ai;
    d->ai_size = w->ai_size;
    d->level_name = name;
    d->seed = seed;
    d->recorder = r;
    d->carry = c;
}

/* A small deterministic stream of its own, so the script doesn't touch the viewer's. */
static uint32_t script_rng = 1;
static float script_random(void) {
    script_rng = script_rng * 1664525u + 1013904223u;
    return (float)(script_rng >> 8) / (float)(1u << 24);
}

/* The draw list the camera's sight reads (the last one drawn), as each frame of the run found it before it ran. */
#define MAX_TRACKED 4096
static uint64_t sight_hash[MAX_TRACKED];
static uint32_t sight_frames;
static bool track_sight;
static uint32_t sight_compared, sight_bad;

/* The list the camera's sight reads: without the afterimage's copies (TC_FLAG_AFTERIMAGE; its sight skips them, and
 * they are made by the draws a frontend happens to ask for, not by the run). */
static uint64_t hash_list(const tc_view_draw *d, uint32_t n) {
    uint64_t h = 1469598103934665603ull;
    uint32_t k, kept = 0;
    size_t i;
    for (k = 0; k < n; k++) {
        const uint8_t *b = (const uint8_t *)&d[k];
        if (d[k].flags & TC_FLAG_AFTERIMAGE) continue;
        for (i = 0; i < sizeof *d; i++) h = (h ^ b[i]) * 1099511628211ull;
        kept++;
    }
    return h ^ kept;
}

/* A player's session: uneven dts, keys, the stick, the mouse, doors, a pause, a frame now and then not drawn. */
static void play(tc_viewer *v, int frames) {
    int i;
    for (i = 0; i < frames; i++) {
        uint32_t count, opaque;
        float dt = 1.0f / 60 + (script_random() - 0.5f) * 0.008f;
        if (i % 97 == 50) dt = 0.1f; /* a hitch: the frontends' cap */
        if (i % 41 == 0) tc_viewer_set_action(v, TC_VA_FORWARD, script_random() < 0.8f);
        if (i % 67 == 0) tc_viewer_set_action(v, TC_VA_JUMP, true);
        if (i % 67 == 6) tc_viewer_set_action(v, TC_VA_JUMP, false);
        if (i % 113 == 0) tc_viewer_set_action(v, TC_VA_ACTION, true);
        if (i % 113 == 5) tc_viewer_set_action(v, TC_VA_ACTION, false);
        tc_viewer_mouse_look(v, (script_random() - 0.5f) * 8, (script_random() - 0.5f) * 3);
        if (i % 200 < 100) tc_viewer_set_move_stick(v, script_random() - 0.5f, 0.9f);
        else tc_viewer_set_move_stick(v, 0, 0);
        if (i == 120) tc_viewer_wheel(v, 2);
        if (i == 180) tc_viewer_toggle_closeup(v);
        if (i == 240) tc_viewer_toggle_closeup(v);
        if (i == 300) tc_viewer_toggle_pause(v);
        if (i == 320) tc_viewer_toggle_pause(v);
        if (i == 360) tc_viewer_toggle_first_person(v);
        if (i == 400) tc_viewer_toggle_first_person(v);
        if (i == 440) tc_viewer_cycle_sectors(v);
        if (i == 460) tc_viewer_step_look(v, 1);
        if (i == 480) tc_viewer_release_all(v);
        if (i == 520) tc_viewer_toggle_pause(v);       /* photo mode, */
        if (i == 530) tc_viewer_set_game_menu(v, true); /* then the game menu over it: out of photo mode first */
        if (i == 560) tc_viewer_set_game_menu(v, false);
        if (i == 580) tc_viewer_set_hud_auto_hide(v, true);
        if (i == 620) tc_viewer_cycle_sectors(v);
        if (track_sight && sight_frames < MAX_TRACKED) sight_hash[sight_frames++] = hash_list(v->draws, v->draw_count);
        tc_viewer_update(v, dt);
        if (i % 53 != 7) tc_viewer_draws(v, &count, &opaque); /* minimised: no draw */
    }
}

/* Not a door: the portal test's move, made at the same frame in the run and in its replay. */
static int place_frame = -1;
static tc_vec3 place_at;
static float place_heading;
static bool stray_inputs;
static bool pause_and_look;
static bool frontend_draws;  /* draw after every step, as the frontends do */
static bool no_prepare;      /* replay without putting the segment's level-saved table back (shows it matters) */
static uint32_t pauses, pauses_restored;

/* A frontend's paused playback: the camera turned, drawn from, then resumed. */
static void pause_replay(tc_replay *r, tc_viewer *v) {
    tc_camera before = v->camera;
    uint32_t c, o;
    int i;
    tc_replay_pause(r, true);
    for (i = 0; i < 40; i++) {
        tc_viewer_set_action(v, TC_VA_FORWARD, true);
        tc_viewer_mouse_look(v, 12, -5);
        if (i == 10) tc_viewer_wheel(v, 3);
        tc_viewer_paused_look(v, 1.0f / 60);
        tc_viewer_draws(v, &c, &o);
    }
    /* it never moved: the test is empty (the level's scripted shots keep theirs: the outro's director) */
    if (!v->director && !memcmp(&before, &v->camera, sizeof before)) pauses_restored = 0xFFFFFFFFu;
    tc_replay_pause(r, false);
    pauses++;
    if (!memcmp(&before, &v->camera, sizeof before) && pauses_restored != 0xFFFFFFFFu) pauses_restored++;
}
static void place_ed(tc_viewer *v) { tc_player_teleport((tc_player *)tc_viewer_player(v), place_at, place_heading); }

static const tc_replay_drift *replay_segment(tc_replay *r, uint32_t i, world *w, const char *name, uint32_t *frames) {
    tc_viewer v;
    tc_viewer_desc d;
    const tc_replay_segment *s = &r->segments[i];
    float dt;
    describe(&d, w, name, s->seed, NULL, s->has_carry ? &s->carry : NULL);
    if (!no_prepare) tc_replay_prepare(r, i);
    if (tc_viewer_init(&v, &d) != TC_OK) return NULL;
    tc_replay_begin(r, i, &v, true);
    do {
        if (frontend_draws) { /* the frame on show: drawn whether or not the run drew it */
            uint32_t c, o;
            tc_viewer_draws(&v, &c, &o);
            /* what the next frame's camera will read: the replay's kept list, else the viewer's */
            if (i == 0 && r->frame < sight_frames && !r->paused) {
                uint64_t h = r->sight_kept ? hash_list(r->sight, r->sight_count) : hash_list(v.draws, v.draw_count);
                sight_compared++;
                if (h != sight_hash[r->frame]) sight_bad++;
            }
        }
        if ((int)r->frame == place_frame && i == 0) place_ed(&v);
        if (pause_and_look && r->drawn && r->frame % 37 == 0) pause_replay(r, &v);
        if (stray_inputs) { /* a player leaning on everything while watching: the frame's own inputs replace them */
            tc_viewer_set_action(&v, TC_VA_FORWARD, r->frame % 2 == 0);
            tc_viewer_set_action(&v, TC_VA_JUMP, r->frame % 3 == 0);
            tc_viewer_mouse_look(&v, 40, -25);
            tc_viewer_set_move_stick(&v, -1, 1);
            tc_viewer_set_look_stick(&v, 1, 1);
            if (r->frame % 50 == 0) tc_viewer_release_all(&v);
        }
    } while (tc_replay_step(r, &dt));
    *frames = r->frame;
    tc_viewer_free(&v);
    return &r->drift;
}

static void show(const char *name, const tc_replay_drift *d) {
    if (d && d->drifted) printf("        %s: frame %u: %s; Ed off by %.3f at most\n", name, d->first_frame, d->first_what, (double)d->max_distance);
}

static void session(const char *folder, const char *name, int frames) {
    world w;
    memfile m = {0};
    tc_recorder *rec;
    tc_viewer v;
    tc_viewer_desc d;
    tc_replay r;
    const tc_replay_drift *drift;
    uint32_t got = 0;
    char what[160];
    if (!load(&w, folder, name)) {
        printf("  (no %s/%s: skipped)\n", folder, name);
        return;
    }
    rec = tc_recorder_create(sink, &m);
    tc_recorder_note(rec, "frontend", "replaycheck");
    check(m.size == 0, "nothing written before a level opens");
    describe(&d, &w, name, 0x1234567u, rec, NULL);
    if (tc_viewer_init(&v, &d) != TC_OK) { check(0, "viewer"); unload(&w); return; }
    tc_viewer_set_look(&v, 1.25f, false, true);
    sight_frames = 0;
    track_sight = true;
    play(&v, frames / 2);
    tc_recorder_mark(rec, "halfway");
    play(&v, frames - frames / 2);
    track_sight = false;
    tc_viewer_free(&v);
    tc_recorder_free(rec);
    check(tc_replay_open(&r, m.data, m.size) == TC_OK && r.segment_count == 1 && r.closed && !r.truncated, "the file reads back");
    drift = replay_segment(&r, 0, &w, name, &got);
    show(name, drift);
    snprintf(what, sizeof what, "%s: %u frames in %zu KB replay exact (%u samples, %u hashes, %u sounds, %u casts)", name, got, m.size / 1024, drift ? drift->samples : 0, drift ? drift->hashes : 0,
             drift ? drift->sounds : 0, drift ? drift->casts : 0);
    check(drift && !drift->drifted && got == (uint32_t)frames && drift->samples > 0 && drift->hashes > 0, what);

    stray_inputs = true;
    drift = replay_segment(&r, 0, &w, name, &got);
    stray_inputs = false;
    show(name, drift);
    check(drift && !drift->drifted && got == (uint32_t)frames, "keys, mouse and sticks while it plays change nothing");
    pause_and_look = true;
    pauses = pauses_restored = 0;
    drift = replay_segment(&r, 0, &w, name, &got);
    pause_and_look = false;
    show(name, drift);
    snprintf(what, sizeof what, "paused %u times with the camera turned: exact, and the camera back each time", pauses);
    check(drift && !drift->drifted && got == (uint32_t)frames && pauses > 3 && pauses_restored == pauses, what);
    frontend_draws = true;
    sight_compared = sight_bad = 0;
    drift = replay_segment(&r, 0, &w, name, &got);
    show(name, drift);
    check(drift && !drift->drifted && got == (uint32_t)frames, "the frontend's own draw after every frame changes nothing");
    snprintf(what, sizeof what, "... and every frame's camera reads the run's draw list (%u of %u differ)", sight_bad, sight_compared);
    check(sight_compared + 1 >= (uint32_t)frames && sight_bad == 0, what);
    pause_and_look = stray_inputs = true;
    drift = replay_segment(&r, 0, &w, name, &got);
    pause_and_look = stray_inputs = frontend_draws = false;
    show(name, drift);
    check(drift && !drift->drifted && got == (uint32_t)frames, "... nor with pauses and stray inputs on top");
    {
        /* a crash's file: cut anywhere, it opens and runs up to the cut */
        tc_replay cut;
        size_t at = m.size / 2 + 3;
        check(tc_replay_open(&cut, m.data, at) == TC_OK && cut.segment_count == 1 && !cut.closed, "cut in half: opens, not closed");
        drift = replay_segment(&cut, 0, &w, name, &got);
        show(name, drift);
        check(drift && !drift->drifted && got > 0 && got < (uint32_t)frames, "cut in half: replays exact up to the cut");
        tc_replay_close(&cut);

        /* a changed input: flip a held key in the file, and it is found */
        {
            uint8_t *copy = (uint8_t *)malloc(m.size);
            size_t o = 8;
            uint32_t frame = 0, want = (uint32_t)frames / 3;
            tc_replay bad;
            memcpy(copy, m.data, m.size);
            while (o + 5 <= m.size) {
                uint32_t n;
                memcpy(&n, copy + o + 1, 4);
                if (copy[o] == TC_RT_FRAME && frame++ == want) {
                    float dt;
                    memcpy(&dt, copy + o + 5, 4);
                    dt += 0.05f; /* an extra game tick or two from here on */
                    memcpy(copy + o + 5, &dt, 4);
                    break;
                }
                o += 5 + n;
            }
            check(tc_replay_open(&bad, copy, m.size) == TC_OK, "changed: opens");
            drift = replay_segment(&bad, 0, &w, name, &got);
            show(name, drift);
            check(drift && drift->drifted && drift->first_frame >= want && drift->first_frame < want + 8,
                  "a frame's dt changed: caught within a few frames of it");
            tc_replay_close(&bad);
            free(copy);
        }
    }
    tc_replay_close(&r);
    free(m.data);
    unload(&w);
}

/* Two levels in one file: the second's carry comes back whole, and one the first level never asked for is called out. */
static void chain(const char *folder) {
    world a, b;
    memfile m = {0};
    tc_recorder *rec;
    tc_viewer v, next;
    tc_viewer_desc d;
    tc_viewer_carry carry;
    tc_replay r;
    uint32_t got = 0;
    const tc_replay_drift *drift;
    if (!load(&a, folder, "sud0") || !load(&b, folder, "bar")) {
        printf("  (no sud0 / bar: chain skipped)\n");
        return;
    }
    rec = tc_recorder_create(sink, &m);
    describe(&d, &a, "sud0", 11, rec, NULL);
    tc_viewer_init(&v, &d);
    play(&v, 200);
    memset(&carry, 0, sizeof carry);
    strcpy(carry.level, "bar");
    carry.dsg_size = 16;
    carry.dsg[3] = 7;
    carry.orbit_distance = 9;
    describe(&d, &b, "bar", 22, rec, &carry);
    tc_viewer_init(&next, &d); /* as both frontends: the next level's viewer first, the last one freed after */
    tc_viewer_free(&v);
    play(&next, 200);
    /* quitting with a level open (no tc_viewer_free before the recorder goes): an ending, not a crash */
    tc_recorder_free(rec);
    tc_viewer_free(&next);
    check(tc_replay_open(&r, m.data, m.size) == TC_OK && r.segment_count == 2, "two levels: two segments");
    check(r.segment_count == 2 && r.segments[0].closed && r.segments[0].frames == 200 && r.segments[1].frames == 200 && r.closed,
          "the next viewer made before the last is freed: both closed, each with its own frames");
    check(r.segment_count == 2 && r.segments[1].has_carry && r.segments[1].carry.dsg[3] == 7 && r.segments[1].carry.dsg_size == 16 &&
          r.segments[1].carry.orbit_distance == 9 && !strcmp(r.segments[1].level, "bar"), "the carry comes back");
    drift = replay_segment(&r, 0, &a, "sud0", &got);
    check(drift && got == 200 && !drift->bad_samples && !drift->bad_hashes && drift->carry_checked && drift->carry_differs,
          "a carry the level never asked for: the run exact, the level change called out");
    drift = replay_segment(&r, 1, &b, "bar", &got);
    show("bar", drift);
    check(drift && !drift->drifted && got == 200, "second segment exact");
    tc_replay_close(&r);
    free(m.data);
    unload(&a);
    unload(&b);
}

/* A real level change, the frontends' way (tc_viewer_pending_level, a new viewer with its carry), through a red portal of
 * sud0 (the first with a level in its fire ops). Ed is put a little in front of it at a fixed frame; the capture, the
 * screen and the level asked for are the game's own, and the next level is the one it asked for. */
#define PORTAL_PLACE_FRAME 30
#define PORTAL_FRAMES (60 * 30)
static void portal(const char *folder) {
    world a, b;
    memfile m = {0};
    tc_recorder *rec;
    tc_viewer v, after;
    tc_viewer_desc d;
    tc_viewer_carry carry;
    const tc_viewer_carry *pending = NULL;
    const tc_ai_model *model;
    const tc_ai_portal *g = NULL;
    tc_replay r;
    const tc_replay_drift *drift;
    uint32_t got = 0, c, o, k;
    int i;
    char what[160];
    if (!load(&a, folder, "sud0")) {
        printf("  (no sud0: portal skipped)\n");
        return;
    }
    rec = tc_recorder_create(sink, &m);
    describe(&d, &a, "sud0", 31, rec, NULL);
    tc_viewer_init(&v, &d);
    model = tc_viewer_driver(&v)->ai.model;
    for (k = 0; k < model->portal_count && !g; k++) {
        const tc_ai_portal *p = &model->portals[k];
        uint16_t f;
        for (f = 0; f < p->fire_count; f++) {
            const tc_ai_portal_op *op = &p->ops[p->capture_count + f];
            if (op->b < model->name_count && !strcmp(model->names[op->b], "bar")) g = p;
        }
    }
    check(g != NULL, "sud0 has a portal to another level");
    if (!g) { tc_viewer_free(&v); tc_recorder_free(rec); free(m.data); unload(&a); return; }
    place_at = tc_v3_add(g->position, tc_v3(-g->rows[1] * g->radius * 0.5f, -g->rows[4] * g->radius * 0.5f, 0.3f));
    place_heading = atan2f(g->rows[1], -g->rows[4]);
    place_frame = PORTAL_PLACE_FRAME;
    for (i = 0; i < PORTAL_FRAMES && !pending; i++) {
        if (i == place_frame) place_ed(&v);
        tc_viewer_update(&v, 1.0f / 60);
        tc_viewer_draws(&v, &c, &o);
        pending = tc_viewer_pending_level(&v);
    }
    check(pending != NULL, "Ed at the portal: the game asks for the next level");
    if (!pending) { place_frame = -1; tc_viewer_free(&v); tc_recorder_free(rec); free(m.data); unload(&a); return; }
    carry = *pending;
    { /* the game's progress goes with him (tc_viewer_carry.has_progress) */
        const tc_cast *cast = tc_viewer_cast(&v);
        check(cast && carry.has_progress && carry.story.powers == cast->globals.powers && carry.lives == cast->globals.lives &&
              !memcmp(carry.story.values, cast->globals.values, sizeof carry.story.values), "the level change carries the powers, lives and save values");
        printf("  carried: powers %#x, lives %u, save value 0 = %d\n", (unsigned)carry.story.powers, (unsigned)carry.lives, (int)carry.story.values[0]);
    }
    if (!load(&b, folder, carry.level)) {
        check(0, "the level the portal asks for loads");
        place_frame = -1;
        tc_viewer_free(&v);
        tc_recorder_free(rec);
        free(m.data);
        unload(&a);
        return;
    }
    describe(&d, &b, carry.level, 32, rec, &carry);
    tc_viewer_init(&after, &d); /* as the frontends: made first, the last one freed after */
    { /* ... and the next level starts from it, where it has a cast (changed here first, to see it is the carry's) */
        tc_viewer probe;
        tc_viewer_desc pd = d;
        tc_viewer_carry changed = carry;
        const tc_cast *cast;
        changed.story.powers = 0x0087;
        changed.lives = 3;
        changed.story.values[0] = 5;
        pd.carry = &changed;
        pd.recorder = NULL;
        tc_viewer_init(&probe, &pd);
        cast = tc_viewer_cast(&probe);
        if (cast)
            check(cast->globals.powers == 0x0087 && cast->globals.lives == 3 && cast->globals.values[0] == 5,
                  "the next level starts with the carried powers, lives and save values");
        else
            printf("  (%s has no cast: nothing to carry into)\n", carry.level);
        tc_viewer_free(&probe);
    }
    tc_viewer_free(&v);
    play(&after, 300);
    tc_viewer_free(&after);
    tc_recorder_free(rec);
    check(tc_replay_open(&r, m.data, m.size) == TC_OK && r.segment_count == 2, "through a portal: two segments");
    drift = replay_segment(&r, 0, &a, "sud0", &got);
    show("sud0", drift);
    snprintf(what, sizeof what, "sud0 -> %s (%u frames): the same run and the same level change", carry.level, got);
    check(drift && !drift->drifted && drift->carry_checked && !drift->carry_differs, what);
    place_frame = -1;
    drift = replay_segment(&r, 1, &b, carry.level, &got);
    show(carry.level, drift);
    check(drift && !drift->drifted && got == 300, "the level after the portal exact, from the recorded carry");
    tc_replay_close(&r);
    free(m.data);
    unload(&b);
    unload(&a);
}

/* What the Replays menu shows. */
static void summaries(const char *folder) {
    world w;
    memfile m = {0};
    tc_recorder *rec;
    tc_viewer v;
    tc_viewer_desc d;
    tc_replay r;
    tc_replay_summary s;
    char what[256];
    if (!load(&w, folder, "bar")) { printf("  (no bar: summaries skipped)\n"); return; }
    rec = tc_recorder_create(sink, &m);
    tc_recorder_note(rec, "started", "2026-11-06_003012");
    describe(&d, &w, "bar", 5, rec, NULL);
    tc_viewer_init(&v, &d);
    play(&v, 120);
    tc_recorder_mark(rec, NULL);
    tc_viewer_free(&v);
    describe(&d, &w, "bar", 6, rec, NULL);
    tc_viewer_init(&v, &d);
    play(&v, 60);
    tc_viewer_free(&v);
    tc_recorder_free(rec);
    tc_replay_open(&r, m.data, m.size);
    tc_replay_summarize(&r, &s);
    snprintf(what, sizeof what, "summary: \"%s\", \"%s\", \"%s\"", s.when, s.levels, s.details);
    check(!strcmp(s.when, "2026-11-06 00:30") && !strcmp(s.levels, "bar") && s.marks == 1 && s.playable &&
          strstr(s.details, "1 mark") && !strstr(s.details, "cleanly"), what);
    tc_replay_close(&r);
    tc_replay_open(&r, m.data, m.size - 3);
    tc_replay_summarize(&r, &s);
    check(s.playable && strstr(s.details, "did not end cleanly"), "cut short: still playable, and it says so");
    tc_replay_close(&r);
    {   /* another format's file: refused, not misread */
        uint32_t other = TC_REC_VERSION + 1;
        memcpy(m.data + 4, &other, 4);
        check(tc_replay_open(&r, m.data, m.size) == TC_ERR_STALE, "another format version: refused");
    }
    free(m.data);
    unload(&w);
}

/* The level-saved table (global: tc_cast_level_saves_*): a segment that starts from a carry (a portal, a loaded game)
 * reads it, so a playback must start it from the recorded one, not from whatever the process holds then. Every
 * level-saved variable of sud0's cast gets another value in the table, the run is recorded on top of it, and then the
 * table is scrambled before the replay. */
static uint32_t level_key(const char *name, uint32_t edition) {
    uint32_t h = 2166136261u ^ edition;
    for (; *name; name++) h = (h ^ (uint32_t)(*name >= 'A' && *name <= 'Z' ? *name + 32 : *name)) * 16777619u;
    return h;
}

static uint32_t fill_saves(tc_viewer *v, const char *name, uint8_t delta) {
    const tc_cast *c = tc_viewer_cast(v);
    uint32_t i, n = 0;
    for (i = 0; c && i < c->count; i++) {
        const tc_cast_actor *a = &c->actors[i];
        const tc_ai_dsg_def *d = &a->model.dsg;
        uint16_t k;
        if (!a->ai->model || !a->ai->dsg) continue;
        for (k = 0; d->vars && k < d->count; k++) {
            int w = tc_ai_dsg_width(d->vars[k].type);
            tc_cast_level_value lv;
            if (!(d->vars[k].save & TC_AI_DSG_SAVE_LEVEL) || w <= 0 || w > 12 || d->vars[k].offset + (uint32_t)w > d->size) continue;
            memset(&lv, 0, sizeof lv);
            lv.level = level_key(name, v->level->edition);
            lv.perso = (uint16_t)a->entry->id;
            lv.var = k;
            lv.size = (uint8_t)w;
            memcpy(lv.bytes, a->ai->dsg + d->vars[k].offset, (size_t)w);
            lv.bytes[0] ^= delta;
            if (tc_cast_level_saves_put(&lv)) n++;
        }
    }
    return n;
}

static void saves(const char *folder) {
    world w;
    memfile m = {0};
    tc_recorder *rec;
    tc_viewer v;
    tc_viewer_desc d;
    tc_viewer_carry carry;
    tc_replay r;
    const tc_replay_drift *drift;
    uint32_t got = 0, n;
    char what[160];
    if (!load(&w, folder, "sud0")) { printf("  (no sud0: saves skipped)\n"); return; }
    describe(&d, &w, "sud0", 3, NULL, NULL);
    tc_viewer_init(&v, &d); /* to find the variables (a fresh start: the table is cleared) */
    n = fill_saves(&v, "sud0", 1);
    tc_viewer_free(&v);
    memset(&carry, 0, sizeof carry);
    strcpy(carry.level, "sud0"); /* arriving, as a portal's or a loaded game's level does: the table is read */
    rec = tc_recorder_create(sink, &m);
    describe(&d, &w, "sud0", 4, rec, &carry);
    tc_viewer_init(&v, &d);
    play(&v, 600);
    tc_viewer_free(&v);
    tc_recorder_free(rec);
    check(tc_replay_open(&r, m.data, m.size) == TC_OK && r.segment_count == 1 && r.segments[0].save_count == n && n > 0,
          "the segment holds the level-saved table it started from");
    printf("  %u level-saved values in sud0's table\n", n);
    tc_cast_level_saves_clear();
    describe(&d, &w, "sud0", 3, NULL, NULL);
    tc_viewer_init(&v, &d);
    fill_saves(&v, "sud0", 2);
    tc_viewer_free(&v);
    drift = replay_segment(&r, 0, &w, "sud0", &got);
    show("sud0", drift);
    snprintf(what, sizeof what, "replayed over another table: exact (%u frames)", got);
    check(drift && !drift->drifted && got == 600, what);
    no_prepare = true;
    tc_cast_level_saves_clear();
    describe(&d, &w, "sud0", 3, NULL, NULL);
    tc_viewer_init(&v, &d);
    fill_saves(&v, "sud0", 2);
    tc_viewer_free(&v);
    drift = replay_segment(&r, 0, &w, "sud0", &got);
    no_prepare = false;
    check(drift && drift->drifted, "... and without putting it back it drifts (the table is what made the difference)");
    tc_cast_level_saves_clear();
    tc_replay_close(&r);
    free(m.data);
    unload(&w);
}

/* P in play. */
static void live_pause(const char *folder) {
    world w;
    tc_viewer v;
    tc_viewer_desc d;
    tc_camera before;
    tc_vec3 ed;
    float speed;
    uint32_t c, o;
    int i;
    bool moved;
    if (!load(&w, folder, "sud0")) { printf("  (no sud0: pause skipped)\n"); return; }
    describe(&d, &w, "sud0", 9, NULL, NULL);
    tc_viewer_init(&v, &d);
    for (i = 0; i < 120; i++) { tc_viewer_update(&v, 1.0f / 60); tc_viewer_draws(&v, &c, &o); }
    before = v.camera;
    ed = tc_viewer_player(&v)->position;
    speed = v.orbit_distance;
    tc_viewer_toggle_pause(&v);
    for (i = 0; i < 60; i++) {
        tc_viewer_set_action(&v, TC_VA_FORWARD, true);
        tc_viewer_mouse_look(&v, 10, 4);
        if (i == 5) tc_viewer_wheel(&v, 2);
        tc_viewer_update(&v, 1.0f / 60);
        tc_viewer_draws(&v, &c, &o);
    }
    moved = tc_v3_distance(v.camera.position, before.position) > 1;
    check(moved && tc_v3_distance(v.camera.position, ed) < 25, "paused in play: the camera turns, staying round Ed (Forward held does nothing)");
    check(tc_v3_distance(tc_viewer_player(&v)->position, ed) == 0, "... and Ed stands");
    tc_viewer_release_all(&v);
    tc_viewer_toggle_pause(&v);
    check(!memcmp(&before, &v.camera, sizeof before) && v.orbit_distance == speed && !v.inspecting, "resumed: the camera exactly where it was");
    tc_viewer_free(&v);
    unload(&w);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "../files/out/ttlv";
    char se[512];
    snprintf(se, sizeof se, "%s/../se/ttlv", dir);
    printf("retail\n");
    session(dir, "sud0", 900);
    session(dir, "Land", 600);
    session(dir, "north", 1200);
    printf("Special Edition\n");
    session(se, "sud0", 600);
    session(se, "outro", 600);
    printf("level change\n");
    chain(dir);
    portal(dir);
    printf("level-saved table\n");
    saves(dir);
    printf("pausing\n");
    live_pause(dir);
    printf("the Replays menu\n");
    summaries(dir);
    printf(failures ? "%d FAILED\n" : "ok\n", failures);
    return failures != 0;
}
