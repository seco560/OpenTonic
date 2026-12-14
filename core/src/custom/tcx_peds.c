/* A city's pedestrians (tcx_life.h; .ttlv PEDS): the game's characters, borrowed from its levels by the custom layer
 * (tools/ttre/custom.py PEDESTRIANS), walking the pavements round Ed. Placed where the ground is open to the sky and a
 * kerb drops off near by, kept to their pavement (no step up or down over TCX_PED_STEP), turning at walls and edges;
 * a car coming at them sends them running, one that hits them knocks them flying (they get up again). Taken away out
 * of reach and placed again near him. Their own animation (the first of their record) runs at their own pace. */
#include "../tc_internal.h"
#include <string.h>
#include "tcx_life.h"
#include "tonic/tc_alloc.h"

typedef enum ped_state { PED_AWAY, PED_WALK, PED_PAUSE, PED_FLEE, PED_FLY, PED_DOWN } ped_state;

typedef struct ped {
    const tcx_ped_data *data;
    float scale;                   /* its record's own size */
    ped_state state;
    tc_vec3 position, velocity;
    float heading;                 /* its front (local -Y, before data->turn) along (sin, -cos) */
    float timer;                   /* s to its next change of mind (walking, pausing, fleeing, lying) */
    float clock;                   /* its animation's time */
    float tumble;                  /* rad about its side: flying or lying */
} ped;

struct tcx_peds {
    tc_collision *world;
    uint32_t count, rng;
    ped *peds;
};

static uint32_t rnd(tcx_peds *p) {
    p->rng ^= p->rng << 13;
    p->rng ^= p->rng >> 17;
    p->rng ^= p->rng << 5;
    return p->rng;
}
static float frand(tcx_peds *p, float lo, float hi) { return lo + (hi - lo) * (float)(rnd(p) & 0xFFFFFF) / 16777216.0f; }

static tc_vec3 front(float heading) { return tc_v3(sinf(heading), -cosf(heading), 0); }

tcx_peds *tcx_peds_create(const tc_level *level, tc_collision *world, uint32_t seed) {
    const tcx_level *d = level->custom;
    tcx_peds *p;
    uint32_t n = d ? (d->ped_count < TCX_PED_COUNT ? d->ped_count : TCX_PED_COUNT) : 0, i;
    if (!n || !(p = (tcx_peds *)tc_calloc(1, sizeof(*p)))) return NULL;
    if (!(p->peds = (ped *)tc_calloc(n, sizeof(ped)))) { tc_free(p); return NULL; }
    p->world = world;
    p->count = n;
    p->rng = seed | 1u;
    for (i = 0; i < n; i++) {
        const tc_mat34 *w = &level->persos[d->peds[i].prso].world;
        p->peds[i].data = &d->peds[i];
        p->peds[i].scale = sqrtf(w->m[0] * w->m[0] + w->m[4] * w->m[4] + w->m[8] * w->m[8]) * d->peds[i].scale;
        p->peds[i].clock = frand(p, 0, 10);
    }
    return p;
}

void tcx_peds_free(tcx_peds *p) {
    if (!p) return;
    tc_free(p->peds);
    tc_free(p);
}

/* The ground under (x, y) within `up` above z and `down` below it: its height, false none (or too steep). */
static bool ground(tcx_peds *p, float x, float y, float z, float up, float down, float *at) {
    tc_hit hit;
    if (!tc_collision_raycast(p->world, tc_v3(x, y, z + up), tc_v3(0, 0, -1), up + down, &hit) || hit.normal.z < 0.8f)
        return false;
    *at = z + up - hit.distance;
    return true;
}

/* A place for a pedestrian: open to the sky, above the sea, near Ed's height, on a pavement (a kerb drops off near by,
 * nothing near rises over it as a kerb would). */
static bool place(tcx_peds *p, ped *e, tc_vec3 main, float water) {
    float a = frand(p, 0, 2 * TC_PI), d = frand(p, TCX_PED_NEAR, TCX_PED_FAR), z, n;
    float x = main.x + d * cosf(a), y = main.y + d * sinf(a);
    bool kerb = false;
    tc_hit hit;
    int k;
    if (!ground(p, x, y, main.z, 8, 16, &z) || z < water + 0.5f) return false;
    if (tc_collision_raycast(p->world, tc_v3(x, y, z + 0.3f), tc_v3(0, 0, 1), 40, &hit)) return false; /* a roof over it */
    for (k = 0; k < 8; k++) {
        float t = (float)k * (TC_PI / 4);
        if (!ground(p, x + 2.2f * cosf(t), y + 2.2f * sinf(t), z, 0.7f, 0.8f, &n)) continue;
        if (n > z + 0.08f) return false;             /* a kerb up: this is the road beside a pavement */
        if (n < z - 0.08f && n > z - 0.6f) kerb = true; /* a kerb down to the road */
    }
    if (!kerb) return false;
    e->position = tc_v3(x, y, z);
    e->velocity = tc_v3(0, 0, 0);
    e->heading = frand(p, 0, 2 * TC_PI);
    e->state = PED_WALK;
    e->timer = frand(p, 2, 6);
    e->tumble = 0;
    return true;
}

/* A step along its heading: false (it stays) where the ground ahead is missing, too steep or further up or down than
 * `step`, or a wall stands within reach. */
static bool walk(tcx_peds *p, ped *e, float speed, float step, float climb) {
    tc_vec3 f = front(e->heading), next;
    float z;
    tc_hit hit;
    if (tc_collision_raycast(p->world, tc_v3(e->position.x, e->position.y, e->position.z + 0.9f), f, 0.9f, &hit)) return false;
    next = tc_v3_add(e->position, tc_v3_scale(f, 0.7f));
    if (!ground(p, next.x, next.y, e->position.z, 0.6f, 0.8f, &z) || fabsf(z - e->position.z) > climb) return false;
    next = tc_v3_add(e->position, tc_v3_scale(f, speed * step));
    if (!ground(p, next.x, next.y, e->position.z, 0.6f, 0.8f, &z) || fabsf(z - e->position.z) > climb) return false;
    e->position = tc_v3(next.x, next.y, z);
    return true;
}

/* Whether car c, moving, is over the pedestrian (its body's footprint, a little wider). */
static bool under_car(const tcx_vehicle *c, tc_vec3 at) {
    const tcx_vehicle_data *d = c->data;
    tc_vec3 o = tc_v3_sub(at, c->position);
    float s = sinf(c->heading), co = cosf(c->heading);
    float lx = co * o.x + s * o.y, ly = -s * o.x + co * o.y; /* into car axes: local X (cos, sin), local Y (-sin, cos) */
    return o.z > -1.5f && o.z < d->box_hi.z + 0.5f && lx > d->box_lo.x - 0.4f && lx < d->box_hi.x + 0.4f &&
           ly > d->box_lo.y - 0.4f && ly < d->box_hi.y + 0.4f;
}

static void think(tcx_peds *p, ped *e, tc_vec3 main, const tcx_vehicle *car, float water, float step, uint32_t *knocked,
                  tc_vec3 *bumped) {
    float speed = car ? tc_v2_length(tc_v2(car->velocity.x, car->velocity.y)) : 0;
    e->timer -= step;
    if (tc_v2_length(tc_v2(e->position.x - main.x, e->position.y - main.y)) > TCX_PED_GONE || e->position.z < water - 1) {
        e->state = PED_AWAY;
        return;
    }
    if (car && speed > 4 && e->state != PED_FLY && under_car(car, e->position)) { /* knocked flying */
        tc_vec3 side = tc_v3_sub(e->position, car->position);
        float l = tc_v2_length(tc_v2(side.x, side.y));
        if (l > 0.01f) side = tc_v3_scale(tc_v3(side.x, side.y, 0), 3 / l);
        e->velocity = tc_v3_add(tc_v3_scale(tc_v3(car->velocity.x, car->velocity.y, 0), 0.8f), side);
        e->velocity.z = 6 + 0.15f * speed;
        e->state = PED_FLY;
        e->timer = 4;
        (*knocked)++;
        *bumped = e->position;
        return;
    }
    if (car && speed > 4 && (e->state == PED_WALK || e->state == PED_PAUSE)) { /* a car coming at it: run */
        tc_vec3 to = tc_v3_sub(e->position, car->position);
        float d = tc_v2_length(tc_v2(to.x, to.y));
        if (d < TCX_PED_FLEE_FROM && tc_v3_dot(car->velocity, to) > 0.5f * speed * d) {
            float side = car->velocity.x * to.y - car->velocity.y * to.x; /* which side of its path */
            tc_vec3 away = side > 0 ? tc_v3(-car->velocity.y, car->velocity.x, 0) : tc_v3(car->velocity.y, -car->velocity.x, 0);
            e->heading = atan2f(away.x, -away.y);
            e->state = PED_FLEE;
            e->timer = frand(p, 1.5f, 2.5f);
        }
    }
    switch (e->state) {
    case PED_WALK:
        e->clock += step;
        if (!walk(p, e, e->data->speed, step, TCX_PED_STEP)) {
            e->heading += frand(p, 0.5f, 1.0f) * TC_PI * (rnd(p) & 1 ? 1 : -1);
            break;
        }
        if (e->timer <= 0) {
            if ((rnd(p) & 3) == 0) e->state = PED_PAUSE, e->timer = frand(p, 1, 3);
            else e->heading += frand(p, -0.6f, 0.6f), e->timer = frand(p, 2, 6);
        }
        break;
    case PED_PAUSE: /* its pose held (its animation is its walk: played on, it trod on the spot) */
        if (e->timer <= 0) e->state = PED_WALK, e->timer = frand(p, 2, 6);
        break;
    case PED_FLEE: { /* its walk played faster, as much as it speeds up (never slower than it walks) */
        float flee = fmaxf(TCX_PED_FLEE_SPEED, e->data->speed);
        e->clock += fminf(3, flee / fmaxf(0.1f, e->data->speed)) * step;
        if (!walk(p, e, flee, step, 0.6f)) e->heading += frand(p, 0.3f, 0.8f) * TC_PI;
        if (e->timer <= 0) e->state = PED_WALK, e->timer = frand(p, 2, 6);
        break;
    }
    case PED_FLY: {
        float z;
        e->velocity.z -= TCX_VEHICLE_GRAVITY * step;
        e->position = tc_v3_add(e->position, tc_v3_scale(e->velocity, step));
        e->tumble += 9 * step;
        if (e->velocity.z < 0 && ground(p, e->position.x, e->position.y, e->position.z, 0.5f, 0.1f - e->velocity.z * step, &z)) {
            e->position.z = z;
            e->state = PED_DOWN;
            e->timer = 2.5f;
            e->tumble = TC_PI / 2;
        } else if (e->timer <= 0) {
            e->state = PED_AWAY;
        }
        break;
    }
    case PED_DOWN:
        if (e->timer <= 0) e->state = PED_WALK, e->tumble = 0, e->timer = frand(p, 2, 6);
        break;
    case PED_AWAY:
        break;
    }
}

void tcx_peds_update(tcx_peds *p, tc_vec3 main, const tcx_vehicle *car, float water, float step, uint32_t *knocked,
                     tc_vec3 *bumped) {
    const uint8_t *solid;
    uint32_t i, tries = 3;
    *knocked = 0;
    if (!p || step <= 0) return;
    solid = p->world->solid;
    p->world->solid = NULL; /* every surface (an import has no sectors) */
    for (i = 0; i < p->count; i++) {
        ped *e = &p->peds[i];
        if (e->state == PED_AWAY) {
            if (tries) tries--, place(p, e, main, water);
            continue;
        }
        think(p, e, main, car, water, step, knocked, bumped);
    }
    p->world->solid = solid;
}

bool tcx_peds_pose(const tcx_peds *p, uint32_t perso, tc_mat34 *world, float *clock) {
    uint32_t i;
    for (i = 0; p && i < p->count; i++) {
        const ped *e = &p->peds[i];
        float h = e->heading + e->data->turn, ch = cosf(h), sh = sinf(h), ct = cosf(e->tumble), st = sinf(e->tumble);
        float k = e->state == PED_AWAY ? 0 : e->scale; /* away: drawn at no size */
        tc_vec3 o;
        int r;
        if (e->data->prso != perso) continue;
        /* turned about z by h, tipped about its own x (onto its back) by the tumble, at its size; its middle over its
         * place, its lowest point on the ground */
        world->m[0] = ch * k, world->m[1] = -sh * ct * k, world->m[2] = sh * st * k;
        world->m[4] = sh * k, world->m[5] = ch * ct * k, world->m[6] = -ch * st * k;
        world->m[8] = 0, world->m[9] = st * k, world->m[10] = ct * k;
        o = tc_v3(-e->data->x, -e->data->y, e->data->lift);
        for (r = 0; r < 3; r++)
            world->m[4 * r + 3] = world->m[4 * r] * o.x + world->m[4 * r + 1] * o.y + world->m[4 * r + 2] * o.z;
        world->m[3] += e->position.x, world->m[7] += e->position.y, world->m[11] += e->position.z;
        *clock = e->clock;
        return true;
    }
    return false;
}
