/* Custom gameplay in a play session (tcx.h): the cars of the level and Ed's ride in one. The host (tc_viewer) calls in at
 * the seams tcx.h lists; nothing here is the game's. */
#include "../tc_internal.h"
#include <stdio.h>
#include <string.h>
#include "tcx_course.h"
#include "tcx_life.h"
#include "tonic/tc_alloc.h"
#include "tonic/tc_anim.h"
#include "tonic/tc_obstacle.h"
#include "tonic/tc_viewer.h"

struct tcx_play {
    const tc_level *level;
    tc_collision *world;
    tc_obstacles *obstacles;
    uint32_t vehicle_count;
    tcx_vehicle *vehicles;
    uint32_t *vehicle_mesh;      /* per car: the first of its parts' tc_viewer_mesh numbers and their count */
    uint16_t *vehicle_paint;     /* per car: the paint it wears this play (TCX_VEHICLE_RANDOM_PAINT: as made) */
    tcx_ride ride;
    bool action_held;            /* the Action that got him in or out: kept from his scripts until it is let go */
    bool shoot_held;             /* the Shoot that took him out of a course's finish: the same */
    tcx_course *course;          /* .ttai CRSE: a course's end (NULL none) */
    bool prompting;              /* Ed is in the finish field: the prompt shows */
    uint8_t leaving;             /* the way back: 1 the cover asked for, 2 the level asked for */
    bool start_text;             /* the skier waits at the start: the start text shows ... */
    bool jumped;                 /* ... until the player presses Jump there (he takes a moment to leave the start) */
    float time;                  /* seconds, for the start text's blink */
    float clock;                 /* a course's clock: seconds of this run (tcx_update) */
    bool clock_on, clock_done;   /* it runs (he has left the start); it stopped in the finish */
    uint32_t record_ms;          /* the app's best time for the course (tcx_host.record_ms), 0 none */
    float water;                 /* the level's sea (tcx_level.water), -INFINITY none */
    tcx_dry ed_dry;              /* where Ed goes back to out of it (keep_dry) */
    tcx_life *life;              /* the city round him (tcx_life.h), NULL none */
    bool lateral_held;           /* Lateral was held last frame (the radio takes a fresh press) */
};

/* The start text (the game's own, as Totalski's scripts show it, tools/ttre/hud.py; core/tests/hudcheck.c checks text
 * 0x250 is "Press 'Jump' to start"): game.dsb's record 0x250, in a window, at y -2.4, blinking on and off every 0.3 s */
#define START_TEXT 0x250u
#define START_TEXT_Y -2.4f
#define START_BLINK 0.3f
/* a course's clocks, as skymap's skier shows the wild canyon's (WSki, Proc_DisplayChrono slots 0 and 1) */
#define CLOCK_TEXT 5u        /* IA_CHRONOVALUE: this run's */
#define CLOCK_Y -2.8f
#define RECORD_TEXT 6u       /* IA_CHRONOVALUE2: the record */
#define RECORD_Y -3.2f
/* the invisible walls' floor: slick and a soft bounce, as SSX's props' steep faces (tools/ttre/ssx.py WALL_FLOOR) */
static const tc_floor WALL_FLOOR = {0.0f, 0.5f};

#define RIDE_ACTION (1u << TC_VA_ACTION)
#define FINISH_SHOOT (1u << TC_VA_SHOOT)
#define HORN (1u << TC_VA_SHOOT)        /* driving: Shoot is the horn ... */
#define RADIO (1u << TC_VA_LATERAL)     /* ... and Lateral the radio's next station */

static bool down(uint32_t held, tc_view_action a) { return (held >> a) & 1u; }

static float axis(uint32_t held, tc_view_action pos, tc_view_action neg) {
    return (down(held, pos) ? 1.0f : 0.0f) - (down(held, neg) ? 1.0f : 0.0f);
}

/* Ed's animation by .ttlv name with at least one sample, or -1. */
static int ed_anim(const tc_level *l, const char *name) {
    int i = tc_ed_find_anim(&l->ed, name);
    return i >= 0 && l->ed.anims[i].sample_count > 0 ? i : -1;
}

static bool riding(const tcx_play *x) { return x && x->ride.phase != TCX_RIDE_NONE && x->ride.vehicle >= 0; }

static const tcx_vehicle *ride_car(const tcx_play *x) { return riding(x) ? &x->vehicles[x->ride.vehicle] : NULL; }

/* A number from `seed` and `k`, well mixed (splitmix32's finaliser): the cars' random paints. */
static uint32_t mix(uint32_t seed, uint32_t k) {
    uint32_t z = seed + 0x9E3779B9u * (k + 1);
    z = (z ^ (z >> 16)) * 0x85EBCA6Bu;
    z = (z ^ (z >> 13)) * 0xC2B2AE35u;
    return z ^ (z >> 16);
}

tcx_play *tcx_play_create(const tc_level *level, const void *ai_data, size_t ai_size, tc_collision *world,
                          struct tc_obstacles *obstacles, uint32_t perso_first, uint32_t variety) {
    const tcx_level *data = level->custom;
    tcx_course *course = tcx_course_read(ai_data, ai_size);
    uint32_t cars = data ? data->vehicle_count : 0;
    bool water = data && data->has_water;
    tcx_play *x;
    uint32_t i, k;
    if (!cars && !course && !water) return NULL;
    if (!(x = (tcx_play *)tc_calloc(1, sizeof(*x)))) { tcx_course_free(course); return NULL; }
    x->level = level;
    x->world = world;
    x->obstacles = obstacles;
    x->ride.vehicle = -1;
    x->course = course;
    x->water = water ? data->water : -INFINITY;
    if (course && course->wall_count && !tc_collision_add(world, course->walls, 3 * course->wall_count, WALL_FLOOR)) {
        tcx_play_free(x);
        return NULL;
    }
    if ((cars || water) && !(x->life = tcx_life_create(level, world, variety))) {
        tcx_play_free(x);
        return NULL;
    }
    if (!cars) return x;
    x->vehicles = (tcx_vehicle *)tc_calloc(cars, sizeof(*x->vehicles));
    x->vehicle_mesh = (uint32_t *)tc_calloc(2 * cars, sizeof(*x->vehicle_mesh));
    x->vehicle_paint = (uint16_t *)tc_calloc(cars, sizeof(*x->vehicle_paint));
    if (!x->vehicles || !x->vehicle_mesh || !x->vehicle_paint) { tcx_play_free(x); return NULL; }
    for (i = 0; i < cars; i++) {
        const tcx_vehicle_data *d = &data->vehicles[i];
        uint32_t first = perso_first;
        tcx_vehicle_init(&x->vehicles[i], d, &level->persos[d->prso].world, world);
        x->vehicles[i].water = x->water;
        for (k = 0; k < d->prso; k++) first += level->persos[k].part_count;
        x->vehicle_mesh[2 * i] = first;
        x->vehicle_mesh[2 * i + 1] = level->persos[d->prso].part_count;
        /* its paint: its own, or one of its paints at random, a fresh pick each play (the user, 2026-12-14) */
        x->vehicle_paint[i] = !d->paint_count ? (uint16_t)TCX_VEHICLE_RANDOM_PAINT
                            : d->paint != TCX_VEHICLE_RANDOM_PAINT ? d->paint : (uint16_t)(mix(variety, i) % d->paint_count);
    }
    x->vehicle_count = data->vehicle_count;
    return x;
}

void tcx_play_free(tcx_play *x) {
    if (!x) return;
    tc_free(x->vehicles);
    tc_free(x->vehicle_mesh);
    tc_free(x->vehicle_paint);
    tcx_course_free(x->course);
    tcx_life_free(x->life);
    tc_free(x);
}

const tcx_course *tcx_play_course(const tcx_play *x) { return x ? x->course : NULL; }

bool tcx_course_end(const tcx_play *x, tc_vec3 *end) {
    if (!x || !x->course) return false;
    *end = x->course->end;
    return true;
}

const char *tcx_prompt(const tcx_play *x) { return !x ? NULL : x->prompting ? TCX_FINISH_PROMPT : tcx_life_notice(x->life); }

static uint32_t clock_ms(float seconds) {
    double ms = (double)seconds * 1000.0 + 0.5;
    return ms < 1 ? 1 : ms > 5999990.0 ? 5999990u : (uint32_t)ms; /* the game's "%02d:%02d:%02d" holds 99:59:99 */
}

static tc_ai_hud_slot hud_slot(uint8_t kind, uint16_t text, float y, int32_t value) {
    tc_ai_hud_slot s;
    memset(&s, 0, sizeof(s));
    s.kind = kind;
    s.active = 1;
    s.font = 0xFF;
    s.text = text;
    s.frames = -1;
    s.y = y;
    s.value = value;
    return s;
}

tc_ai_hud_slot tcx_hud_clock(uint16_t text, float y, int32_t ms) { return hud_slot(TC_AI_HUD_CLOCK, text, y, ms); }

uint32_t tcx_hud_slots(const tcx_play *x, tc_ai_hud_slot *slots, uint32_t max) {
    uint32_t n = 0;
    if (!x) return 0;
    n = tcx_life_hud_slots(x->life, slots, max, x->record_ms);
    if (n < max && x->start_text && fmodf(x->time, 2 * START_BLINK) < START_BLINK) {
        slots[n] = hud_slot(TC_AI_HUD_STRING, START_TEXT, START_TEXT_Y, 0);
        slots[n++].backdrop = 1;
    }
    if (!x->course) return n;
    if (n < max && (x->clock_on || x->clock_done))
        slots[n++] = hud_slot(TC_AI_HUD_CLOCK, CLOCK_TEXT, CLOCK_Y, (int32_t)clock_ms(x->clock));
    if (n < max && x->record_ms) slots[n++] = hud_slot(TC_AI_HUD_CLOCK, RECORD_TEXT, RECORD_Y, (int32_t)x->record_ms);
    return n;
}

/* A course's clock: reset while he waits at the start, running from the player's Jump there (the start's wait lasts a
 * while longer as he sets off; held back or paused the clock stops), stopped when he first reaches the finish field,
 * where a time better than the app's record (or the first) is handed out. */
static void course_clock(tcx_play *x, const tcx_host *h, float step, tcx_events *out) {
    if (!x->course) return;
    x->record_ms = h->record_ms;
    if (h->at_start && !x->jumped) {
        x->clock = 0;
        x->clock_on = x->clock_done = false;
        return;
    }
    if (!x->clock_on && !x->clock_done) x->clock_on = true;
    if (!x->clock_on) return;
    if (!h->held_back) x->clock += step;
    if (tcx_course_in_finish(x->course, h->player->position)) {
        uint32_t ms = clock_ms(x->clock);
        x->clock_on = false;
        x->clock_done = true;
        if (!h->record_ms || ms < h->record_ms) out->record_ms = ms;
    }
}

/* A course's finish: the prompt in its field; Shoot there (press: a fresh one) covers the screen, then (covered) the way
 * back. */
static void finish(tcx_play *x, const tcx_host *h, bool press, tcx_events *out) {
    const tcx_course *c = x->course;
    x->prompting = false;
    if (!c) return;
    if (x->leaving == 1 && h->covered) {
        out->level = c->level;
        out->place = c->place[0] ? c->place : NULL;
        out->camera_place = c->camera_place[0] ? c->camera_place : NULL;
        x->leaving = 2;
    }
    if (x->leaving || x->ride.phase != TCX_RIDE_NONE || !h->may_start || h->held_back ||
        !tcx_course_in_finish(c, h->player->position))
        return;
    x->prompting = !h->paused;
    if (press) {
        x->leaving = 1;
        x->shoot_held = true;
        x->prompting = false;
        out->cover = true;
    }
}

/* The move keys and the left stick as the car's: forward / back the throttle (back brakes, then reverses), left / right
 * the steering, Jump (Space) the handbrake, Fast (Shift) a hop (swapped 2026-11-12, user). */
static tcx_vehicle_input drive_input(uint32_t held, float move_x, float move_y) {
    tcx_vehicle_input in;
    in.throttle = fmaxf(-1, fminf(1, axis(held, TC_VA_FORWARD, TC_VA_BACK) + move_y));
    in.steer = fmaxf(-1, fminf(1, axis(held, TC_VA_RIGHT, TC_VA_LEFT) + move_x));
    in.handbrake = down(held, TC_VA_JUMP);
    in.hop = down(held, TC_VA_FAST);
    return in;
}

/* Ed back on his feet at the ride's landing place (the host starts his own control over from there). */
static void land(tcx_play *x, tc_player *player) {
    tc_player_teleport(player, x->ride.to, x->ride.heading);
    x->ride.phase = TCX_RIDE_NONE;
    x->ride.vehicle = -1;
}

static void car_abort(void *self, tc_player *player) {
    tcx_play *x = (tcx_play *)self;
    const tcx_vehicle *c = ride_car(x);
    if (!c) return;
    if (x->ride.phase != TCX_RIDE_LEAVING && !tcx_ride_leave(&x->ride, c, x->world)) { /* nowhere free: on its roof */
        const tcx_vehicle_data *d = c->data;
        x->ride.to = tcx_vehicle_point(c, tc_v3(0.5f * (d->box_lo.x + d->box_hi.x), 0.5f * (d->box_lo.y + d->box_hi.y),
                                                d->box_hi.z + 0.05f));
        x->ride.heading = tcx_vehicle_drawn_heading(c);
    }
    land(x, player);
}

/* Ed on his own feet (not riding): his last dry ground noted, and back there when he has sunk under the sea in the
 * open (tcx_sunk: a tunnel's or a pier's roof over him keeps him where he is). */
static void keep_dry(tcx_play *x, tc_player *p, float step, tcx_events *out) {
    if (!isfinite(x->water) || step <= 0 || x->ride.phase != TCX_RIDE_NONE) return;
    tcx_dry_note(&x->ed_dry, p->position, p->heading, p->grounded && p->position.z > x->water + 0.3f, step);
    if (!tcx_sunk(x->world, p->position, x->water, TCX_WATER_SINK)) return;
    if (out->sound_count < TCX_MAX_SOUNDS) { /* a splash where he went in */
        tcx_sound *s = &out->sounds[out->sound_count++];
        memset(s, 0, sizeof(*s));
        s->event = (uint16_t)(TCX_SOUND_BASE + TCX_SND_SPLASH);
        s->source.kind = TC_SOUND_OTHER;
        s->source.emitter = TC_SOUND_EMITTER_POINT;
        s->source.at = tc_v3(p->position.x, p->position.y, x->water);
    }
    if (x->ed_dry.has) tc_player_teleport(p, tc_v3_add(x->ed_dry.position, tc_v3(0, 0, 0.3f)), x->ed_dry.heading);
    else tc_player_respawn(p);
}

bool tcx_holds_action(const tcx_play *x) { return x && x->action_held; }

bool tcx_holds_shoot(const tcx_play *x) { return x && x->shoot_held; }

/* The cars move (the one Ed drives by the player's keys, the others coast), their collision posed where they are; then
 * Action within reach of one gets Ed in (the car takes the main character's slot: car_frame from now). */
bool tcx_update(tcx_play *x, const tcx_host *h, float dt, tcx_events *out) {
    tcx_ride *r;
    float step;
    bool press;
    uint32_t k;
    memset(out, 0, sizeof(*out));
    if (!x) return false;
    r = &x->ride;
    step = h->paused ? 0 : dt;
    x->time += step;
    if (!h->at_start) x->jumped = false;
    else if (h->held & (1u << TC_VA_JUMP)) x->jumped = true;
    if (h->at_start && !x->jumped && !x->start_text) x->time = 0; /* the blink starts on */
    x->start_text = h->at_start && !x->jumped;
    if (!(h->held & RIDE_ACTION)) x->action_held = false;
    if (!(h->held & FINISH_SHOOT)) x->shoot_held = false;
    course_clock(x, h, step, out);
    if (!h->held_back) keep_dry(x, h->player, step, out);
    finish(x, h, (h->held & FINISH_SHOOT) && !x->shoot_held && !h->held_back && !h->paused, out);
    press = (h->held & RIDE_ACTION) && !x->action_held && !h->held_back && !h->paused;
    if (out->cover) return false;
    for (k = 0; k < x->vehicle_count; k++) {
        tcx_vehicle *c = &x->vehicles[k];
        tcx_vehicle_input in = drive_input(h->held, h->move_x, h->move_y);
        bool driven = r->phase == TCX_RIDE_DRIVING && (int32_t)k == r->vehicle && !h->held_back;
        tc_obstacle *ob;
        tc_mat34 w;
        tcx_vehicle_update(c, x->world, driven ? &in : NULL, step);
        w = tcx_vehicle_world(c);
        if (c->data->collision_id != 0xFFFF && (ob = tc_obstacles_find(x->obstacles, c->data->collision_id)) != NULL)
            tc_obstacle_pose_static(ob, &w);
    }
    {   /* the city round him: the car's sounds, the radio, stunts, the race, the sea, the birds, the pedestrians */
        tcx_life_frame f;
        tcx_vehicle_input in = drive_input(h->held, h->move_x, h->move_y);
        bool driving = r->phase == TCX_RIDE_DRIVING && r->vehicle >= 0;
        memset(&f, 0, sizeof(f));
        f.main = h->player->position;
        f.main_velocity = h->player->velocity;
        f.car = driving ? &x->vehicles[r->vehicle] : NULL;
        f.active = !h->held_back && !h->paused;
        f.throttle = driving && f.active ? in.throttle : 0;
        f.handbrake = driving && f.active && in.handbrake;
        f.horn = driving && f.active && (h->held & HORN);
        f.radio = driving && (h->held & RADIO) && !x->lateral_held;
        f.record_ms = h->record_ms;
        x->record_ms = h->record_ms;
        tcx_life_update(x->life, &f, step, out);
    }
    x->lateral_held = (h->held & RADIO) != 0;
    if (r->phase == TCX_RIDE_NONE && press && h->may_start) {
        for (k = 0; k < x->vehicle_count; k++)
            if (tcx_ride_in_reach(&x->vehicles[k], h->player->position)) {
                tcx_ride_board(r, (int32_t)k, &x->vehicles[k], h->player->position, x->world);
                x->action_held = true;
                return true;
            }
    }
    return false;
}

/* The car as the main character (tc_main.h), from the frame Ed got in: Action hops him out (from the seat), the ride's
 * hop runs, and he is drawn hopping (his jump clip, stretched over it, his size going to the seat's or back) or in the
 * seat. Gives the slot back when he lands. */
static bool car_frame(void *self, const tc_character_input *h, float dt, tc_character_pose *ed) {
    tcx_play *x = (tcx_play *)self;
    tcx_ride *r = &x->ride;
    const tc_level *l = x->level;
    float step = h->paused ? 0 : dt;
    bool press = (h->held & RIDE_ACTION) && !x->action_held && !h->held_back && !h->paused;
    if (r->phase == TCX_RIDE_DRIVING && press) {
        if (tcx_ride_leave(r, ride_car(x), x->world)) x->action_held = true;
    }
    if (!riding(x)) return false;
    if (tcx_ride_step(r, step) && r->phase == TCX_RIDE_NONE) {
        land(x, h->ed);
        return false; /* his own control from this frame on */
    }
    {
        const tcx_vehicle *c = ride_car(x);
        tc_vec3 feet;
        float heading, scale, done;
        int jump = ed_anim(l, "jump"), idle = ed_anim(l, "idle");
        tcx_ride_pose(r, c, &feet, &heading, &scale, &done);
        /* the player stays with him (his sector follows the car through the portals; the recording reads it) */
        h->ed->position = r->phase == TCX_RIDE_DRIVING ? tcx_vehicle_drawn_position(c) : feet;
        h->ed->heading = heading;
        h->ed->velocity = r->phase == TCX_RIDE_DRIVING ? c->velocity : tc_v3(0, 0, 0);
        if (r->phase == TCX_RIDE_DRIVING) { /* in the seat, shrunk, riding the body; his idle */
            tc_mat34 m = tcx_ride_seat_matrix(c);
            ed->model = tc_mat4_from34(&m);
            ed->clip = idle;
            ed->loop = true;
            ed->phase = h->ed_clip == idle ? h->ed_phase : 0;
            if (idle >= 0) {
                const tc_ed_anim *a = &l->ed.anims[idle];
                ed->phase = tc_phase_advance(ed->phase, step * (a->sample_rate / 4) * h->animation_speed, a->sample_count, true);
            }
        } else { /* the hop: his take-off, stretched over it, his size going to the seat's or back */
            tc_player at = *h->ed;
            int i;
            at.position = feet;
            at.heading = heading;
            ed->model = tc_player_model_matrix(&at);
            for (i = 0; i < 12; i++) if (i % 4 != 3) ed->model.m[i] *= scale;
            ed->clip = jump >= 0 ? jump : idle;
            ed->loop = false;
            ed->phase = ed->clip >= 0 ? done * (float)(l->ed.anims[ed->clip].sample_count - 1) : 0;
        }
    }
    return true;
}

static void car_camera_target(const void *self, struct tc_cam_target *t) {
    const tcx_play *x = (const tcx_play *)self;
    const tcx_vehicle *c = ride_car(x);
    float heading, scale, done;
    if (!c) return;
    /* the hop, then the car: the ski follow's preset (pulled back with speed, a slow rope) and the chase behind it */
    tcx_ride_pose(&x->ride, c, &t->position, &heading, &scale, &done);
    t->behind = TC_PI - heading;
    t->speed = 0;
    t->velocity = tc_v3(0, 0, 0);
    t->situation = 0;
    if (x->ride.phase == TCX_RIDE_DRIVING) {
        t->position = tcx_vehicle_drawn_position(c); /* the car's ground */
        t->velocity = c->velocity;
        t->speed = sqrtf(c->velocity.x * c->velocity.x + c->velocity.y * c->velocity.y);
        t->shot = TC_CAM_SHOT_SKI;
        t->chase = TCX_VEHICLE_CHASE_TIME;
    }
}

void tcx_camera_obstacles(tcx_play *x, bool on) {
    uint32_t k;
    for (k = 0; x && k < x->vehicle_count; k++) {
        tc_obstacle *ob = x->vehicles[k].data->collision_id != 0xFFFF
                              ? tc_obstacles_find(x->obstacles, x->vehicles[k].data->collision_id) : NULL;
        if (ob) ob->live = on;
    }
}

static const tcx_vehicle *vehicle_of(const tcx_play *x, uint32_t perso) {
    uint32_t k;
    for (k = 0; x && k < x->vehicle_count; k++)
        if (x->vehicles[k].data->prso == perso) return &x->vehicles[k];
    return NULL;
}

bool tcx_perso_pose(const tcx_play *x, uint32_t perso, tc_mat34 *world) {
    const tcx_vehicle *c = vehicle_of(x, perso);
    float clock;
    if (!c) return x && tcx_life_perso_pose(x->life, perso, world, &clock);
    *world = tcx_vehicle_world(c);
    return true;
}

int32_t tcx_part_texture(const tcx_play *x, uint32_t perso, uint32_t part, int32_t texture) {
    uint32_t k, j;
    for (k = 0; x && k < x->vehicle_count; k++) {
        const tcx_vehicle_data *d = x->vehicles[k].data;
        if (d->prso != perso) continue;
        if (x->vehicle_paint[k] == TCX_VEHICLE_RANDOM_PAINT) return texture;
        for (j = 0; j < d->painted_count; j++)
            if (d->painted[j] == part) return d->paint_texture[x->vehicle_paint[k]][j];
        return texture;
    }
    return texture;
}

bool tcx_perso_clock(const tcx_play *x, uint32_t perso, float *t) {
    tc_mat34 world;
    return x && !vehicle_of(x, perso) && tcx_life_perso_pose(x->life, perso, &world, t);
}

bool tcx_sound_place(const tcx_play *x, uint32_t k, tc_vec3 *at, float *gain, float *pitch) {
    return x && tcx_life_sound_place(x->life, k, at, gain, pitch);
}

void tcx_frame_look(const tcx_play *x, struct tc_view_frame *frame) {
    if (x) tcx_life_frame_look(x->life, frame);
}

bool tcx_next_daylight(tcx_play *x) { return x && tcx_life_next_daylight(x->life); }

uint16_t tcx_play_vehicle_paint(const tcx_play *x, uint32_t i) {
    return x && i < x->vehicle_count ? x->vehicle_paint[i] : (uint16_t)TCX_VEHICLE_RANDOM_PAINT;
}

tc_mat34 tcx_perso_channel(const tcx_play *x, uint32_t perso, uint16_t channel) {
    const tcx_vehicle *c = vehicle_of(x, perso);
    tc_mat34 m = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}};
    return c ? tcx_vehicle_channel(c, channel) : m;
}

/* A car's parts: the camera follows from inside one, and its ~100k triangles per ray would be the frame's biggest cost;
 * its PCOL box still stops Ed. */
bool tcx_sight_skips(const tcx_play *x, uint32_t mesh) {
    uint32_t k;
    for (k = 0; x && k < x->vehicle_count; k++)
        if (mesh >= x->vehicle_mesh[2 * k] && mesh < x->vehicle_mesh[2 * k] + x->vehicle_mesh[2 * k + 1]) return true;
    return false;
}

static bool car_status(const void *self, char *out, size_t size) {
    const tcx_play *x = (const tcx_play *)self;
    if (!riding(x) || x->ride.phase != TCX_RIDE_DRIVING) return false;
    snprintf(out, size, ", driving %.0f km/h", (double)(fabsf(tcx_vehicle_speed(ride_car(x))) * 3.6f)); /* units ~ metres */
    return true;
}

uint32_t tcx_play_vehicle_count(const tcx_play *x) { return x ? x->vehicle_count : 0; }

const tcx_vehicle *tcx_play_vehicle(const tcx_play *x, uint32_t i) { return x && i < x->vehicle_count ? &x->vehicles[i] : NULL; }

const tcx_ride *tcx_play_ride(const tcx_play *x) { return x ? &x->ride : NULL; }

static const tc_brain_ops car_brain = {
    .frame = car_frame, .camera_target = car_camera_target, .status = car_status, .abort = car_abort};

const tc_brain_ops *tcx_character(void) { return &car_brain; }
