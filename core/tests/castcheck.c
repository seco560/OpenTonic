/* The cast (tc_cast.h, .ttlv CAST) through the viewer, per level: Ed stands 10 s, then runs 2 s; how many persos are
 * awake and thinking, the primitives their scripts skipped, every frame's draw list valid. Then Ed is put at every
 * perso that sleeps behind an activation radius (PROC 18 / 20: pickups, props) for 2 s each, and the check counts the
 * ones that wake (their AI runs) and the ones that take themselves out (PROC 257: picked up). Ed must still run at the
 * end. The levers and machines (every perso may force Ed: forcecheck judges the others): a lever takes Ed over on
 * Action and lets him go; a popcorn machine makes him Super Ed, drawn with other parts, until it wears off. Usage:
 * castcheck DIR [level ...] (default: sud0 north Land). Env: FORCE_TRACE (who forces Ed), GAP_TRACE (the first-frame pose gaps). Test-only stdio. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "tonic/tonic.h"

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

static int failures, bad_frames;
static uint32_t lines_heard;
static uint32_t cast_draws;

static void check(int ok, const char *what) {
    printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

static tc_view_draw saved[4096];
static uint32_t saved_count;

/* The largest distance between the same perso part's origin in the saved draws and in the last frame's. */
static float pose_gap(tc_viewer *v) {
    uint32_t count, opaque, i, k;
    const tc_view_draw *d = tc_viewer_draws(v, &count, &opaque);
    float gap = 0;
    for (i = 0; i < count; i++) {
        float best = INFINITY;
        if (d[i].mesh < v->perso_first || d[i].mesh >= v->ed_first) continue;
        for (k = 0; k < saved_count; k++) /* the nearest draw of the same mesh (an object shown by two channels: two) */
            if (saved[k].mesh == d[i].mesh) {
                float dx = d[i].model.m[12] - saved[k].model.m[12], dy = d[i].model.m[13] - saved[k].model.m[13],
                      dz = d[i].model.m[14] - saved[k].model.m[14];
                best = fminf(best, sqrtf(dx * dx + dy * dy + dz * dz));
            }
        if (best < INFINITY && best > gap && getenv("GAP_TRACE")) {
            uint32_t m = d[i].mesh - v->perso_first, pi = 0;
            const tc_cast *c = tc_viewer_cast(v);
            const tc_cast_actor *a;
            while (pi < v->level->perso_count && m >= v->level->persos[pi].part_count) m -= v->level->persos[pi++].part_count;
            a = c ? tc_cast_actor_of(c, pi) : NULL;
            printf("    gap %.3f: prso %u perso %d state %u frame %.2f\n", (double)best, pi, a ? (int)a->entry->id : -1,
                   a ? (unsigned)a->ai->state : 0, a ? (double)a->ai->state_frame : 0.0);
        }
        if (best < INFINITY) gap = fmaxf(gap, best);
    }
    return gap;
}

/* A portal or level changer the cast runs (TC_CAST2_MOVES_MAIN: an arch, a zone teleport, a walk-in passage, Doc's way
 * home ...; portalcheck tests those): not one of the levers, machines or pit markers below, though it may force Ed too. */
static bool cast_portal(const tc_viewer *v, uint32_t id) {
    const tc_cast *c = tc_viewer_cast(v);
    uint32_t i;
    for (i = 0; c && i < c->count; i++)
        if (c->actors[i].entry->id == id) return (c->actors[i].entry->flags2 & TC_CAST2_MOVES_MAIN) != 0;
    return false;
}

/* Its scripts hold a ForceBehaviour / ForceReflex (PROC 237 / 238). */
static bool forces_others(const tc_ai_model *m) {
    uint32_t n;
    for (n = 0; n < m->node_count; n++)
        if (m->nodes[n].type == TC_AI_PROC && (m->nodes[n].param == 237 || m->nodes[n].param == 238)) return true;
    return false;
}

/* Whether its scripts force the main actor's falling death (ForceBehaviour(.., B60): the holes of nothingness, World's
 * fall height): the pit markers, among the many invisible persos allowed to force him since 2026-11-17 (the signposts'
 * and explainers' triggers hold him for their text). */
static bool forces_fall(const tc_ai_model *m) {
    uint32_t n;
    for (n = 0; n + 2 < m->node_count; n++)
        if (m->nodes[n].type == TC_AI_PROC && m->nodes[n].param == 237 && m->nodes[n + 2].type == TC_AI_BEHAVIOUR &&
            m->nodes[n + 2].param == 60)
            return true;
    return false;
}

/* Where a marker takes him: the middle of its first ZDD zone's first primitive (the SE's lie beside the perso), else half
 * a unit above the perso. A box is entered a unit under its top, as he falls in. */
static tc_vec3 marker_place(const tc_cast_actor *a) {
    const tc_cast_zone_prim *q = a->entry->zone_count && a->entry->zones[0].count ? a->entry->zones[0].prims : NULL;
    const float *m = a->entry->zone_inverse;
    tc_vec3 at;
    if (!q) return tc_v3_add(a->ai->position, tc_v3(0, 0, 0.5f));
    at = q->a;
    if (q->kind == 8) at = tc_v3((q->a.x + q->b.x) / 2, (q->a.y + q->b.y) / 2, fmaxf(q->b.z - 1, (q->a.z + q->b.z) / 2));
    at = tc_v3(at.x - m[3], at.y - m[7], at.z - m[11]); /* a rotation's inverse is its transpose */
    return tc_v3(m[0] * at.x + m[4] * at.y + m[8] * at.z, m[1] * at.x + m[5] * at.y + m[9] * at.z,
                 m[2] * at.x + m[6] * at.y + m[10] * at.z);
}

static void save_draws(tc_viewer *v) {
    uint32_t count, opaque;
    const tc_view_draw *d = tc_viewer_draws(v, &count, &opaque);
    saved_count = count < 4096 ? count : 4096;
    memcpy(saved, d, saved_count * sizeof(*d));
}

static uint32_t cast_sounds;

static void frame(tc_viewer *v) {
    uint32_t count, opaque, i, k;
    const tc_view_draw *d;
    const tc_cast *c;
    { /* the player takes each line away (Jump), as he must: a character's line holds Ed (docs/ENGINE.md "Speech") */
        static int tapped;
        if (tc_viewer_speech(v) || tapped) {
            tapped = !tapped && tc_viewer_speech(v);
            lines_heard += tapped;
            tc_viewer_set_action(v, TC_VA_JUMP, tapped);
        }
    }
    tc_viewer_update(v, 1.0f / 60);
    if ((c = tc_viewer_cast(v)) != NULL) cast_sounds += c->sounds_out_count; /* the last tick's (a frame has 0-1 ticks) */
    d = tc_viewer_draws(v, &count, &opaque);
    cast_draws = 0;
    for (i = 0; i < count; i++) {
        const tc_mesh *m = tc_viewer_mesh(v, d[i].mesh);
        if (!m || !m->index_count || d[i].first_index + d[i].index_count > m->index_count) { bad_frames++; break; }
        for (k = 0; k < 16; k++)
            if (!(d[i].model.m[k] == d[i].model.m[k])) { bad_frames++; break; }
        if (d[i].mesh >= v->perso_first && d[i].mesh < v->ed_first) cast_draws++;
    }
}

static void run(tc_viewer *v, float seconds, uint32_t actions) {
    int i, n = (int)(seconds * 60 + 0.5f), a;
    for (a = 0; a < TC_VA_COUNT; a++) tc_viewer_set_action(v, (tc_view_action)a, (actions >> a) & 1u);
    for (i = 0; i < n; i++) frame(v);
    tc_viewer_release_all(v);
}

/* How far Ed runs in 2 s, forward or else back (beside a prop he may face a wall). */
/* Ed's parts drawn this frame, as a bit set over his part list (up to 256). */
static void ed_parts(tc_viewer *v, uint32_t *bits) {
    uint32_t count, opaque, i;
    const tc_view_draw *d = tc_viewer_draws(v, &count, &opaque);
    memset(bits, 0, 8 * sizeof(uint32_t));
    for (i = 0; i < count; i++)
        if (d[i].mesh >= v->ed_first && d[i].mesh < v->ed_first + 256 && d[i].mesh < v->ed_first + v->level->ed.part_count)
            bits[(d[i].mesh - v->ed_first) / 32] |= 1u << ((d[i].mesh - v->ed_first) % 32);
}

static float best_run(tc_viewer *v) {
    float best = 0;
    int k;
    static const tc_view_action ways[] = {TC_VA_FORWARD, TC_VA_BACK, TC_VA_LEFT, TC_VA_RIGHT}; /* a wall may be on any side */
    for (k = 0; k < 4 && best <= 2; k++) {
        tc_vec3 a = tc_viewer_player(v)->position, b;
        run(v, 2, 1u << ways[k]);
        b = tc_viewer_player(v)->position;
        best = fmaxf(best, sqrtf((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y)));
        if (tc_viewer_driver(v) && tc_viewer_driver(v)->portal >= 0) break; /* an arch took him: no more ways to try */
    }
    return best;
}

static void skipped(const tc_cast *c) {
    static const char *kinds[] = {"KW", "COND", "OP", "FUNC", "PROC", "META", "6", "7", "8", "FIELD"};
    static uint32_t u[10 * TC_AI_UNKNOWN_STRIDE];
    uint32_t i, k, shown = 0, total = 0;
    tc_cast_unknown(c, u);
    for (i = 0; i < 10 * TC_AI_UNKNOWN_STRIDE; i++) total += u[i];
    printf("  skipped primitive uses %u; most:", total);
    for (k = 0; k < 12; k++) { /* the 12 most used */
        uint32_t best = 0, bi = 0;
        for (i = 0; i < 10 * TC_AI_UNKNOWN_STRIDE; i++) if (u[i] > best) best = u[i], bi = i;
        if (!best) break;
        printf(" %s_%u(%u)", kinds[bi / TC_AI_UNKNOWN_STRIDE], bi % TC_AI_UNKNOWN_STRIDE, best);
        u[bi] = 0;
        shown++;
    }
    printf("%s\n", shown ? "" : " none");
}

static void level(const char *dir, const char *name) {
    char path[1024], status[512];
    size_t size, ai_size = 0;
    uint8_t *data, *ai;
    tc_level lv;
    tc_viewer v;
    tc_viewer_desc desc;
    const tc_cast *c;
    tc_vec3 start, end;
    uint32_t i, sleepers = 0, visited = 0, unreached = 0, woke = 0, taken = 0, before_inactive = 0, most_awake = 0;
    float moved;
    uint32_t k;
    double frame_ms;
    printf("%s:\n", name);
    cast_sounds = 0;
    snprintf(path, sizeof(path), "%s/%s.ttlv", dir, name);
    if (!(data = read_file(path, &size)) || tc_level_load(&lv, data, size) != TC_OK) {
        free(data);
        check(0, "the level loads");
        return;
    }
    free(data);
    snprintf(path, sizeof(path), "%s/%s.ttai", dir, name);
    ai = read_file(path, &ai_size);
    memset(&desc, 0, sizeof(desc));
    desc.level = &lv;
    desc.level_name = name;
    desc.ai_data = ai;
    desc.ai_size = ai_size;
    desc.seed = 7;
    if (tc_viewer_init(&v, &desc) != TC_OK) { check(0, "the viewer starts"); free(ai); tc_level_free(&lv); return; }
    if (!v.playing && tc_viewer_can_play(&v)) tc_viewer_toggle_play(&v);
    c = tc_viewer_cast(&v);
    printf("  CAST: %u entries, %u families; running %u\n", lv.cast.count, lv.cast.family_count, c ? c->count : 0);
    if (!c) { /* a .ttlv without CAST: Ed alone, for comparison */
        for (i = 0; i < 600; i++) frame(&v);
        start = tc_viewer_player(&v)->position;
        run(&v, 2, 1u << TC_VA_FORWARD);
        end = tc_viewer_player(&v)->position;
        printf("  no cast: Ed ran %.1f in 2 s\n", (double)sqrtf((end.x - start.x) * (end.x - start.x) + (end.y - start.y) * (end.y - start.y)));
        tc_viewer_free(&v); free(ai); tc_level_free(&lv); return;
    }
    check(c->count > 0 && c->count * 10 >= lv.cast.count * 9, "the cast runs (at least 90 % of the entries load)");

    { /* first frame: the cast's poses (initial states) against the baked loops (the simple controller draws those) */
        uint32_t with_cast, baked;
        float gap;
        tc_viewer_toggle_pause(&v); /* both at time 0: the cast's initial states, the baked loops' first sample */
        frame(&v);
        with_cast = cast_draws;
        save_draws(&v);
        tc_viewer_toggle_ai(&v);
        frame(&v);
        baked = cast_draws;
        gap = pose_gap(&v);
        tc_viewer_toggle_ai(&v);
        tc_viewer_toggle_pause(&v);
        printf("  first frame: %u perso parts drawn from the cast, %u from the baked loops; the same part at most %.3f "
               "apart\n", with_cast, baked, (double)gap);
        check(with_cast * 2 >= baked && with_cast <= baked * 2, "the cast draws about the persos the baked loops do");
        check(gap < 0.01f, "... and poses them as the baked loops at their start");
    }
    { /* 10 s standing. Raw script sounds per perso (before the throttle: a script that replays one floods the
       * mixer, cavedoc's HEG_Inventaire did 1600 in 10 s), and who stops being drawn though Ed was never near */
        static uint32_t raw[2048];
        static int drawn_at_start[2048];
        uint32_t worst = 0, worst_id = 0, vanished = 0, scene_out = 0;
        clock_t t0;
        for (i = 0; i < c->count && i < 2048; i++) {
            tc_mat34 w; const tc_cast_anim *an; tc_sample sm;
            raw[i] = 0;
            drawn_at_start[i] = tc_cast_pose(c, &c->actors[i], 0, &w, &an, &sm);
        }
        t0 = clock();
        for (k = 0; k < 600; k++) {
            uint32_t ticks_before = c->main->time_ms;
            frame(&v);
            if (c->awake > most_awake) most_awake = c->awake;
            if (c->main->time_ms != ticks_before) /* a tick ran: count its raw sounds once (an actor whose AI did not run
                                                    * keeps its last step's list: not sounds of this tick) */
                for (i = 0; i < c->count && i < 2048; i++) raw[i] += c->actors[i].thought ? c->actors[i].ai->sound_count : 0;
        }
        frame_ms = (double)(clock() - t0) * 1000 / CLOCKS_PER_SEC / 600;
        for (i = 0; i < c->count && i < 2048; i++) {
            tc_mat34 w; const tc_cast_anim *an; tc_sample sm;
            if (raw[i] > worst) worst = raw[i], worst_id = c->actors[i].entry->id;
            if (drawn_at_start[i] && !tc_cast_pose(c, &c->actors[i], 0, &w, &an, &sm) && !c->actors[i].ai->near_main_ms) {
                if (c->actors[i].entry->flags & TC_CAST_SCENE) { scene_out++; continue; } /* the scene's own removals */
                vanished++;
                printf("    vanished: perso %u\n", (unsigned)c->actors[i].entry->id);
            }
        }
        printf("  10 s standing: most sounds from one perso %u (perso %u); %u drawn persos vanished far from Ed; "
               "%.2f ms per frame (core, headless)\n", worst, worst_id, vanished, frame_ms);
        if (scene_out) printf("  scene actors (TC_CAST_SCENE) that took themselves out: %u\n", scene_out);
        check(worst <= 40, "no perso replays sounds (at most 40 in 10 s standing, before the throttle)");
        check(vanished == 0, "no drawn perso leaves the world while Ed is far (story checks keep them as props)");
        check(frame_ms < 4, "the core's frame stays under 4 ms headless");
    }
    for (i = 0; i < c->count; i++) {
        const tc_ai_perso *p = c->actors[i].ai;
        if (!p->active) before_inactive++;
        else if (p->radius2 > 0) sleepers++;
    }
    printf("  after 10 s standing: up to %u awake, %u thinking, %u asleep behind a radius, %u out of the world; "
           "%u perso parts drawn\n", most_awake, c->thinking, sleepers, before_inactive, cast_draws);
    skipped(c);
    printf("  lines dismissed so far: %u\n", lines_heard);
    printf("  Ed: behaviour %u, reflex %u, state %u, last forced by perso %d\n", (unsigned)c->main->normal.behaviour,
           (unsigned)c->main->reflex.behaviour, (unsigned)c->main->state, (int)c->main->forced_by);
    { /* a scripted picture or the director's shot holds Ed (tc_viewer.picture_left / director): the player taps Jump to
       * get past them (port choice), as many times as it takes, at most 20 */
        int taps = 0;
        while ((v.game->picture_left > 0 || tc_viewer_directed(&v)) && taps < 20) {
            run(&v, 0.1f, 1u << TC_VA_JUMP);
            run(&v, 0.1f, 0);
            taps++;
        }
        if (taps) printf("  scripted pictures / camera: %d Jump taps to get past them%s\n", taps,
                         v.game->picture_left > 0 || tc_viewer_directed(&v) ? " (still held)" : "");
        for (k = 0; taps && k < 120; k++) frame(&v); /* landed again */
    }
    start = tc_viewer_player(&v)->position;
    moved = best_run(&v);
    printf("  Ed ran %.1f in 2 s\n", (double)moved);
    check(moved > 2, "Ed runs with the cast awake");
    { /* Dying: Ed's hit points to 0; his scripts (death, the cover, GameAction0 or the 'death' level) and the port's
       * respawn (tc_ed_ai) must bring him back playing within 15 s */
        uint32_t f2, back = 0;
        const bool skier = strcmp(name, "Totalski") == 0 || strcmp(name, "skymap") == 0;
        tc_player_teleport((tc_player *)tc_viewer_player(&v), start, 0);
        run(&v, 1, 0);
        c->main->hit_points = 0;
        if (skier) tc_ai_force_behaviour(c->main, 9); /* he dies by crashing with no hit points (B9 -> B16 -> B15) */
        for (f2 = 0; f2 < 60 * 15 && !back; f2++) {
            frame(&v);
            if (f2 > 60 && v.game->phase == TC_GP_PLAY && c->main->hit_points > 0) back = f2;
        }
        run(&v, 2, 0);
        if (skier) { /* he sits at the start gate again (B2), until Jump */
            run(&v, 0.1f, 1u << TC_VA_JUMP);
            run(&v, 3, 0);
        }
        moved = best_run(&v);
        printf("  died: back playing after %.1f s (HP %d, behaviour %u), then ran %.1f\n", back / 60.0,
               (int)c->main->hit_points, (unsigned)c->main->normal.behaviour, (double)moved);
        if (c->main->reflex.behaviour == (uint32_t)c->main->model->normal_count + 13)
            printf("  info  Super Ed (BigBoss's lasts the level) does not die of hit points\n");
        else {
            /* running he may reach a portal (SE LeCanyon: its exit arch is 6.3 behind the start, its zone reaches 5):
             * the walk-in takes him then, which still shows he was under control if he moved first */
            const tc_ed_ai *dr = tc_viewer_driver(&v);
            bool portal = dr && dr->portal >= 0 && moved > 1;
            if (portal) printf("  (he ran into a portal, which took him: walk-in behaviour %u)\n", (unsigned)c->main->normal.behaviour);
            check(back && (moved > 2 || portal), "Ed dies and comes back (the port's respawn), and runs");
        }
    }

    /* Ed at each sleeper (its origin, 0.5 up), 2 s; pickups take themselves out */
    for (i = 0; i < c->count; i++) {
        const tc_cast_actor *a = &c->actors[i];
        const tc_ai_perso *p = a->ai;
        uint32_t k, thought = 0;
        if (!p->active || !(p->radius2 > 0)) continue;
        visited++;
        tc_player_teleport((tc_player *)tc_viewer_player(&v), tc_v3_add(p->position, tc_v3(0, 0, 0.5f)), 0);
        {
            unsigned before = c->main->normal.behaviour;
            float nearest = INFINITY; /* where the cast saw him (after his ticks) */
            for (k = 0; k < 120 && p->active; k++) {
                frame(&v);
                thought += a->thought;
                nearest = fminf(nearest, tc_v3_distance(c->main->position, p->position));
            }
            if (!thought && nearest > 2) { unreached++; continue; } /* he was held elsewhere */
            if (getenv("FORCE_TRACE") && c->main->normal.behaviour != before)
                printf("    visiting perso %u: Ed B%u -> B%u (reflex %u)\n", (unsigned)a->entry->id, before,
                       (unsigned)c->main->normal.behaviour, (unsigned)c->main->reflex.behaviour);
        }
        woke += thought > 0;
        if (c->main->forced_by == (int32_t)a->entry->id && getenv("FORCE_TRACE"))
            printf("    perso %u forced Ed: behaviour %u reflex %u\n", (unsigned)a->entry->id,
                   (unsigned)c->main->normal.behaviour, (unsigned)c->main->reflex.behaviour);
        if (!p->active) {
            taken++;
            if (taken <= 8) printf("    taken: perso %u (state %u)\n", (unsigned)a->entry->id, (unsigned)p->state);
        }
    }
    printf("  Ed visited %u sleepers (%u not reached: he was held where an earlier visit left him): %u woke, %u took "
           "themselves out; cast sound events heard %u\n", visited, unreached, woke, taken, cast_sounds);
    visited -= unreached;
    check(visited == 0 || woke * 10 >= visited * 9, "the sleepers wake when Ed comes within their radius");
    /* The levers and the popcorn machines: Ed beside one, Action; he must be taken over (B47, B11), then let go (back to
     * running). Only drawn ones whose scripts force him (PROC 237 / 238). Since 2026-11-19 every perso may force Ed
     * (tools/ttre/cast.py KEPT_OFF_MAIN): the others it takes are forcecheck's, which judges every forcer of every
     * level. */
    for (i = 0; i < c->count; i++) {
        const tc_cast_actor *a = &c->actors[i];
        int side, k, taken_over = 0;
        unsigned forced_into = 0, held_on, state_before, state_after;
        if (!(a->entry->flags & TC_CAST_MAY_FORCE_MAIN) || !a->ai->active || a->entry->prso == 0xFFFF ||
            cast_portal(&v, a->entry->id) || !forces_others(&a->model))
            continue;
        /* each from a fresh level: an earlier visit can leave Ed in another behaviour (Action by a grille he cannot
         * work yet: B69), and the next machine then never takes him (Land: the grille 53 beside the machine 54) */
        tc_viewer_free(&v);
        if (tc_viewer_init(&v, &desc) != TC_OK) { check(0, "the viewer starts again"); free(ai); tc_level_free(&lv); return; }
        c = tc_viewer_cast(&v);
        a = &c->actors[i];
        run(&v, 1, 0);
        /* a level's opening scene holds Ed first (Land's entrance camera, cock01's guard, pyramide's projector: allowed
         * since 2026-11-17): let it end (frame() takes the lines away), or a visit lands in it */
        for (k = 0; k < 60 && (c->main->normal.behaviour == 15 || c->main->normal.behaviour == 102); k++) run(&v, 0.5f, 0);
        for (side = 0; side < 4 && !taken_over; side++) {
            float h = side * TC_PI / 2;
            tc_player_teleport((tc_player *)tc_viewer_player(&v),
                               tc_v3_add(a->ai->position, tc_v3(1.2f * sinf(h), -1.2f * cosf(h), 0.3f)), h + TC_PI);
            run(&v, 1, 0);
            run(&v, 0.1f, 1u << TC_VA_ACTION);
            for (k = 0; k < 360; k++) {
                frame(&v);
                if (!taken_over && c->main->forced_by == (int32_t)a->entry->id) forced_into = c->main->normal.behaviour;
                taken_over |= c->main->forced_by == (int32_t)a->entry->id;
            }
        }
        if (taken_over && forced_into != 11 && forced_into != 47) { /* not a lever's or a machine's: forcecheck's */
            printf("  info  perso %u took Ed into B%u: forcecheck judges it\n", (unsigned)a->entry->id, forced_into);
            continue;
        }
        if (forced_into == 11) { /* a popcorn (Crunch) machine: Super Ed (Ed's B11 -> B93, reflex R13 until dsg15 ms) */
            uint32_t r13 = (uint32_t)c->main->model->normal_count + 13, t, super_at = 0, ended_at = 0;
            float ms = tc_ai_dsgvar_float(c->main, 15), ran;
            uint32_t normal_parts[8], super_parts[8], differ = 0, w;
            for (t = 0; t < 60 * 15 && !super_at; t++) { frame(&v); if (c->main->reflex.behaviour == r13) super_at = t + 1; }
            run(&v, 1, 0);
            ed_parts(&v, super_parts);
            ran = best_run(&v);
            for (t = 0; super_at && t < (uint32_t)(ms * 0.06f) + 60 * 6 && !ended_at; t++) {
                frame(&v);
                /* his mode too (dsg0, 100 and up: Super Ed): falling off a ledge takes another reflex for a moment */
                if (c->main->reflex.behaviour != r13 && tc_ai_dsgvar_float(c->main, 0) < 100) ended_at = t + 1;
            }
            run(&v, 3, 0);
            ed_parts(&v, normal_parts); /* standing again, after it wore off */
            for (w = 0; w < 8; w++) differ += (uint32_t)__builtin_popcount(normal_parts[w] ^ super_parts[w]);
            printf("  machine perso %u: %u of Ed's drawn parts differ between Super Ed and Ed after it\n",
                   (unsigned)a->entry->id, differ);
            printf("  machine perso %u: Super Ed (R13) after %.1f s, ran %.1f in 2 s as him, over %.1f s later (dsg15 %.0f ms);"
                   " behaviour then %u\n", (unsigned)a->entry->id, super_at / 60.0, (double)ran,
                   ended_at ? 2 + ended_at / 60.0 : -1.0, (double)ms, (unsigned)c->main->normal.behaviour);
            check(!ended_at || differ > 0, "Super Ed is drawn with other parts than Ed");
            check(super_at && ran > 2 && (ended_at || ms > 600000),
                  "a machine makes Ed Super Ed, who runs, and it wears off (BigBoss's lasts the level)");
            continue;
        }
        /* holding it (Ed's B48): Action pulls, Jump lets go */
        held_on = c->main->normal.behaviour;
        state_before = a->ai->state;
        run(&v, 0.1f, 1u << TC_VA_ACTION);
        run(&v, 3, 0);
        state_after = a->ai->state;
        run(&v, 0.1f, 1u << TC_VA_JUMP);
        run(&v, 2, 0);
        if (c->main->normal.behaviour == held_on && held_on != 87) { /* still holding: try the other ways out */
            printf("    still in B%u (dsg3 %.0f, dsg13 %.0f): Action, then Shoot\n", held_on,
                   (double)tc_ai_dsgvar_float(c->main, 3), (double)tc_ai_dsgvar_float(c->main, 13));
            run(&v, 0.1f, 1u << TC_VA_ACTION);
            run(&v, 3, 0);
            run(&v, 0.1f, 1u << TC_VA_SHOOT);
            run(&v, 2, 0);
            if (c->main->normal.behaviour == held_on) { /* B48: lean it (left: dsg13 1), then Action lets go */
                run(&v, 1, 1u << TC_VA_LEFT);
                run(&v, 2, 0);
                printf("    leant left: dsg13 %.0f, state %u, wanted %u\n", (double)tc_ai_dsgvar_float(c->main, 13),
                       (unsigned)c->main->state, (unsigned)c->main->wanted_state);
                run(&v, 0.1f, 1u << TC_VA_ACTION);
                run(&v, 3, 0);
            }
            printf("    then B%u\n", (unsigned)c->main->normal.behaviour);
        }
        { /* a chameleon (docs/ENGINE.md "The chameleons"): Ed's Action at its generator makes it the player; Action in
           * it gives the player back to Ed, where it stands. The presses above may have left it in control */
            int k;
            for (k = 0; k < 3 && (c->globals.main_character != 0 || !c->main->active); k++) {
                run(&v, 3, 0);
                if (c->globals.main_character == 0 && c->main->active) break;
                printf("    a chameleon (perso %d) has the player: Action gives him back\n", c->globals.main_character);
                run(&v, 0.2f, 1u << TC_VA_ACTION);
                run(&v, 5, 0);
            }
            check(c->globals.main_character == 0 && c->main->active, "the player is Ed's again (no chameleon keeps him)");
        }
        moved = best_run(&v);
        printf("  lever perso %u: held in B%u; Action: lever state %u -> %u;", (unsigned)a->entry->id, held_on,
               (unsigned)state_before, (unsigned)state_after);
        printf("  lever perso %u: Ed taken over %s (into B%u); then behaviour %u, ran %.1f\n", (unsigned)a->entry->id,
               taken_over ? "yes" : "no", forced_into, (unsigned)c->main->normal.behaviour, (double)moved);
        if (taken_over) check(moved > 2, "an allowed perso (a lever) that takes Ed over on Action lets him go");
        else printf("  info  perso %u did not take Ed over from beside it\n", (unsigned)a->entry->id);
    }
    tc_viewer_status(&v, NULL, status, sizeof(status));
    printf("  status: %s\n", status);
    tc_player_teleport((tc_player *)tc_viewer_player(&v), start, 0);
    run(&v, 1, 0);
    start = tc_viewer_player(&v)->position;
    run(&v, 2, 1u << TC_VA_FORWARD);
    end = tc_viewer_player(&v)->position;
    moved = sqrtf((end.x - start.x) * (end.x - start.x) + (end.y - start.y) * (end.y - start.y));
    printf("  after the visits: Ed in behaviour %u, reflex %u, state %u, last forced by %d; ran %.1f\n",
           (unsigned)c->main->normal.behaviour, (unsigned)c->main->reflex.behaviour, (unsigned)c->main->state,
           (int)c->main->forced_by, (double)moved);
    /* Info only: the visits put Ed in arbitrary places (into holes, onto props, mid-air), and some leave him in a
     * behaviour he does not leave by running (Transit: B54 at the flight spy's spot, with that spy switched off too;
     * marmite: still holding a lever). The real check is "Ed runs with the cast awake" above. */
    printf("  info  Ed %s after the visits\n", moved > 2 ? "runs" : "does not run");
    /* Falling into a pit (docs/NOTES.md "Falling into pits"): the invisible markers allowed to force Ed that are not
     * always awake are the holes of nothingness (ZOR_LesTrousDeNeantCestBonMangezEn), plus north's World below z -105. Ed
     * dropped into one's zone must be put into his falling death (B60: falling, B77's 1000 ms, the cover) within
     * 1 s, covered within 1.2 s of it, or of his landing when that comes first (R28) (carota and Land have pit floors 8-18 below their markers,
     * in his own sector's collision list: the original's data), and back playing; twice for the first marker (each
     * fires once and takes itself out; the respawn brings it back: tc_cast_respawn). In a fresh viewer: the visits
     * above leave Ed anywhere, even stepping into a portal. */
    tc_viewer_free(&v);
    if (tc_viewer_init(&v, &desc) != TC_OK) { check(0, "the viewer starts again"); free(ai); tc_level_free(&lv); return; }
    c = tc_viewer_cast(&v);
    run(&v, 3, 0);
    for (i = 0; i <= c->count; i++) {
        const tc_cast_actor *a = i < c->count ? &c->actors[i] : NULL;
        tc_vec3 at;
        uint32_t f, fell_at = 0, covered_at = 0, back_at = 0, landed = 0, struck_at = 0, limit;
        char what[160];
        static int second_fall;
        if (i == 0) second_fall = 0;
        if (a) {
            if (!(a->entry->flags & TC_CAST_MAY_FORCE_MAIN) || (a->entry->flags & TC_CAST_ALWAYS_AWAKE) ||
                a->entry->prso != 0xFFFF || !a->ai->active || cast_portal(&v, a->entry->id) || !forces_fall(&a->model))
                continue;
            at = marker_place(a);
        } else if (strcmp(name, "north") == 0 && lv.edition == 0) { /* retail north (the SE's is another map) */
            at = tc_v3(0, 0, -100); /* World's R0: z < -105 */
        } else continue;
        tc_player_teleport((tc_player *)tc_viewer_player(&v), at, 0);
        for (f = 0; f < 60 * 12 && !back_at; f++) {
            frame(&v);
            if (!fell_at && c->main->normal.behaviour == 60) fell_at = f + 1;
            if (fell_at && !covered_at && !struck_at && c->main->normal.behaviour == 102) struck_at = f + 1;
            if (fell_at && !covered_at && v.game->phase != TC_GP_PLAY) covered_at = f + 1;
            if (fell_at && !covered_at && (c->main->contacts & (TC_AI_CONTACT_GROUND | TC_AI_CONTACT_SLOPE))) landed++;
            if (covered_at && v.game->phase == TC_GP_PLAY && c->main->hit_points > 0) back_at = f + 1;
        }
        printf("  pit %s %u at (%.1f, %.1f, %.1f): falling death after %.2f s, covered %.2f s later, on ground %u "
               "frames before it, back playing after %.1f s\n", a ? "marker" : "World", a ? (unsigned)a->entry->id : 0,
               (double)at.x, (double)at.y, (double)at.z, fell_at / 60.0, covered_at > fell_at ? (covered_at - fell_at) / 60.0 : 0,
               landed, back_at / 60.0);
        snprintf(what, sizeof(what), "falling into the pit (%s %u): the falling death, the cover after 1 s, then back",
                 a ? "marker" : "World", a ? (unsigned)a->entry->id : 0);
        /* His falling reflex (R28), when he lands before the 1000 ms are up: B102, the landing state 141 to its end
         * (1.2 s), then B73 and the cover */
        limit = struck_at ? struck_at - fell_at + 84 : 72;
        check(fell_at && fell_at <= 60 && covered_at && covered_at - fell_at <= limit && back_at, what);
        run(&v, 1, 0);
        if (a && !second_fall) { second_fall = 1; i--; } /* the same pit again */
    }
    check(bad_frames == 0, "every frame's draw list is valid");
    bad_frames = 0;
    tc_viewer_free(&v);
    free(ai);
    tc_level_free(&lv);
}

/* sud0's wall across the river (the sector sctporte; docs/ENGINE.md "Game progress"): Suzy's first schedule drops it 50
 * (Proc_TranslateLocalSector) when Ed has power 7, and leaves it when he has not. Seen from the collision (a ray across
 * where it stands) and from the cast's moving sectors. An export from before the wall was kept has nothing to check. */
static int wall_run(const char *dir, uint16_t powers, bool *hit, float *z, bool *moved) {
    char path[1024];
    size_t size, ai_size = 0;
    uint8_t *data, *ai;
    tc_level lv;
    tc_viewer v;
    tc_viewer_desc desc;
    tc_cast *c;
    tc_collision *world;
    const uint8_t *solid;
    const tc_mat34 *m = NULL;
    tc_hit h;
    uint16_t i, sector = TC_SECTOR_NONE;
    snprintf(path, sizeof(path), "%s/sud0.ttlv", dir);
    if (!(data = read_file(path, &size)) || tc_level_load(&lv, data, size) != TC_OK) { free(data); return 0; }
    free(data);
    snprintf(path, sizeof(path), "%s/sud0.ttai", dir);
    ai = read_file(path, &ai_size);
    memset(&desc, 0, sizeof(desc));
    desc.level = &lv;
    desc.level_name = "sud0";
    desc.ai_data = ai;
    desc.ai_size = ai_size;
    desc.seed = 7;
    if (tc_viewer_init(&v, &desc) != TC_OK) { free(ai); tc_level_free(&lv); return 0; }
    if (!v.playing && tc_viewer_can_play(&v)) tc_viewer_toggle_play(&v);
    c = (tc_cast *)tc_viewer_cast(&v);
    for (i = 0; i < lv.sectors.count; i++)
        if (lv.sectors.sectors[i].name && !strcmp(lv.sectors.sectors[i].name, "sctporte")) sector = i;
    if (!c || sector == TC_SECTOR_NONE) { tc_viewer_free(&v); free(ai); tc_level_free(&lv); return 0; }
    c->globals.powers = powers; /* before the first tick: her schedule tests it at once */
    for (i = 0; i < 120; i++) frame(&v);
    m = tc_cast_sector_matrix(c, sector);
    *moved = m != NULL;
    *z = m ? m->m[11] : 0;
    world = tc_viewer_player(&v)->world;
    solid = world->solid;
    world->solid = NULL; /* every sector's triangles */
    *hit = tc_collision_raycast(world, tc_v3(-112, 45, 1), tc_v3(1, 0, 0), 20, &h) && h.distance > 6 && h.distance < 12;
    world->solid = solid;
    tc_viewer_free(&v);
    free(ai);
    tc_level_free(&lv);
    return 1;
}

static void river_wall(const char *dir) {
    bool hit_with, hit_without, moved_with, moved_without;
    float z_with, z_without;
    if (!wall_run(dir, 0, &hit_without, &z_without, &moved_without) || !wall_run(dir, TC_AI_POWERS_ALL, &hit_with, &z_with, &moved_with))
        return;
    printf("sud0's river wall: without power 7 %s (moved %d, z %.1f); with it %s (moved %d, z %.1f)\n",
           hit_without ? "it stands" : "nothing there", moved_without, (double)z_without,
           hit_with ? "it stands" : "nothing there", moved_with, (double)z_with);
    if (!hit_without && !moved_with) {
        printf("  info  this export has no wall and no sector the scripts can name (made before 2026-11-11: reinstall)\n");
        return;
    }
    check(hit_without && !moved_without, "without power 7 the wall across the river stands");
    check(moved_with && fabsf(z_with + 50) < 0.01f && !hit_with, "with power 7 Suzy drops it 50: the way is open");
}

/* The level's saved values (tc_cast.h): a pickup taken on one visit is not there on the next (the user, 2026-11-13:
 * "antidotes respawn BUT they still count as picked up"), and is there again in a new run. Totalski: the skier is put on
 * a bonus while he waits at the start. The way out is the viewer's own step (tc_cast_level_save, as its level change and
 * the debug menu's reload call it), then a viewer that arrives with a carry. */
static bool saves_open(const char *dir, const tc_viewer_carry *carry, tc_level *lv, tc_viewer *v, uint8_t **ai) {
    char path[1024];
    size_t size, ai_size = 0;
    uint8_t *data;
    tc_viewer_desc desc;
    snprintf(path, sizeof(path), "%s/Totalski.ttlv", dir);
    if (!(data = read_file(path, &size)) || tc_level_load(lv, data, size) != TC_OK) { free(data); return false; }
    free(data);
    snprintf(path, sizeof(path), "%s/Totalski.ttai", dir);
    *ai = read_file(path, &ai_size);
    memset(&desc, 0, sizeof(desc));
    desc.level = lv;
    desc.level_name = "Totalski";
    desc.ai_data = *ai;
    desc.ai_size = ai_size;
    desc.carry = carry;
    desc.seed = 7;
    if (tc_viewer_init(v, &desc) != TC_OK) { free(*ai); tc_level_free(lv); return false; }
    if (!v->playing && tc_viewer_can_play(v)) tc_viewer_toggle_play(v);
    return true;
}

static const tc_cast_actor *actor_of(const tc_cast *c, int32_t id) {
    return c && id > 0 && (uint32_t)id < c->id_count && c->by_id[id] >= 0 && (uint32_t)c->by_id[id] < c->count
               ? &c->actors[c->by_id[id]] : NULL;
}

static bool level_saved(const tc_cast_actor *a) {
    uint16_t k;
    for (k = 0; a->model.dsg.vars && k < a->model.dsg.count; k++)
        if (a->model.dsg.vars[k].save & TC_AI_DSG_SAVE_LEVEL) return true;
    return false;
}

static void taken_stays_taken(const char *dir) {
    tc_level lv;
    tc_viewer v;
    tc_viewer_carry *carry;
    uint8_t *ai;
    const tc_cast *c;
    const tc_cast_actor *a;
    int32_t taken = 0, other = 0, count_before = 0;
    uint32_t i, saved = 0;
    char what[256];
    int k;
    if (!saves_open(dir, NULL, &lv, &v, &ai)) return;
    printf("Totalski, a bonus taken and the level entered again:\n");
    c = tc_viewer_cast(&v);
    for (i = 0; c && i < c->count; i++) saved += level_saved(&c->actors[i]);
    if (!saved) {
        printf("  info  this export does not say which variables the level saves (made before 2026-11-13: reinstall)\n");
        tc_viewer_free(&v); free(ai); tc_level_free(&lv);
        return;
    }
    for (k = 0; k < 30; k++) frame(&v);
    for (i = 0; i < c->count && !taken; i++) { /* the first drawn, level-saved pickup that goes when the skier is on it */
        const tc_cast_actor *b = &c->actors[i];
        if (b->entry->prso == 0xFFFF || !b->ai->active || !level_saved(b) || !b->ai->removal_guard) continue;
        tc_player_teleport((tc_player *)tc_viewer_player(&v), b->ai->position, 0);
        for (k = 0; k < 240 && b->ai->active; k++) frame(&v);
        if (!b->ai->active) taken = b->entry->id;
    }
    for (i = 0; i < c->count && !other; i++) {
        const tc_cast_actor *b = &c->actors[i];
        if (b->entry->prso != 0xFFFF && b->ai->active && !b->ai->frozen && level_saved(b) && b->entry->id != taken) other = b->entry->id;
    }
    snprintf(what, sizeof(what), "the skier takes a pickup (perso %d); another (perso %d) is left", taken, other);
    check(taken && other, what);
    for (k = 0; k < 31; k++) count_before += c->globals.values[k] > 0 ? c->globals.values[k] : 0;
    carry = (tc_viewer_carry *)calloc(1, sizeof(*carry));
    snprintf(carry->level, sizeof(carry->level), "totalski");
    carry->has_progress = 1;
    carry->lives = c->globals.lives;
    carry->story.edition = (uint8_t)(c->level->edition + 1);
    carry->story.powers = c->globals.powers;
    memcpy(carry->story.values, c->globals.values, sizeof(carry->story.values));
    tc_cast_level_save(c);
    tc_viewer_free(&v); free(ai); tc_level_free(&lv);
    if (!taken || !other) { free(carry); return; }

    if (!saves_open(dir, carry, &lv, &v, &ai)) { check(0, "Totalski opens again"); free(carry); return; }
    for (k = 0; k < 90; k++) frame(&v);
    c = tc_viewer_cast(&v);
    a = actor_of(c, taken);
    snprintf(what, sizeof(what), "back in the level it is gone: active %d, frozen %d (it was %.0f away from the start)",
             a ? a->ai->active : -1, a ? a->ai->frozen : -1,
             a ? (double)tc_v3_distance(a->ai->position, tc_viewer_player(&v)->position) : 0.0);
    check(a && !a->ai->active && !a->ai->frozen, what);
    a = actor_of(c, other);
    check(a && a->ai->active && !a->ai->frozen, "the one not taken is still there");
    { int now = 0; for (k = 0; k < 31; k++) now += c->globals.values[k] > 0 ? c->globals.values[k] : 0;
      check(now == count_before, "and the counts are as they were"); }
    tc_viewer_free(&v); free(ai); tc_level_free(&lv);
    free(carry);

    if (!saves_open(dir, NULL, &lv, &v, &ai)) { check(0, "Totalski opens a third time"); return; }
    for (k = 0; k < 90; k++) frame(&v);
    a = actor_of(tc_viewer_cast(&v), taken);
    check(a && a->ai->active, "a new run (no carry): it is there again");
    tc_viewer_free(&v); free(ai); tc_level_free(&lv);
}


/* Ed's damage and life (2026-11-17; docs/ENGINE.md "Ed's damage and life"), on sud0: his hit points as the data starts
 * them (5 of 5, STDG), a boxing mushroom's punch takes one (his R0's hit list, B1, SubHitPoints), the floating mercury
 * gives one back, the 10th thermometer gives a life point more (HEG_Inventaire, the cheat-code reader's dsg26 + 10,
 * carried into a saved game), the explainer's text holds him until a button, and none at 0: his death, a life less. */
static tc_cast_actor *actor_id(tc_cast *c, int id) {
    uint32_t j;
    for (j = 0; j < c->count; j++) if (c->actors[j].entry->id == id) return &c->actors[j];
    return NULL;
}

static float fix_dsg26(tc_cast *c) {
    uint32_t j;
    for (j = 0; j < c->ghost_count; j++)
        if (c->ghosts[j].fix_role == 2) return tc_ai_dsgvar_float(&c->ghosts[j].ai, 26);
    return -1;
}

static void damage(const char *dir) {
    char path[1024];
    size_t size, ai_size = 0;
    uint8_t *data, *ai;
    tc_level lv;
    tc_viewer v;
    tc_viewer_desc desc;
    tc_cast *c;
    tc_cast_actor *a;
    int i, hp0, max0;
    snprintf(path, sizeof(path), "%s/sud0.ttlv", dir);
    if (!(data = read_file(path, &size)) || tc_level_load(&lv, data, size) != TC_OK) { free(data); return; }
    free(data);
    snprintf(path, sizeof(path), "%s/sud0.ttai", dir);
    ai = read_file(path, &ai_size);
    memset(&desc, 0, sizeof(desc));
    desc.level = &lv, desc.ai_data = ai, desc.ai_size = ai_size, desc.level_name = "sud0";
#define FRESH() do { if (tc_viewer_init(&v, &desc) != TC_OK) { check(0, "the viewer starts"); goto done; } \
                     c = (tc_cast *)tc_viewer_cast(&v); run(&v, 1, 0); } while (0)
    FRESH();
    hp0 = c->main->hit_points, max0 = c->main->hit_points_max;
    if (!c->main->model->has_std) { printf("  info  this export has no STDG (made before 2026-11-17: reinstall)\n"); tc_viewer_free(&v); goto done; }
    printf("sud0's Ed starts with %d of %d hit points (the data's std game)\n", hp0, max0);
    check(hp0 == 5 && max0 == 5, "Ed starts with his data's hit points (5 of 5)");
    /* the boxing mushroom HEG_Champi-Boxeur2 (perso 7): Ed 2.5 in front of it, still */
    a = actor_id(c, 7);
    if (a) {
        float h = a->ai->heading;
        int hits = 0, last = hp0;
        tc_player_teleport((tc_player *)tc_viewer_player(&v), tc_v3_add(a->ai->position, tc_v3(-sinf(h) * 2.5f, cosf(h) * 2.5f, 0.5f)), h + TC_PI);
        for (i = 0; i < 60 * 4; i++) {
            frame(&v);
            if (c->main->hit_points < last) hits++;
            last = c->main->hit_points;
        }
        printf("  the boxer punched Ed %d times in 4 s: %d of %d left, behaviour %d\n", hits, c->main->hit_points, max0, c->main->normal.behaviour);
        check(hits >= 1 && c->main->hit_points == hp0 - hits, "a boxer's punch costs Ed a hit point each");
    }
    tc_viewer_free(&v);
    FRESH(); /* a tree mushroom (HEG_ChampiArbre02, perso 71): it chases Ed and punches by PROC 241 (within 7) */
    a = actor_id(c, 71);
    if (a) {
        float h;
        int t;
        for (t = 0; t < 60 * 15; t++) frame(&v);
        h = a->ai->heading;
        tc_player_teleport((tc_player *)tc_viewer_player(&v), tc_v3_add(a->ai->position, tc_v3(sinf(h) * 2, -cosf(h) * 2, 0.3f)), h + TC_PI);
        for (t = 0; t < 60 * 8; t++) frame(&v);
        printf("  the tree mushroom: Ed %d of %d after 8 s in front of it\n", c->main->hit_points, c->main->hit_points_max);
        check(c->main->hit_points < c->main->hit_points_max, "a tree mushroom's punch (PROC 241) hurts Ed");
    }
    tc_viewer_free(&v);
    FRESH(); /* the mercury (gen_icon3 HEG_CoeurSousSol01, perso 133) */
    a = actor_id(c, 133);
    if (a) {
        c->main->hit_points = 3;
        tc_player_teleport((tc_player *)tc_viewer_player(&v), a->ai->position, 0);
        run(&v, 2, 0);
        printf("  the mercury: 3 -> %d of %d\n", c->main->hit_points, c->main->hit_points_max);
        check(c->main->hit_points == 4 && !a->ai->active, "the floating mercury gives a hit point and goes");
    }
    tc_viewer_free(&v);
    FRESH(); /* the 10th thermometer (gen_icon_argen HEG_PiqueArgentSousSol, perso 134): save value 10 is sud0's */
    a = actor_id(c, 134);
    if (a) {
        float before = fix_dsg26(c);
        uint8_t *saved;
        size_t saved_size = 0;
        tc_save_game g;
        c->globals.values[10] = 9;
        tc_player_teleport((tc_player *)tc_viewer_player(&v), a->ai->position, 0);
        run(&v, 2, 0);
        printf("  the 10th thermometer: value %d, Ed %d of %d, the next reward at %g (was %g)\n", c->globals.values[10],
               c->main->hit_points, c->main->hit_points_max, (double)fix_dsg26(c), (double)before);
        check(c->globals.values[10] == 10 && c->main->hit_points_max == max0 + 1 && c->main->hit_points == max0 + 1 &&
              fix_dsg26(c) == before + 10, "every 10th thermometer gives a life point more, filled");
        saved = tc_save_make(&v, "castcheck", 0, &saved_size);
        check(saved && tc_save_read(saved, saved_size, &g) == TC_OK && g.carry.hit_points_max == max0 + 1 &&
              g.carry.fix_dsg_size > 0, "a saved game keeps the life points and the thermometers' next reward");
        tc_free(saved);
    }
    tc_viewer_free(&v);
    FRESH(); /* the explainer (YAS_ExpliqueBonusThermo, perso 277), the first antidote taken: its text holds Ed; Action pages
              * on, Shoot ends it (its own script waits for Jump alone: cast.py PROMPT_ANY_BUTTON) */
    a = actor_id(c, 277);
    c->globals.values[9] = 1;
    {
        if (a) {
            tc_vec3 at;
            int held;
            for (i = 0; i < 60 * 6 && c->main->normal.behaviour != 102; i++) frame(&v);
            held = c->main->normal.behaviour == 102 && c->main->forced_by == 277;
            at = c->main->position;
            run(&v, 1, 1u << TC_VA_FORWARD);
            printf("  the explainer: Ed %s by it, moved %.2f walking 1 s; text %d\n", held ? "held" : "not held",
                   (double)tc_v3_length(tc_v3_sub(c->main->position, at)), c->globals.hud[4].active);
            check(held && tc_v3_length(tc_v3_sub(c->main->position, at)) < 0.05f && c->globals.hud[4].active,
                  "the thermometers' explainer holds Ed while its text shows");
            run(&v, 0.1f, 1u << TC_VA_ACTION);
            run(&v, 1.5f, 0);
            run(&v, 0.1f, 1u << TC_VA_SHOOT);
            run(&v, 1.5f, 0);
            printf("  ... after Action, then Shoot: Ed's behaviour %d, text %d\n", c->main->normal.behaviour, c->globals.hud[4].active);
            check(c->main->normal.behaviour != 102 && !c->globals.hud[4].active, "Action pages on, Shoot dismisses it (as Jump)");
        }
    }
    tc_viewer_free(&v);
    FRESH(); /* none left: his hurt behaviour's SubHitPoints takes the last one */
    {
        int lives = c->globals.lives, died = 0;
        c->main->hit_points = 1;
        tc_ai_dsgvar_set_int(c->main, 0, 5);
        tc_ai_force_behaviour(c->main, 1);
        for (i = 0; i < 60 * 12; i++) { frame(&v); died |= c->main->normal.behaviour == 14; }
        printf("  hurt at 1 hit point: his death %s, back with %d of %d, lives %d -> %d\n", died ? "yes" : "no",
               c->main->hit_points, c->main->hit_points_max, lives, c->globals.lives);
        check(died && c->main->hit_points == c->main->hit_points_max && c->globals.lives == lives - 1,
              "with no hit points left Ed dies, loses a life and comes back filled");
    }
    tc_viewer_free(&v);
#undef FRESH
done:
    free(ai);
    tc_level_free(&lv);
}

int main(int argc, char **argv) {
    const char *dir = argc > 1 ? argv[1] : "../files/out/ttlv";
    static const char *defaults[] = {"sud0", "north", "Land"};
    int i;
    if (argc > 2)
        for (i = 2; i < argc; i++) level(dir, argv[i]);
    else
        for (i = 0; i < 3; i++) level(dir, defaults[i]);
    if (argc <= 2) river_wall(dir);
    if (argc <= 2) taken_stays_taken(dir);
    if (argc <= 2) damage(dir);
    printf(failures ? "FAIL (%d)\n" : "ok\n", failures);
    return failures ? 1 : 0;
}
