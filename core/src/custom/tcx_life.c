/* What makes a city of an imported level: its sounds, the car radio, stunts, the checkpoint race and dusk (tcx_life.h). */
#include "../tc_internal.h"
#include <stdio.h>
#include <string.h>
#include "tcx_life.h"
#include "tonic/tc_alloc.h"
#include "tonic/tc_viewer.h"

/* The radio's stations, in custom.py RADIO's order (its rows TCX_SND_RADIO + k): the game's tracks under made-up names. */
static const char *const STATIONS[TCX_RADIO_STATIONS] = {
    "Radio North Plain", "Vegetable HQ Beats", "Glacier Cocktail Lounge", "Doc's Cave Classics", "Canyon Rock",
    "Grogh FM", "Pressure Cooker Hits", "Pyramid Radio", "Ski Slope 80", "Crazy Town Bonus", "South Plain Sound"};

/* The engine's five gears (u/s at the top of each): the revs climb through a gear and drop at the change. */
static const float GEAR_TOP[] = {9, 16, 24, 32, 45};
#define GEARS (sizeof(GEAR_TOP) / sizeof(GEAR_TOP[0]))

#define SEA_PROBE_EVERY 0.4f       /* s between looks round for open water */
#define LOOP_AGAIN 0.5f            /* s: a loop that should be playing is started again (a no-op while it plays: the
                                      frontends keep one voice per loop and emitter), in case it found no free voice */
#define DUSK_FOG_NEAR (-250.0f)    /* dusk's haze: some of its colour even at the camera ... */
#define DUSK_FOG_FAR 1000.0f       /* ... all of it from here */
static const float DUSK_FOG[3] = {0.86f, 0.52f, 0.40f}, DUSK_SKY[3] = {0.80f, 0.46f, 0.38f};
#define DUSK_LIGHT 0.55f           /* the baked light's share at dusk */

struct tcx_life {
    const tc_level *level;
    const tcx_level *data;
    tc_collision *world;
    float water;                   /* -INFINITY: none (no sea, no birds, no dusk) */
    uint32_t rng;
    float time;
    tcx_peds *peds;
    /* the car's sounds */
    bool alive[TCX_EMIT_COUNT];
    float again[TCX_EMIT_COUNT];   /* s to the next start of a playing loop */
    tc_vec3 car_at;
    float rpm, engine_gain, screech, land_wait, knock_wait;
    /* the sea and the birds */
    tc_vec3 main;
    float sea, sea_want, sea_wait, chirp_wait;
    /* the radio: -1 the level's own music, TCX_RADIO_STATIONS off */
    int station;
    /* a notice (tcx_prompt) */
    char notice[96];
    float notice_left;
    /* a stunt under way */
    const tcx_vehicle *stunt_car;
    bool in_air;
    tc_vec3 takeoff;
    float air, turned, heading_prev, best_stunt;
    /* the race */
    bool racing, armed;            /* armed: the car has been away from the start since the last run */
    uint32_t next;                 /* the checkpoint to reach */
    float clock, shown_left;       /* this run's seconds; the final time stays up this long */
    char ahead[96];                /* where the next checkpoint is (shown when no notice is) */
    float side;                    /* the way to it from the car's heading, eased (radians, + left) */
    float *ground;                 /* the ground under each checkpoint (the marker stands on it) */
    /* dusk */
    bool dusk;
    float dusk_mix;
};

static uint32_t rnd(tcx_life *l) {
    l->rng ^= l->rng << 13;
    l->rng ^= l->rng >> 17;
    l->rng ^= l->rng << 5;
    return l->rng;
}
static float frand(tcx_life *l, float lo, float hi) { return lo + (hi - lo) * (float)(rnd(l) & 0xFFFFFF) / 16777216.0f; }

static float smooth(float x, float target, float rate, float dt) { return x + (target - x) * (1 - expf(-rate * dt)); }

static void notice(tcx_life *l, const char *text) {
    snprintf(l->notice, sizeof(l->notice), "%s", text);
    l->notice_left = TCX_NOTICE_TIME;
}

/* A sound to start: from one of the emitters (k >= 0), a place (k < 0, at), or nowhere (flat: flat true). */
static void push(tcx_events *out, uint32_t snd, int k, tc_vec3 at, bool flat) {
    tcx_sound *s;
    if (out->sound_count >= TCX_MAX_SOUNDS) return;
    s = &out->sounds[out->sound_count++];
    memset(s, 0, sizeof(*s));
    s->event = (uint16_t)(TCX_SOUND_BASE + snd);
    if (flat) return; /* TC_SOUND_FLAT, emitter 0 */
    s->source.kind = TC_SOUND_OTHER;
    s->source.emitter = k >= 0 ? TC_SOUND_EMITTER_CUSTOM - k : TC_SOUND_EMITTER_POINT;
    s->source.at = at;
}

tcx_life *tcx_life_create(const tc_level *level, tc_collision *world, uint32_t variety) {
    const tcx_level *data = level->custom;
    tcx_life *l;
    if (!data || (!data->vehicle_count && !data->has_water)) return NULL;
    if (!(l = (tcx_life *)tc_calloc(1, sizeof(*l)))) return NULL;
    l->level = level;
    l->data = data;
    l->world = world;
    l->water = data->has_water ? data->water : -INFINITY;
    l->rng = variety * 2654435761u | 1u;
    l->station = -1;
    l->armed = true;
    l->chirp_wait = 3;
    l->best_stunt = 0;
    if (data->race_count) { /* the ground under each checkpoint: the marker stands on it (it floated over the road) */
        const uint8_t *solid = world->solid;
        uint32_t i;
        if (!(l->ground = (float *)tc_calloc(data->race_count, sizeof(float)))) {
            tc_free(l);
            return NULL;
        }
        world->solid = NULL;
        for (i = 0; i < data->race_count; i++) {
            tc_vec3 at = data->race[i];
            tc_hit hit;
            l->ground[i] = tc_collision_raycast(world, tc_v3(at.x, at.y, at.z + 4), tc_v3(0, 0, -1), 12, &hit)
                               ? at.z + 4 - hit.distance : at.z;
        }
        world->solid = solid;
    }
    if (data->ped_count && !(l->peds = tcx_peds_create(level, world, rnd(l)))) {
        tc_free(l->ground);
        tc_free(l);
        return NULL;
    }
    return l;
}

void tcx_life_free(tcx_life *l) {
    if (!l) return;
    tcx_peds_free(l->peds);
    tc_free(l->ground);
    tc_free(l);
}

/* ---- the car ---- */

/* The rev counter (0 idle .. 1 the top of a gear) for the car's speed and the throttle. */
static float revs(const tcx_vehicle *c, float throttle) {
    float s = fabsf(tcx_vehicle_speed(c)), lo = 0, want;
    uint32_t g = 0;
    if (!c->grounded) return 0.3f + 0.7f * fabsf(throttle); /* the wheels free: it revs up */
    while (g + 1 < GEARS && s > GEAR_TOP[g]) lo = 0.55f * GEAR_TOP[g], g++;
    want = 0.25f + 0.75f * fminf(1, fmaxf(0, (s - lo) / (GEAR_TOP[g] - lo)));
    if (s < 2) want = fmaxf(want, 0.25f + 0.35f * fabsf(throttle)); /* revved standing */
    return fabsf(throttle) < 0.1f ? 0.85f * want : want;
}

static void car_sounds(tcx_life *l, const tcx_life_frame *f, float step, tcx_events *out) {
    const tcx_vehicle *c = f->car;
    float slide;
    l->alive[TCX_EMIT_ENGINE] = l->alive[TCX_EMIT_CAR] = c != NULL;
    if (!c) {
        l->alive[TCX_EMIT_SCREECH] = l->alive[TCX_EMIT_HORN] = false;
        l->screech = 0;
        l->rpm = 0.25f;
        return;
    }
    l->car_at = tcx_vehicle_drawn_position(c);
    l->rpm = smooth(l->rpm, revs(c, f->throttle), 8, step);
    l->engine_gain = smooth(l->engine_gain, 0.55f + 0.45f * fabsf(f->throttle), 6, step);
    slide = fminf(1, fmaxf(0, (c->slip - 2.5f) / 5));
    if (f->handbrake && c->grounded && fabsf(tcx_vehicle_speed(c)) > 5) slide = fmaxf(slide, 0.5f);
    l->screech = smooth(l->screech, slide, slide > l->screech ? 20 : 6, step);
    l->alive[TCX_EMIT_SCREECH] = l->screech > 0.05f;
    l->alive[TCX_EMIT_HORN] = f->horn;
    l->land_wait = fmaxf(0, l->land_wait - step);
    l->knock_wait = fmaxf(0, l->knock_wait - step);
    if (c->landed > 6 && l->land_wait <= 0) push(out, TCX_SND_LAND, TCX_EMIT_CAR, l->car_at, false), l->land_wait = 0.25f;
    if (c->knock > 5 && l->knock_wait <= 0) push(out, TCX_SND_KNOCK, TCX_EMIT_CAR, l->car_at, false), l->knock_wait = 0.25f;
    if (c->splashed) push(out, TCX_SND_SPLASH, -1, c->splash_at, false);
}

/* The loops: started when they come alive (and now and then while alive: LOOP_AGAIN); the host stops one once
 * tcx_sound_place says it is silent. */
static void loops(tcx_life *l, float step, tcx_events *out) {
    static const uint32_t SND[TCX_EMIT_COUNT] = {TCX_SND_ENGINE, TCX_SND_SCREECH, TCX_SND_SEA, TCX_SND_HORN, 0};
    uint32_t k;
    for (k = 0; k < TCX_EMIT_COUNT; k++) {
        if (k == TCX_EMIT_CAR) continue; /* one-shots only */
        if (!l->alive[k]) { l->again[k] = 0; continue; }
        l->again[k] -= step;
        if (l->again[k] > 0) continue;
        l->again[k] = LOOP_AGAIN;
        push(out, SND[k], (int)k, l->main, false);
    }
}

bool tcx_life_sound_place(const tcx_life *l, uint32_t k, tc_vec3 *at, float *gain, float *pitch) {
    if (!l || k >= TCX_EMIT_COUNT || !l->alive[k]) return false;
    *at = l->car_at;
    *gain = 1;
    *pitch = 1;
    switch (k) {
    case TCX_EMIT_ENGINE: *gain = l->engine_gain, *pitch = 0.5f + 1.3f * l->rpm; break;
    case TCX_EMIT_SCREECH: *gain = l->screech, *pitch = 0.9f + 0.2f * l->screech; break;
    case TCX_EMIT_SEA: *at = tc_v3(l->main.x, l->main.y, l->water), *gain = l->sea; break;
    default: break;
    }
    return true;
}

/* ---- the sea, the birds ---- */

/* The share of open water round `p` (rays down at three distances all round: nothing under them, or only below the
 * sea's level). */
static float open_water(tcx_life *l, tc_vec3 p) {
    static const float RADII[3] = {10, 25, 45};
    const uint8_t *solid = l->world->solid;
    float top = p.z + 20;
    tc_hit hit;
    int a, r, open = 0;
    l->world->solid = NULL;
    for (r = 0; r < 3; r++)
        for (a = 0; a < 12; a++) {
            float t = (float)a * (2 * TC_PI / 12) + (float)r * 0.26f;
            tc_vec3 o = tc_v3(p.x + RADII[r] * cosf(t), p.y + RADII[r] * sinf(t), top);
            if (!tc_collision_raycast(l->world, o, tc_v3(0, 0, -1), top - l->water + 1, &hit) ||
                top - hit.distance < l->water + 0.3f)
                open++;
        }
    l->world->solid = solid;
    return (float)open / 36;
}

static void ambience(tcx_life *l, float step, tcx_events *out) {
    if (!isfinite(l->water)) return;
    l->sea_wait -= step;
    if (l->sea_wait <= 0) {
        float high = fmaxf(0, l->main.z - l->water - 40) / 60; /* high above it, fainter */
        l->sea_wait = SEA_PROBE_EVERY;
        l->sea_want = powf(open_water(l, l->main), 0.7f) * fmaxf(0, 1 - high);
    }
    l->sea = smooth(l->sea, l->sea_want, 1.5f, step);
    l->alive[TCX_EMIT_SEA] = l->sea > 0.03f;
    l->chirp_wait -= step;
    if (l->chirp_wait <= 0) { /* a bird up in the air by day, a cricket in the grass at dusk, somewhere near */
        bool dusk = l->dusk_mix > 0.5f;
        float a = frand(l, 0, 2 * TC_PI), d = frand(l, 8, dusk ? 16 : 26);
        tc_vec3 at = tc_v3(l->main.x + d * cosf(a), l->main.y + d * sinf(a), l->main.z + (dusk ? 0.5f : frand(l, 5, 12)));
        uint32_t first = dusk ? TCX_SND_CRICKET : TCX_SND_BIRD, n = dusk ? 2 : 4;
        l->chirp_wait = frand(l, dusk ? 1.5f : 2.5f, dusk ? 4.0f : 7.0f) * (l->sea > 0.6f ? 2 : 1); /* fewer out at sea */
        push(out, first + rnd(l) % n, -1, at, false);
    }
}

/* ---- the radio ---- */

static void radio(tcx_life *l, tcx_events *out) {
    char text[96];
    l->station = l->station + 1 > TCX_RADIO_STATIONS ? 0 : l->station + 1;
    if (l->station == TCX_RADIO_STATIONS) {
        push(out, TCX_SND_RADIO_OFF, 0, l->main, true);
        notice(l, "Radio off");
        return;
    }
    push(out, TCX_SND_RADIO + (uint32_t)l->station, 0, l->main, true);
    snprintf(text, sizeof(text), "Radio: %s", STATIONS[l->station]);
    notice(l, text);
}

/* ---- stunts ---- */

static void stunts(tcx_life *l, const tcx_vehicle *c, float step, tcx_events *out) {
    if (c != l->stunt_car) l->stunt_car = c, l->in_air = false;
    if (!c) return;
    if (!l->in_air) {
        if (!c->grounded) {
            l->in_air = true;
            l->takeoff = c->position;
            l->air = l->turned = 0;
            l->heading_prev = c->heading;
        }
        return;
    }
    if (c->splashed) { l->in_air = false; return; } /* put back on the road: no landing */
    if (!c->grounded) {
        l->air += step;
        l->turned += fabsf(remainderf(c->heading - l->heading_prev, 2 * TC_PI));
        l->heading_prev = c->heading;
        return;
    }
    l->in_air = false;
    if (c->landed <= 0) return; /* put back somewhere (a fall reset), not a landing */
    {
        float along = tc_v2_length(tc_v2(c->position.x - l->takeoff.x, c->position.y - l->takeoff.y));
        char text[96];
        if (l->air < TCX_STUNT_AIR || along < TCX_STUNT_DISTANCE) return;
        snprintf(text, sizeof(text), "Stunt! %.1f s in the air, %.0f m%s%s", (double)l->air, (double)along,
                 l->turned > 5.5f ? ", a full turn" : l->turned > 2.6f ? ", a half turn" : "",
                 along > l->best_stunt ? (l->best_stunt > 0 ? ": your longest" : "") : "");
        if (along > l->best_stunt) l->best_stunt = along;
        notice(l, text);
        push(out, TCX_SND_STUNT, 0, l->main, true);
    }
}

/* ---- the race ---- */

static bool reached(tc_vec3 p, tc_vec3 at) {
    return tc_v2_length(tc_v2(p.x - at.x, p.y - at.y)) < TCX_RACE_REACH && fabsf(p.z - at.z) < 8;
}

static void clock_text(char *out, size_t size, float seconds) {
    int cs = (int)(seconds * 100 + 0.5f);
    snprintf(out, size, "%d:%02d.%02d", cs / 6000, cs / 100 % 60, cs % 100);
}

/* Where the next checkpoint is from the car: its distance and its side. */
static void ahead_text(tcx_life *l, const tcx_vehicle *c, float step) {
    tc_vec3 to = tc_v3_sub(l->data->race[l->next], c->position);
    float d = tc_v2_length(tc_v2(to.x, to.y)), h = tcx_vehicle_drawn_heading(c), a;
    const char *side;
    /* + = to the left: the heading grows turning left (its front (sin h, -cos h); until 2026-12-14 the sides were
     * swapped, the user's "extremely wonky" directions). Eased over a third of a second, so a swerve or a wiggle of the
     * wheel does not flick it between two sides. */
    a = d > 0.01f ? remainderf(atan2f(to.x, -to.y) - h, 2 * TC_PI) : 0;
    l->side += remainderf(a - l->side, 2 * TC_PI) * fminf(1, 3 * step);
    l->side = remainderf(l->side, 2 * TC_PI);
    a = l->side;
    side = fabsf(a) < 0.6f ? "ahead" : fabsf(a) > 2.4f ? "behind" : a > 0 ? (fabsf(a) < 1.3f ? "ahead left" : "left")
                                                                     : (fabsf(a) < 1.3f ? "ahead right" : "right");
    bool last = l->next + 1 == l->data->race_count;
    if (d > 50) d = 10 * roundf(d / 10); /* in tens far off: the notice's picture is drawn again only when it changes */
    if (last) snprintf(l->ahead, sizeof(l->ahead), "Finish: %.0f m %s", (double)d, side);
    else snprintf(l->ahead, sizeof(l->ahead), "Checkpoint %u of %u: %.0f m %s", l->next, l->data->race_count - 2,
                  (double)d, side);
}

static void race(tcx_life *l, const tcx_life_frame *f, float step, tcx_events *out) {
    const tcx_level *d = l->data;
    const tcx_vehicle *c = f->car;
    char text[96], t[24];
    l->ahead[0] = 0;
    l->shown_left = fmaxf(0, l->shown_left - step);
    if (!d->race_count) return;
    if (!l->racing) {
        /* by the start: what the arch is (it stood there saying nothing; the user, 2026-12-14) */
        if (tc_v2_length(tc_v2(f->main.x - d->race[0].x, f->main.y - d->race[0].y)) < TCX_RACE_TELL)
            snprintf(l->ahead, sizeof(l->ahead), "%s", c ? "Race: drive through the arch to start"
                                                         : "Race: drive a car through the arch to start");
        if (!c) return;
        if (!reached(c->position, d->race[0])) {
            if (tc_v2_length(tc_v2(c->position.x - d->race[0].x, c->position.y - d->race[0].y)) > 2 * TCX_RACE_REACH)
                l->armed = true;
            return;
        }
        /* driven through: getting in at the start (a car stands there) is not a start yet */
        if (!l->armed || !f->active || tc_v2_length(tc_v2(c->velocity.x, c->velocity.y)) < 4) return;
        l->racing = true;
        l->armed = false;
        l->next = 1;
        l->clock = 0;
        l->shown_left = 0;
        notice(l, "Race! Through the checkpoints to the finish");
        push(out, TCX_SND_CHECKPOINT, 0, l->main, true);
        return;
    }
    if (!c) { /* out of the car: the run is over */
        l->racing = false;
        notice(l, "Race abandoned");
        return;
    }
    if (f->active) l->clock += step;
    if (reached(c->position, d->race[l->next])) {
        if (l->next + 1 < d->race_count) {
            l->next++;
            push(out, TCX_SND_CHECKPOINT, 0, l->main, true);
        } else {
            uint32_t ms = (uint32_t)(l->clock * 1000 + 0.5f);
            bool best = !f->record_ms || ms < f->record_ms;
            l->racing = false;
            l->shown_left = 5;
            clock_text(t, sizeof(t), l->clock);
            snprintf(text, sizeof(text), "Finish! %s%s", t, best ? (f->record_ms ? ", a new record" : "") : "");
            notice(l, text);
            if (best) out->record_ms = ms ? ms : 1;
            push(out, TCX_SND_FINISH, 0, l->main, true);
            return;
        }
    }
    ahead_text(l, c, step);
}

uint32_t tcx_life_hud_slots(const tcx_life *l, tc_ai_hud_slot *slots, uint32_t max, uint32_t record_ms) {
    uint32_t n = 0;
    if (!l || !l->data->race_count || (!l->racing && l->shown_left <= 0)) return 0;
    if (n < max) slots[n++] = tcx_hud_clock(5u, -2.8f, (int32_t)(l->clock * 1000 + 0.5f));
    if (n < max && record_ms) slots[n++] = tcx_hud_clock(6u, -3.2f, (int32_t)record_ms);
    return n;
}

/* ---- the frame ---- */

void tcx_life_update(tcx_life *l, const tcx_life_frame *f, float step, tcx_events *out) {
    uint32_t knocked = 0;
    tc_vec3 bumped;
    if (!l) return;
    l->time += step;
    l->main = f->main;
    l->notice_left = fmaxf(0, l->notice_left - step);
    l->dusk_mix = fminf(1, fmaxf(0, l->dusk_mix + (l->dusk ? step : -step) / TCX_DUSK_FADE));
    car_sounds(l, f, step, out);
    if (f->car && f->radio && f->active) radio(l, out);
    stunts(l, f->car, step, out);
    race(l, f, step, out);
    ambience(l, step, out);
    tcx_peds_update(l->peds, f->main, f->car, l->water, step, &knocked, &bumped);
    if (knocked) push(out, TCX_SND_BUMP, -1, bumped, false);
    loops(l, step, out);
}

const char *tcx_life_notice(const tcx_life *l) {
    if (!l) return NULL;
    if (l->notice_left > 0) return l->notice;
    return l->ahead[0] ? l->ahead : NULL;
}

/* The race's marker: an arch standing on the checkpoint to reach (the start between runs), its opening along the route
 * there (its model's -Y, as the portal arches': custom.py), at its record's own size near by and larger far off, a
 * beacon over the streets (the next checkpoint was out of sight once the start's arch was passed; the user, 2026-12-14). */
static bool marker_pose(const tcx_life *l, uint32_t perso, tc_mat34 *world, float *clock) {
    const tcx_level *d = l->data;
    const tc_mat34 *own;
    uint32_t j;
    tc_vec3 at, from, to;
    float h, c, s, k, mx, my;
    if (!d->race_count || d->race_marker == 0xFFFF || perso != d->race_marker) return false;
    own = &l->level->persos[perso].world;
    j = l->racing ? l->next : 0;
    at = d->race[j];
    from = j > 0 ? d->race[j - 1] : at;  /* the way in; at the start, the way out to the first checkpoint */
    to = j > 0 ? at : d->race[1];
    h = atan2f(to.x - from.x, -(to.y - from.y)); /* its front (sin h, -cos h) along from -> to */
    c = cosf(h), s = sinf(h);
    k = sqrtf(own->m[0] * own->m[0] + own->m[4] * own->m[4] + own->m[8] * own->m[8]);
    k *= fminf(TCX_RACE_GROW_MAX, fmaxf(1, tc_v2_length(tc_v2(at.x - l->main.x, at.y - l->main.y)) / TCX_RACE_GROW_FROM));
    /* its middle over the checkpoint, its foot on the ground there (its origin is not at its foot: it floated) */
    mx = -d->race_marker_x * k, my = -d->race_marker_y * k;
    world->m[0] = c * k, world->m[1] = -s * k, world->m[2] = 0, world->m[3] = at.x + c * mx - s * my;
    world->m[4] = s * k, world->m[5] = c * k, world->m[6] = 0, world->m[7] = at.y + s * mx + c * my;
    world->m[8] = 0, world->m[9] = 0, world->m[10] = k, world->m[11] = l->ground[j] + d->race_marker_lift * k;
    *clock = l->time;
    return true;
}

bool tcx_life_perso_pose(const tcx_life *l, uint32_t perso, tc_mat34 *world, float *clock) {
    if (!l) return false;
    return marker_pose(l, perso, world, clock) || tcx_peds_pose(l->peds, perso, world, clock);
}

/* ---- dusk ---- */

bool tcx_life_next_daylight(tcx_life *l) {
    if (!l || !isfinite(l->water)) return false;
    l->dusk = !l->dusk;
    notice(l, l->dusk ? "Dusk" : "Day");
    return true;
}

void tcx_life_frame_look(const tcx_life *l, struct tc_view_frame *f) {
    float m;
    int i;
    if (!l || l->dusk_mix <= 0) return;
    m = l->dusk_mix * l->dusk_mix * (3 - 2 * l->dusk_mix);
    if (!f->fog_on || !(f->fog_far > f->fog_near)) { /* no fog of its own (or G took it away): dusk's haze alone */
        f->fog_on = true;
        f->fog_near = DUSK_FOG_NEAR, f->fog_far = DUSK_FOG_FAR;
        memcpy(f->fog_color, DUSK_FOG, sizeof(f->fog_color));
        f->fog_strength = m;
    } else {
        f->fog_near += (DUSK_FOG_NEAR - f->fog_near) * m;
        f->fog_far += (DUSK_FOG_FAR - f->fog_far) * m;
        for (i = 0; i < 3; i++) f->fog_color[i] += (DUSK_FOG[i] - f->fog_color[i]) * m;
    }
    for (i = 0; i < 3; i++) {
        f->clear_color[i] += (DUSK_SKY[i] - f->clear_color[i]) * m;
        f->sky_light[i] *= 1 - 0.55f * m;
    }
    f->baked_scale *= 1 - (1 - DUSK_LIGHT) * m;
}
