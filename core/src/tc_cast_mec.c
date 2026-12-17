/* The cast's mechanics: card types 0, 4, 6, 7, 9, 10, 12 (docs/ENGINE.md "Moving collision, read", "Walkers", "Perso motion").
 * Read from the exe; the port's choices are marked "port". */
#include "tc_internal.h"
#include <string.h>
#include "tonic/tc_cast.h"
#include "tonic/tc_mec.h"
#include "tonic/tc_obstacle.h"

static tc_vec3 local_to_global(float heading, tc_vec3 v) {
    float c = cosf(heading), s = sinf(heading);
    return tc_v3(c * v.x - s * v.y, s * v.x + c * v.y, v.z);
}

static float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }

/* The exe's speed / turn clamp (DNM_RequestType7_004b17d1): |x| above max -> +-max, below min -> +-min (the sign kept). */
static float clamp_magnitude(float x, float min, float max) {
    float m = fabsf(x);
    if (m > max) return x < 0 ? -max : max;
    if (m < min) return x < 0 ? -min : min;
    return x;
}

/* ---- Type 6: DNM_RequestType6_004b11ea (the integrator DNM_IntegrateType6_004aca45 only shifts the snapshots) ---- */
static void lift_request(tc_cast_dyn *d, tc_ai_perso *p, int mode, const float *pr, float dt) {
    tc_vec3 a = tc_v3(pr[1], pr[2], pr[3]), b = tc_v3(pr[4], pr[5], pr[6]), dir = tc_v3_sub(b, a), pos = p->position;
    float half = 0.5f * pr[0], len = tc_v3_length(dir), s = d->lift_s, l2 = tc_v3_dot(dir, dir);
    if (l2 != 0 && l2 != 1) dir = tc_v3_scale(dir, 1 / sqrtf(l2));
    if (mode == 14) { /* to the start */
        s = 0;
        d->lift_x = d->lift_rate = 0;
        pos = a;
        d->moving = true;
    } else if (mode == 15) { /* on along the way */
        float lag = half != 0 ? half : 0.001f; /* FUN_004c9afb's guard */
        d->lift_rate = (len - d->lift_x) / lag;
        d->lift_x += d->lift_rate * dt;
        if (fabsf(s) < fabsf(len * 0.6321f)) { /* 1 - 1/e of the way: exponentially, in T / 2 */
            d->lift_elapsed = half;
            s = d->lift_x;
        } else { /* then on at that speed: there at T */
            s = ((d->lift_elapsed - half) / (half * 2.718f) + 0.6321f) * len;
            d->lift_elapsed += dt;
        }
        pos = tc_v3_add(a, tc_v3_scale(dir, s));
        if (fabsf(s) < fabsf(len)) {
            d->moving = true;
        } else {
            d->moving = false;
            pos = b;
        }
    }
    d->lift_s = s;
    d->velocity = tc_v3_scale(tc_v3_sub(pos, p->position), dt); /* as the exe stores it (dt x the step) */
    p->position = pos;
}

/* ---- Type 7: DNM_RequestType7_004b17d1, DNM_IntegrateType7_004acb49, forces DNM_Type7Forces_004c831a ----
 * Card: +4 mass, +0xC min speed, +0x10 min turn, +0x14 max speed, +0x18 max turn, +0x1C gravity factor, +0x20 damping,
 * +0x24 stiffness. */
typedef struct wanted7 { tc_vec3 v; float turn; } wanted7; /* DynamWork +0x6C: cleared every frame (FUN_004b26cb) */

static void float_request(tc_cast_dyn *d, tc_ai_perso *p, const tc_ai_card *card, int mode, const float *pr, float dt,
                          wanted7 *w) {
    float min_speed = tc_ai_card_f32(card, 0x0C), min_turn = tc_ai_card_f32(card, 0x10);
    float max_speed = tc_ai_card_f32(card, 0x14), max_turn = tc_ai_card_f32(card, 0x18);
    switch (mode) {
    case 3: case 4: { /* turn by [0xD] */
        float t = mode == 3 ? pr[0xD] : -pr[0xD];
        w->turn = clamp_magnitude(t, min_turn, max_turn);
        break;
    }
    case 5: w->turn = (pr[0xD] - p->heading) / dt; break; /* to the angle [0xD] (about [0xE..0x10]: up here) */
    case 0x12: w->turn = clamp_magnitude((pr[0xD] - p->heading) / dt, min_turn, max_turn); break;
    case 12: { /* the move direction x speed, in its axes */
        float speed = clamp_magnitude(pr[10], min_speed, max_speed);
        d->unk_70 = -1;
        w->v = local_to_global(p->heading, tc_v3_scale(tc_v3(pr[7], pr[8], pr[9]), speed));
        break;
    }
    case 0x14: { /* the same in world axes, turning towards it (FUN_004ae280: the angle from its front) */
        tc_vec3 dir = tc_v3(pr[7], pr[8], pr[9]);
        float speed;
        d->unk_70 = -1;
        if (dir.x == 0 && dir.y == 0 && dir.z == 0) break;
        speed = clamp_magnitude(pr[10], min_speed, max_speed);
        w->v = tc_v3_scale(dir, speed);
        if (max_turn > 0 && (dir.x != 0 || dir.y != 0)) {
            float want = atan2f(dir.x, -dir.y), da = remainderf(want - p->heading, 2 * TC_PI);
            w->turn = clamp_magnitude(clampf(da / dt, -max_turn, max_turn), min_turn, max_turn);
        }
        break;
    }
    case 0x15: /* a spring towards ProposalVecA (gravity factor 0 only) */
        if (tc_ai_card_f32(card, 0x1C) == 0 && d->unk_70 < 0) {
            tc_vec3 n = tc_v3_sub(tc_v3(pr[1], pr[2], pr[3]), p->position);
            float k = 6.2831855f * pr[0], l2; /* 2 pi x the frequency [0] (DAT_004d2f18) */
            d->unk_70 = 0;
            if (n.x == 0 && n.y == 0 && n.z == 0) { d->unk_70 = -1; break; }
            d->velocity = tc_v3_scale(n, k);
            l2 = tc_v3_dot(n, n);
            if (l2 != 0 && l2 != 1) n = tc_v3_scale(n, 1 / sqrtf(l2));
            d->plane_n = n;
            d->plane_k = k * k * tc_ai_card_f32(card, 0x04);
            d->plane_offset = tc_v3_dot(n, p->position);
        }
        break;
    default: break; /* 0x17 (an orbit about ProposalVecA): not ported */
    }
}

/* DNM_Type7Forces_004c831a for one substep h: the velocity the forces give (linear and angular). load: the masses
 * riding it and the first rider's position (FUN_004c32f6). */
static void float_forces(tc_cast_dyn *d, const tc_ai_perso *p, const tc_ai_card *card, float gravity, float load,
                         tc_vec3 load_at, float h, tc_vec3 *v, tc_vec3 *w) {
    float mass = tc_ai_card_f32(card, 0x04), g = tc_ai_card_f32(card, 0x1C) * gravity;
    *v = tc_v3(0, 0, 0);
    *w = tc_v3(0, 0, 0);
    if (!(mass > 0)) return;
    if (g == 0) {
        if (d->unk_70 >= 0) { /* the plane spring of mode 0x15 */
            float f = (d->plane_offset - tc_v3_dot(p->position, d->plane_n)) * d->plane_k;
            *v = tc_v3_add(d->velocity, tc_v3_scale(d->plane_n, f * h / mass));
        }
        return;
    }
    {
        float k = tc_ai_card_f32(card, 0x24), m = mass + load, c = -(m * g), damp = -(tc_ai_card_f32(card, 0x20) * d->velocity.z);
        if (d->unk_70 < 0) { /* the rest height latches where it is, under the load it has now */
            d->rest_z = p->position.z - c / k;
            d->unk_70 = 0;
            d->substeps = true;
        }
        *v = tc_v3_add(d->velocity, tc_v3(0, 0, (damp + (d->rest_z - p->position.z) * k + c) * h / m));
        if (mass > 125) { /* the tilt (DAT_004e77fc): towards the first rider, more than 0.5 off centre */
            float dx = load_at.x - p->position.x, dy = load_at.y - p->position.y;
            tc_vec3 t = tc_v3(0, 0, 0);
            if (dx * dx + dy * dy > 0.25f) {
                float c2 = -((200 + load) * g);
                t = tc_v3(c2 * dy, -(dx * c2), 0);
            }
            t = tc_v3_add(t, tc_v3_scale(tc_v3(d->rot.x, d->rot.y, 0), -25000)); /* back to level */
            t = tc_v3_add(t, d->omega);                                           /* as read (FUN_004b73db) */
            t = tc_v3_add(t, tc_v3_scale(tc_v3(d->omega.x, d->omega.y, 0), -3250)); /* damped */
            *w = tc_v3_add(d->omega, tc_v3_scale(t, h / mass));
        }
    }
}

/* The world as an actor sweeps it: its sector's collide list, itself left out of the perso obstacles, met by its own
 * collide set's rules (+0x34, +0x35). see_back puts back what it was. */
typedef struct world_view {
    const uint8_t *solid;
    int32_t self, ignore;
    uint8_t priority;
    bool meets;
} world_view;

static world_view see_as(tc_cast *c, const tc_cast_actor *a) {
    tc_collision *w = c->world;
    world_view kept = {w->solid, w->self, w->ignore, w->self_priority, w->self_meets};
    w->solid = c->sectors && a->sector.sector != TC_SECTOR_NONE ? tc_sectors_solid(c->sectors, a->sector.sector) : NULL;
    w->self = a->entry->id;
    w->ignore = -1;
    w->self_priority = a->entry->collide->priority;
    w->self_meets = a->entry->collide->meets != 0;
    return kept;
}

static void see_back(tc_cast *c, world_view kept) {
    tc_collision *w = c->world;
    w->solid = kept.solid;
    w->self = kept.self;
    w->ignore = kept.ignore;
    w->self_priority = kept.priority;
    w->self_meets = kept.meets;
}

/* MEC_CollideMoveNoTurn_004bedd6 (flags 4, no card) at the end of the type 7 integrator: its own sweep from where it
 * started this step to where its motion took it. The type 7 persos read so far have no ZDM of their own but a collide
 * set of a single sphere at their origin (+0x36; MEC_SweepSphere_0043d480: radius +0x30 / 2): the cavedoc crate.
 * It meets the static world of its sector's collide list and the persos its set allows (+0x34, +0x35). */
static void own_sweep(tc_cast *c, tc_cast_actor *a, tc_vec3 start, float dt) {
    tc_ai_perso *p = a->ai;
    tc_ai_sphere_set body;
    tc_vec3 v, end = p->position;
    world_view kept;
    if (!c->world || !(a->entry->collide->radius >= 0) || !(dt > 0)) return; /* radius 0: a point's sweep (FUN_004717d0,
                                                                     sud0's cannon tomato rolling down its corridor) */
    if (end.x == start.x && end.y == start.y && end.z == start.z) return;
    memset(&body, 0, sizeof(body));
    body.count = 1;
    body.spheres[0].radius = a->entry->collide->radius;
    body.spheres[0].point = a->entry->collide->radius > 0 ? 0 : 1;
    body.spheres[0].flags = 1;
    body.spheres[0].rebound = body.spheres[0].grip = 1;
    kept = see_as(c, a);
    p->position = start;
    v = tc_v3_scale(tc_v3_sub(end, start), 1 / dt);
    tc_mec_sphere_move(&a->dyn->walk, c->world, &body, dt, &p->position, &v);
    see_back(c, kept);
}

static void float_step(tc_cast *c, tc_cast_actor *a, const tc_ai_card *card, const wanted7 *wanted, float dt) {
    tc_cast_dyn *d = a->dyn;
    tc_ai_perso *p = a->ai;
    float left = dt, step, load = 0;
    tc_vec3 load_at = p->position, start = p->position;
    if (c->main && c->main_carrier == a->entry->id) { /* FUN_004c32f6: its riders (the main actor) */
        load = c->main_mass;
        load_at = c->main->position;
    }
    step = d->substeps ? 0.005f : dt;
    if (dt < step) step = dt;
    while (left > 0) {
        float h = step <= left ? step : left;
        tc_vec3 v, w, mv, mw;
        /* port: g of the air environment every level's sectors share (the exe looks the perso's own up, MEC_EnvAt) */
        float_forces(d, p, card, 9.81f, load, load_at, h, &v, &w);
        mv = tc_v3_add(wanted->v, v);
        mw = tc_v3_add(tc_v3(0, 0, wanted->turn), w);
        if (mv.x == 0 && mv.y == 0 && mv.z == 0 && mw.x == 0 && mw.y == 0 && mw.z == 0 && !d->substeps) break;
        d->rot_set = true; /* the exe sets the matrix's rotation from the position's angle when it turns or substeps */
        p->position = tc_v3_add(p->position, tc_v3_scale(mv, h));
        d->rot = tc_v3_add(d->rot, tc_v3_scale(mw, h)); /* FUN_004c36e7: the rotations as vectors */
        d->velocity = v;
        d->omega = w;
        left -= step;
    }
    if (a->capsule && dt > 0) { /* its capsule (the main character's: tc_player_move), not a single collide sphere */
        tc_vec3 end = p->position;
        a->body->position = start;
        tc_player_move(a->body, dt, tc_v3_scale(tc_v3_sub(end, start), 1 / dt));
        p->position = a->body->position;
    } else if (a->entry->collide->radius >= 0) {
        /* its sweep's contacts are its contacts (the collide-move's records: NoContact, AgainstWall). Until 2026-11-18
         * a float reported none, and the cannon tomato's roll (B1: until Not NoContact) never ended */
        own_sweep(c, a, start, dt);
        p->contacts = tc_mec_walk_contacts(&d->walk) & 0x1F;
    }
    d->tilted = d->rot.x != 0 || d->rot.y != 0;
    p->heading = d->rot.z;
    d->moving = tc_v3_length_sq(d->velocity) > 0 || tc_v3_length_sq(wanted->v) > 0;
}

/* The ground walkers' wanted motion this frame (DNM_RequestWalk_004ae392, types 0 and 12; type 12's card fields sit 4
 * bytes lower): mode 12's move direction x speed in its axes, mode 0x14's in the world's (turning it), else the
 * animation's own motion (FUN_0042a8d0 pushes it as mode 12). */
static tc_vec3 ground_wanted(tc_ai_perso *p, const tc_ai_card *card, float dt) {
    const tc_ai_motion *m = &p->motion;
    const tc_ai_state *st = &p->model->states[p->state];
    /* mode 12 moves by the proposal's direction [7..9] and speed [10], which keep their values (dynamics +0x314): set
     * this frame (SetMoveDirection) or earlier, when a script asks for the mode again (SetMechMode12 every frame:
     * carota's spinning carrots, cavedoc's corn). Before 2026-11-17 only the frame of SetMoveDirection moved them. */
    if ((m->direction_set || tc_ai_mode_requested(m, 12)) && m->mech_mode == 12) {
        float speed = clamp_magnitude(m->proposal[10], 0, tc_ai_card_f32(card, card->type == 12 ? 0x10 : 0x14));
        return tc_v3_scale(local_to_global(p->heading, tc_v3(m->proposal[7], m->proposal[8], m->proposal[9])), speed);
    }
    if (m->direction_set && m->mech_mode == 20) { /* the GoTo meta-actions (GoToWP, GoOverWay) */
        float turn;
        tc_vec3 v = tc_mec_walk_request_world(card, m->proposal, p->heading, dt, &turn);
        p->heading += turn * dt;
        return v;
    }
    if (st->root_count && !p->state_ended) { /* held at its end: no frame passes (tc_mec_root_motion) */
        uint32_t fr = p->state_frame > 0 ? (uint32_t)p->state_frame % st->root_count : 0;
        return tc_v3_scale(local_to_global(p->heading, p->model->root[st->root_first + fr]), (float)p->frame_rate);
    }
    return tc_v3(0, 0, 0);
}

/* Mode 3's rate through the walk card's max turn (DNM_RequestWalk_004ae392; type 12's field sits 4 bytes lower). Type 4's
 * air request (FUN_004b0f2a) takes it as it is. */
static float walker_turn(const tc_ai_card *card, float rate) {
    float max_turn;
    if (card->type == 4) return rate;
    max_turn = tc_ai_card_f32(card, card->type == 12 ? 0x14 : 0x18);
    return fabsf(rate) > max_turn ? (rate < 0 ? -max_turn : max_turn) : rate;
}

/* The port's stand-in for a walker's state without a body (types 0, 4, 12): it goes where its requests take it, at its
 * height, through walls. */
static void drift_step(tc_cast_actor *a, const tc_ai_card *card, float dt) {
    tc_ai_perso *p = a->ai;
    tc_cast_dyn *d = a->dyn;
    tc_vec3 v = tc_v3(0, 0, 0);
    if (p->motion.turning) p->heading += walker_turn(card, p->motion.turn_speed) * dt;
    if (!p->motion.stop) v = ground_wanted(p, card, dt);
    v.z = 0;
    p->position = tc_v3_add(p->position, tc_v3_scale(v, dt));
    d->velocity = v;
    p->velocity = v;
    p->contacts = TC_AI_CONTACT_GROUND;
    d->moving = tc_v3_length_sq(v) > 0;
}

/* Type 12 (DNM_IntegrateType12_004a9d20, tc_mec_glide_step). Until 2026-12-10 every one of them started as grounded and
 * never collided: cock01's skating guards stayed 0.84 above the ice, too high for their waypoints, and stopped there. */
static void glide_step(tc_cast *c, tc_cast_actor *a, const tc_ai_card *card, const tc_ai_sphere_set *body, float dt) {
    tc_ai_perso *p = a->ai;
    tc_cast_dyn *d = a->dyn;
    tc_mec_env env = tc_mec_env_default();
    tc_vec3 wanted = tc_v3(0, 0, 0);
    world_view kept = see_as(c, a);
    if (c->sectors && a->sector.sector != TC_SECTOR_NONE) tc_mec_env_at(c->sectors, a->sector.sector, p->position, &env);
    if (p->motion.detach) d->walk.carrier = -1;
    tc_mec_walk_carry(&d->walk, c->world, body, &p->heading, dt, &p->position);
    if (p->motion.turning) p->heading += walker_turn(card, p->motion.turn_speed) * dt;
    if (p->motion.velocity_set) d->velocity = p->motion.velocity;
    if (p->motion.stop) d->velocity = tc_v3(0, 0, 0);
    else wanted = ground_wanted(p, card, dt);
    tc_mec_glide_step(&d->walk, card, env, c->world, body, p->heading, wanted, dt, &p->position, &d->velocity);
    see_back(c, kept);
    p->velocity = d->velocity;
    p->contacts = tc_mec_walk_contacts(&d->walk) & 0x1F;
    p->report_high = (d->walk.report | d->walk.report_prev) & TC_MEC_ON_PERSO;
    p->standing_on = d->walk.carrier > 0 ? d->walk.carrier : 0;
    d->moving = tc_v3_length_sq(d->velocity) > 0;
}

/* ---- Types 0 and 4: the walkers (DNM_IntegrateWalk_004aa6af with DNM_RequestWalk_004ae392 on the ground, FUN_004b0f2a
 * in the air), as Ed's (tc_ed_ai.c walk()): its state's ZDM body (CMEC's walker part), riding (tc_mec_walk_carry), the
 * requests or else the animation's root motion, then the collide-and-move of tc_mec_walk_step. Returns false when the
 * state has no body (then drift_step). */
static bool walk_step(tc_cast *c, tc_cast_actor *a, const tc_ai_card *card, const tc_ai_sphere_set *body, float dt) {
    tc_ai_perso *p = a->ai;
    const tc_ai_motion *m = &p->motion;
    const float *pr = m->proposal;
    tc_cast_dyn *d = a->dyn;
    tc_collision *w = c->world;
    tc_vec3 wanted = tc_v3(0, 0, 0), jump = tc_v3(0, 0, 0), push;
    const tc_vec3 *impulse = NULL;
    const uint8_t *solid;
    int32_t self, ignore;
    uint8_t prio, k;
    bool meets, air = card->type == 4;
    tc_mec_env env = tc_mec_env_default();
    if (!w || !body) return false;
    solid = w->solid, self = w->self, ignore = w->ignore, prio = w->self_priority, meets = w->self_meets;
    if (a != c->main_actor) /* the main character's are his driver's: his sector's and the one below him (set_solid) */
        w->solid = c->sectors && a->sector.sector != TC_SECTOR_NONE ? tc_sectors_solid(c->sectors, a->sector.sector) : NULL;
    w->self = a->entry->id;
    w->ignore = -1;
    w->self_priority = a->entry->collide->priority;
    w->self_meets = a->entry->collide->meets != 0;
    if (c->sectors && a->sector.sector != TC_SECTOR_NONE) tc_mec_env_at(c->sectors, a->sector.sector, p->position, &env);
    p->env_water = env.water != 0;
    if (m->detach) d->walk.carrier = -1;
    tc_mec_walk_carry(&d->walk, w, body, &p->heading, dt, &p->position);
    if (air) tc_mec_walk_air(&d->walk);
    if (m->turning) p->heading += walker_turn(card, m->turn_speed) * dt;
    if (m->velocity_set) d->velocity = m->velocity;
    if (a->obstacle && a->obstacle->pushed) { /* what ran into it gives it this step's velocity (tc_obstacle.push) */
        push = a->obstacle->push;
        impulse = &push;
        a->obstacle->pushed = false;
    }
    if (air) {
        for (k = 0; k < m->mode_count; k++) {
            tc_vec3 va = local_to_global(p->heading, tc_v3(pr[1], pr[2], pr[3]));
            switch (m->modes[k]) {
            case 6: case 7: case 21: jump = va; impulse = &jump; wanted = tc_v3(0, 0, 0); break;
            case 8: wanted = tc_v3_add(wanted, va); break;
            case 9: wanted = tc_v3_add(wanted, local_to_global(p->heading, tc_v3(pr[4], pr[5], pr[6]))); break;
            default: break;
            }
        }
    } else if (m->stop) {
        d->velocity = tc_v3(0, 0, 0);
    } else {
        wanted = ground_wanted(p, card, dt);
    }
    if (air && m->stop) d->velocity = tc_v3(0, 0, 0);
    tc_mec_walk_step(&d->walk, card, env, w, body, p->heading, wanted, air, impulse, dt, &p->position, &d->velocity);
    w->solid = solid, w->self = self, w->ignore = ignore, w->self_priority = prio, w->self_meets = meets;
    if (p->position.z < w->bounds_min.z - 20) { /* port: fell out of the level: back where it was placed, at rest */
        p->position = tc_v3(a->entry->world.m[3], a->entry->world.m[7], a->entry->world.m[11]);
        d->velocity = tc_v3(0, 0, 0);
        tc_mec_walk_reset(&d->walk);
    }
    p->velocity = d->velocity;
    p->contacts = tc_mec_walk_contacts(&d->walk) & 0x1F;
    p->report_high = (d->walk.report | d->walk.report_prev) & TC_MEC_ON_PERSO;
    p->standing_on = p->report_high == TC_MEC_ON_PERSO && d->walk.carrier > 0 ? d->walk.carrier : 0;
    p->ground_material = d->walk.ground_own;
    p->wall_material = d->walk.wall_own;
    p->ground_kind = d->walk.ground_kind, p->wall_kind = d->walk.wall_kind, p->perso_kind = d->walk.other_kind;
    d->moving = tc_v3_length_sq(d->velocity) > 0;
    return true;
}

/* ---- Type 10: the projectiles (DNM_RequestType10_004b252e, DNM_IntegrateType10_004adfc3, forces FUN_004c709a) ----
 * Card +4 mass, +8 gravity factor. ProposalVecA is a target point for modes 0x13 / 0x16 and a velocity for 0x15; [0] is the
 * apex height of 0x13 and the speed of 0x16. */

/* Mode 0x13: the velocity that lobs it onto `target` under gravity g, topping out `apex` above where it stands (raised to
 * the target's height when that is higher); FUN_004c709a in the vertical plane through the target (FUN_004caf30 / 004cb195:
 * x along the ground towards it, y up; FUN_004cb303 back). */
static tc_vec3 lob_velocity(tc_vec3 from, tc_vec3 target, float apex, float g) {
    tc_vec3 d = tc_v3_sub(target, from);
    float x = sqrtf(d.x * d.x + d.y * d.y), y = d.z, vx, vy = 0, h = apex;
    if (g == 0 || apex < 0) return tc_v3(0, 0, 0);
    if (h < y) h = y;
    if (h <= 0) {
        if (y >= 0) return tc_v3(0, 0, 0);
        vx = sqrtf(g) * x / sqrtf(-(y * 2)); /* below it and no apex: thrown level */
    } else {
        float t = 1 - y / h;
        vy = sqrtf(g * h * 2);
        vx = t <= 0 ? g * x / vy : g * x / ((sqrtf(t) + 1) * vy);
    }
    if (x == 0) return tc_v3(0, 0, vy);
    return tc_v3(d.x / x * vx, d.y / x * vx, vy);
}

/* Mode 0x16: towards `target` at `speed`, its velocity turning a fifth of the angle between them each frame (FUN_004b7121
 * about their common normal), the first frame straight at it. */
static tc_vec3 homing_velocity(tc_vec3 from, tc_vec3 target, tc_vec3 v, float speed) {
    tc_vec3 d = tc_v3_sub(target, from), axis;
    float vl = tc_v3_length(v), dl = tc_v3_length(d), c, angle, co, si;
    if (dl == 0) return tc_v3(0, 0, 0);
    if (vl == 0) return tc_v3_scale(d, speed / dl);
    c = tc_v3_dot(v, d) / (vl * dl);
    if (c >= 1) return v;
    angle = (c <= -1 ? TC_PI : acosf(c)) * 0.2f;
    axis = tc_v3_cross(v, d);
    if (tc_v3_length_sq(axis) == 0) return v;
    axis = tc_v3_scale(axis, 1 / tc_v3_length(axis));
    co = cosf(angle), si = sinf(angle); /* Rodrigues; v is perpendicular to axis */
    v = tc_v3_add(tc_v3_scale(v, co), tc_v3_scale(tc_v3_cross(axis, v), si));
    return vl != speed ? tc_v3_scale(v, speed / vl) : v;
}

/* No request: the velocity as it is with no gravity factor (Ed's bees fly straight), else gravity on it. Port: the card's
 * +0x10 (a turn of the velocity towards gravity over time) is not ported, and its own sweep (MEC_CollideMoveNoTurn_004bedd6)
 * runs for what gravity pulls: the bees keep ending at the wall their scripts probed. */
static void projectile_step(tc_cast *c, tc_cast_actor *a, const tc_ai_card *card, float dt) {
    tc_ai_perso *p = a->ai;
    const tc_ai_motion *m = &p->motion;
    const float *pr = m->proposal;
    tc_cast_dyn *d = a->dyn;
    tc_vec3 v = d->velocity, va = tc_v3(pr[1], pr[2], pr[3]), start = p->position;
    float g = tc_ai_card_f32(card, 0x08) * 9.81f; /* port: every level's air */
    uint8_t k;
    bool requested = false;
    if (m->velocity_set) v = m->velocity;
    for (k = 0; k < m->mode_count; k++) {
        if (m->modes[k] == 0x13) v = lob_velocity(p->position, va, pr[0], g), requested = true;
        else if (m->modes[k] == 0x16) v = homing_velocity(p->position, va, v, pr[0]), requested = true;
        else if (m->modes[k] == 0x15) {
            v = local_to_global(p->heading, va);
            v.z -= g * dt;
            requested = true;
        }
    }
    if (!requested) v.z -= g * dt;
    if (m->turning) p->heading += m->turn_speed * dt;
    p->position = tc_v3_add(p->position, tc_v3_scale(v, dt));
    p->contacts = 0;
    if (g != 0) {
        own_sweep(c, a, start, dt);
        p->contacts = tc_mec_walk_contacts(&d->walk) & 0x1F;
        if (p->contacts & (TC_AI_CONTACT_GROUND | TC_AI_CONTACT_SLOPE)) v = tc_v3(0, 0, 0); /* port: it lies where it fell */
    }
    d->velocity = v;
    p->velocity = v;
    d->moving = tc_v3_length_sq(v) > 0;
}

/* ---- Type 9: the rolling stones (DNM_RequestType9_004b239c, DNM_IntegrateType9_004ad386, forces FUN_004c5aa0) ----
 * Card: +4 mass, +8 diameter, +0x18 the longest substep (1/60 s in the data). Ported 2026-12-10. */

/* FUN_004b6d50: the turn `by` after `rot`, both rotation vectors; of the vectors for the result, the one nearest `rot`
 * (a full turn more or less), so the frames drawn between two ticks turn the short way. */
static tc_vec3 turned(tc_vec3 rot, tc_vec3 by) {
    float a = tc_v3_length(by), b = tc_v3_length(rot), w, s, angle;
    tc_vec3 u, v, axis;
    if (!(a > 0)) return rot;
    u = tc_v3_scale(by, sinf(a / 2) / a);
    v = b > 0 ? tc_v3_scale(rot, sinf(b / 2) / b) : tc_v3(0, 0, 0);
    w = cosf(a / 2) * cosf(b / 2) - tc_v3_dot(u, v);
    axis = tc_v3_add(tc_v3_add(tc_v3_scale(v, cosf(a / 2)), tc_v3_scale(u, cosf(b / 2))), tc_v3_cross(u, v));
    s = tc_v3_length(axis);
    if (!(s > 1e-7f)) return tc_v3(0, 0, 0);
    angle = 2 * atan2f(s, w);
    axis = tc_v3_scale(axis, 1 / s);
    angle += 2 * TC_PI * roundf((tc_v3_dot(rot, axis) - angle) / (2 * TC_PI));
    return tc_v3_scale(axis, angle);
}

/* FUN_004c5aa0's mode 0x13: its velocity turns towards `target` about up, by `share` of the angle between them. Always
 * the same way round, as read (the angle comes from acos and has no sign). */
static void steer_rolling(tc_cast_dyn *d, tc_vec3 at, tc_vec3 target, float share) {
    float dx = target.x - at.x, dy = target.y - at.y, len = sqrtf(dx * dx + dy * dy);
    float speed = sqrtf(d->velocity.x * d->velocity.x + d->velocity.y * d->velocity.y), c, z = d->velocity.z;
    if (!(share > 0) || !(len > 0) || !(speed > 0)) return;
    c = (dx * d->velocity.x + dy * d->velocity.y) / (len * speed);
    if (c >= 1) return;
    d->velocity = local_to_global((c <= -1 ? TC_PI : acosf(c)) * fminf(share, 1), d->velocity);
    d->velocity.z = z;
}

/* One substep's new velocity and spin under gravity, the surface it lay on after the last one and `force`
 * (FUN_004c5aa0, FUN_004c96c8, FUN_004c3c61). On a surface the normal's part of gravity is taken off, and it spins as it
 * rolls, by the surface's grip: the spin follows the speed, nothing brakes the speed. At rest on flat ground (within
 * 10 degrees) below a kinetic energy of mass / 4 it stops. */
static void rolling_forces(const tc_cast_dyn *d, const tc_ai_card *card, float gravity, tc_vec3 force, float h, tc_vec3 *v,
                           tc_vec3 *spin) {
    const tc_mec_walk *w = &d->walk;
    float mass = tc_ai_card_f32(card, 0x04), radius = tc_ai_card_f32(card, 0x08) * 0.5f, diameter = 2 * radius, energy;
    bool ground = (w->report & (TC_AI_CONTACT_GROUND | TC_AI_CONTACT_SLOPE)) != 0;
    tc_vec3 pull = tc_v3(0, 0, -gravity), n = ground ? w->ground_normal : w->wall_normal;
    *v = d->velocity;
    *spin = d->omega;
    if (!(mass > 0)) return;
    if (gravity > 0 && (w->report & 0x1F) != 0) {
        float grip = fminf(fmaxf(ground ? w->ground_grip : w->wall_grip, 0), 1);
        pull = tc_v3_sub(pull, tc_v3_scale(n, tc_v3_dot(pull, n)));
        *v = tc_v3_add(*v, tc_v3_scale(tc_v3_add(pull, tc_v3_scale(force, 1 / mass)), h));
        *spin = radius > 0 ? tc_v3_scale(tc_v3_cross(n, *v), grip / radius) : tc_v3(0, 0, 0);
    } else {
        *v = tc_v3_add(*v, tc_v3_scale(tc_v3_add(pull, tc_v3_scale(force, 1 / mass)), h));
    }
    energy = (tc_v3_length_sq(*v) + tc_v3_length_sq(*spin) * diameter * diameter * 0.1f) * 0.5f;
    if ((w->report & TC_AI_CONTACT_GROUND) != 0 && w->ground_normal.z > 0.98481f && energy < 0.25f)
        *v = *spin = tc_v3(0, 0, 0);
}

/* The integrator: substeps of forces, a move by the mean of the old and new velocity, and the collide-and-move of its body
 * (no card: it slides along what it meets, bouncing only off what throws it up). */
static void roll_step(tc_cast *c, tc_cast_actor *a, const tc_ai_card *card, const tc_ai_sphere_set *body, float dt) {
    tc_ai_perso *p = a->ai;
    const tc_ai_motion *m = &p->motion;
    const float *pr = m->proposal;
    tc_cast_dyn *d = a->dyn;
    tc_vec3 force = tc_v3(0, 0, 0), front;
    float left = dt, longest = tc_ai_card_f32(card, 0x18);
    uint32_t before = d->walk.report, bits = 0;
    tc_mec_env env = tc_mec_env_default();
    world_view kept = see_as(c, a);
    uint8_t k;
    if (m->stop) d->velocity = d->omega = tc_v3(0, 0, 0);
    if (m->velocity_set) d->velocity = m->velocity;
    for (k = 0; k < m->mode_count; k++) { /* the last request stands; the others of its card type mean nothing */
        if (m->modes[k] == 0x13) steer_rolling(d, p->position, tc_v3(pr[1], pr[2], pr[3]), pr[0]);
        else if (m->modes[k] == 0x15) force = tc_v3(pr[1], pr[2], pr[3]);
    }
    if (!(longest > 0)) longest = dt;
    while (left > 1e-6f) {
        float h = fminf(left, longest);
        tc_vec3 v, spin, mean;
        uint32_t got;
        if (c->sectors && a->sector.sector != TC_SECTOR_NONE)
            tc_mec_env_at(c->sectors, a->sector.sector, p->position, &env);
        rolling_forces(d, card, env.gravity, force, h, &v, &spin);
        /* as read (FUN_004c5aa0 clears the old spin on a surface): there it is drawn turning at half its spin */
        d->rot = turned(d->rot, tc_v3_scale(tc_v3_add((d->walk.report & 0x1F) != 0 ? tc_v3(0, 0, 0) : d->omega, spin), h / 2));
        mean = tc_v3_scale(tc_v3_add(d->velocity, v), 0.5f);
        got = tc_mec_collide_move(&d->walk, NULL, c->world, body, p->heading, h, &p->position, &mean);
        d->velocity = got != 0 ? mean : v; /* what it met changed its velocity */
        d->omega = spin;
        bits |= got;
        force = tc_v3(0, 0, 0); /* for the first substep only (the request is cleared with it) */
        left -= longest;
    }
    see_back(c, kept);
    d->walk.report_prev = before;
    d->walk.report = bits; /* the contacts of all the substeps: what its AI sees, and the next step's surface */
    front = tc_v3_rotate(d->rot, tc_v3(0, -1, 0));
    if (front.x != 0 || front.y != 0) p->heading = atan2f(front.x, -front.y);
    d->tilted = true;
    p->velocity = d->velocity;
    p->contacts = tc_mec_walk_contacts(&d->walk) & 0x1F;
    p->report_high = (d->walk.report | d->walk.report_prev) & TC_MEC_ON_PERSO;
    p->ground_material = d->walk.ground_own;
    p->wall_material = d->walk.wall_own;
    p->ground_kind = d->walk.ground_kind, p->wall_kind = d->walk.wall_kind, p->perso_kind = d->walk.other_kind;
    d->moving = tc_v3_length_sq(d->velocity) > 0;
}

/* The card types the cast had no integrator of its own for, and Ed's mechanics have (tc_mec_perso.c: 1 swimming, 2 skiing,
 * 5 flight, 8 the kinematic, 11 hanging): the shared step, on its state's ZDM body (CMEC's walker part; none: false, it
 * turns in place as before), in its own sector's collision, with itself left out of the perso obstacles as walk_step
 * does. Its body carries the position, heading and velocity in and out. Until 2026-11-13 these turned in place. */
static bool shared_step(tc_cast *c, tc_cast_actor *a, const tc_ai_card *card, float dt) {
    const tc_cast_collide *k = a->entry->collide;
    tc_ai_perso *p = a->ai;
    tc_cast_dyn *d = a->dyn;
    tc_collision *w = c->world;
    world_view kept;
    tc_mec_perso x;
    if (!w || !k->body || p->state >= k->state_count || k->body[p->state] == 0xFFFF) return false;
    if (!a->has_body) {
        tc_player_init(a->body, w, p->position, p->heading);
        a->has_body = true;
    }
    a->body->world = w;
    a->body->position = p->position;
    a->body->heading = p->heading;
    a->body->velocity = d->velocity;
    kept = see_as(c, a);
    d->env = tc_mec_env_default();
    d->env_depth = c->sectors && a->sector.sector != TC_SECTOR_NONE
                       ? tc_mec_env_at(c->sectors, a->sector.sector, p->position, &d->env) : 0;
    x.ai = p;
    x.body = a->body;
    x.dyn = d;
    x.card = card;
    x.spheres = &k->bodies[k->body[p->state]];
    x.root = tc_mec_root_motion(p);
    x.ground = 0;
    x.sectors = c->sectors;
    x.sector = a->sector.sector;
    tc_mec_perso_step(&x, dt);
    see_back(c, kept);
    p->position = a->body->position;
    p->heading = a->body->heading;
    d->velocity = p->velocity = a->body->velocity;
    p->contacts = d->contacts;
    p->ground_material = d->walk.ground_own;
    p->wall_material = d->walk.wall_own;
    p->ground_kind = d->walk.ground_kind, p->wall_kind = d->walk.wall_kind, p->perso_kind = d->walk.other_kind;
    d->moving = tc_v3_length_sq(d->velocity) > 0;
    return true;
}

/* One step of an actor's mechanics on its state's card (body: its ZDM, NULL none): the integrator by the card's type.
 * false: a type the cast does not run (it turns in place). */
static bool card_step(tc_cast *c, tc_cast_actor *a, const tc_ai_card *card, const tc_ai_sphere_set *body, float dt) {
    tc_ai_perso *p = a->ai;
    const tc_ai_motion *m = &p->motion;
    tc_cast_dyn *d = a->dyn;
    uint8_t k;
    if (d->card_type == 9 && card->type != 9) { /* DNM_CardTypeInit_004a7459: of a stone's turn, the part about up */
        p->heading = d->rot.z;
        d->tilted = false;
    }
    if (m->heading_set) p->heading = m->heading; /* mode 5, on any card: the angle at once (the type's own rate is angle / dt) */
    if (card->type == 10) {
        d->card_type = 10;
        projectile_step(c, a, card, dt);
        p->mech_moving = d->moving;
        return true;
    }
    if (card->type == 0 || card->type == 4 || card->type == 12) { /* the walkers */
        if (card->type != d->card_type) {
            if (d->card_type != 0 && d->card_type != 4 && d->card_type != 12)
                tc_mec_walk_reset(&d->walk), d->velocity = tc_v3(0, 0, 0);
            d->card_type = card->type;
        }
        if (card->type == 12 && c->world && body) glide_step(c, a, card, body, dt);
        else if (card->type == 12 || !walk_step(c, a, card, body, dt)) drift_step(a, card, dt);
        p->mech_moving = d->moving;
        return true;
    }
    if ((card->type == 1 || card->type == 2 || card->type == 5 || card->type == 8 || card->type == 11) &&
        shared_step(c, a, card, dt)) {
        p->mech_moving = d->moving;
        return true;
    }
    if (card->type == 9 && c->world && body) {
        if (d->card_type != 9) { /* DNM_CardTypeInit_004a7459: upright as it stands, on with the velocity it has */
            tc_mec_walk_reset(&d->walk);
            d->omega = tc_v3(0, 0, 0);
            d->rot = tc_v3(0, 0, p->heading);
            d->card_type = 9;
        }
        roll_step(c, a, card, body, dt);
        p->mech_moving = d->moving;
        return true;
    }
    if (card->type != 6 && card->type != 7) return false;
    if (card->type != d->card_type) { /* DNM_CardTypeInit_004a7459 (port: what the two types need) */
        d->velocity = d->omega = tc_v3(0, 0, 0);
        d->rot = tc_v3(0, 0, p->heading);
        d->unk_70 = -1;
        d->card_type = card->type;
    }
    if (card->type == 6) {
        if (m->mode_count == 0) lift_request(d, p, 0, m->proposal, dt); /* the default request */
        for (k = 0; k < m->mode_count; k++) lift_request(d, p, m->modes[k], m->proposal, dt);
        d->rot = tc_v3(0, 0, p->heading);
    } else {
        wanted7 w = {{0, 0, 0}, 0};
        d->rot.z = p->heading;
        if (m->velocity_set) { /* PROC 35's pending velocity (z := 0), for the next forces */
            d->velocity = tc_v3(m->velocity.x, m->velocity.y, 0);
        }
        if (m->mode_count == 0) float_request(d, p, card, 0, m->proposal, dt, &w);
        for (k = 0; k < m->mode_count; k++) float_request(d, p, card, m->modes[k], m->proposal, dt, &w);
        if (!memchr(m->modes, 12, m->mode_count) && !memchr(m->modes, 0x14, m->mode_count)) {
            /* GAM_0042a8d0: the playing animation's root motion is a mode 12 request when the scripts make no move
             * (the walk-in to a portal, 228, walks by it). Until 2026-11-13 the cast's type 7 left it out. */
            tc_vec3 row = tc_v3_scale(tc_mec_root_motion(p), (float)p->frame_rate);
            float len = tc_v3_length(row), pr[32];
            if (len > 0) {
                memcpy(pr, m->proposal, sizeof(pr));
                pr[7] = row.x / len, pr[8] = row.y / len, pr[9] = row.z / len, pr[10] = len;
                float_request(d, p, card, 12, pr, dt, &w);
            }
        }
        float_step(c, a, card, &w, dt);
    }
    p->mech_moving = d->moving;
    return true;
}

bool tc_cast_mechanics(tc_cast *c, tc_cast_actor *a, float dt) {
    const tc_cast_family *f = &c->level->cast.families[a->entry->family];
    const tc_cast_collide *k = a->entry->collide;
    tc_ai_perso *p = a->ai;
    tc_ai_sphere_set own;
    uint16_t ci;
    if (!f->cards || p->state >= f->state_count || (ci = f->cards[p->state]) == 0xFFFF) {
        if (p->motion.stop) a->dyn->velocity = a->dyn->omega = tc_v3(0, 0, 0); /* PROC 34 writes the speeds themselves */
        return false;
    }
    if (k->radius >= 0) {
        /* its collide set sweeps one sphere at its origin whatever the state (+0x36: GAM_00431720, FUN_0043d480; radius
         * +0x30 / 2, a point at 0), not the family's ZDM: a body is the perso's own, not its family's. sud0's cannon,
         * kamikaze and baseball tomatoes sweep a point; their family's other perso, the marsh chameleon, a ZDM sphere.
         * Until 2026-11-18 the family's first perso decided for all, and the tomatoes had no body: they glided through
         * walls and Ed, never in contact (their roll ends on contact: it never did) */
        memset(&own, 0, sizeof(own));
        own.count = 1;
        own.spheres[0].radius = k->radius;
        own.spheres[0].point = k->radius > 0 ? 0 : 1;
        own.spheres[0].rebound = own.spheres[0].grip = 1;
        return card_step(c, a, &c->level->cast.cards[ci], &own, dt);
    }
    return card_step(c, a, &c->level->cast.cards[ci],
                     k->body && p->state < k->state_count && k->body[p->state] != 0xFFFF ? &k->bodies[k->body[p->state]] : NULL,
                     dt);
}

/* COND 30 (GAM_ZdxStuff_00420df0): its ZDM zone number `zone` swept from where it stands to `offset` in its axes, against
 * its sector's persos and world and those of that sector's collide list (GAM_ZdxStuff_00420ea0): whoever is active,
 * neither side's collide set asked (+0x34, +0x35). Port: the persos' own ZDM zones are not met (00420ff0's lists 1 and
 * 3), their channels' objects are. */
bool tc_cast_probe(void *user, const tc_ai_perso *p, int32_t zone, tc_vec3 offset) {
    tc_cast *c = (tc_cast *)user;
    const tc_cast_probes *probes;
    const tc_cast_actor *a;
    world_view kept;
    tc_mec_hit hit;
    bool met;
    if (!c->world || p->self_id <= 0 || (uint32_t)p->self_id >= c->id_count || c->by_id[p->self_id] < 0 ||
        (uint32_t)c->by_id[p->self_id] >= c->count)
        return false;
    a = &c->actors[c->by_id[p->self_id]];
    probes = a->entry->probes;
    if (!probes || zone < 1 || zone > probes->count) return false;
    kept = see_as(c, a);
    c->world->self_priority = 0xFF, c->world->self_meets = true;
    met = tc_mec_sweep(c->world, &probes->zones[zone - 1], p->heading, p->position,
                       tc_v3_add(p->position, local_to_global(p->heading, offset)), &hit);
    see_back(c, kept);
    return met;
}

void tc_cast_main_mechanics(tc_cast *c, const tc_mec_perso *x, float dt) {
    tc_cast_actor *a = c ? c->main_actor : NULL;
    const tc_ai_card *card = x->card;
    uint32_t type = card ? card->type : TC_AI_NONE16;
    tc_ai_perso *p;
    tc_cast_dyn *d;
    tc_player *b;
    tc_vec3 before;
    /* the cast's integrators: the walkers with a body, 6, 7, 10, 12; the rest is the shared step's (tc_mec_perso.c:
     * 1 2 5 8 11, and his capsule where a state has no body or no card) */
    if (!a || !c->world || !card ||
        !(((type == 0 || type == 4) && x->spheres) || type == 6 || type == 7 || type == 10 || type == 12)) {
        tc_mec_perso_step(x, dt);
        return;
    }
    p = a->ai, d = a->dyn, b = a->body;
    if (type != d->card_type && d->card_type == 5) b->velocity = tc_v3(0, 0, 0); /* leaving flight (GAM_0042ab20) */
    if (type != 0 && type != 4) d->walk.carrier = -1; /* port: riding is the walkers' */
    a->sector.sector = x->sector;
    /* his physics in the actor's terms: the AI record's place and heading, the dynamics' velocity */
    before = p->position = b->position;
    p->heading = b->heading;
    d->velocity = b->velocity;
    card_step(c, a, card, x->spheres, dt);
    b->position = p->position;
    b->heading = p->heading;
    if (type == 6 || type == 7) { /* the move it made (the float's velocity is its forces': none at gravity factor 0) */
        b->velocity = dt > 0 ? tc_v3_scale(tc_v3_sub(p->position, before), 1 / dt) : tc_v3(0, 0, 0);
        if (type == 7) d->contacts = (b->grounded ? TC_AI_CONTACT_GROUND : 0) | (b->against_wall ? TC_AI_CONTACT_WALL : 0);
    } else {
        b->velocity = d->velocity;
        d->contacts = p->contacts;
        if (type == 0 || type == 4) {
            b->grounded = (d->contacts & (TC_AI_CONTACT_GROUND | TC_AI_CONTACT_SLOPE)) != 0;
            b->against_wall = (d->contacts & TC_AI_CONTACT_WALL) != 0;
            b->ground_normal = d->walk.ground_normal;
            b->wall_normal = d->walk.wall_normal;
            b->ground_grip = d->walk.ground_grip;
        }
    }
}
