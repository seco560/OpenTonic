/* The ripples round a perso in water (docs/ENGINE.md "Mode291 / 292"; GAM_00414330, read 2026-12-19): the persos the
 * scripts put in the ripple table (tc_ai_perso.ripples: PROC 291 / 292 with 2, Ed's B63 at every level start) leave
 * rings on the water while their feet are in and their head out. A ring grows from a half size of 0.25 to 1.5 as it
 * fades over 1.5 s; the next comes after 700 ms when the perso is about still, 100 ms when fast, else 200 ms. Drawn
 * flat on the surface with the fix's ripple quad's texture (tc_level.ripple_texture), alpha-blended, after the
 * particles (the exe draws them right after the world, unlit). Port: stepped with the game's ticks (the exe: once a
 * drawn frame, by its frame's milliseconds) and drawn between them; not game state: nothing in the scripts reads it. */
#include "tc_viewer_internal.h"
#include <math.h>
#include <string.h>

#define RING_LIFE_MS 1500.0f     /* 0x5dc */
#define LIFE_SCALE 0.000666f     /* DAT_004d2064: life (ms) to f, 1 when new */
#define HALF_GROWTH (-1.25f)     /* DAT_004d2068: half size = f x -1.25 + 1.5 */
#define HALF_LAST 1.5f           /* -DAT_004d206c */
#define ABOVE_SURFACE 0.1f       /* -DAT_004d2188 in GAM_0041df90, then -DAT_004d2060: 0.05 twice */
#define SLOW 0.6f                /* DAT_004d2070 */
#define FAST 4.0f                /* DAT_004d2074 */

static void reset(tc_viewer_ripples *R, uint32_t tick) {
    uint32_t k;
    memset(R, 0, sizeof(*R));
    for (k = 0; k < TC_RIPPLE_RINGS; k++) R->life_ms[k] = -1;
    R->started = true;
    R->tick = tick;
}

/* GAM_0041df90: its feet's sample point (water zone kind 6) in the water and its head's (kind 1) out, both present; the
 * surface above its origin (MEC_EnvLookup in its sector: the depth below the last surface) + 0.1. */
static bool feet_in_head_out(const tc_viewer *v, const tc_ai_perso *p, uint16_t sector, tc_vec3 *at) {
    tc_mec_env env;
    float depth;
    if (p->zone[6] != 1 || p->zone[1] != 0) return false;
    depth = tc_mec_env_at(v->sectors, sector, p->position, &env);
    *at = tc_v3(p->position.x, p->position.y, p->position.z + depth + ABOVE_SURFACE);
    return true;
}

/* GAM_0042b5b0(perso, 0.5 s): its average velocity over the last half second, here from its places (the exe averages
 * the dynamics' own velocities), as a speed. */
static float average_speed(const tc_viewer_ripples *R, uint32_t s) {
    uint32_t n = R->trail_count[s];
    tc_vec3 now, then;
    if (n < 2) return 0;
    now = R->trail[s][(R->trail_next[s] + TC_RIPPLE_TRAIL - 1) % TC_RIPPLE_TRAIL];
    then = R->trail[s][(R->trail_next[s] + TC_RIPPLE_TRAIL - n) % TC_RIPPLE_TRAIL];
    return tc_v3_length(tc_v3_sub(now, then)) / ((float)(n - 1) * TC_ED_AI_TICK);
}

/* The table as the scripts have it now: a perso turned off leaves its slot (GAM_00414300), one turned on takes a free
 * one if it has none (GAM_004142b0; none free: left out), its timer at -1. */
static void sync_slots(tc_viewer_ripples *R, const tc_ai_perso *const *on, uint32_t n) {
    uint32_t s, i;
    for (s = 0; s < TC_RIPPLE_SLOTS; s++) {
        bool kept = false;
        for (i = 0; i < n && R->perso[s]; i++) kept = kept || on[i] == R->perso[s];
        if (!kept) R->perso[s] = NULL;
    }
    for (i = 0; i < n; i++) {
        bool has = false;
        for (s = 0; s < TC_RIPPLE_SLOTS; s++) has = has || R->perso[s] == on[i];
        for (s = TC_RIPPLE_SLOTS; !has && s-- > 0;) /* GAM_004142b0 fills from the last slot down */
            if (!R->perso[s]) {
                R->perso[s] = on[i];
                R->timer_ms[s] = -1;
                R->trail_count[s] = R->trail_next[s] = 0;
                has = true;
            }
    }
}

static uint16_t sector_of(const tc_viewer *v, const tc_ai_perso *p) {
    const tc_game *g = v->game;
    uint32_t i;
    if (g->main.has_driver && p == &g->main.driver.ai) return tc_main_sector(&g->main);
    for (i = 0; g->has_cast && i < g->cast.count; i++)
        if (g->cast.actors[i].ai == p) return g->cast.actors[i].sector.sector;
    return TC_SECTOR_NONE;
}

/* One game tick: the rings age, then each slot (from the last) whose timer ran out puts a ring in the first free place
 * of the pool counting down (the count goes on from slot to slot, as the exe's). */
static void tick(tc_viewer *v) {
    tc_viewer_ripples *R = &v->ripples;
    const tc_game *g = v->game;
    const tc_ai_perso *on[TC_RIPPLE_SLOTS + 1];
    const float ms = TC_ED_AI_TICK * 1000;
    uint32_t n = 0, i;
    int32_t s, k = TC_RIPPLE_RINGS - 1;
    if (g->main.has_driver && !tc_main_riding(&g->main) && g->main.driver.ai.ripples) on[n++] = &g->main.driver.ai;
    for (i = 0; g->has_cast && i < g->cast.count && n < TC_RIPPLE_SLOTS; i++) {
        const tc_ai_perso *p = g->cast.actors[i].ai;
        if (p && p->ripples && p != &g->main.driver.ai) on[n++] = p;
    }
    sync_slots(R, on, n);
    for (i = 0; i < TC_RIPPLE_RINGS; i++)
        if (R->life_ms[i] >= 0) R->life_ms[i] -= ms;
    for (s = TC_RIPPLE_SLOTS - 1; s >= 0; s--) {
        const tc_ai_perso *p = R->perso[s];
        tc_vec3 at;
        if (!p) continue;
        R->trail[s][R->trail_next[s]] = p->position;
        R->trail_next[s] = (R->trail_next[s] + 1) % TC_RIPPLE_TRAIL;
        if (R->trail_count[s] < TC_RIPPLE_TRAIL) R->trail_count[s]++;
        R->timer_ms[s] -= ms;
        if (R->timer_ms[s] >= 0 || !feet_in_head_out(v, p, sector_of(v, p), &at)) continue;
        for (; k >= 0; k--) {
            float speed;
            if (R->life_ms[k] >= 0) continue;
            R->life_ms[k] = RING_LIFE_MS;
            R->ring[k] = at;
            speed = average_speed(R, (uint32_t)s);
            R->timer_ms[s] = speed < SLOW ? 700 : speed > FAST ? 100 : 200;
            break;
        }
    }
}

void tcv_update_ripples(tc_viewer *v) {
    tc_viewer_ripples *R = &v->ripples;
    uint32_t ticks;
    if (!v->game) return;
    if (!R->started) reset(R, v->game->tick_serial);
    ticks = v->game->tick_serial - R->tick;
    R->tick = v->game->tick_serial;
    if (ticks > 8) ticks = 8;
    while (ticks--) tick(v);
}

uint32_t tcv_ripple_count(const tc_viewer *v) {
    uint32_t k, n = 0;
    for (k = 0; k < TC_RIPPLE_RINGS; k++) n += v->ripples.life_ms[k] >= 0;
    return n;
}

/* The rings as triangles (GAM_00414330's quad: (x - h, y + h), (x - h, y - h), (x + h, y - h), (x + h, y + h), the fix
 * object's uvs (0, 0), (1, 0), (1, 1), (0, 1)), t (0..1) into the tick; at most max vertices. Returns the count. */
uint32_t tcv_build_ripples(const tc_viewer *v, float t, tc_particle_vertex *out, uint32_t max) {
    const tc_viewer_ripples *R = &v->ripples;
    static const float corner[4][2] = {{-1, 1}, {-1, -1}, {1, -1}, {1, 1}}, uv[4][2] = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    static const int order[6] = {0, 1, 2, 0, 2, 3};
    uint32_t n = 0, k;
    int j;
    for (k = TC_RIPPLE_RINGS; k-- > 0 && n + 6 <= max;) {
        float life = R->life_ms[k] - t * TC_ED_AI_TICK * 1000, f, h;
        if (R->life_ms[k] < 0 || life < 0) continue;
        f = life * LIFE_SCALE;
        h = f * HALF_GROWTH + HALF_LAST;
        for (j = 0; j < 6; j++) {
            tc_particle_vertex *o = &out[n++];
            int c = order[j];
            o->position[0] = R->ring[k].x + corner[c][0] * h;
            o->position[1] = R->ring[k].y + corner[c][1] * h;
            o->position[2] = R->ring[k].z;
            o->uv[0] = uv[c][0], o->uv[1] = uv[c][1];
            o->color[0] = o->color[1] = o->color[2] = 1;
            o->color[3] = f < 1 ? f : 1; /* FUN_00445ad0(f x 255): the draw's transparency */
        }
    }
    return n;
}
