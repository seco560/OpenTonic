/* The main character (tc_main.h): Ed, his physics, his scripts and the game's tick around him. Moved out of the viewer
 * (tc_viewer_play.c) on 2026-11-13 as it was: the same steps in the same order. */
#include "tc_internal.h"
#include <stdio.h>
#include <string.h>
#include "tonic/tc_main.h"
#include "tonic/custom/tcx.h"
#include "tc_prof_hooks.h"

/* Ed's animation by .ttlv name with at least one sample, or -1. */
static int ed_anim(const tc_level *l, const char *name) {
    int i = tc_ed_find_anim(&l->ed, name);
    return i >= 0 && l->ed.anims[i].sample_count > 0 ? i : -1;
}

void tc_main_init(tc_main *m, const tc_level *l, tc_collision *world, const void *ai_data, size_t ai_size,
                  const char *level_name, tc_result *ai_result) {
    tc_mat34 start = l->ed.start;
    uint32_t i;
    int s;
    memset(m, 0, sizeof(*m));
    m->level = l;
    m->sectors = l->sectors.count ? &l->sectors : NULL;
    m->sector.sector = TC_SECTOR_NONE;
    tc_player_init(&m->player, world, tc_v3(start.m[3], start.m[7], start.m[11]), tc_heading_of(&start));
    tc_player_apply_floors(&m->player);
    /* Lengths of the one-shot clips the simple controller plays (jump, land). */
    for (i = 0; i < l->ed.anim_count; i++) {
        const tc_ed_anim *a = &l->ed.anims[i];
        if (a->sample_count == 0 || !a->name || a->loop != 0) continue;
        for (s = 0; s < TC_ANIM_COUNT; s++)
            if (strcmp(tc_anim_state_name((tc_anim_state)s), a->name) == 0)
                m->player.clip_length[s] = (float)a->sample_count / fmaxf(a->sample_rate, 1e-3f);
    }
    if (level_name) {
        strncpy(m->level_name, level_name, sizeof(m->level_name) - 1);
        m->level_name[sizeof(m->level_name) - 1] = 0;
    }
    if (ai_data) {
        *ai_result = tc_ai_model_load(&m->model, (const uint8_t *)ai_data, ai_size);
        m->has_model = *ai_result == TC_OK;
        if (m->has_model) tc_ai_model_link(&m->model, l);
    }
    if (m->has_model && m->model.alt_data && m->model.mode_zone_count) {
        m->has_alt = tc_ai_model_load(&m->alt, m->model.alt_data, m->model.alt_size) == TC_OK;
        if (m->has_alt) tc_ai_model_link(&m->alt, l);
    }
    if (m->has_model) {
        tc_result r = tc_ed_ai_init(&m->driver, &m->model, &m->player, m->level_name);
        m->has_driver = r == TC_OK;
        if (r != TC_OK) *ai_result = r;
        if (m->has_driver) tc_ed_ai_set_sectors(&m->driver, m->sectors);
        if (m->has_driver && m->has_alt) m->driver.dyn.walk.firm_floors = true;
    }
}

void tc_main_free(tc_main *m) {
    if (m->has_driver) tc_ed_ai_free(&m->driver);
    if (m->has_model) tc_ai_model_free(&m->model);
    if (m->has_alt) tc_ai_model_free(&m->alt);
    m->has_driver = m->has_model = m->has_alt = false;
}

int tc_main_mode_zones(tc_main *m, tc_cast *cast) {
    uint32_t i;
    /* The SE's walk / ski switch. With a cast (SE Totalski's pickups and World since 2026-11-05) the cast is handed
     * the new driver: it holds links into the old one's AI (tc_cast_detach_main / tc_cast_set_main). */
    if (!m->has_alt || !m->has_driver) return 0;
    for (i = 0; i < m->model.mode_zone_count; i++) {
        const tc_ai_mode_zone *z = &m->model.mode_zones[i];
        tc_ai_model *next = z->mode == TC_AI_MODE_SKI ? &m->alt : &m->model;
        if (z->mode == m->mode || (i < 64 && z->once && m->zone_fired[i])) continue;
        if (z->require && z->require != m->mode + 1) continue;
        if (!tc_ai_zone_contains(z->inverse, z->prim, z->prim_count, m->player.position)) continue;
        if (z->teleport == 1) {
            m->player.position = z->vector;
            m->player.velocity = tc_v3(0, 0, 0);
            m->player.placed++;
        } else if (z->teleport == 2) {
            m->player.position = tc_v3_add(m->player.position, z->vector);
            m->player.placed++;
        }
        if (cast) tc_cast_detach_main(cast);
        tc_ed_ai_free(&m->driver);
        m->has_driver = tc_ed_ai_init(&m->driver, next, &m->player, m->level_name) == TC_OK;
        if (!m->has_driver) return -1;
        tc_ed_ai_set_sectors(&m->driver, m->sectors);
        if (cast) tc_cast_set_main(cast, &m->driver.ai);
        m->mode = z->mode;
        m->driver.dyn.walk.firm_floors = m->mode == TC_AI_MODE_WALK;
        if (i < 64) m->zone_fired[i] = 1;
        return 1;
    }
    return 0;
}

void tc_main_capture(tc_main *m) {
    char name[16];
    int i;
    snprintf(name, sizeof(name), "s%u", (unsigned)tc_ed_ai_anim(&m->driver));
    i = ed_anim(m->level, name);
    m->pose_cur = tc_ed_ai_model_matrix(&m->driver);
    m->clip_cur = i >= 0 ? i : ed_anim(m->level, "idle");
    m->phase_cur = tc_ed_ai_frame(&m->driver);
    m->loop_cur = tc_ed_ai_loops(&m->driver);
    m->rate_cur = (float)m->driver.ai.frame_rate;
    if (!m->have_pose) {
        m->pose_prev = m->pose_cur, m->clip_prev = m->clip_cur, m->phase_prev = m->phase_cur;
        m->have_pose = true;
    }
}

/* His sound k: on him (TC_SOUND_EMITTER_MAIN), or on the perso his script named (OP 24's). */
static tc_sound_source main_source(const tc_ai_perso *ai, const tc_cast *cast, uint32_t k) {
    tc_sound_source s;
    const tc_ai_perso *q = ai;
    memset(&s, 0, sizeof(s));
    s.kind = ai->sound_kind[k];
    s.emitter = TC_SOUND_EMITTER_MAIN;
    if (ai->sound_emitter[k] && cast && tc_cast_sound_emitter(cast, ai->sound_emitter[k]) != TC_SOUND_EMITTER_MAIN &&
        ai->find) {
        s.emitter = ai->sound_emitter[k];
        q = ai->find(ai->find_user, s.emitter);
    }
    s.serial = q ? q->sound_serial : 0;
    return s;
}

/* The cast's sounds this tick, after his. */
static void cast_sounds(const tc_cast *cast, uint16_t *sounds, tc_sound_source *sources, uint32_t *count, uint32_t cap) {
    uint32_t n;
    for (n = 0; n < cast->sounds_out_count && *count < cap; n++) {
        sources[*count] = cast->sources_out[n];
        sounds[(*count)++] = cast->sounds_out[n];
    }
}

/* v turned by angle about the unit axis r (Rodrigues). */
static tc_vec3 turn_about(tc_vec3 v, tc_vec3 r, float angle) {
    float c = cosf(angle), s = sinf(angle);
    return tc_v3_add(tc_v3_add(tc_v3_scale(v, c), tc_v3_scale(tc_v3_cross(r, v), s)), tc_v3_scale(r, tc_v3_dot(r, v) * (1 - c)));
}

/* From `o` towards the first thing the look (first person: in->heading, aim_pitch, from the eye) meets, or along the look
 * where that is nothing or too near to aim at. */
static tc_vec3 aim_at(const tc_cast *cast, const tc_main_input *in, tc_vec3 o) {
    tc_vec3 look = tc_v3(sinf(in->heading) * cosf(in->aim_pitch), -cosf(in->heading) * cosf(in->aim_pitch), sinf(in->aim_pitch));
    tc_collision *seen = cast->sight ? cast->sight : cast->world;
    tc_hit hit;
    tc_vec3 to;
    if (!seen || !tc_collision_raycast_front(seen, in->eye, look, 1000, &hit)) return look;
    to = tc_v3_sub(tc_v3_add(in->eye, tc_v3_scale(look, hit.distance)), o);
    return tc_v3_dot(to, look) > 2 ? tc_v3_normalize(to) : look;
}

/* His animation's launch event (GAM_00436910 case 2: tc_ai_perso.launch_channel) this step: what his META 11 made leaves
 * from the channel (his blowpipe, id 88: 0.79 in front, 1.30 up in state 126; along his head, so along the flight path,
 * in flight state 187), placed as he is drawn (tc_ed_ai_model_matrix times the channel's matrix at this frame).
 * Port: in first person (in->face) it leaves towards what the gunsight covers (aim_at): the original hangs its camera on
 * his head's channel, which pitches with the blowpipe; the port's eye does not, so a shot along the look passed up to a
 * unit under it (north's KEV_Bonnecible_dalfou, 50 degrees up, was missed by well-aimed shots). */
static void launch_main(tc_main *m, tc_cast *cast, const tc_main_input *in) {
    char name[16];
    /* without his state animation or that channel: the blowpipe as in state 126, ahead of him (port) */
    static const tc_mat34 blowpipe = {{1, 0, 0, 0, 0, 1, 0, -0.79f, 0, 0, 1, 1.30f}};
    const tc_ed_anim *an;
    const tc_mat34 *t = &blowpipe;
    tc_mat4 mm;
    tc_mat34 w;
    tc_vec3 col[3], right, o;
    uint32_t ch = (uint32_t)m->driver.ai.launch_channel, smp;
    int i, k;
    snprintf(name, sizeof(name), "s%u", (unsigned)tc_ed_ai_anim(&m->driver));
    if ((i = ed_anim(m->level, name)) >= 0 && ch < (an = &m->level->ed.anims[i])->channel_count) {
        smp = m->driver.ai.state_frame > 0 ? (uint32_t)m->driver.ai.state_frame : 0;
        if (smp >= an->sample_count) smp = an->sample_count - 1u;
        t = &an->transforms[(size_t)smp * an->channel_count + ch];
    }
    mm = tc_ed_ai_model_matrix(&m->driver);
    for (k = 0; k < 3; k++) { /* the model's rotation times the channel's axis k */
        tc_vec3 a = tc_v3(t->m[k], t->m[4 + k], t->m[8 + k]);
        col[k] = tc_v3(mm.m[0] * a.x + mm.m[4] * a.y + mm.m[8] * a.z, mm.m[1] * a.x + mm.m[5] * a.y + mm.m[9] * a.z,
                       mm.m[2] * a.x + mm.m[6] * a.y + mm.m[10] * a.z);
    }
    o = tc_v3(mm.m[0] * t->m[3] + mm.m[4] * t->m[7] + mm.m[8] * t->m[11] + mm.m[12],
              mm.m[1] * t->m[3] + mm.m[5] * t->m[7] + mm.m[9] * t->m[11] + mm.m[13],
              mm.m[2] * t->m[3] + mm.m[6] * t->m[7] + mm.m[10] * t->m[11] + mm.m[14]);
    right = tc_v3_normalize(tc_v3(mm.m[0], mm.m[1], mm.m[2]));
    if (in->face) {
        tc_vec3 front, axis, d;
        float s;
        if (in->aim_pitch != 0) /* front (-Y) towards up for a positive pitch: about his x axis by -pitch */
            for (k = 0; k < 3; k++) col[k] = turn_about(col[k], right, -in->aim_pitch);
        front = tc_v3_scale(tc_v3_normalize(col[1]), -1);
        d = aim_at(cast, in, o);
        axis = tc_v3_cross(front, d);
        s = tc_v3_length(axis);
        if (s > 1e-5f)
            for (k = 0; k < 3; k++) col[k] = turn_about(col[k], tc_v3_scale(axis, 1 / s), atan2f(s, tc_v3_dot(front, d)));
    }
    w.m[0] = col[0].x, w.m[1] = col[1].x, w.m[2] = col[2].x, w.m[3] = o.x;
    w.m[4] = col[0].y, w.m[5] = col[1].y, w.m[6] = col[2].y, w.m[7] = o.y;
    w.m[8] = col[0].z, w.m[9] = col[1].z, w.m[10] = col[2].z, w.m[11] = o.z;
    tc_cast_launch_main(cast, &w);
}

/* Ed's brain (tc_brain.h): his driver's tick, between the cast's passes (tc_cast_tick) or alone; what it works with is
 * m->tick (tc_main_tick sets it). */
static void ed_step(void *self, float dt) {
    tc_main *m = (tc_main *)self;
    const tc_main_input *in = m->tick.in;
    tc_cast *cast = m->tick.cast;
    uint32_t n;
    double prof;
    /* port: in first person Ed faces where the player looks (the original's stick mode turns him with the stick, B29),
     * so what he shoots goes where the gunsight is */
    if (in->face) {
        m->player.heading = in->heading;
        tc_mec_walk_face(&m->driver.dyn.walk, m->player.world, m->player.heading);
    }
    if (m->driver.dyn.card_type == 2 && (m->level->custom || m->custom)) { /* custom gameplay: the skier's (tcx.h) */
        const tc_ai_state *ski_state = &m->driver.ai.model->states[m->driver.ai.state];
        if (ski_state->card != TC_AI_NONE16)
            tcx_ski_tick(m->custom, m->level->custom, &m->driver.dyn.ski, m->player.position, m->player.velocity,
                         m->driver.dyn.contacts, &m->driver.ai.model->cards[ski_state->card]);
    }
    /* the start text shows: the player presses Jump. Not where the level itself asks for the automatic start
     * (.ttai AUTO 1: the Special Edition's Totalski), which has no such text; AUTO 2 (the SSX courses) has the custom
     * layer's (tcx_start_text) */
    m->driver.wait_start = in->hud_waits && m->driver.ai.model->auto_start != TC_AI_AUTO_ALWAYS;
    /* (Waiting there the skier sits still by his own state: 119, a card of type 6, set by the start's B4.) */
    prof = TC_PROF_BEGIN();
    tc_ed_ai_step(&m->driver, dt, in->inputs, in->stick_x, in->stick_y, in->eye);
    TC_PROF_END(TC_PZ_ED, prof);
    if (cast && m->driver.ai.launch_channel >= 0) launch_main(m, cast, in);
    for (n = 0; n < m->driver.ai.sound_count && *m->tick.count < m->tick.cap; n++) {
        m->tick.sources[*m->tick.count] = main_source(&m->driver.ai, cast, n);
        m->tick.sounds[(*m->tick.count)++] = m->driver.ai.sounds[n];
    }
}

static uint16_t ed_sector(const void *self) { return ((const tc_main *)self)->driver.sector.sector; }

static const tc_brain_ops ed_brain = {.tick = ed_step, .sector = ed_sector};

/* His mechanics: the cast's, as any actor's (tc_cast_main_mechanics). */
static void cast_mechanics(void *user, const tc_mec_perso *x, float dt) { tc_cast_main_mechanics((tc_cast *)user, x, dt); }

/* Ed riding the character in the slot: his scripts and mechanics sleep, but the cast's scripts still see him as the main
 * actor where it carries him, and the game's clock (his: the cast runs on it) goes on as his own step would move it. */
static void ride_step(void *self, float dt) {
    tc_main *m = (tc_main *)self;
    m->driver.ai.position = m->player.position;
    m->driver.ai.velocity = m->player.velocity;
    m->driver.ai.heading = m->player.heading;
    m->driver.ai.time_ms += (uint32_t)(dt * 1000 + 0.5f); /* as tc_ai_step */
}

static const tc_brain_ops ride_brain = {.tick = ride_step, .sector = ed_sector};

/* He is the cast's actor: his record, his mechanics through the cast's, and the brain it steps him by. */
static void attach(tc_main *m, tc_cast *cast, const tc_brain_ops *brain) {
    tc_brain b;
    b.ops = brain;
    b.self = m;
    tc_cast_attach_main(cast, &m->driver.ai, &m->driver.dyn, &m->player, b);
}

/* What the cast's scripts asked of the game this tick, as the host's events (tc_ed_ai_events): a cover (GameAction2), a
 * level change (ChangeLevel, PROC 29 with its places: a speaker's way out, docs/ENGINE.md "Walkable scenes"; the arches,
 * docs/PORTALS.md), and where a perso put the camera (PROC 8's second pair, SetPositionFrom on it: the host's camera
 * looks at Ed from there). */
static void take_requests(tc_main *m, tc_cast *cast) {
    tc_ed_ai_events *ev = &m->driver.events;
    const tc_ai_model *model = m->driver.ai.model;
    if (cast->game_cover) {
        cast->game_cover = false;
        ev->cover = true;
        m->driver.screen_covered = false;
    }
    if (cast->game_level) {
        ev->level = cast->game_level;
        ev->place = cast->game_place;
        ev->camera_place = cast->game_camera_place;
        cast->game_level = cast->game_place = cast->game_camera_place = NULL;
    }
    if (m->driver.camera >= 0 && (uint32_t)m->driver.camera < model->other_count && m->driver.ai.find) {
        tc_ai_perso *cam = m->driver.ai.find(m->driver.ai.find_user, (int32_t)model->others[m->driver.camera].id);
        if (cam && cam->place_requested) {
            cam->place_requested = false;
            ev->camera_set = true;
            ev->camera = cam->place_at;
        }
    }
}

/* The frame's end (the engine states the frame's scripts set, GAM_0040ede0): the markers a save picked, then the level's
 * restart after a death or on a change of sub-map. The exe saves after the latter, once both persos are placed: here at
 * the next tick's end, as he is placed at his step. */
static void end_frame(tc_main *m, tc_cast *cast) {
    tc_ai_perso *ed = &m->driver.ai;
    if (cast) {
        tc_ai_globals *g = &cast->globals;
        bool map_change = g->map_change, dead = ed->restart_requested;
        if (g->pick_checkpoint && !ed->place_requested)
            tc_cast_pick_checkpoint(cast, m->sectors, m->driver.sector.sector, m->player.position, m->player.heading);
        g->pick_checkpoint = g->map_change = false;
        if (map_change || dead) {
            tc_cast_restart(cast);
            tc_ed_ai_restart(&m->driver, dead);
            g->pick_checkpoint = map_change;
        }
    }
    if (m->driver.events.restarted) {
        m->driver.events.restarted = false;
        memset(m->zone_fired, 0, sizeof(m->zone_fired)); /* the SE reloads the level: its triggers fire again */
    }
}

/* A tick while another character holds the slot: the cast's passes round Ed riding it. */
static bool ride_tick(tc_main *m, tc_cast *cast, uint16_t *sounds, tc_sound_source *sources, uint32_t *count,
                      uint32_t cap) {
    if (!cast) {
        ride_step(m, TC_ED_AI_TICK);
        return true;
    }
    cast->main_carrier = -1; /* he rides it, not a perso of theirs */
    cast->main_mass = 0;
    cast->talk_press = false; /* his Action is its own (getting out) */
    attach(m, cast, &ride_brain); /* his brain asleep: carried */
    tc_cast_tick(cast, TC_ED_AI_TICK, m->sectors);
    cast_sounds(cast, sounds, sources, count, cap);
    take_requests(m, cast);
    return true;
}

bool tc_main_tick(tc_main *m, tc_cast *cast, const tc_main_input *in, uint16_t *sounds, tc_sound_source *sources,
                  uint32_t *count, uint32_t cap, int *mode_switch) {
    *mode_switch = 0;
    if (tc_main_riding(m)) return m->has_driver && ride_tick(m, cast, sounds, sources, count, cap);
    m->pose_prev = m->pose_cur, m->clip_prev = m->clip_cur, m->phase_prev = m->phase_cur;
    *mode_switch = tc_main_mode_zones(m, cast);
    if (!m->has_driver) return false;
    m->tick.cast = cast, m->tick.in = in, m->tick.sounds = sounds, m->tick.sources = sources;
    m->tick.count = count, m->tick.cap = cap;
    if (cast) {
        /* what the run-first persos need of him: what he rides and what he weighs on it */
        const tc_ai_state *st = &m->driver.ai.model->states[m->driver.ai.state];
        cast->main_carrier = m->driver.dyn.walk.carrier;
        cast->talk_press = in->talk_press;
        cast->main_mass = st->card != TC_AI_NONE16 ? tc_ai_card_f32(&m->driver.ai.model->cards[st->card], 4) : 0;
        /* he is the cast's actor: his record, his brain, and his mechanics through the cast's (again after a walk / ski
         * switch) */
        attach(m, cast, &ed_brain);
        m->driver.cast_portals = true; /* the portals it runs are its (TC_AI_PORTAL_CAST) */
        m->driver.mechanics = cast_mechanics;
        m->driver.mechanics_user = cast;
        m->driver.host_restarts = true;
        /* the exe's frame (docs/ENGINE.md): the run-first persos (platforms, lifts) move before the rest, so Ed rides
         * and collides with them where they are this tick; then Ed, then the other persos */
        tc_cast_tick(cast, TC_ED_AI_TICK, m->sectors);
        cast_sounds(cast, sounds, sources, count, cap);
        take_requests(m, cast);
    } else
        ed_step(m, TC_ED_AI_TICK);
    end_frame(m, cast);
    memset(&m->tick, 0, sizeof(m->tick)); /* nothing of this tick's outlives it */
    tc_main_capture(m);
    return true;
}

void tc_main_track_sector(tc_main *m) {
    if (!m->sectors) return;
    if (m->has_driver) tc_ed_ai_track_sector(&m->driver);
    else tc_sector_follow(&m->sector, m->sectors, m->player.position, m->player.placed);
}

uint16_t tc_main_sector(const tc_main *m) {
    if (!m->sectors) return TC_SECTOR_NONE;
    return m->has_driver ? m->driver.sector.sector : m->sector.sector;
}

/* ---- the slot ---- */

void tc_main_take(tc_main *m, const tc_brain_ops *ops, void *self) {
    m->slot.ops = ops;
    m->slot.self = self;
}

bool tc_main_frame(tc_main *m, const tc_character_input *in, float dt) {
    if (!m->slot.ops) return false;
    if (m->slot.ops->frame && m->slot.ops->frame(m->slot.self, in, dt, &m->rider)) return true;
    m->slot.ops = NULL, m->slot.self = NULL; /* Ed on his feet: main again */
    return false;
}

void tc_main_abort(tc_main *m) {
    if (!m->slot.ops) return;
    if (m->slot.ops->abort) m->slot.ops->abort(m->slot.self, &m->player);
    m->slot.ops = NULL, m->slot.self = NULL;
}

void tc_main_camera_target(const tc_main *m, struct tc_cam_target *t) {
    if (m->slot.ops && m->slot.ops->camera_target) m->slot.ops->camera_target(m->slot.self, t);
}

bool tc_main_status(const tc_main *m, char *out, size_t size) {
    return m->slot.ops && m->slot.ops->status && m->slot.ops->status(m->slot.self, out, size);
}
