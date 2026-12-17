#include "tc_internal.h"
#include <string.h>
#include "tonic/tc_mec.h"
#include "tonic/tc_obstacle.h"

/* Card types 0 and 4 (docs/NOTES.md "MEC collisions"). Card fields used (Ed's ground card / air cards):
 * +4 mass 120, +8 step height 1 / 0, +0x1C..+0x28 the contact classes by normal . up (cos 50 / 70 / 120 / 170 deg:
 * ground, steep slope, wall, overhang, else ceiling), +0x2C sin of how far a wall may lean and still be stepped
 * onto (7 deg), +0x30 cos of how flat the step's top must be (20 deg), +0x34 re-snap distance 0.4 / 0.3 at 30 fps,
 * +0x38 gravity factor 1 / 3.5 / 3. */

#define PUSH_OUT 0.01f       /* DAT_004d3010: every contact moves the target this far out along the normal */
#define HEAD_ON -0.70710677f /* DAT_004d3004: velocity . normal / |velocity| below this = head-on */
#define RISE 0.35f           /* DAT_004d301c */
#define PASSES 6             /* MEC_004be1bd */

static const tc_vec3 UP = {0, 0, 1};

void tc_mec_walk_reset(tc_mec_walk *w) {
    memset(w, 0, sizeof(*w));
    w->ground_normal = UP;
    w->wall_normal = tc_v3(1, 0, 0);
    w->ground_grip = w->wall_grip = 1;
    w->ground_tri = w->wall_tri = UINT32_MAX;
    w->carrier = w->other = -1;
    w->ground_sound = 0xFF;
}

uint32_t tc_mec_walk_contacts(const tc_mec_walk *w) { return w->report | w->report_prev; }

void tc_mec_walk_air(tc_mec_walk *w) {
    w->report = 0;
    w->report_prev = 0;
}

static tc_vec3 turn(float heading, tc_vec3 v) {
    float c = cosf(heading), s = sinf(heading);
    return tc_v3(c * v.x - s * v.y, s * v.x + c * v.y, v.z);
}

/* ---- Sweep (the collision library, docs/DECOMP.md: FUN_0043bff0 -> FUN_00464440 -> FUN_004657f0, a body made
 * of spheres only, -> FUN_00465520 -> FUN_00464c80 -> FUN_00465b60 per sphere and triangle) ---- */

#define FLOOR_ONLY_Z 0.93f /* DAT_004dc9bc: the flag 8 spheres' sweep counts only floors this flat */

/* FUN_004661b0: real roots of a t^2 + b t + c; 2 roots: r1 = (-b + sqrt) / 2a, r2 = (-b - sqrt) / 2a. */
static int quadratic(float a, float b, float c, float *r1, float *r2) {
    float disc, inv;
    if (a == 0) {
        if (b != 0) { *r1 = -(c / b); return 1; }
        return 0;
    }
    disc = b * b - c * a * 4;
    if (disc > 0) {
        inv = 1 / (a + a);
        *r1 = (sqrtf(disc) - b) * inv;
        *r2 = (-b - sqrtf(disc)) * inv;
        return 2;
    }
    if (disc == 0) { *r1 = -(b / (a + a)); return 1; }
    return 0;
}

/* The smaller root of quadratic(), when it lies in 0..1 (FUN_0046a220 / FUN_00469500's choice). The edge test rejects
 * t < 0 or t > 1, the corner test keeps 0 <= t <= 1: they differ only on a NaN root, which the edge test keeps. */
static bool first_root(float a, float b, float c, bool keep_nan, float *t) {
    float r1 = 0, r2 = 0;
    int n = quadratic(a, b, c, &r1, &r2);
    if (n == 0) return false;
    if (n == 2 && r2 <= r1) r1 = r2;
    if (keep_nan ? r1 < 0 || r1 > 1 : !(r1 >= 0 && r1 <= 1)) return false;
    *t = r1;
    return true;
}

/* The exe's box rejection on one axis: the interval swept from p by d against the one from q by e, grown by r. */
static bool overlap_axis(float p, float d, float q, float e, float r) {
    return p + fminf(d, 0) <= q + fmaxf(e, 0) + r && q + fminf(e, 0) - r <= p + fmaxf(d, 0);
}
static bool overlap(tc_vec3 p, tc_vec3 d, tc_vec3 q, tc_vec3 e, float r) {
    return overlap_axis(p.x, d.x, q.x, e.x, r) && overlap_axis(p.y, d.y, q.y, e.y, r) &&
           overlap_axis(p.z, d.z, q.z, e.z, r);
}

/* FUN_0046a220: sphere p0 + d t (radius r) against segment e0 + e s: t in 0..1 (the smaller root, which must be >= 0:
 * a sphere already overlapping the edge's line does not hit), s in 0..1; centre at t and the segment point. */
static bool sphere_edge(tc_vec3 p0, tc_vec3 d, tc_vec3 e0, tc_vec3 e, float r, float *t, tc_vec3 *centre,
                        tc_vec3 *on_edge) {
    float ee, inv, de, pe, k, s;
    tc_vec3 f, u, w;
    if (!overlap(p0, d, e0, e, r)) return false;
    ee = tc_v3_dot(e, e);
    if (ee == 0) return false;
    inv = 1 / ee;
    f = tc_v3_sub(p0, e0);
    de = tc_v3_dot(e, d);
    pe = tc_v3_dot(e, f);
    k = de * inv;
    if (k * e.x == d.x && d.y == k * e.y && d.z == k * e.z) return false; /* moving exactly along the edge */
    u = tc_v3_sub(tc_v3_scale(e, k), d);                 /* the motion across the edge's line */
    w = tc_v3_sub(tc_v3_scale(e, pe * inv), f);          /* the start's offset from it */
    if (!first_root(tc_v3_dot(u, u), tc_v3_dot(u, w) * 2, tc_v3_dot(w, w) - r * r, true, t)) return false;
    *centre = tc_v3_add(tc_v3_scale(d, *t), p0);
    s = (de * *t + pe) * inv;
    if (!(s >= 0) || s > 1) return false;
    *on_edge = tc_v3_add(tc_v3_scale(e, s), e0);
    return true;
}

/* FUN_00469500 (called with the motion reversed): point v against sphere p0 + d t (radius r): t in 0..1. */
static bool sphere_vertex(tc_vec3 v, tc_vec3 d, tc_vec3 p0, float r, float *t) {
    tc_vec3 back = tc_v3_scale(d, -1), f = tc_v3_sub(v, p0);
    if (!overlap(v, back, p0, tc_v3(0, 0, 0), r)) return false;
    return first_root(tc_v3_dot(back, back), tc_v3_dot(back, f) * 2, tc_v3_dot(f, f) - r * r, false, t);
}

/* FUN_00465870: is the plane point (a, b, c = the corners minus it) inside, by the cross products' signs along the
 * normal's largest axis (z first, then y, else x; 1/sqrt 3 picks it). */
static bool same_side(float n, float cross) { return (n >= 0) == (cross >= 0); }
static bool inside(tc_vec3 a, tc_vec3 b, tc_vec3 c, tc_vec3 n) {
    if (fabsf(n.z) >= 0.57735026f)
        return same_side(n.z, b.y * a.x - a.y * b.x) && same_side(n.z, c.y * b.x - b.y * c.x) &&
               same_side(n.z, a.y * c.x - c.y * a.x);
    if (fabsf(n.y) >= 0.57735026f)
        return same_side(n.y, a.z * b.x - b.z * a.x) && same_side(n.y, b.z * c.x - b.x * c.z) &&
               same_side(n.y, c.z * a.x - a.z * c.x);
    return same_side(n.x, a.y * b.z - b.y * a.z) && same_side(n.x, b.y * c.z - b.z * c.y) &&
           same_side(n.x, c.y * a.z - c.z * a.y);
}

int tc_mec_sphere_tri(tc_vec3 p0, tc_vec3 d, float r, tc_vec3 n, tc_vec3 a, tc_vec3 b, tc_vec3 c, int *kind, float *t,
                      tc_vec3 *normal, tc_vec3 *point) {
    const tc_vec3 *from[3] = {&a, &a, &b}, *to[3] = {&b, &c, &c}, *corner[3] = {&a, &b, &c};
    float dn = tc_v3_dot(d, n), best = 0, tt;
    tc_vec3 centre, on_edge;
    int k, which = 0;
    if (dn < 0) { /* the face: its nearest point q = p0 - r n reaches the plane within this move */
        tc_vec3 q = tc_v3_add(tc_v3_scale(n, -r), p0);
        float s = -tc_v3_dot(tc_v3_sub(q, a), n);
        if (dn <= s && s <= 0) {
            tt = s / dn;
            *point = tc_v3_add(tc_v3_scale(d, tt), q);
            if (inside(tc_v3_sub(a, *point), tc_v3_sub(b, *point), tc_v3_sub(c, *point), n)) {
                *t = tt;
                *kind = TC_MEC_FACE;
                *normal = n;
                return 1;
            }
        }
    }
    for (k = 0; k < 3; k++) { /* the edges a-b, a-c, b-c: the earliest (a tie keeps the first) */
        if (!sphere_edge(p0, d, *from[k], tc_v3_sub(*to[k], *from[k]), r, &tt, &centre, &on_edge)) continue;
        if (which && !(tt < best)) continue;
        which = k + 1;
        best = tt;
        *normal = centre;
        *point = on_edge;
    }
    if (which) {
        *t = best;
        *kind = TC_MEC_EDGE;
        *normal = tc_v3_scale(tc_v3_sub(*normal, *point), 1 / r);
        return which;
    }
    for (k = 0; k < 3; k++) { /* the corners */
        if (!sphere_vertex(*corner[k], d, p0, r, &tt)) continue;
        if (which && !(tt < best)) continue;
        which = k + 1;
        best = tt;
    }
    if (!which) return 0;
    *t = best;
    *kind = TC_MEC_VERTEX;
    *point = *corner[which - 1];
    *normal = tc_v3_scale(tc_v3_sub(tc_v3_add(tc_v3_scale(d, best), p0), *point), 1 / r);
    return 1;
}

/* FUN_00467d40: the plane point inside the triangle, by cross products on the normal's largest axis (z first, then x,
 * else y): FUN_00465870's test with other operand orders, kept as the exe has them (they differ on zeros and NaN). */
static bool inside_point(tc_vec3 p, tc_vec3 a, tc_vec3 b, tc_vec3 c, tc_vec3 n) {
    tc_vec3 A = tc_v3_sub(a, p), B = tc_v3_sub(b, p), C = tc_v3_sub(c, p);
    if (fabsf(n.z) >= 0.57735026f)
        return same_side(n.z, B.y * A.x - B.x * A.y) && same_side(n.z, C.y * B.x - C.x * B.y) &&
               (n.z >= 0) == !(C.x * A.y - C.y * A.x < 0);
    if (fabsf(n.x) >= 0.57735026f)
        return same_side(n.x, B.z * A.y - B.y * A.z) && same_side(n.x, C.z * B.y - C.y * B.z) &&
               (n.x >= 0) == !(C.y * A.z - C.z * A.y < 0);
    return same_side(n.y, B.x * A.z - B.z * A.x) && same_side(n.y, C.x * B.z - C.z * B.x) &&
           same_side(n.y, C.z * A.x - C.x * A.z);
}

/* The exe's box rejection for a point: its swept interval on one axis against the triangle's. */
static bool point_axis(float p, float d, float a, float b, float c) {
    return fmaxf(fmaxf(a, b), c) >= p + fminf(d, 0) && p + fmaxf(d, 0) >= fminf(fminf(a, b), c);
}

int tc_mec_point_tri(tc_vec3 p0, tc_vec3 d, tc_vec3 n, tc_vec3 a, tc_vec3 b, tc_vec3 c, float *t, tc_vec3 *point) {
    float dn = n.z * d.z + n.y * d.y + n.x * d.x, s, tt;
    tc_vec3 hit;
    if (dn >= 0) return 0;
    if (!point_axis(p0.x, d.x, a.x, b.x, c.x) || !point_axis(p0.y, d.y, a.y, b.y, c.y) ||
        !point_axis(p0.z, d.z, a.z, b.z, c.z))
        return 0;
    s = n.z * p0.z + n.y * p0.y + n.x * p0.x + -(n.z * a.z + n.y * a.y + n.x * a.x); /* FUN_004683b0 */
    if (!(s > 0) || !(s < -dn)) return 0;
    tt = -(s / dn);
    hit = tc_v3_add(tc_v3_scale(d, tt), p0);
    if (!inside_point(hit, a, b, c, n)) return 0;
    *t = tt;
    *point = hit;
    return 1;
}

typedef struct sweep_ctx {
    tc_vec3 c0, d;
    float r;
    bool point;
    uint16_t flags;
    float rebound, grip;
    tc_mec_hit best;
    bool found;
    const tc_pcol_prim *prims;   /* the obstacles' primitives (tc_pcol.prims) */
} sweep_ctx;

/* FUN_00464c80: keep the contact when it is earlier than the best so far (the first of equal ones stays). */
static int zone_type(uint16_t flags);
static void sweep_tri(const tc_tri *tri, void *user) {
    sweep_ctx *x = (sweep_ctx *)user;
    tc_mec_hit h;
    if (x->point) { /* FUN_0046ff70: a face contact, normal = the face's */
        if (!tc_mec_point_tri(x->c0, x->d, tri->normal, tri->a, tri->b, tri->c, &h.t, &h.point)) return;
        h.kind = TC_MEC_FACE;
        h.normal = tri->normal;
    } else if (!tc_mec_sphere_tri(x->c0, x->d, x->r, tri->normal, tri->a, tri->b, tri->c, &h.kind, &h.t, &h.normal,
                                  &h.point)) {
        return;
    }
    if (x->found ? !(h.t < x->best.t) : !(h.t < 2)) return; /* DAT_0050e140 starts at 2 (FUN_00460210) */
    h.zone_type = zone_type(x->flags);
    h.own_flags = x->flags;
    h.own_rebound = x->rebound;
    h.own_grip = x->grip;
    h.own_point = x->point;
    h.tri = tri;
    h.obstacle = -1;
    h.obstacle_channel = 0;
    h.floor = tri->floor;
    h.collide_id = 0;
    h.sound = 0xFF;
    x->best = h;
    x->found = true;
}

/* A perso obstacle's parts (tc_obstacle.h), each tested in its own axes as the exe does (FUN_00464240: the mover's start
 * and end into the obstacle's axes, radii divided by its scale; the contact back through its matrix). Primitives:
 * triangles as the static world's (FUN_00465b60 / FUN_0046ff70), spheres FUN_0046d600 / FUN_004704c0 (the centre against
 * the sphere's centre at R + r), boxes FUN_0046d8a0 / FUN_00470610 (the box grown by r). The earliest contact wins over
 * everything so far (DAT_0050e140). */
static void sweep_obstacle(sweep_ctx *x, const tc_obstacle *ob, bool zones_only, bool skip_zones) {
    uint16_t k;
    uint32_t j;
    for (k = 0; k < ob->part_count; k++) {
        const tc_obstacle_part *q = &ob->parts[k];
        const tc_pcol_object *o = q->object;
        tc_vec3 p0, d, e = tc_v3_sub(q->centre, x->c0);
        if (o->object & TC_PCOL_ZONE) { /* its ZDR zones (FUN_0043c7d0): those of this pass's kind (flag 8 or not) */
            if (skip_zones || o->hand != ((x->flags & 8) != 0)) continue;
        } else if (zones_only) {
            continue;
        }
        float r, dd = tc_v3_dot(x->d, x->d), s = dd > 0 ? tc_v3_dot(e, x->d) / dd : 0, reach = q->radius + x->r + 1e-3f;
        s = s < 0 ? 0 : s > 1 ? 1 : s;
        if (tc_v3_length_sq(tc_v3_sub(e, tc_v3_scale(x->d, s))) > reach * reach) continue; /* the port's pretest */
        p0 = tc_m34_point(&q->inv, x->c0);
        d = tc_m34_vector(&q->inv, x->d);
        r = x->r / q->scale;
        for (j = 0; j < o->count; j++) {
            const tc_pcol_prim *pr = &x->prims[o->first + j];
            tc_mec_hit h;
            tc_vec3 cen, nrm;
            if (pr->kind == TC_PCOL_TRIANGLE) {
                if (x->point) {
                    if (!tc_mec_point_tri(p0, d, pr->n, pr->a, pr->b, pr->c, &h.t, &h.point)) continue;
                    h.kind = TC_MEC_FACE;
                    h.normal = pr->n;
                } else if (!tc_mec_sphere_tri(p0, d, r, pr->n, pr->a, pr->b, pr->c, &h.kind, &h.t, &h.normal, &h.point)) {
                    continue;
                }
            } else if (pr->kind == TC_PCOL_SPHERE) {
                float R = pr->r + r;
                if (!tc_mec_point_sphere(p0, d, pr->a, R, &h.t, &cen, &nrm)) continue;
                h.point = tc_v3_add(cen, tc_v3_scale(tc_v3_sub(pr->a, cen), r / R));
                h.normal = nrm;
                h.kind = TC_MEC_SPHERE;
            } else if (pr->kind == TC_PCOL_BOX) {
                if (!tc_mec_sphere_box(p0, tc_v3_add(p0, d), d, pr->a, pr->b, r, &h.t, &cen, &nrm)) continue;
                h.point = tc_v3_sub(cen, tc_v3_scale(nrm, r));
                h.normal = nrm;
                h.kind = TC_MEC_BOX;
            } else {
                continue;
            }
            if (x->found ? !(h.t < x->best.t) : !(h.t < 2)) continue;
            h.point = tc_m34_point(&q->m, h.point);
            h.normal = tc_v3_scale(tc_m34_vector(&q->m, h.normal), 1 / q->scale);
            if (q->squashed) h.normal = tc_v3_normalize(h.normal); /* port: the exe leaves its length */
            h.zone_type = zone_type(x->flags);
            h.own_flags = x->flags;
            h.own_rebound = x->rebound;
            h.own_grip = x->grip;
            h.own_point = x->point;
            h.tri = NULL;
            h.obstacle = ob->id;
            h.obstacle_channel = q->channel;
            h.floor = pr->floor;
            h.collide_id = pr->collide_id;
            h.sound = pr->sound;
            x->best = h;
            x->found = true;
        }
    }
}

/* The obstacles this mover meets (FUN_0043c640): live, not itself, in a sector it collides with, with no collide set
 * or one that meets persos (+0x35), and of a priority (+0x34) up to its own; the mover's own +0x35 must be set. A
 * perso's own ZDR zones are met whatever its priority (FUN_0043c7d0 runs before the priority test, with the mover's ZDM:
 * GAM_ZdxStuff_004207f0 returns the ZDM set it built just before, so this "ZDR against ZDR" pass runs for every mover
 * with a body, Ed included; docs/ENGINE.md "Moving collision, read"). */
static void sweep_obstacles(tc_collision *world, sweep_ctx *x) {
    const tc_obstacles *os = world->obstacles;
    tc_vec3 lo, hi, c1 = tc_v3_add(x->c0, x->d);
    uint32_t i;
    if (!os || !world->self_meets) return;
    lo = tc_v3_adds(tc_v3_min(x->c0, c1), -x->r - 1e-3f);
    hi = tc_v3_adds(tc_v3_max(x->c0, c1), x->r + 1e-3f);
    x->prims = os->data->prims;
    for (i = 0; i < os->count; i++) {
        const tc_obstacle *ob = &os->items[i];
        if (!ob->live || ob->id == world->self || ob->id == world->ignore || !ob->part_count) continue;
        if (world->solid && ob->sector < world->solid_count && !world->solid[ob->sector]) continue;
        if ((ob->flags & TC_PCOL_HAS_SET) && !(ob->flags & TC_PCOL_MEETS_PERSOS)) continue;
        if (ob->lo.x > hi.x || ob->lo.y > hi.y || ob->lo.z > hi.z || ob->hi.x < lo.x || ob->hi.y < lo.y || ob->hi.z < lo.z)
            continue;
        sweep_obstacle(x, ob, ob->priority > world->self_priority, world->self_skips_zones);
    }
}

/* FUN_0043bf70: the zone type of a sphere's collide flags. */
static int zone_type(uint16_t flags) {
    if ((flags & 1) == 1) return 1;
    if ((flags & 2) == 2) return 4;
    if ((flags & 4) == 4) return 3;
    return (flags & 8) == 8 ? 2 : -1;
}

/* One sweep over the parts the mask selects (FUN_00420610: flag 8 set, or clear; flag 0x10 never). Within a zone the
 * exe tests its points (FUN_00470b40) before its spheres; the earliest contact wins either way. */
static bool sweep_spheres(tc_collision *world, const tc_ai_sphere_set *body, float heading, tc_vec3 from, tc_vec3 d,
                          bool floor_spheres, tc_mec_hit *hit) {
    sweep_ctx x;
    uint16_t i;
    x.found = false;
    x.d = d;
    for (i = 0; i < body->count; i++) {
        const tc_ai_sphere *s = &body->spheres[i];
        tc_vec3 c1;
        if (s->flags & 0x10 || ((s->flags & 8) != 0) != floor_spheres) continue;
        x.c0 = tc_v3_add(from, turn(heading, s->center));
        x.r = s->point ? 0 : s->radius;
        x.point = s->point != 0;
        x.flags = s->flags;
        x.rebound = s->rebound;
        x.grip = s->grip;
        c1 = tc_v3_add(x.c0, x.d);
        sweep_obstacles(world, &x); /* the persos first, then the static trees (MEC_SweepPass_0043c830) */
        tc_collision_query(world, tc_v3_adds(tc_v3_min(x.c0, c1), -x.r - 1e-3f),
                           tc_v3_adds(tc_v3_max(x.c0, c1), x.r + 1e-3f), sweep_tri, &x);
    }
    if (x.found) *hit = x.best;
    return x.found;
}

bool tc_mec_sweep(tc_collision *world, const tc_ai_sphere_set *body, float heading, tc_vec3 from, tc_vec3 to,
                  tc_mec_hit *hit) {
    tc_vec3 d = tc_v3_sub(to, from);
    tc_mec_hit floor_hit, hit_b;
    bool a, b;
    if (!world || !body || (d.x == 0 && d.y == 0 && d.z == 0)) return false;
    a = sweep_spheres(world, body, heading, from, d, true, &floor_hit);
    if (a && floor_hit.obstacle >= 0) { /* the hand point lands on a perso only if its collide set allows it (+0x37) */
        const tc_obstacle *ob = tc_obstacles_find(world->obstacles, floor_hit.obstacle);
        if (ob && (ob->flags & TC_PCOL_HAS_SET) && !(ob->flags & TC_PCOL_FLOOR_OK)) a = false;
    }
    b = sweep_spheres(world, body, heading, from, d, false, &hit_b);
    /* FUN_0043bff0: the floor spheres' contact wins when it is a floor and not later than the others' */
    if (a && floor_hit.normal.z >= FLOOR_ONLY_Z && (!b || floor_hit.t <= hit_b.t)) {
        if (hit) *hit = floor_hit;
        return true;
    }
    if (b && hit) *hit = hit_b;
    return b;
}

/* ---- Responses (MEC_004bc477 and the handlers it calls) ---- */

typedef struct collide_ctx {
    tc_collision *world;
    const tc_ai_sphere_set *body;
    const tc_ai_card *card;
    float heading, dt;
    tc_vec3 start, target, velocity;
    uint32_t report_prev;
    tc_mec_walk *w;
    bool carry;                  /* the carried move (DNM_FollowCarrier_004a83d2: collide-and-move with flags 0) */
    int pass;
} collide_ctx;

static float card_f(const tc_ai_card *c, uint32_t offset, float fallback) {
    return c ? tc_ai_card_f32(c, offset) : fallback;
}

/* FUN_004c99af: 1 when b <= 0 or a <= b, else (2ab - b^2) / a^2 (falls from 1 towards 2b / a). */
static float soften(float a, float b) { return b > 0 && b < a ? (a * b * 2 - b * b) / (a * a) : 1; }

static float clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }

/* Where the body was at the impact, and the time left after it. */
static tc_vec3 impact(const collide_ctx *x, float t) {
    return tc_v3_add(x->start, tc_v3_scale(tc_v3_sub(x->target, x->start), t));
}

/* A contact's rebound and grip: the obstacle's mechanics material times the touching part's own (record +0x34 x +0x50,
 * +0x38 x +0x54; no material: 1). Ed's body spheres have rebound 0.85 and grip 0, his feet none. */
static float hit_rebound(const tc_mec_hit *h) { return h->floor.rebound * h->own_rebound; }
static float hit_grip(const tc_mec_hit *h) { return h->floor.grip * h->own_grip; }

/* v -= n x (2 - r)(v . n): r = 1 slides along, r = 0 bounces back fully (MEC_004bb66b). */
static tc_vec3 rebound(tc_vec3 v, tc_vec3 n, float r) { return tc_v3_sub(v, tc_v3_scale(n, (2 - r) * tc_v3_dot(v, n))); }

static tc_vec3 tangent(tc_vec3 v, tc_vec3 n) { return tc_v3_sub(v, tc_v3_scale(n, tc_v3_dot(v, n))); }

static void continue_from(collide_ctx *x, tc_vec3 at, float t) {
    x->target = tc_v3_add(at, tc_v3_scale(x->velocity, (1 - t) * x->dt));
}

/* The ground contact record (+0xCC): the obstacle's normal, grip, triangle or sound and identifier, the own part's
 * flags, the kind. */
static void keep_ground(tc_mec_walk *w, const tc_mec_hit *h) {
    w->ground_normal = h->normal;
    w->ground_grip = hit_grip(h);
    w->ground_tri = h->tri ? h->tri->source : UINT32_MAX;
    w->ground_sound = h->tri ? 0xFF : h->sound;
    w->ground_touched = h->tri ? 0 : h->collide_id;
    w->ground_own = h->own_flags;
    w->ground_kind = (uint8_t)h->kind;
}

/* MEC_004bb904: ground (slope = false) or steep slope (slope = true, with a card). */
static void respond_ground(collide_ctx *x, const tc_mec_hit *h, bool slope) {
    tc_vec3 at = impact(x, h->t), v = x->velocity;
    float s = tc_v3_length(v), c;
    if (!(s > 0)) {
        x->target = at;
        return;
    }
    c = fminf(fmaxf(tc_v3_dot(v, h->normal) / s, -1), 1);
    if (tc_v3_dot(v, UP) <= RISE || c >= HEAD_ON) {
        float k = clamp01(slope ? 1 - soften(s, 6) : 0); /* steep slopes: the speed along them tends to 12 */
        v = tc_v3_scale(tangent(v, h->normal), 1 - k);
    } else {
        v = rebound(v, h->normal, clamp01(hit_rebound(h)));
    }
    x->velocity = v;
    continue_from(x, at, h->t);
}

/* MEC_004bc20a: overhang, ceiling. Head-on: bounce back (rebound 0), else slide. */
static void respond_ceiling(collide_ctx *x, const tc_mec_hit *h) {
    tc_vec3 at = impact(x, h->t), v = x->velocity;
    float s = tc_v3_length(v);
    if (!(s > 0)) {
        x->target = at;
        return;
    }
    v = tc_v3_dot(v, h->normal) / s >= HEAD_ON ? tangent(v, h->normal) : rebound(v, h->normal, 0);
    x->velocity = v;
    continue_from(x, at, h->t);
}

/* MEC_004bb06e: probe for a floor on top of the wall: put the body 0.15 beyond the contact (at the feet's height),
 * card +8 higher, and sweep it down. A floor within card +0x30 of flat lifts Ed onto it: this pass moves from
 * there (the start, raised) to the step's top; the velocity is that move per frame. */
static bool step_up(collide_ctx *x, const tc_mec_hit *h) {
    float height = card_f(x->card, 8, 0), flat = card_f(x->card, 0x30, 0.99619f);
    tc_vec3 d = tc_v3_sub(h->point, x->start), off, low, high, top, from;
    tc_mec_hit s;
    float l;
    d = tangent(d, UP);
    l = tc_v3_length(d);
    if (!(l > 1e-6f)) return false;
    off = tc_v3_add(d, tc_v3_scale(d, 0.15f / l));
    low = tc_v3_add(x->start, off);
    high = tc_v3_add(low, tc_v3_scale(UP, height));
    if (!tc_mec_sweep(x->world, x->body, x->heading, high, low, &s)) return false;
    if (fabsf(tc_v3_dot(s.normal, UP)) < flat) return false;
    top = impact(&(collide_ctx){.start = high, .target = low}, s.t);
    from = tc_v3_add(tc_v3_sub(top, off), tc_v3_scale(s.normal, PUSH_OUT));
    x->start = from;
    x->target = top;
    x->velocity = x->dt > 0 ? tc_v3_div(off, x->dt) : tc_v3(0, 0, 0);
    keep_ground(x->w, &s);
    return true;
}

/* MEC_004bbc4c: wall. Stepped up (0x41) or slid along / bounced off (4). */
static uint32_t respond_wall(collide_ctx *x, const tc_mec_hit *h, float up_dot) {
    tc_vec3 at = impact(x, h->t), v = x->velocity;
    float s = tc_v3_length(v), lean = card_f(x->card, 0x2C, 0.08715574f);
    if (!(s > 0)) {
        x->target = at;
        return 4;
    }
    /* Step up: ground last frame, the touching sphere of zone type 1 (collide flag 1: the feet and lower body), a step
     * height; and an edge, or a wall within the lean (the 0x40 collide flag that forces both is unused by Ed). */
    if ((x->report_prev & 3) && h->zone_type == 1 && card_f(x->card, 8, 0) > 0 &&
        (h->kind == TC_MEC_EDGE || (up_dot >= -lean && up_dot <= lean)) && step_up(x, h))
        return TC_AI_CONTACT_GROUND | TC_MEC_STEPPED;
    if (tc_v3_dot(v, h->normal) / s >= HEAD_ON) {
        /* The exe softens with x^2 + x^2 (velocity x twice) against 36; z is not scaled. */
        float k = clamp01(x->card ? 1 - soften(v.x * v.x * 2, 36) : 0);
        v = tangent(v, h->normal);
        v.x *= 1 - k;
        v.y *= 1 - k;
    } else {
        v = rebound(v, h->normal, clamp01(hit_rebound(h)));
    }
    x->velocity = v;
    continue_from(x, at, h->t);
    return 4;
}

/* The contact's record: the ground's (+0xCC) or the wall's (+0x148), by its class. */
static void keep_contact(tc_mec_walk *w, const tc_mec_hit *h, uint32_t bits) {
    if (bits & (TC_AI_CONTACT_GROUND | TC_AI_CONTACT_SLOPE)) {
        if (!(bits & TC_MEC_STEPPED)) keep_ground(w, h);
        return;
    }
    w->wall_normal = h->normal;
    w->wall_grip = hit_grip(h);
    w->wall_tri = h->tri ? h->tri->source : UINT32_MAX;
    w->wall_touched = h->tri ? 0 : h->collide_id;
    w->wall_own = h->own_flags;
    w->wall_kind = (uint8_t)h->kind;
}

/* MEC_004bc477: classify by normal . up with the card's cosines, respond, push the target out by 0.01. */
static uint32_t classify(collide_ctx *x, const tc_mec_hit *h) {
    float c = fminf(fmaxf(tc_v3_dot(h->normal, UP), -1), 1);
    uint32_t bits;
    if (c >= card_f(x->card, 0x1C, 0.70710677f)) {
        respond_ground(x, h, false);
        bits = TC_AI_CONTACT_GROUND;
    } else if (c >= card_f(x->card, 0x20, 0.5f)) {
        respond_ground(x, h, x->card != NULL);
        bits = TC_AI_CONTACT_SLOPE;
    } else if (c >= card_f(x->card, 0x24, -0.5f)) {
        bits = respond_wall(x, h, c);
    } else {
        respond_ceiling(x, h);
        bits = c >= card_f(x->card, 0x28, -0.70710677f) ? TC_AI_CONTACT_OVERHANG : TC_AI_CONTACT_CEILING;
    }
    keep_contact(x->w, h, bits);
    x->target = tc_v3_add(x->target, tc_v3_scale(h->normal, PUSH_OUT));
    return bits;
}

static void keep_other(collide_ctx *x, const tc_mec_hit *h) {
    x->w->other = h->obstacle;
    x->w->other_channel = h->obstacle_channel;
    x->w->other_kind = (uint8_t)h->kind;
    x->w->other_touched = h->collide_id;
}

/* MEC_004bd689: a contact with a perso. The carrier itself: as any contact, and 0x30000 (still on it); on the carried
 * move's first pass it ends the move with no contact at all (0: the carried move is taken whole). Another perso: with
 * the card's ride byte (+0x3C), a carrier (std game +0x31), the normal within the steep slope's cosine and a part of
 * zone type 1 or 2 (the feet), the ground response and 0x30001 (ground) / 0x30002 (steep), else the usual
 * classification (a step-up onto a carrier adds 0x30000). The exe hands MEC_RespondGround_004bb904 the steep flag the
 * other way round from MEC_Classify_004bc477 here (on a perso's ground the steep slope's softening applies, on its
 * steep slope not): kept as read. */
/* Whether the contact is a mover's feet (zone type 1 or 2), as MEC_004bd689 asks before a perso carries it. */
static bool on_feet(const tc_mec_hit *h) { return h->zone_type == 1 || h->zone_type == 2; }

/* The Special Edition's exchange of momentum (0x51fb2b): the two velocities after a contact, from each other's masses and
 * k, how much it gives back (0: a dead stop for both). Whole velocities, not their parts along the normal. As read: the
 * exe tests the ratio against 1/4 before 1/16, so its last case is never reached. */
static void trade_momentum(tc_vec3 *v, float mass, tc_vec3 *other, float other_mass, float k) {
    tc_vec3 a = *v, b = *other;
    float ratio = mass / other_mass, own, theirs, sum = mass + other_mass;
    if (ratio > 16) { /* it goes through */
        *other = tc_v3_sub(a, tc_v3_scale(b, k));
    } else if (ratio > 4) {
        *v = tc_v3_add(a, tc_v3_scale(b, k * 2 / ratio));
        *other = tc_v3_sub(tc_v3_scale(a, 2), tc_v3_scale(b, k));
    } else if (ratio < 0.25f) { /* it bounces off */
        *v = tc_v3_sub(tc_v3_scale(b, 2), tc_v3_scale(a, k));
        *other = tc_v3_add(b, tc_v3_scale(a, k * 2 * ratio));
    } else {
        own = fminf(k / ratio, 1), theirs = fminf(k * ratio, 1);
        *v = tc_v3_div(tc_v3_add(tc_v3_scale(a, (mass - other_mass) * own), tc_v3_scale(b, 2 * other_mass * theirs)), sum);
        *other = tc_v3_div(tc_v3_add(tc_v3_scale(b, (other_mass - mass) * theirs), tc_v3_scale(a, 2 * mass * own)), sum);
    }
}

/* A walker against another that can be pushed (tc_obstacle.mass): 0x5205e7's last case, 0x52031f; the contact's bits by
 * its slope alone (0x52f2a3). 0: not one, or not moving into it (the exe ends the move there; here the usual response
 * takes it). */
static uint32_t respond_push(collide_ctx *x, const tc_mec_hit *h, tc_obstacle *ob, float up_dot) {
    float mass = card_f(x->card, 4, 0);
    uint32_t bits;
    tc_vec3 at, other;
    if (!ob || !(ob->mass > 0) || !(mass > 0) || tc_v3_dot(x->velocity, h->normal) > 0) return 0;
    at = impact(x, h->t);
    other = ob->pushed ? ob->push : ob->velocity;
    trade_momentum(&x->velocity, mass, &other, ob->mass, 1 - clamp01(hit_rebound(h)));
    ob->push = other;
    ob->pushed = true;
    continue_from(x, at, h->t);
    bits = up_dot >= card_f(x->card, 0x1C, 0.70710677f)    ? TC_AI_CONTACT_GROUND
           : up_dot >= card_f(x->card, 0x20, 0.5f)         ? TC_AI_CONTACT_SLOPE
           : up_dot >= card_f(x->card, 0x24, -0.5f)        ? TC_AI_CONTACT_WALL
           : up_dot >= card_f(x->card, 0x28, -0.70710677f) ? TC_AI_CONTACT_OVERHANG
                                                           : TC_AI_CONTACT_CEILING;
    keep_other(x, h);
    keep_contact(x->w, h, bits);
    x->target = tc_v3_add(x->target, tc_v3_scale(h->normal, PUSH_OUT));
    return bits;
}

/* Port (2026-11-21): the exe takes every contact of a move (up to 5); the port the earliest only. Standing on carota's
 * guided platform IVP_plate_forme1, Ed's body sphere (zone type 4, collide flag 2) is the only one on its deck, so the
 * feet's contact the exe would also see never came and the platform never knew him on it (its B2 waits for
 * StandingOnPerso): it stayed where it was. A body contact on the carrier's top (within the ground slope) rides too. */
static uint32_t respond_perso(collide_ctx *x, const tc_mec_hit *h) {
    tc_obstacle *ob = tc_obstacles_find(x->world->obstacles, h->obstacle);
    float c = fminf(fmaxf(tc_v3_dot(h->normal, UP), -1), 1), ground = card_f(x->card, 0x1C, 0.70710677f);
    bool ride = x->card && (tc_ai_card_u32(x->card, 0x3C) & 0xFF) && ob && (ob->flags & TC_PCOL_CARRIES);
    uint32_t bits;
    if (h->obstacle == x->w->carrier) {
        if (x->carry && x->pass == 0) return 0;
        keep_other(x, h);
        return classify(x, h) | TC_MEC_ON_PERSO;
    }
    if (ride && c >= card_f(x->card, 0x20, 0.5f) && (on_feet(h) || (h->zone_type == 4 && c >= ground))) {
        respond_ground(x, h, c >= ground && x->card != NULL);
        bits = TC_MEC_ON_PERSO | (c < ground ? TC_AI_CONTACT_SLOPE : TC_AI_CONTACT_GROUND);
        keep_other(x, h);
        keep_ground(x->w, h);
        x->target = tc_v3_add(x->target, tc_v3_scale(h->normal, PUSH_OUT));
        return bits;
    }
    if ((bits = respond_push(x, h, ob, c)) != 0) return bits;
    bits = classify(x, h);
    if ((bits & TC_MEC_STEPPED) && ride) {
        keep_other(x, h);
        bits |= TC_MEC_ON_PERSO;
    }
    return bits;
}

static uint32_t respond(collide_ctx *x, const tc_mec_hit *h) {
    return h->obstacle >= 0 ? respond_perso(x, h) : classify(x, h);
}

/* MEC_004be1bd: sweep start -> target and respond, up to 6 times; a clear sweep ends it. Still blocked after the
 * sixth response: back to the start with no velocity (and last frame's contacts). A response of 0 (the carrier on the
 * carried move's first pass) ends it at once with no contact. */
static uint32_t collide(collide_ctx *x) {
    tc_vec3 start = x->start;
    uint32_t bits = 0, got;
    int pass;
    for (pass = 0; pass < PASSES; pass++) {
        tc_mec_hit h;
        x->w->passes = (uint32_t)pass;
        x->pass = pass;
        if (!tc_mec_sweep(x->world, x->body, x->heading, x->start, x->target, &h)) return bits;
        if (!(got = respond(x, &h))) return 0;
        bits |= got;
    }
    x->w->passes = PASSES;
    x->w->blocked++;
    x->start = x->target = start;
    x->velocity = tc_v3(0, 0, 0);
    return bits | (x->report_prev & 0x1F);
}

/* MEC_004bf9f0: look for ground within distance below; with normal . up >= min_cos, stand on it (0.01 above) if the
 * way there is free. */
static bool resnap(collide_ctx *x, tc_vec3 *position, float distance, float min_cos) {
    tc_mec_hit h;
    tc_vec3 low = tc_v3_sub(*position, tc_v3_scale(UP, distance)), to;
    float c;
    if (!(distance > 0) || !tc_mec_sweep(x->world, x->body, x->heading, *position, low, &h)) return false;
    c = tc_v3_dot(h.normal, UP);
    if (!(c > 0) || c < min_cos) return false;
    to = tc_v3_add(impact(&(collide_ctx){.start = *position, .target = low}, h.t), tc_v3_scale(UP, PUSH_OUT / c));
    if (tc_mec_sweep(x->world, x->body, x->heading, *position, to, NULL)) return false;
    *position = to;
    keep_ground(x->w, &h);
    return true;
}

/* Push the body out of triangles it overlaps (not in the exe, which never overlaps by construction; here a state
 * change can swap in a bigger sphere set). */
typedef struct depen_ctx { tc_vec3 c; float r; tc_vec3 push; } depen_ctx;
static void depen_tri(const tc_tri *t, void *user) {
    depen_ctx *x = (depen_ctx *)user;
    tc_vec3 q = tc_closest_point_on_triangle(t->a, t->b, t->c, x->c), diff = tc_v3_sub(x->c, q);
    float d2 = tc_v3_length_sq(diff), d;
    if (!(d2 < x->r * x->r) || d2 < 1e-12f) return;
    d = sqrtf(d2);
    x->push = tc_v3_add(x->push, tc_v3_scale(diff, (x->r - d) / d));
}
static void depenetrate(collide_ctx *x, tc_vec3 *position) {
    int pass;
    uint16_t i;
    for (pass = 0; pass < 4 && x->body; pass++) {
        tc_vec3 total = tc_v3(0, 0, 0);
        for (i = 0; i < x->body->count; i++) {
            depen_ctx d;
            d.c = tc_v3_add(*position, turn(x->heading, x->body->spheres[i].center));
            d.r = x->body->spheres[i].radius;
            d.push = tc_v3(0, 0, 0);
            tc_collision_query(x->world, tc_v3_adds(d.c, -d.r), tc_v3_adds(d.c, d.r), depen_tri, &d);
            if (tc_v3_length_sq(d.push) > tc_v3_length_sq(total)) total = d.push;
        }
        if (tc_v3_length_sq(total) < 1e-8f) break;
        *position = tc_v3_add(*position, tc_v3_add(total, tc_v3_scale(tc_v3_normalize(total), 1e-3f)));
    }
}

static void setup(collide_ctx *x, tc_mec_walk *w, const tc_ai_card *card, tc_collision *world,
                  const tc_ai_sphere_set *body, float heading, float dt);

/* ---- Riding (DNM_IntegrateWalk_004aa6af, DNM_FollowCarrier_004a83d2, DNM_LeftCarrier_004a8388) ---- */

/* The carrier's channel as posed now (whichever of its objects it shows: the exe's rider is the channel SuperObject's
 * child); NULL: the perso is gone, or the channel shows nothing with collision now. */
static const tc_obstacle_part *carrier_part(const tc_collision *world, int32_t id, uint16_t channel) {
    const tc_obstacle *ob = tc_obstacles_find(world->obstacles, id);
    uint16_t k;
    if (!ob || !ob->live) return NULL;
    for (k = 0; k < ob->part_count; k++)
        if (ob->parts[k].channel == channel) return &ob->parts[k];
    return NULL;
}

static tc_vec3 front_of(float heading) { return tc_v3(sinf(heading), -cosf(heading), 0); }

/* Where the rider is in the carrier object's axes (the exe's local matrix: carrier world^-1 x world). */
static void ride_local(tc_mec_walk *w, const tc_obstacle_part *q, float heading, tc_vec3 position) {
    w->carrier_local = tc_m34_point(&q->inv, position);
    w->carrier_front = tc_m34_vector(&q->inv, front_of(heading));
}

/* FUN_004c2ba0(position, 0.2): the body swept 0.2 down still meets the carrier (its same channel). */
static bool still_on(tc_mec_walk *w, tc_collision *world, const tc_ai_sphere_set *body, float heading, tc_vec3 position) {
    tc_mec_hit h;
    if (!tc_mec_sweep(world, body, heading, position, tc_v3_sub(position, tc_v3_scale(UP, 0.2f)), &h)) return false;
    return h.obstacle == w->carrier && h.obstacle_channel == w->carrier_channel;
}

/* After the integrator's collide-and-move: on a perso this frame (report 0x30000) and not on the carrier yet: ride it
 * (SPO_SetParent_00483430). Neither this frame nor the last and no longer touching it 0.2 below: let go, keeping 2/3
 * of the carried velocity (FUN_004c2ac1, DAT_004d3034 = 0.666666; the exe skips that when the carrier's std game +0x26
 * is 3, not exported: port). Then where the rider is in the carrier's axes. */
static void ride(tc_mec_walk *w, tc_collision *world, const tc_ai_sphere_set *body, float heading, uint32_t bits,
                 tc_vec3 position, tc_vec3 *velocity) {
    const tc_obstacle_part *q;
    if ((bits & TC_MEC_ON_PERSO) == TC_MEC_ON_PERSO) {
        if (w->other >= 0 && (w->other != w->carrier || w->other_channel != w->carrier_channel) &&
            carrier_part(world, w->other, w->other_channel)) {
            w->carrier = w->other;
            w->carrier_channel = w->other_channel;
            w->carried = tc_v3(0, 0, 0);
        }
    } else if ((w->report_prev & TC_MEC_ON_PERSO) != TC_MEC_ON_PERSO && w->carrier >= 0 &&
               !still_on(w, world, body, heading, position)) {
        *velocity = tc_v3_add(*velocity, tc_v3_scale(w->carried, 0.666666f));
        w->carrier = -1;
    }
    if (w->carrier >= 0 && (q = carrier_part(world, w->carrier, w->carrier_channel))) ride_local(w, q, heading, position);
}

/* A heading set from outside the mechanics (PROC 242 SetHeading, first person's look) stands on a carrier too: the front
 * it keeps in the carrier's axes is this one, or the carry would turn the rider back to the last tick's. */
void tc_mec_walk_face(tc_mec_walk *w, tc_collision *world, float heading) {
    const tc_obstacle_part *q;
    if (w->carrier >= 0 && (q = carrier_part(world, w->carrier, w->carrier_channel)))
        w->carrier_front = tc_m34_vector(&q->inv, front_of(heading));
}

void tc_mec_walk_carry(tc_mec_walk *w, tc_collision *world, const tc_ai_sphere_set *body, float *heading, float dt,
                       tc_vec3 *position) {
    const tc_obstacle_part *q;
    tc_vec3 to, f, v;
    uint32_t report = w->report, report_prev = w->report_prev, bits;
    collide_ctx x;
    w->carried = tc_v3(0, 0, 0);
    if (w->carrier < 0) return;
    if (!(q = carrier_part(world, w->carrier, w->carrier_channel))) { /* gone: back to the world (no momentum) */
        w->carrier = -1;
        return;
    }
    to = tc_m34_point(&q->m, w->carrier_local);
    f = tc_m34_vector(&q->m, w->carrier_front);
    if (f.x * f.x + f.y * f.y > 1e-12f) *heading = atan2f(f.x, -f.y); /* front (sin h, -cos h): only the turn about up */
    if (!(dt > 0)) return;
    v = tc_v3_scale(tc_v3_sub(to, *position), 1 / dt);
    setup(&x, w, NULL, world, body, *heading, dt);
    x.carry = true;
    x.start = *position;
    x.target = to;
    x.velocity = v;
    bits = collide(&x);
    if (w->passes == PASSES) { /* blocked (0x20): it stays and carries nothing */
        w->report = report;
        w->report_prev = report_prev;
        return;
    }
    if (!bits) {
        w->report = report;
        w->report_prev = report_prev;
    } else {
        w->report_prev = report;
        w->report = bits;
    }
    w->carried = tc_v3_scale(tc_v3_sub(x.target, *position), 1 / dt);
    *position = x.target;
}

tc_vec3 tc_mec_walk_request_world(const tc_ai_card *card, const float *pr, float heading, float dt, float *turn) {
    bool t12 = card && card->type == 12;
    float max_speed = card_f(card, t12 ? 0x10 : 0x14, 0), max_turn = card_f(card, t12 ? 0x14 : 0x18, 0);
    float min_turn = card_f(card, t12 ? 0x0C : 0x10, 0), x = pr[7], y = pr[8], h, speed = pr[10];
    *turn = 0;
    if (x == 0 && y == 0) return tc_v3(0, 0, 0);
    h = sqrtf(x * x + y * y);
    x *= h, y *= h;
    if (fabsf(speed) > max_speed) speed = speed < 0 ? -max_speed : max_speed;
    if (min_turn < max_turn && dt > 0) {
        /* FUN_004ae280: acos(-y) signed by x, minus the heading, both wrapped to [-pi, pi] (on the scaled vector) */
        float a = -y >= 1 ? 0 : -y <= -1 ? TC_PI : acosf(-y), rate;
        if (x < 0) a = -a;
        a = remainderf(a - remainderf(heading, 2 * TC_PI), 2 * TC_PI);
        rate = a / dt;
        if (fabsf(rate) > max_turn) rate = rate < 0 ? -max_turn : max_turn;
        else if (fabsf(rate) < min_turn) rate = rate < 0 ? -min_turn : min_turn;
        *turn = rate;
    }
    return tc_v3(x * speed, y * speed, 0);
}

/* Ice (a ground grip below 1; FUN_004c41c5, FUN_004c3e50): the ground takes the weight's part into it (the slope part
 * stays), the wanted motion is scaled by grip^4 and friction -m grip^4 / dt x v brakes last frame's velocity, so each
 * frame v = (1 - grip^4) v_old + slope dt + grip^4 wanted: Ed eases towards the wanted speed (grip 1: at once). grip^4
 * is the exe's share per 1/30 s frame, converted to dt. */
static void on_ice(tc_vec3 normal, float grip, float mass, tc_vec3 v_old, float dt, tc_vec3 *force, tc_vec3 *wanted) {
    float g4 = tc_mec_per_frame(grip * grip * grip * grip, dt);
    *force = tc_v3_sub(*force, tc_v3_scale(normal, tc_v3_dot(*force, normal)));
    *force = tc_v3_add(*force, tc_v3_scale(v_old, -mass * g4 / dt));
    *wanted = tc_v3_scale(*wanted, g4);
}

/* DNM_ClampVelocity_004c39f0: below 0.025 of kinetic energy, stop; never over 100 u/s. */
static tc_vec3 clamped(tc_vec3 v, float mass) {
    if (tc_v3_length_sq(v) * mass * 0.5f < 0.025f) return tc_v3(0, 0, 0);
    return tc_v3_length_sq(v) > 10000 ? tc_v3_scale(v, 100 / tc_v3_length(v)) : v;
}

void tc_mec_glide_step(tc_mec_walk *w, const tc_ai_card *card, tc_mec_env env, tc_collision *world,
                       const tc_ai_sphere_set *body, float heading, tc_vec3 wanted, float dt, tc_vec3 *position,
                       tc_vec3 *velocity) {
    float mass = card_f(card, 4, 1), grip = clamp01(w->ground_grip);
    tc_vec3 force = env.gravity > 0 ? tc_v3(0, 0, -mass * env.gravity) : tc_v3(0, 0, 0);
    const tc_obstacle_part *q;
    if (!(mass > 0)) mass = 1;
    if (!(dt > 0)) return;
    if (!(tc_mec_walk_contacts(w) & 3)) {
        wanted = tc_v3(0, 0, 0);
    } else if (grip >= 1) {
        force = *velocity = tc_v3(0, 0, 0);
    } else {
        on_ice(w->ground_normal, grip, mass, *velocity, dt, &force, &wanted);
    }
    *velocity = clamped(tc_v3_add(tc_v3_add(*velocity, tc_v3_scale(force, dt / mass)), wanted), mass);
    if (velocity->x == 0 && velocity->y == 0 && velocity->z == 0) return;
    if (w->report & 3) {
        *position = tc_v3_add(*position, tc_v3_scale(*velocity, dt));
    } else {
        uint32_t bits = tc_mec_collide_move(w, NULL, world, body, heading, dt, position, velocity);
        if ((bits & TC_MEC_ON_PERSO) == TC_MEC_ON_PERSO && w->other >= 0 && carrier_part(world, w->other, w->other_channel)) {
            w->carrier = w->other;
            w->carrier_channel = w->other_channel;
        }
    }
    if (w->carrier >= 0 && (q = carrier_part(world, w->carrier, w->carrier_channel))) ride_local(w, q, heading, *position);
}

void tc_mec_walk_step(tc_mec_walk *w, const tc_ai_card *card, tc_mec_env env, tc_collision *world,
                      const tc_ai_sphere_set *body, float heading, tc_vec3 wanted, bool wanted_in_air,
                      const tc_vec3 *impulse, float dt, tc_vec3 *position, tc_vec3 *velocity) {
    float mass = card_f(card, 4, 1), weight;
    bool grounded = (tc_mec_walk_contacts(w) & 3) != 0;
    tc_vec3 force, v_old = impulse ? *impulse : *velocity, v;
    uint32_t before = w->report_prev, bits;
    if (!(mass > 0)) mass = 1;
    if (!(dt > 0)) return;

    /* FUN_004c41c5: forces and grip */
    weight = env.gravity * card_f(card, 0x38, 1);
    force = weight < 0 ? tc_v3(0, 0, 0) : tc_v3(0, 0, -mass * weight);
    if (!grounded) {
        if (!wanted_in_air) wanted = tc_v3(0, 0, 0);
    } else {
        float grip = clamp01(w->ground_grip);
        if (w->firm_floors && grip <= 0.01f) grip = 1; /* tc_mec_walk.firm_floors: the SE's snow, walked */
        wanted = tangent(wanted, w->ground_normal); /* FUN_004c1541: along the ground (mode 12 does this) */
        if (grip >= 1) {
            force = tc_v3(0, 0, 0);
            if (!impulse) v_old = tc_v3(0, 0, 0);
        } else {
            on_ice(w->ground_normal, grip, mass, v_old, dt, &force, &wanted);
        }
        /* The ground press (FUN_004c41c5, DAT_004d3084 = -0.04): grounded by the step before but not by the last, the
         * wanted motion goes 0.04 into the ground (along its normal) this step, so a grounded perso touches its ground
         * every other step, standing still too (below): his report_seen keeps the ground, and on a perso its bits */
        if (!(w->report & 3) && dt > 0) wanted = tc_v3_add(wanted, tc_v3_scale(w->ground_normal, -0.04f / dt));
    }
    v = tc_v3_add(tc_v3_add(v_old, tc_v3_scale(force, dt / mass)), wanted);

    *velocity = v = clamped(v, mass);
    w->moved = false;
    if (v.x == 0 && v.y == 0 && v.z == 0) {
        /* Standing: no move. Dynamics +0x38C (keep_reports) is 0 in the data for Ed (cavedoc, Land, sud0), so the
         * report shifts (report_prev := report, report := 0); the next step's press puts him back on the ground. */
        w->report_prev = w->report;
        w->report = 0;
        return;
    }

    bits = tc_mec_collide_move(w, card, world, body, heading, dt, position, velocity);
    w->moved = true;

    /* Ground lost this frame and the last, not the one before: re-snap within card +0x34 (scaled by frames of 1/30 s) */
    if (!(bits & 3) && !(w->report_prev & 3) && (before & 3)) {
        float distance = card_f(card, 0x34, 0) * (dt > 1.0f / 30 ? dt * 30 : 1);
        tc_mec_resnap(w, world, body, heading, distance, card_f(card, 0x20, 0.5f), position);
        bits |= w->report;
    }
    ride(w, world, body, heading, bits, *position, velocity);
}

static void setup(collide_ctx *x, tc_mec_walk *w, const tc_ai_card *card, tc_collision *world,
                  const tc_ai_sphere_set *body, float heading, float dt) {
    memset(x, 0, sizeof(*x));
    x->world = world;
    x->body = body;
    x->card = card;
    x->heading = heading;
    x->dt = dt;
    x->w = w;
    x->report_prev = w->report;
}

static uint32_t collide_move(collide_ctx *x, tc_vec3 *position, tc_vec3 *velocity) {
    uint32_t bits;
    x->start = *position;
    x->target = tc_v3_add(*position, tc_v3_scale(*velocity, x->dt));
    x->velocity = *velocity;
    bits = collide(x);
    x->w->report_prev = x->w->report;
    x->w->report = bits;
    *position = x->target;
    *velocity = x->velocity;
    return bits;
}

uint32_t tc_mec_collide_move(tc_mec_walk *w, const tc_ai_card *card, tc_collision *world, const tc_ai_sphere_set *body,
                             float heading, float dt, tc_vec3 *position, tc_vec3 *velocity) {
    collide_ctx x;
    setup(&x, w, card, world, body, heading, dt);
    depenetrate(&x, position);
    return collide_move(&x, position, velocity);
}

uint32_t tc_mec_sphere_move(tc_mec_walk *w, tc_collision *world, const tc_ai_sphere_set *body, float dt,
                            tc_vec3 *position, tc_vec3 *velocity) {
    collide_ctx x;
    setup(&x, w, NULL, world, body, 0, dt);
    return collide_move(&x, position, velocity);
}

bool tc_mec_resnap(tc_mec_walk *w, tc_collision *world, const tc_ai_sphere_set *body, float heading, float distance,
                   float min_cos, tc_vec3 *position) {
    collide_ctx x;
    setup(&x, w, NULL, world, body, heading, 0);
    if (!resnap(&x, position, distance, min_cos)) return false;
    w->report |= TC_AI_CONTACT_GROUND;
    return true;
}
