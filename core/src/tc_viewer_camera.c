/* The viewer's play camera: its update, the sight test against the drawn persos, the director's shot, its settings. */
#include "tc_viewer_internal.h"

static float camera_sight_test(tc_viewer *v, tc_vec3 from, tc_vec3 to, float *inside);

/* The camera perso's collide set for its sweep (tc_cam_target.use_priority), when the export has it. */
static void tcv_camera_collide_set(const tc_viewer *v, tc_cam_target *t) {
    const tc_pcol *c = &v->level->pcol;
    t->use_priority = c->has_camera;
    t->priority = c->camera_priority;
    t->meets = (c->camera_flags & TC_PCOL_MEETS_PERSOS) != 0;
}

/* The camera's sight test against the persos drawn last frame (tc_cam_sight_fn): their parts, both faces, not sprites,
 * water or blended ones (smoke, glass), nor Ed. The original's camera tests the persos of the sectors on its line by
 * their drawn geometry (FUN_004a3920 -> FUN_00484210); here every drawn perso, culled by its parts' bounding spheres. */
static float segment_tri_t(tc_vec3 o, tc_vec3 d, tc_vec3 a, tc_vec3 b, tc_vec3 c) {
    tc_vec3 e1 = tc_v3_sub(b, a), e2 = tc_v3_sub(c, a), p = tc_v3_cross(d, e2), s, q;
    float det = tc_v3_dot(e1, p), inv, u, w, t;
    if (fabsf(det) < 1e-12f) return 2;
    inv = 1 / det;
    s = tc_v3_sub(o, a);
    u = tc_v3_dot(s, p) * inv;
    if (u < 0 || u > 1) return 2;
    q = tc_v3_cross(s, e1);
    w = tc_v3_dot(d, q) * inv;
    if (w < 0 || u + w > 1) return 2;
    t = tc_v3_dot(e2, q) * inv;
    return t >= 0 && t <= 1 ? t : 2;
}

static tc_vec3 model_point(const tc_mat4 *m, const float *p) {
    const float *a = m->m;
    return tc_v3(a[0] * p[0] + a[4] * p[1] + a[8] * p[2] + a[12], a[1] * p[0] + a[5] * p[1] + a[9] * p[2] + a[13],
                 a[2] * p[0] + a[6] * p[1] + a[10] * p[2] + a[14]);
}

void tcv_mesh_spheres(tc_viewer *v) {
    uint32_t i, k;
    if (v->mesh_sphere || !(v->mesh_sphere = (float *)tc_alloc(sizeof(float) * 4 * (v->mesh_count ? v->mesh_count : 1))))
        return;
    for (i = 0; i < v->mesh_count; i++) {
        const tc_mesh *m = v->meshes[i];
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f}, r = 0, *s = v->mesh_sphere + 4 * i;
        int j;
        for (k = 0; m && k < m->vertex_count; k++)
            for (j = 0; j < 3; j++) lo[j] = fminf(lo[j], m->vertices[k].position[j]), hi[j] = fmaxf(hi[j], m->vertices[k].position[j]);
        for (j = 0; j < 3; j++) s[j] = m && m->vertex_count ? (lo[j] + hi[j]) / 2 : 0;
        for (k = 0; m && k < m->vertex_count; k++) {
            const float *q = m->vertices[k].position;
            float dx = q[0] - s[0], dy = q[1] - s[1], dz = q[2] - s[2];
            r = fmaxf(r, dx * dx + dy * dy + dz * dz);
        }
        s[3] = sqrtf(r);
    }
    /* which perso each part belongs to (its index + 1; 0: not a perso's): the sight test takes a perso's parts as one */
    if ((v->mesh_perso = (uint16_t *)tc_calloc(v->mesh_count ? v->mesh_count : 1, sizeof(uint16_t))) != NULL) {
        uint32_t first = v->perso_first;
        for (i = 0; i < v->level->perso_count && i < 0xFFFFu; first += v->level->persos[i].part_count, i++)
            for (k = 0; k < v->level->persos[i].part_count && first + k < v->mesh_count; k++)
                v->mesh_perso[first + k] = (uint16_t)(i + 1);
    }
}

#define SIGHT_FAR 30.0f      /* how long the rays are that find where a perso ends (Ed inside it, or beside it) */

#define SIGHT_SPANS 32       /* persos on one ray, at most (more: the nearest are not sure to be among them) */

#define SIGHT_ROOM 0.85f     /* a gap between two solids the eye fits in: twice the camera's radius and a little */

/* Port (2026-11-21, docs/CAMERA.md "Persos at Ed"): the eye stopped in front of a perso this near Ed's head (the
 * camera's radius in) would be in Ed (TC_CAM_HIDE_DISTANCE): the camera went into his head and the watchdog spun round
 * whenever he talked to someone, walked into a perso without collision or stood beside a pickup. Such a perso is passed
 * instead (the eye goes beyond it), and the eye is never brought in nearer than this for one. */
#define SIGHT_PASS 1.2f

/* Whether a draw is one the camera's perso tests see: a perso's part (not Ed, statics, pieces), nothing see-through
 * (sprites, water, blended ones: smoke, glass), not one they are told to leave out. */
static bool sight_draw(const tc_viewer *v, const tc_view_draw *dr) {
    if (dr->mesh < v->perso_first || dr->mesh >= v->ed_first) return false;
    if (dr->flags & (TC_FLAG_BILLBOARD | TC_FLAG_WATER | TC_FLAG_TRANSPARENT | TC_FLAG_AFTERIMAGE)) return false;
    if (v->game && tcx_sight_skips(v->game->custom, dr->mesh)) return false;
    return !(dr->mesh >= v->sight_skip_lo && dr->mesh < v->sight_skip_hi);
}

/* A drawn part's bounding sphere in the world: centre, radius. */
static float draw_sphere(const tc_viewer *v, const tc_view_draw *dr, tc_vec3 *centre) {
    const float *s = v->mesh_sphere + 4 * dr->mesh;
    float scale = fmaxf(tc_v3_length(tc_v3(dr->model.m[0], dr->model.m[1], dr->model.m[2])),
                        fmaxf(tc_v3_length(tc_v3(dr->model.m[4], dr->model.m[5], dr->model.m[6])),
                              tc_v3_length(tc_v3(dr->model.m[8], dr->model.m[9], dr->model.m[10]))));
    *centre = model_point(&dr->model, s);
    return s[3] * scale;
}

/* Where one drawn perso meets a ray: its first and last crossing (shares of the ray) and how many there are. A perso's
 * parts are open shells that close together, so they are counted as one. */
typedef struct sight_span { uint32_t perso, count; float first, last; } sight_span;

/* The span of `perso` among the *n in spans: a new one while there is room (*n grows), else NULL. */
static sight_span *span_of(sight_span *spans, uint32_t *n, uint32_t cap, uint32_t perso, float t) {
    uint32_t j;
    for (j = 0; j < *n; j++)
        if (spans[j].perso == perso) return &spans[j];
    if (*n == cap) return NULL;
    spans[*n].perso = perso;
    spans[*n].count = 0;
    spans[*n].first = spans[*n].last = t;
    return &spans[(*n)++];
}

/* The drawn persos' crossings of the ray from + d x t, t in 0..1, one span per perso (at most cap; only: that perso
 * alone, its index + 1, or 0 for all). Returns the spans filled. */
static uint32_t perso_spans(const tc_viewer *v, tc_vec3 from, tc_vec3 d, uint32_t only, sight_span *spans, uint32_t cap) {
    float len2 = tc_v3_dot(d, d);
    uint32_t i, k, n = 0;
    for (i = 0; i < v->draw_count; i++) {
        const tc_view_draw *dr = &v->draws[i];
        const tc_mesh *m;
        sight_span *sp;
        uint32_t perso;
        tc_vec3 c, rel;
        float r, along;
        if (!sight_draw(v, dr) || !(perso = v->mesh_perso[dr->mesh]) || (only && perso != only)) continue;
        r = draw_sphere(v, dr, &c);
        rel = tc_v3_sub(c, from);
        along = fmaxf(0, fminf(1, tc_v3_dot(rel, d) / len2));
        if (tc_v3_length(tc_v3_sub(rel, tc_v3_scale(d, along))) > r) continue; /* the ray misses its sphere */
        m = v->meshes[dr->mesh];
        TC_PROF_COUNT(TC_PC_SIGHT_TRIS, dr->index_count / 3);
        for (k = dr->first_index; k + 2 < dr->first_index + dr->index_count && k + 2 < m->index_count; k += 3) {
            float t = segment_tri_t(from, d, model_point(&dr->model, m->vertices[m->indices[k]].position),
                                    model_point(&dr->model, m->vertices[m->indices[k + 1]].position),
                                    model_point(&dr->model, m->vertices[m->indices[k + 2]].position));
            if (t > 1 || !(sp = span_of(spans, &n, cap, perso, t))) continue;
            sp->count++;
            sp->first = fminf(sp->first, t);
            sp->last = fmaxf(sp->last, t);
        }
    }
    return n;
}

/* Whether `from` is inside the perso of span s (crossed an odd number of times along the ray): two more rays from it must
 * agree, as a sheet is crossed once too. */
static bool sight_inside(const tc_viewer *v, tc_vec3 from, const sight_span *s) {
    static const float other[2][3] = {{0.9f, -0.37f, 0.22f}, {-0.41f, 0.88f, -0.24f}};
    int r;
    if (!(s->count & 1)) return false;
    for (r = 0; r < 2; r++) {
        sight_span o;
        tc_vec3 d = tc_v3(other[r][0] * SIGHT_FAR, other[r][1] * SIGHT_FAR, other[r][2] * SIGHT_FAR);
        if (perso_spans(v, from, d, s->perso, &o, 1) == 0 || !(o.count & 1)) return false;
    }
    return true;
}

/* How near the drawn persos' surfaces come to point p (Ed's excluded), up to `within`: the camera's near plane needs its
 * radius clear all round, not only along the line the sight ray follows (a slanted surface beside the eye). */
static float perso_clearance(const tc_viewer *v, tc_vec3 p, float within) {
    float best = within;
    uint32_t i, k;
    for (i = 0; i < v->draw_count; i++) {
        const tc_view_draw *dr = &v->draws[i];
        const tc_mesh *m;
        tc_vec3 c;
        float r;
        if (!sight_draw(v, dr)) continue;
        r = draw_sphere(v, dr, &c);
        if (tc_v3_distance(c, p) > r + best) continue;
        m = v->meshes[dr->mesh];
        for (k = dr->first_index; k + 2 < dr->first_index + dr->index_count && k + 2 < m->index_count; k += 3) {
            tc_vec3 a = model_point(&dr->model, m->vertices[m->indices[k]].position);
            tc_vec3 b = model_point(&dr->model, m->vertices[m->indices[k + 1]].position);
            tc_vec3 q = model_point(&dr->model, m->vertices[m->indices[k + 2]].position);
            float d = tc_v3_distance(tc_closest_point_on_triangle(a, b, q, p), p);
            if (d < best) best = d;
        }
    }
    return best;
}

#define SIGHT_STEP 0.1f      /* how far in at a time the eye comes while a perso's surface is within its radius */

/* Whether the eye at p has its radius clear of the drawn persos (its near plane in none of them). */
static bool eye_clear(const tc_viewer *v, tc_vec3 p) { return perso_clearance(v, p, TC_CAM_RADIUS) >= TC_CAM_RADIUS * 0.9f; }

/* tc_cam_sight_fn over the persos as drawn last frame: the nearest one met, as the exe's ray (FUN_004a3920), but each
 * perso as a whole along a long ray (where it starts and ends). Port (docs/CAMERA.md "Persos at Ed"): one at Ed
 * (SIGHT_PASS), round his head (inside it: a cast actor he does not collide with, which he can walk into), or one the eye
 * cannot sit clear of before SIGHT_PASS, is passed: *inside where the last of those ends, when the eye has room beyond
 * it before the next; without the room they are left out (Ed in them hides; the eye does not go into him). */
static float camera_sight(void *user, tc_vec3 from, tc_vec3 to, float *inside) {
    double prof = TC_PROF_BEGIN();
    float r = camera_sight_test((tc_viewer *)user, from, to, inside);
    TC_PROF_END(TC_PZ_SIGHT, prof);
    return r;
}

static float camera_sight_test(tc_viewer *v, tc_vec3 from, tc_vec3 to, float *inside) {
    tc_vec3 d = tc_v3_sub(to, from), dir;
    float len2 = tc_v3_dot(d, d), len, far_len;
    sight_span spans[SIGHT_SPANS];
    bool passed[SIGHT_SPANS];
    uint32_t n, k;
    *inside = 0;
    if (len2 < 1e-10f || !v->draws) return 1;
    tcv_mesh_spheres(v);
    if (!v->mesh_sphere || !v->mesh_perso) return 1;
    len = sqrtf(len2);
    dir = tc_v3_scale(d, 1 / len);
    far_len = fmaxf(len, SIGHT_FAR);
    n = perso_spans(v, from, tc_v3_scale(d, far_len / len), 0, spans, SIGHT_SPANS);
    for (k = 0; k < n; k++) {
        float first = spans[k].first * far_len;
        passed[k] = first < len && (first - TC_CAM_RADIUS < SIGHT_PASS || sight_inside(v, from, &spans[k]));
    }
    for (;;) { /* each round passes one more perso, at most */
        float block = INFINITY, end = 0, at, dist, low;
        int blocker = -1;
        for (k = 0; k < n; k++) {
            float first = spans[k].first * far_len;
            if (first >= len) continue; /* beyond the eye */
            if (passed[k]) end = fmaxf(end, spans[k].last * far_len);
            else if (first < block) block = first, blocker = (int)k;
        }
        if (end > 0 && end + SIGHT_ROOM > fminf(block, len)) end = 0; /* no room beyond them within reach: left out */
        /* where the eye would be (its radius short of what the ray met), a surface beside it within the radius: in
         * towards the pivot until clear (a slanted shoulder, a sleeve; docs/BUGS.md "Camera Inside Persos"), never nearer
         * than a passed perso's end or SIGHT_PASS */
        at = fminf(block, len), low = fmaxf(end + SIGHT_STEP, SIGHT_PASS);
        for (dist = at; dist - TC_CAM_RADIUS > low && !eye_clear(v, tc_v3_add(from, tc_v3_scale(dir, dist - TC_CAM_RADIUS)));)
            dist -= SIGHT_STEP;
        if (dist - TC_CAM_RADIUS <= low) { /* nowhere clear before the floor */
            if (blocker >= 0) {
                passed[blocker] = true; /* the perso in the way is as near as one at Ed: passed too */
                continue;
            }
            dist = at; /* only persos beside the line: the eye where it was, not in towards Ed */
        }
        *inside = end;
        return dist < len ? dist / len : 1;
    }
}

/* The director's shot (tc_viewer.director): camera mode 6 on a target, from the cast's scripts (tc_ai_globals). fresh:
 * Jump, Action or Shoot pressed this frame (ends it: port choice). Returns whether the shot is on. */
static bool update_director(tc_viewer *v, bool fresh) {
    tc_game *p = v->game;
    const tc_ai_globals *g;
    tc_vec3 target, d;
    bool want;
    if (!p->has_cast) return v->director = false;
    g = &p->cast.globals;
    if (g->cam_serial != v->director_serial) { /* a new camera write: the scripts direct again */
        v->director_serial = g->cam_serial;
        v->director_released = false;
    }
    want = g->cam_mode == 6 && g->cam_target != 0 && !v->director_released &&
           tc_cast_drawn_position(&p->cast, g->cam_target, p->tick_time / TC_ED_AI_TICK, &target);
    if (want && v->director && fresh) {
        want = false;
        v->director_released = true;
    }
    if (want && !v->director) { /* mode 6 stays where the camera is: in the level data, before it has moved */
        v->director = true;
        v->director_saved_fov = v->camera.vertical_fov;
        if (!g->cam_perso || !tc_cast_placed_position(&p->cast, g->cam_perso, &v->director_eye))
            v->director_eye = v->camera.position;
    } else if (!want && v->director) {
        v->director = false;
        v->camera.vertical_fov = v->director_saved_fov;
        v->cam.placed = false; /* the follow, placed afresh behind Ed */
    }
    if (!v->director) return false;
    if (g->cam_focal > 0) v->camera.vertical_fov = tc_camera_vfov_from_hfov_43(g->cam_focal);
    v->camera.position = v->director_eye;
    d = tc_v3_sub(target, v->director_eye);
    if (tc_v3_length(d) > 1e-4f) {
        v->camera.yaw = atan2f(d.x, d.y);
        v->camera.pitch = atan2f(d.z, sqrtf(d.x * d.x + d.y * d.y));
    }
    return true;
}

bool tc_viewer_directed(const tc_viewer *v) { return v->director; }

float tc_viewer_tick_fraction(const tc_viewer *v) {
    return v->game ? fminf(1, fmaxf(0, v->game->tick_time / TC_ED_AI_TICK)) : 1;
}

/* The camera's dsgvar k as Ed's copy holds it (the cast's directors and characters write it there), 0 / false none. A
 * value that is not a number (what a primitive the port does not model returns: cavedoc's ruby lifts once took their
 * shot's elevation from such a FUNC, and the follow kept it for good) counts as none. */
static float cam_f(const tc_ed_ai *e, uint32_t k) {
    float x = tc_ai_other_dsgvar_float(&e->ai, (uint32_t)e->camera, k);
    return isfinite(x) ? x : 0;
}
static bool cam_v(const tc_ed_ai *e, uint32_t k, tc_vec3 *out) {
    return tc_ai_other_dsgvar_vec(&e->ai, (uint32_t)e->camera, k, out) && isfinite(out->x) && isfinite(out->y) &&
           isfinite(out->z);
}

/* Ed as the directed shots aim at him: his origin as drawn, and the aim height (the follow's record +0x24 offset, which
 * B8 keeps; B22 clears it: the rail aims at his origin). */
static tc_vec3 ed_drawn(const tc_viewer *v) { return tcv_main_drawn(v); }

tc_vec3 tcv_main_drawn(const tc_viewer *v) {
    const tc_game *p = v->game;
    const tc_cast_actor *a = tc_game_main(p).actor; /* a chameleon holds the player */
    tc_vec3 out;
    if (a && tc_cast_drawn_position(&p->cast, a->entry->id, p->tick_time / TC_ED_AI_TICK, &out)) return out;
    return p->use_ai ? tc_v3(v->ed_pose.m[12], v->ed_pose.m[13], v->ed_pose.m[14]) : p->main.player.position;
}

float tcv_main_drawn_heading(const tc_viewer *v) {
    const tc_game *p = v->game;
    const tc_cast_actor *a = tc_game_main(p).actor;
    if (a) {
        float t = fminf(1, fmaxf(0, p->tick_time / TC_ED_AI_TICK));
        return a->rot_prev.z + remainderf(a->ai->heading - a->rot_prev.z, 2 * TC_PI) * t;
    }
    return p->main.player.heading;
}

/* Port (the user, 2026-11-16: no zoom blocking): the wheel's zoom and the close-up (5) changed since the eye shot
 * started dolly its eye along the line to the look point, by the same ratio they change the follow's distance. */
#define TC_VIEW_DOLLY_MIN 1.5f       /* the eye no nearer its look point than this by the dolly (the wheel's nearest) */
static float shot_dolly(const tc_viewer *v) {
    float f = v->shot.entry_orbit > 0 ? v->orbit_distance / v->shot.entry_orbit : 1;
    if (v->cam.closeup != v->shot.entry_closeup)
        f *= v->cam.closeup ? TC_CAM_CLOSEUP_DISTANCE / TC_CAM_DISTANCE : TC_CAM_DISTANCE / TC_CAM_CLOSEUP_DISTANCE;
    return fmaxf(0.1f, fminf(10, f));
}

/* The eye of a fixed or rail shot looking at `at`, turned round it by the player's turn (tc_viewer.shot.look_*: yaw as
 * the follow's, rise lifts the eye) and dollied by the zoom (shot_dolly). Port, for a moved eye (2026-11-16, the user:
 * turned round Agent XYZ the camera "clips through and gets stuck between Xyz and the ground"): a perso's look point is
 * its origin, at its feet (feet: another perso of a fixed shot, Ed on the rail), so the eye orbits a pivot raised to the follow's aim height (eased in over the first 0.3 rad
 * of turning: no jump), within the follow's elevations, and kept off the level and the drawn persos by the follow's
 * own test (tc_cam_clearance: the camera's sphere swept, the persos' surfaces). Unturned, the scripts' framing as is. */
#define TC_VIEW_LOOK_EASE 0.3f       /* rad of the player's turn over which the raised pivot comes in */

/* How far the camera's sphere gets from `from` along dir (unit), up to len: the follow's own test (tc_cam_clearance: the
 * sphere swept against the level, the drawn persos' surfaces), the perso the shot looks at left out (its drawn parts,
 * its collision). */
static float shot_clearance(tc_viewer *v, tc_vec3 from, tc_vec3 dir, float len) {
    float reach;
    tc_cam_target t;
    struct tc_obstacle *ob = NULL;
    bool live = false;
    const uint8_t *solid = v->game->world.solid;
    uint32_t prso, first = v->perso_first;
    if (len < 1e-4f) return len;
    memset(&t, 0, sizeof(t));
    t.world = &v->game->world;
    tcv_camera_collide_set(v, &t);
    t.sight = camera_sight;
    t.sight_user = v;
    if (v->shot.look_perso && v->game->has_cast) {
        for (prso = 0; prso < v->level->perso_count; first += v->level->persos[prso].part_count, prso++) {
            const tc_cast_actor *a = tc_cast_actor_of(&v->game->cast, prso);
            if (a && a->entry->id == v->shot.look_perso) {
                v->sight_skip_lo = first;
                v->sight_skip_hi = first + v->level->persos[prso].part_count;
                break;
            }
        }
        if (v->game->world.obstacles && (ob = tc_obstacles_find(v->game->world.obstacles, (uint16_t)v->shot.look_perso)))
            live = ob->live, ob->live = false;
    }
    v->game->world.solid = tc_sectors_camera_solid(&v->level->sectors); /* the camera's (as the follow's) */
    reach = tc_cam_clearance(&t, from, dir, len);
    v->game->world.solid = solid;
    if (ob) ob->live = live;
    v->sight_skip_lo = v->sight_skip_hi = 0;
    return reach;
}

/* The eye of a fixed or rail shot turned by yaw and rise round its pivot, dollied: on its orbit round the pivot, at the
 * scripts' eye's distance times the zoom's, within the follow's elevations. */
static tc_vec3 orbit_eye(tc_vec3 eye, tc_vec3 pivot, float yaw_turn, float rise, float dolly) {
    tc_vec3 rel = tc_v3_sub(eye, pivot);
    float lo = TC_CAM_ELEVATION + TC_CAM_RISE_MIN, hi = TC_CAM_ELEVATION + TC_CAM_RISE_MAX, r = tc_v3_length(rel);
    float yaw = atan2f(-rel.x, -rel.y) + yaw_turn, elevation = atan2f(rel.z, sqrtf(rel.x * rel.x + rel.y * rel.y)), want;
    elevation = fmaxf(fminf(lo, elevation), fminf(fmaxf(hi, elevation), elevation + rise));
    want = r * dolly;
    if (dolly < 1) want = fmaxf(want, fminf(r, TC_VIEW_DOLLY_MIN));
    return tc_v3_add(pivot, tc_v3_scale(tc_v3(-sinf(yaw) * cosf(elevation), -cosf(yaw) * cosf(elevation), sinf(elevation)), want));
}

/* The eye of a fixed or rail shot looking at `at`. Unturned and unzoomed: the scripts' eye as it is (a fixed eye may
 * stand beyond a roof or a booth's wall from what it looks at; the original's never collides). Port (the player's turn
 * and zoom, 2026-11-13 / 16; the user: turned round Agent XYZ the camera "clips through and gets stuck between Xyz and
 * the ground"): the eye orbits a pivot (a perso's feet raised to the follow's aim height, eased in over the first 0.3
 * rad of turning: feet = another perso of a fixed shot, Ed on the rail), within the follow's elevations. Walls as the
 * follow's (2026-11-17, the user: "zooming causes the camera to clip through walls, but simply moving it gets it stuck";
 * wanted: zooming never clips, turning slides along the walls, in as far as it must and back out after): the turn and
 * the zoom are always taken, and the eye stands on their line from the pivot no further than the camera's sphere gets
 * (shot_clearance): pulled in at once, easing back out over TC_CAM_RELEASE_TIME; pulled nearer than TC_VIEW_SLIDE_NEAR
 * (the ground under a low turn, a wall at the pivot's side: it put the eye in Agent XYZ's head) the turn slides up
 * instead (the least rise that clears), and where that does not clear either, the turn stops at the last one that left
 * the room. (Before, a blocked turn went back to
 * the last one that fitted, and a blocked zoom was kept through the wall.) Where the pivot itself has no room (a perso
 * pressed into a wall), the scripts' eye. */
#define TC_VIEW_SLIDE_NEAR 2.0f       /* the eye no nearer its pivot than this by a turn (else it slides up, or stops) */
#define TC_VIEW_SLIDE_STEP 0.05f      /* rad, the slide's steps up (at most 12: 0.6 rad) */

/* The turned eye's line for this yaw and rise, from `safe` (the pivot at its full aim height: the eased-in pivot starts
 * at a perso's feet, on the ground) to the orbit's eye round `pivot`: its direction, the distance wanted, the room. */
static float turned_line(tc_viewer *v, tc_vec3 eye, tc_vec3 pivot, tc_vec3 safe, float yaw, float rise, float dolly,
                         tc_vec3 *dir, float *room) {
    tc_vec3 n = tc_v3_sub(orbit_eye(eye, pivot, yaw, rise, dolly), safe);
    float want = tc_v3_length(n);
    *dir = want > 1e-4f ? tc_v3_scale(n, 1 / want) : tc_v3(0, 0, 1);
    *room = want > 1e-4f ? shot_clearance(v, pivot, *dir, want) : 0;
    return want;
}

static void look_from(tc_viewer *v, tc_vec3 eye, tc_vec3 at, bool feet, float dt) {
    tc_vec3 d = tc_v3_sub(at, eye);
    float len = tc_v3_length(d), dolly = shot_dolly(v);
    if (len > 1e-4f) { /* the rise kept within what shows: no dead travel turning back */
        float lo = TC_CAM_ELEVATION + TC_CAM_RISE_MIN, hi = TC_CAM_ELEVATION + TC_CAM_RISE_MAX;
        float elevation = atan2f(-d.z, sqrtf(d.x * d.x + d.y * d.y));
        v->shot.look_rise = fmaxf(fminf(lo, elevation) - elevation, fminf(fmaxf(hi, elevation) - elevation, v->shot.look_rise));
    }
    if (len > 1e-4f && (v->shot.look_yaw != 0 || v->shot.look_rise != 0 || dolly != 1)) {
        float turned = fabsf(v->shot.look_yaw) + fabsf(v->shot.look_rise), want, room, pull;
        tc_vec3 pivot = tc_v3_add(at, tc_v3(0, 0, feet ? TC_CAM_AIM_HEIGHT * fminf(1, turned / TC_VIEW_LOOK_EASE) : 0)), dir;
        tc_vec3 safe = tc_v3_add(at, tc_v3(0, 0, feet ? TC_CAM_AIM_HEIGHT : 0));
        bool fits;
        want = turned_line(v, eye, pivot, safe, v->shot.look_yaw, v->shot.look_rise, dolly, &dir, &room);
        fits = room >= fminf(want, TC_VIEW_SLIDE_NEAR);
        if (!fits) { /* the ground under a low turn, a wall at the pivot's side: up along it ... */
            float rise = v->shot.look_rise, r2, w2;
            tc_vec3 d2;
            int k;
            for (k = 1; k <= 12 && !fits; k++) {
                rise += TC_VIEW_SLIDE_STEP;
                w2 = turned_line(v, eye, pivot, safe, v->shot.look_yaw, rise, dolly, &d2, &r2);
                if (r2 >= fminf(w2, TC_VIEW_SLIDE_NEAR)) v->shot.look_rise = rise, want = w2, dir = d2, room = r2, fits = true;
                else if (asinf(fmaxf(-1, fminf(1, d2.z))) >= TC_CAM_ELEVATION + TC_CAM_RISE_MAX - 1e-3f) break;
            }
        }
        if (!fits && v->shot.good_fits &&
            (v->shot.good_yaw != v->shot.look_yaw || v->shot.good_rise != v->shot.look_rise)) {
            /* ... else the turn stops at the last that left room (into it the eye would sit in the perso's head) */
            v->shot.look_yaw = v->shot.good_yaw, v->shot.look_rise = v->shot.good_rise;
            want = turned_line(v, eye, pivot, safe, v->shot.look_yaw, v->shot.look_rise, dolly, &dir, &room);
            room = fmaxf(room, fminf(want, TC_VIEW_SLIDE_NEAR)); /* it had the room a moment ago (the perso moves) */
        } else if (!fits) /* none left room yet (the scripts' own eye stands beyond a wall, as the original's may): the
                           * turn goes on, the eye kept TC_VIEW_SLIDE_NEAR out, until it finds room */
            room = fmaxf(room, fminf(want, TC_VIEW_SLIDE_NEAR));
        if (fits) v->shot.good_yaw = v->shot.look_yaw, v->shot.good_rise = v->shot.look_rise, v->shot.good_fits = true;
        if (want > 1e-4f && (v->shot.look_yaw != 0 || v->shot.look_rise != 0 || dolly != 1)) {
            pull = want - fminf(room, want);
            if (!v->shot.has_cur || pull > v->shot.pull) v->shot.pull = pull;      /* blocked: in at once */
            else v->shot.pull += (pull - v->shot.pull) * (dt > 0 ? 1 - expf(-dt / TC_CAM_RELEASE_TIME) : 0); /* out, gently */
            /* never more than leaves the room it was given (an older pull easing out under a turn that changed) */
            v->shot.pull = fminf(fmaxf(v->shot.pull, 0), want - fminf(room, fminf(want, TC_VIEW_SLIDE_NEAR)));
            eye = tc_v3_add(safe, tc_v3_scale(dir, want - v->shot.pull));
            at = pivot;
            d = tc_v3_sub(at, eye);
        } else v->shot.pull = 0; /* back to the scripts' own framing */
    } else v->shot.pull = 0;
    v->shot.cur_eye = eye;
    v->shot.has_cur = true;
    v->camera.position = eye;
    v->cam.hide_target = false; /* away from him: he is drawn */
    if (tc_v3_length(d) > 1e-4f) {
        v->camera.yaw = atan2f(d.x, d.y);
        v->camera.pitch = fmaxf(-TC_CAM_PITCH_LIMIT, fminf(TC_CAM_PITCH_LIMIT, atan2f(d.z, sqrtf(d.x * d.x + d.y * d.y))));
    }
}

/* The camera's target perso (PROC 180 SetCameraTarget, cine +0x10: what B7 / B8 read as dsg5 =
 * Function_Camera_GetTargetCamera), where a fixed shot looks: true when it is Ed (none set, the main actor or his
 * alias), *out his drawn origin + the aim height; else the perso's origin (InPersoContext(dsg5, GetPosition)). The
 * directors point it at what they show (Land's bridge, cock01's fridge, north's flying guard) and back at Ed after. */
static bool shot_target(const tc_viewer *v, int32_t id, tc_vec3 *out) {
    const tc_game *p = v->game;
    if (id != 0 && !tc_cast_is_main_id(&p->cast, id) &&
        tc_cast_drawn_position(&p->cast, id, p->tick_time / TC_ED_AI_TICK, out) && isfinite(out->x) && isfinite(out->y) &&
        isfinite(out->z))
        return false;
    *out = tc_v3_add(ed_drawn(v), tc_v3(0, 0, TC_CAM_AIM_HEIGHT));
    return true;
}

/* A fixed shot as the scripts give it: the camera's shot 6 (its dsgvars) or a camera they placed themselves (the
 * viewer's shot.cine). */
typedef struct fixed_shot {
    tc_vec3 place;
    bool glide;               /* it moves there, else it is put there */
    bool at_perso;            /* looks at `target` (0: Ed), else at `point` */
    int32_t target;
    tc_vec3 point;
    float ease;               /* > 1: 1 / ease of the way to a new point per camera tick; else at once */
} fixed_shot;

static bool fixed_shot_of(const tc_viewer *v, const tc_ed_ai *e, fixed_shot *f) {
    memset(f, 0, sizeof *f);
    if (v->shot.cine.on) {
        f->place = f->point = v->shot.cine.place;
        f->glide = v->shot.cine.glides;
        f->at_perso = true;
        f->target = v->shot.cine.target;
        return true;
    }
    if (!e || e->camera < 0 || !cam_v(e, TC_AI_CAMERA_FIXED_PLACE, &f->place)) return false;
    f->glide = cam_f(e, TC_AI_CAMERA_FIXED_GLIDE) == 1;
    f->at_perso = cam_f(e, TC_AI_CAMERA_FIXED_TARGET) == 1;
    f->target = v->game->has_cast ? v->game->cast.globals.cam_target : 0;
    f->ease = cam_f(e, TC_AI_CAMERA_FIXED_EASE) == 1 ? cam_f(e, TC_AI_CAMERA_FIXED_STEPS) : 0;
    if (!cam_v(e, TC_AI_CAMERA_FIXED_POINT, &f->point)) f->point = f->place;
    return true;
}

/* Whether a fixed shot is a reveal: it looks at a place or at a perso other than Ed. */
static bool fixed_reveal(const tc_viewer *v, const tc_ed_ai *e) {
    fixed_shot f;
    tc_vec3 at;
    return !fixed_shot_of(v, e, &f) || !f.at_perso || !shot_target(v, f.target, &at);
}

/* The fixed shot: the camera's shot 6 (camera reflex 2 -> B8, then B7 every tick; its dsgvars as the scripts that pick it
 * write them, TC_AI_CAMERA_FIXED_*). B8: with dsg89 1 it moves to the place dsg92 (B7's Action_Camera_GoToPosition,
 * META 30: the camera's own mechanics carry it until within 0.1), else it is put there; it looks at its target perso
 * (dsg91 1: shot_target, Ed unless a director pointed it elsewhere) or at the point dsg93, which with dsg95 1 it eases
 * to (dsg2 += (dsg93 - dsg2) / dsg94 per tick). Port: the move to the place (the camera's mechanics' speed not read) is
 * a smoothstep round the look point (its direction, height angle and distance from it eased together: a straight line
 * swung the view round Ed when it passed near him, and an exponential ease started at full speed), taking
 * tc_cine_glide_time for the length of the move. */
static tc_vec3 glide_eye(const tc_viewer *v, tc_vec3 place, tc_vec3 look) {
    tc_vec3 a = tc_v3_sub(v->shot.glide_from, look), b = tc_v3_sub(place, look);
    float u = v->shot.glide_time > 0 ? fminf(1, v->shot.glide_t / v->shot.glide_time) : 1, s = u * u * (3 - 2 * u);
    float ra = tc_v3_length(a), rb = tc_v3_length(b), ha, hb, ya, yb, pa, pb, yaw, pitch, r;
    if (s >= 1) return place;
    if (ra < 0.5f || rb < 0.5f) return tc_v3_add(v->shot.glide_from, tc_v3_scale(tc_v3_sub(place, v->shot.glide_from), s));
    ha = sqrtf(a.x * a.x + a.y * a.y), hb = sqrtf(b.x * b.x + b.y * b.y);
    ya = atan2f(a.x, a.y), yb = atan2f(b.x, b.y), pa = atan2f(a.z, ha), pb = atan2f(b.z, hb);
    yaw = ya + remainderf(yb - ya, 2 * TC_PI) * s;
    pitch = pa + (pb - pa) * s;
    r = ra + (rb - ra) * s;
    return tc_v3_add(look, tc_v3(sinf(yaw) * cosf(pitch) * r, cosf(yaw) * cosf(pitch) * r, sinf(pitch) * r));
}

static bool update_fixed(tc_viewer *v, const tc_ed_ai *e, float dt) {
    fixed_shot f;
    tc_vec3 target;
    if (!fixed_shot_of(v, e, &f)) return false;
    target = f.point;
    v->shot.look_perso = f.at_perso && !shot_target(v, f.target, &target) ? f.target : 0;
    v->shot.glides = f.glide;
    if (!v->shot.on) { /* B8: from where the camera is, or put at the place; the look starts at its point */
        v->shot.glide_from = v->shot.eye = f.glide ? v->camera.position : f.place;
        v->shot.glide_t = 0;
        v->shot.glide_time = tc_cine_glide_time(tc_v3_distance(f.place, v->shot.eye));
        v->shot.look = target;
    }
    if (!f.at_perso && f.ease > 1) /* 1 / ease of the way per camera tick (30 a second) */
        v->shot.look = tc_v3_add(v->shot.look, tc_v3_scale(tc_v3_sub(target, v->shot.look),
                                                             1 - powf(1 - 1 / f.ease, dt * 30)));
    else v->shot.look = target;
    v->shot.glide_t += dt;
    v->shot.eye = f.glide ? glide_eye(v, f.place, v->shot.look) : f.place;
    look_from(v, v->shot.eye, v->shot.look, v->shot.look_perso != 0, dt);
    return true;
}

/* The camera where the scripts' fixed shot puts it, for the cast (tc_viewer_shot.scripts_eye; after the shown camera's
 * update). Port: the shown camera may be the player's (his turn, or his taking it back: scripted_shot), the exe's never
 * is, and the cast's persos wait for it at its place. Ed's own copy stays the shown eye (tc_cast_set_scripts_eye). */
static void update_scripts_eye(tc_viewer *v, int shot, float dt) {
    tc_game *p = v->game;
    tc_viewer_shot *s = &v->shot;
    const tc_ed_ai *e = p->main.has_driver ? &p->main.driver : NULL;
    fixed_shot f;
    tc_vec3 place;
    if (!p->has_cast) return;
    if (!p->use_ai || !e || v->director || shot != TC_CAM_SHOT_FIXED || !fixed_shot_of(v, e, &f)) {
        s->scripts_on = false;
        tc_cast_set_scripts_eye(&p->cast, false, tc_v3(0, 0, 0));
        return;
    }
    place = f.place;
    if (!s->scripts_on || tc_v3_distance(place, s->scripts_place) > 1e-3f) { /* a new place: from where it was */
        s->scripts_from = s->scripts_on ? s->scripts_eye : v->camera.position;
        s->scripts_place = place;
        s->scripts_t = 0;
        s->scripts_time = tc_cine_glide_time(tc_v3_distance(place, s->scripts_from));
        s->scripts_on = true;
    }
    if (s->on) { /* shown (update_fixed): its own eye; were it taken back now, the rest of the way from here */
        s->scripts_eye = s->scripts_from = s->eye;
        s->scripts_t = 0;
        s->scripts_time = tc_cine_glide_time(tc_v3_distance(place, s->eye));
    } else if (!f.glide) s->scripts_eye = place;
    else { /* the glide's timing and smoothstep (update_fixed), along the straight line */
        float u, k;
        if (!v->paused) s->scripts_t += dt;
        u = s->scripts_time > 0 ? fminf(1, s->scripts_t / s->scripts_time) : 1;
        k = u * u * (3 - 2 * u);
        s->scripts_eye = tc_v3_add(s->scripts_from, tc_v3_scale(tc_v3_sub(place, s->scripts_from), k));
    }
    tc_cast_set_scripts_eye(&p->cast, true, s->scripts_eye);
}

/* The rail: shot 4 (camera B22 -> B21). The eye on the segment dsg82 -> dsg83 at Ed's place along it (his origin
 * projected, held within the ends, plus dsg85 of its length), eased there by dsg84 (at most 10: (1.95 - 0.15 dsg84) / 9
 * of the way per tick; 0: at once), mode 3: looking at him. A segment of no length ends the shot (B21: dsg39 := 0). */
static bool update_rail(tc_viewer *v, const tc_ed_ai *e, float dt) {
    tc_vec3 a, b, ab, ed = ed_drawn(v), point;
    float len2, s, smooth;
    if (!cam_v(e, 82, &a) || !cam_v(e, 83, &b)) return false;
    ab = tc_v3_sub(b, a);
    len2 = tc_v3_dot(ab, ab);
    if (len2 <= 0) return false;
    s = tc_v3_dot(tc_v3_sub(ed, a), ab) / len2;
    s = fminf(1, fmaxf(0, s)) + cam_f(e, 85);
    point = tc_v3_add(a, tc_v3_scale(ab, s));
    smooth = fminf(10, cam_f(e, 84));
    if (!v->shot.on) v->shot.eye = smooth != 0 ? v->camera.position : point;
    if (smooth != 0) {
        float k = (1.95f - 0.15f * smooth) / 9;
        k = k <= 0 ? 0 : k >= 1 ? 1 : 1 - powf(1 - k, dt * 30);
        v->shot.eye = tc_v3_add(v->shot.eye, tc_v3_scale(tc_v3_sub(point, v->shot.eye), k));
    } else v->shot.eye = point;
    look_from(v, v->shot.eye, ed, true, dt);
    return true;
}

/* The directors' follows, shots 2, 7 and 8 (tc_cam_target.shot_*): 2 (camera B5 -> B28) the follow at the base distance
 * (dsg76 + dsg77) / 2 and the camera's elevation dsg78; 7 (B10 -> B9) and 8 (B20 -> B19) at dsg102 (at least 1.6) and
 * elevation dsg103, the camera on the side of Ed the direction dsg106 gives (SetCameraPivotOffset op 100: FUN_004a1310
 * takes -it for his front): 7 the director's dsg100, turned round at the start when dsg104 is 1 and Ed faces along it;
 * 8 dsg100 while Ed faces along dsg107, its mirror in dsg107 (dsg108) while he faces against it, each switch after
 * 600 ms of facing the other way (the camera's flag word 2 not read: its 600 ms default). */
static void director_follow(tc_viewer *v, const tc_ed_ai *e, int shot, tc_cam_target *t, float dt) {
    tc_vec3 dir, facing = tc_v3(sinf(v->game->main.player.heading), -cosf(v->game->main.player.heading), 0);
    if (shot == TC_CAM_SHOT_NEAR) {
        float lo = cam_f(e, 76), hi = cam_f(e, 77);
        if (lo + hi <= 0) return;
        t->shot_distance = (lo + hi) / 2;
        t->shot_elevation = cam_f(e, 78);
        return;
    }
    if (!cam_v(e, 100, &dir)) return;
    dir.z = 0;
    if (tc_v3_length(dir) < 1e-4f) return;
    dir = tc_v3_normalize(dir);
    t->shot_distance = fmaxf(1.6f, cam_f(e, 102));
    t->shot_elevation = cam_f(e, 103);
    if (shot == TC_CAM_SHOT_AXIS) {
        if (!v->shot.on) v->shot.axis_flip = cam_f(e, 104) == 1 && facing.x * dir.x + facing.y * dir.y > 0;
        if (v->shot.axis_flip) dir = tc_v3_scale(dir, -1);
    } else { /* the mirror */
        tc_vec3 m;
        float along;
        if (!cam_v(e, 107, &m)) m = tc_v3(0, 0, 0);
        along = facing.x * m.x + facing.y * m.y;
        if (!v->shot.on) { /* B20: its state by the way he faces now, its clock from now */
            v->shot.mirror_state = along >= 0;
            v->shot.mirror_since = 0;
        }
        if ((v->shot.mirror_state == 0 && along >= 0) || (v->shot.mirror_state == 1 && along < 0)) v->shot.mirror_since = 0;
        else if ((v->shot.mirror_since += dt) >= 0.6f) {
            v->shot.mirror_state = !v->shot.mirror_state;
            v->shot.mirror_since = 0;
        }
        if (v->shot.mirror_state) { /* dsg108: dsg100 mirrored in dsg107 (B20's formula) */
            tc_vec3 r = tc_v3(dir.x * m.y * m.y - 2 * dir.y * m.x * m.y - dir.x * m.x * m.x,
                              dir.y * m.x * m.x - 2 * dir.x * m.x * m.y - dir.y * m.y * m.y, 0);
            if (tc_v3_length(r) > 1e-4f) dir = tc_v3_normalize(r);
        }
    }
    t->shot_axis = true;
    t->shot_yaw = atan2f(-dir.x, -dir.y) + v->shot.look_yaw; /* the camera at Ed + dir: looking along -dir; the player's
                                                               * turn kept on top */
}

/* ---- the cameras the scripts drive themselves (tc_cine.h) ---- */

/* Whether the level's cast drives the cameras itself: it has cameras standing in it (the Special Edition's). Elsewhere the
 * main camera's target is read by the fix camera's own script, whose shots say when it matters (retail Transit's and
 * cavedoc's scripts leave it on somebody for 12 to 16 s while the camera follows Ed). */
static bool cast_drives_cameras(const tc_level *l) {
    uint32_t i;
    for (i = 0; i < l->cast.count; i++)
        if (l->cast.entries[i].flags2 & TC_CAST2_CAMERA) return true;
    return false;
}

/* The place to follow the perso `target` from (port: the exe's follow turns behind him; this keeps the side of him the
 * camera came from, at the follow's distance and elevation, nearer when something is in the way). False: he is not
 * there. */
#define TC_VIEW_OTHER_TIME 0.4f      /* s: the distance's easing */
static bool follow_other(tc_viewer *v, int32_t target, float dt, tc_vec3 *place) {
    const tc_game *p = v->game;
    tc_viewer_shot *s = &v->shot;
    tc_vec3 at, aim, dir;
    float clear;
    if (!tc_cast_drawn_position(&p->cast, target, p->tick_time / TC_ED_AI_TICK, &at)) return false;
    aim = tc_v3_add(at, tc_v3(0, 0, TC_CAM_AIM_HEIGHT));
    if (s->other != target) {
        dir = tc_v3_sub(v->camera.position, at);
        dir.z = 0;
        dir = tc_v3_length(dir) > 1e-3f ? tc_v3_normalize(dir) : tc_v3(0, -1, 0);
        s->other_dir = tc_v3(dir.x * cosf(TC_CAM_ELEVATION), dir.y * cosf(TC_CAM_ELEVATION), sinf(TC_CAM_ELEVATION));
    }
    clear = shot_clearance(v, aim, s->other_dir, TC_CAM_DISTANCE);
    if (s->other != target) s->other_distance = clear;
    else s->other_distance += (clear - s->other_distance) * (1 - expf(-dt / TC_VIEW_OTHER_TIME));
    s->other = target;
    *place = tc_v3_add(aim, tc_v3_scale(s->other_dir, s->other_distance));
    return true;
}

/* What they ask for, as the shot of the fix camera it comes to (v->shot.cine filled), or `shot` as it was:
 *   - the view given to another camera, or the main one told to stay: the fixed shot, at its place, on its target (a
 *     reveal when that is not Ed, else a framing the player may override);
 *   - a follow of Ed, whichever camera does it: the play camera's own;
 *   - a follow of another perso: the fixed shot, from where that camera stands, or for the main one from where it would
 *     follow him (follow_other: Land's opening shows the guards who drop in), unless a director's own shot is on;
 *   - Ed and the guard he fights (mode 5): the follow on an axis.
 * The main camera's mode 6 is the director's (update_director). */
static int cine_shot(tc_viewer *v, int shot, float dt) {
    const tc_game *p = v->game;
    struct tc_viewer_cine_shot *s = &v->shot.cine;
    const tc_ai_globals *g;
    const tc_cine_camera *cam, *shown;
    bool main_target;
    memset(s, 0, sizeof *s);
    if (!p->has_cast || !p->main.has_driver) return shot;
    g = &p->cast.globals;
    shown = tc_cast_shown_camera(&p->cast);
    cam = shown ? shown : &g->cine.main_camera;
    s->target = shown ? cam->target : g->cam_target;
    s->sig = tc_v3((float)g->cine.owner, (float)g->cine.owner_serial, (float)cam->serial);
    main_target = s->target == 0 || tc_cast_is_main_id(&p->cast, s->target);
    if (!shown && cam->mode == TC_CINE_WATCH) return shot;
    if (tc_cine_pairs(cam)) {
        s->on = s->pair = true;
        return TC_CAM_SHOT_AXIS;
    }
    if (!tc_cine_stays(&g->cine, cam) && (!shown || main_target)) {
        bool director = shot == TC_CAM_SHOT_FIXED || shot == TC_CAM_SHOT_RAIL || shot == TC_CAM_SHOT_NEAR ||
                        shot == TC_CAM_SHOT_AXIS || shot == TC_CAM_SHOT_MIRROR;
        if (main_target || director || !cast_drives_cameras(v->level) || !follow_other(v, s->target, dt, &s->place)) {
            v->shot.other = 0;
            return shot;
        }
        s->sig = tc_v3((float)s->target, -1, 0);
        s->on = s->glides = true;
        return TC_CAM_SHOT_FIXED;
    }
    v->shot.other = 0;
    s->glides = cam->placed && cam->glides;
    if (cam->placed) s->place = cam->place;
    else if (!shown || !tc_cast_drawn_position(&p->cast, g->cine.owner, p->tick_time / TC_ED_AI_TICK, &s->place))
        return shot;
    s->on = true;
    return TC_CAM_SHOT_FIXED;
}

/* Mode 5 (tc_cine_pair_view): the follow's pivot moved off Ed towards the other, its axis from the side the scripts give,
 * its distance to hold them both. Blocked that way (a wall, or the gap too narrow for half of it), the plain follow, as
 * the exe's does (FUN_004a6fe0), for a while at least: not back and forth while they circle. */
#define TC_VIEW_PAIR_TIME 0.4f       /* s: the pivot's easing between Ed and the pair's look point */
#define TC_VIEW_PAIR_CLEAR 0.5f      /* of the distance that must be free ... */
#define TC_VIEW_PAIR_BLOCKED 1.5f    /* ... else the plain follow for these s */
static void pair_follow(tc_viewer *v, tc_cam_target *t, float dt) {
    const tc_game *p = v->game;
    const tc_cine_camera *shown = tc_cast_shown_camera(&p->cast);
    const tc_cine_camera *cam = shown ? shown : &p->cast.globals.cine.main_camera;
    tc_vec3 aim = tc_v3(0, 0, TC_CAM_AIM_HEIGHT), ed = tc_v3_add(ed_drawn(v), aim), other, look, dir;
    float distance, ease = 1 - expf(-dt / TC_VIEW_PAIR_TIME);
    v->shot.pair_blocked = fmaxf(0, v->shot.pair_blocked - dt);
    if (v->cam.first_person || v->shot.overridden ||
        !tc_cast_drawn_position(&p->cast, cam->second, p->tick_time / TC_ED_AI_TICK, &other)) return;
    other = tc_v3_add(other, aim);
    if (!tc_cine_pair_view(cam, ed, other, TC_CAMERA_HFOV_43, &look, &dir, &distance)) return;
    if (shot_clearance(v, look, dir, distance) < TC_VIEW_PAIR_CLEAR * distance) v->shot.pair_blocked = TC_VIEW_PAIR_BLOCKED;
    if (v->shot.pair_blocked > 0) return;
    v->shot.pair_shift = tc_v3_add(v->shot.pair_shift, tc_v3_scale(tc_v3_sub(look, ed), ease)); /* against its decay */
    t->shot_distance = distance;
    t->shot_elevation = TC_CAM_ELEVATION;
    t->shot_axis = true;
    t->shot_yaw = atan2f(-dir.x, -dir.y) + v->shot.look_yaw;
}

/* The player and the directors (port; the user, 2026-11-16: "don't let custom camera scripts take over if the user has
 * already moved the camera"; docs/CAMERA.md "Player and directors"). The original locked the player's camera keys in
 * every one of these shots (camera B5, B8, B10, B20, B22 set dsg8 = 1); here they are hints the player can override:
 *   - a directed stretch: from a director's shot (2, 4, 6, 7, 8) until none has been on for TC_VIEW_STRETCH_GAP (the
 *     directors hand over from one to the next as Ed walks on: cavedoc's cliffs, cock01's fridge);
 *   - the player holds the camera once he turns it (TC_VIEW_TURN_MIN: not a nudge) during one of its framings, takes a
 *     fixed or rail eye back (a fresh Jump, Action or Shoot), or turned it less than TC_VIEW_OWN_RECENT before a
 *     framing began; until the stretch ends or he leaves the camera alone for TC_VIEW_HOLD_IDLE. Then the framings (the follows' axis, the rail, a fixed shot looking at Ed) don't take it: the
 *     follows keep their distance and elevation, the turning is his. The reveals (a fixed shot looking at a place or
 *     another perso: shot_target) still take the camera: they show what a switch did;
 *   - recentre (X, middle button, L2) gives the camera back to the scripts: onto the axis, back into the framing. */
#define TC_VIEW_OWN_RECENT 1.5f     /* s: turned this recently when a framing begins, the camera stays his */
#define TC_VIEW_STRETCH_GAP 1.0f    /* s without a director's shot that end the stretch (and the player's hold) */
#define TC_VIEW_HOLD_IDLE 4.0f      /* s of the camera left alone after which the framing comes back (eased: the axis's
                                       critically damped turn, an eye's transition) */
#define TC_VIEW_TURN_MIN 0.08f      /* rad turned within about TC_VIEW_TURN_TIME for it to count as turning (a mouse's
                                       nudge or a stick's drift does not take the camera) */
#define TC_VIEW_TURN_TIME 0.3f

/* The scripted shots (2, 4, 6, 7, 8: the cast's directors and characters; docs/CAMERA.md "The directors' shots"). Port
 * (the user, 2026-11-13): the player turns the shot's camera (tc_viewer.shot.look_*: the eye round its look point, a
 * follow's direction), and takes it back from the shots that do not follow Ed (4, 6) with a fresh Jump, Action or
 * Shoot, until the scripts pick another shot or place; with the player's hold above. Returns whether the eye is the
 * shot's (4, 6); a follow (2, 7, 8) fills t. */
static bool scripted_shot(tc_viewer *v, int shot, tc_cam_target *t, float dt, bool fresh) {
    const tc_game *p = v->game;
    const tc_ed_ai *e = p->main.has_driver ? &p->main.driver : NULL;
    bool eye = shot == TC_CAM_SHOT_FIXED || shot == TC_CAM_SHOT_RAIL;
    bool follow = shot == TC_CAM_SHOT_NEAR || shot == TC_CAM_SHOT_AXIS || shot == TC_CAM_SHOT_MIRROR;
    bool directing = e && (e->camera >= 0 || v->shot.cine.on) && (eye || follow);
    bool turned;
    bool reveal;
    tc_vec3 sig = tc_v3(0, 0, 0);
    bool on = false;
    /* the player turning: how much he turned lately (a decaying sum), over TC_VIEW_TURN_MIN */
    v->shot.turn_sum = v->shot.turn_sum * (dt > 0 ? expf(-dt / TC_VIEW_TURN_TIME) : 1) + fabsf(v->look_yaw_frame) +
                       fabsf(v->look_rise_frame);
    turned = v->shot.turn_sum > TC_VIEW_TURN_MIN && (v->look_yaw_frame != 0 || v->look_rise_frame != 0);
    /* the stretch, and whether the player holds the camera in it */
    v->shot.since_look = turned ? 0 : v->shot.since_look + dt;
    if (v->shot.overridden && v->shot.since_look >= TC_VIEW_HOLD_IDLE) { /* left alone: the follows' axis again (an
                                                                      * eye he dismissed stays dismissed: released) */
        v->shot.overridden = false;
        v->shot.look_yaw = v->shot.look_rise = 0;
    }
    if (directing) {
        v->shot.in_stretch = true;
        v->shot.stretch_gap = 0;
    } else if (v->shot.in_stretch && (v->shot.stretch_gap += dt) >= TC_VIEW_STRETCH_GAP)
        v->shot.in_stretch = v->shot.overridden = false;
    if (directing) { /* what the scripts gave: a new one takes the camera again */
        uint32_t k = shot == TC_CAM_SHOT_FIXED ? TC_AI_CAMERA_FIXED_PLACE : shot == TC_CAM_SHOT_RAIL ? 82u
                   : shot == TC_CAM_SHOT_NEAR ? 76u : 100u;
        if (v->shot.cine.on) sig = v->shot.cine.sig;
        else if (!cam_v(e, k, &sig)) sig = tc_v3(cam_f(e, k), shot == TC_CAM_SHOT_NEAR ? cam_f(e, 77) : 0, 0);
    }
    if (shot != v->shot.seen || tc_v3_distance(sig, v->shot.sig) > 1e-3f) {
        v->shot.seen = shot;
        v->shot.sig = sig;
        v->shot.released = false;
        v->shot.look_yaw = v->shot.look_rise = 0;
        v->shot.good_yaw = v->shot.good_rise = v->shot.pull = 0;
        v->shot.good_fits = false;
        v->shot.has_cur = false;
        v->shot.on = false; /* entered afresh */
    }
    reveal = directing && shot == TC_CAM_SHOT_FIXED && fixed_reveal(v, e);
    /* a framing arriving while the player is (or was just) turning the camera: his */
    if (directing && !v->shot.on && !v->shot.released && !reveal && v->shot.since_look < TC_VIEW_OWN_RECENT)
        v->shot.overridden = true;
    if (v->shot.on) { /* the player turns the shot's camera (port); turning a framing makes it his */
        v->shot.look_yaw += v->look_yaw_frame;
        v->shot.look_rise = fmaxf(-1.2f, fminf(1.2f, v->shot.look_rise + v->look_rise_frame));
        if (turned && !(eye && v->shot.reveal)) v->shot.overridden = true;
    }
    if (v->shot.on && eye && fresh) { /* a fresh Jump, Action or Shoot takes it back from a fixed or rail eye */
        v->shot.released = true;
        v->shot.blend_want = true;
        if (!v->shot.reveal) v->shot.overridden = true;
        v->cam.placed = false; /* the follow, placed afresh behind Ed */
    }
    /* a framing eye that is not on yet stays off while the player holds the camera (one already on stays: its turn is
     * the 2026-11-13 orbit) */
    if (eye && !reveal && v->shot.overridden && !v->shot.on) v->shot.released = true;
    if (directing && !v->shot.released) {
        if (eye && !v->shot.on) { /* the zoom it starts from (shot_dolly) */
            v->shot.entry_orbit = v->orbit_distance;
            v->shot.entry_closeup = v->cam.closeup;
        }
        if (shot == TC_CAM_SHOT_FIXED) on = update_fixed(v, e, dt);
        else if (shot == TC_CAM_SHOT_RAIL) on = update_rail(v, e, dt);
        else if (follow) {
            if (v->shot.cine.on) pair_follow(v, t, dt);
            else director_follow(v, e, shot, t, dt);
            on = t->shot_distance > 0;
            if (v->shot.overridden) t->shot_axis = false; /* his to turn */
        }
    }
    if (!on && v->shot.on && eye) v->cam.placed = false, v->shot.blend_want = true;  /* out of the eye: the follow's */
    /* into it: put at its place, or (a glide) turned to its look point */
    if (on && !v->shot.on && eye) v->shot.blend_want = true; /* a glide moves from where the camera is, but turns at once */
    v->shot.on = on;
    v->shot.reveal = on && reveal;
    return on && eye;
}

bool tc_viewer_fixed_shot(const tc_viewer *v) { return v->shot.on; }

/* The transition (port; the user, 2026-11-16: "if the transition between two angles is too harsh, I believe it'd be
 * better to animate between them"). The original cuts into and out of its fixed and rail shots (B8 puts the camera at
 * its place; their end places the follow afresh behind Ed). Here such a switch eases from the view shown before to the
 * new one (smoothstep, position and angles; its length grows with the distance and the turn), when the two eyes are
 * within TC_VIEW_BLEND_FAR of each other, look within TC_VIEW_BLEND_TURN of the same way and no surface is between
 * them: a swoop through a wall, across the level or round to face the other way reads worse than a cut, so those stay
 * cuts. The camera's own state (the follow's yaw) runs on underneath. */
#define TC_VIEW_BLEND_FAR 25.0f     /* units between the two eyes beyond which it cuts */
#define TC_VIEW_BLEND_MIN 0.3f      /* s, the shortest blend ... */
#define TC_VIEW_BLEND_MAX 1.0f      /* ... and the longest */
#define TC_VIEW_BLEND_TURN 2.0f     /* rad (yaw + pitch) between the two views beyond which it cuts: a turn round is
                                       a reversal, which reads better cut (and as a pan, it whips) */
#define TC_VIEW_BLEND_RATE 3.5f     /* rad/s: the fastest the view turns at the blend's middle (smoothstep: 1.5 x the
                                       mean) */

static float wrap_pi(float a) { return remainderf(a, 2 * TC_PI); }

void tcv_camera_settle(tc_viewer *v) { v->shot.blending = v->shot.blend_want = false; } /* the shown view becomes the live one */

static void blend_begin(tc_viewer *v, const tc_camera *from) {
    tc_vec3 d = tc_v3_sub(v->camera.position, from->position);
    float dist = tc_v3_length(d), turn = fabsf(wrap_pi(v->camera.yaw - from->yaw)) + fabsf(v->camera.pitch - from->pitch);
    tc_hit hit;
    bool clear = true;
    if (dist > TC_VIEW_BLEND_FAR || !(dist == dist) || turn > TC_VIEW_BLEND_TURN) return;
    if (dist > 1e-3f) {
        const uint8_t *solid = v->game->world.solid;
        v->game->world.solid = tc_sectors_camera_solid(&v->level->sectors); /* as the camera's own tests */
        clear = !tc_collision_raycast(&v->game->world, from->position, tc_v3_scale(d, 1 / dist), dist, &hit);
        v->game->world.solid = solid;
    }
    if (!clear) return;
    v->shot.blending = true;
    v->shot.blend_from = *from;
    v->shot.blend_t = 0;
    v->shot.blend_time = fmaxf(TC_VIEW_BLEND_MIN, fminf(TC_VIEW_BLEND_MAX, fmaxf(0.25f + 0.02f * dist,
                                                                                  1.5f * turn / TC_VIEW_BLEND_RATE)));
}

/* The view shown this frame: v->camera (live) eased from blend_from; the live yaw kept for the follow's next frame. */
static void blend_apply(tc_viewer *v, float dt) {
    float u, s;
    if (!v->shot.blending) return;
    if (tc_v3_distance(v->camera.position, v->shot.live_position) > TC_CAM_TELEPORT && v->shot.blend_t > 0) {
        v->shot.blending = false; /* the live view jumped (a teleport, a respawn): no swoop after it */
        return;
    }
    v->shot.live_yaw = v->camera.yaw;
    v->shot.live_position = v->camera.position;
    v->shot.blend_t += dt;
    u = fminf(1, v->shot.blend_t / v->shot.blend_time);
    s = u * u * (3 - 2 * u);
    v->camera.position = tc_v3_add(v->shot.blend_from.position,
                                   tc_v3_scale(tc_v3_sub(v->camera.position, v->shot.blend_from.position), s));
    v->camera.yaw = wrap_pi(v->shot.blend_from.yaw + wrap_pi(v->shot.live_yaw - v->shot.blend_from.yaw) * s);
    v->camera.pitch = v->shot.blend_from.pitch + (v->camera.pitch - v->shot.blend_from.pitch) * s;
    v->shot.shown_yaw = v->camera.yaw;
    if (u >= 1) {
        v->shot.blending = false;
        v->camera.yaw = v->shot.live_yaw;
    }
    if (s < 0.5f) v->cam.hide_target = false; /* still near the old eye: away from him */
}

void tcv_update_camera(tc_viewer *v, float dt, bool fresh) {
    tc_game *p = v->game;
    double prof = TC_PROF_BEGIN();
    /* The play camera (tc_cam.h): round Ed as drawn, turned by the player; against every surface of the level that is
     * solid for anyone (no sector row of its own: the camera must not see through anything Ed could not walk through). */
    {
        tc_cam_target t;
        const uint8_t *solid = p->world.solid;
        const tc_game_main_info who = tc_game_main(p); /* who the player plays: Ed, a chameleon, the car */
        const tc_cast_actor *chara = who.actor;
        t.position = tcv_main_drawn(v);
        t.behind = TC_PI - tcv_main_drawn_heading(v); /* camera forward (sin yaw, cos yaw) = Ed's front (sin h, -cos h) */
        if (p->use_ai && v->ski_shot) /* his facing as drawn (blended between his AI's ticks, as his position is), not
                                       * the last tick's: the ski follow holds within 0.05 rad of it and stepped at 30 Hz
                                       * with it */
            t.behind -= remainderf(atan2f(v->ed_pose.m[1], v->ed_pose.m[0]) - atan2f(p->main.pose_cur.m[1], p->main.pose_cur.m[0]),
                                   2 * TC_PI); /* behind = pi - heading: a heading change counts negative */
        t.speed = v->inspecting ? 0 : tc_player_horizontal_speed(&p->main.player); /* paused he stands, whatever he was doing */
        t.velocity = v->inspecting ? tc_v3(0, 0, 0) : p->main.player.velocity;
        if (chara) { /* its own speed: what it moved last tick */
            tc_vec3 d = tc_v3_scale(tc_v3_sub(chara->ai->position, chara->position_prev), 1 / TC_ED_AI_TICK);
            t.velocity = v->inspecting ? tc_v3(0, 0, 0) : d;
            t.speed = v->inspecting ? 0 : sqrtf(d.x * d.x + d.y * d.y);
        }
        t.distance = v->orbit_distance;
        t.situation = tc_viewer_camera_situation(v);
        /* riding on a sliding stage (the skier is the player there: the cast's main alias; Ed's own slides on the walking
         * levels use the same card and keep the walking camera, his scripts setting the shot to 0): tc_viewer_camera_shot */
        if (p->use_ai && p->main.has_driver && p->main.driver.dyn.card_type == 2 && v->level->cast.main_alias != 0) v->ski_shot = true;
        t.shot = cine_shot(v, tc_viewer_camera_shot(v), dt);
        t.chase = 0;
        if (who.kind == TC_GAME_MAIN_CHARACTER) tc_main_camera_target(&p->main, &t); /* the car says where to look */
        t.world = &p->world;
        tcv_camera_collide_set(v, &t);
        t.sight = camera_sight; /* the persos as drawn last frame */
        t.sight_user = v;
        /* every surface solid for anyone (tc_sectors_camera_solid): not the skies and foliage nothing collides with
         * (2026-11-21: Ed in a bush of sud0's sctfeuille3, the eye sat on his head and the watchdog spun round) */
        p->world.solid = tc_sectors_camera_solid(&v->level->sectors);
        tcx_camera_obstacles(p->custom, false); /* custom gameplay's cars don't stop the camera */
        t.shot_distance = t.shot_elevation = t.shot_yaw = 0;
        t.shot_axis = false;
        {
            tc_camera shown = v->camera;
            if (v->shot.blending) /* the follow's own yaw under the shown one, with the player's turn since */
                v->camera.yaw = wrap_pi(v->shot.live_yaw + wrap_pi(v->camera.yaw - v->shot.shown_yaw));
            v->shot.blend_want = false;
            v->shot.pair_shift = tc_v3_scale(v->shot.pair_shift, expf(-dt / TC_VIEW_PAIR_TIME)); /* pair_follow's */
            t.position = tc_v3_add(t.position, v->shot.pair_shift);
            if (!update_director(v, fresh) && !scripted_shot(v, t.shot, &t, dt, fresh)) tc_cam_update(&v->cam, &v->camera, &t, dt);
            if (v->shot.blend_want) {
                v->shot.blend_want = false;
                v->shot.blending = false;
                if (!v->cam.first_person) blend_begin(v, &shown); /* first person is at his head at once */
                v->shot.live_position = v->camera.position;
            }
            blend_apply(v, dt);
        }
        update_scripts_eye(v, t.shot, dt);
        if (p->has_cast) { /* the current record, as the scripts' FUNC 59-66 read it: the follow's (camera B28's bands) */
            tc_ai_globals *g = &p->cast.globals;
            float d = v->cam.distance;
            g->cam_now[0] = d - 0.3f, g->cam_now[1] = d + 0.3f, g->cam_now[2] = d - 1.3f, g->cam_now[3] = d + 3;
            g->cam_now[4] = 0, g->cam_now[5] = 0.05f, g->cam_now[6] = v->cam.elevation, g->cam_now[7] = 0;
            g->has_cam_now = isfinite(d) && isfinite(v->cam.elevation);
            g->cine.eye = v->camera.position;
            g->cine.has_eye = true;
        }
        v->looked = false;
        v->look_yaw_frame = v->look_rise_frame = 0;
        tcx_camera_obstacles(p->custom, true);
        p->world.solid = solid;
    }
    TC_PROF_END(TC_PZ_CAMERA, prof);
}

void tc_viewer_paused_look(tc_viewer *v, float dt) {
    tcv_look(v, dt);
    if (v->playing && v->game) tcv_update_camera(v, dt, false);
}

void tc_viewer_recenter_camera(tc_viewer *v) {
    REC_DOOR(TC_RD_RECENTER, 0, 0);
    if (!v->playing) return;
    tc_cam_recenter(&v->cam);
    if (v->shot.in_stretch) { /* port: the camera back to the scripts (scripted_shot) */
        v->shot.overridden = v->shot.released = false;
        v->shot.look_yaw = v->shot.look_rise = 0;
    }
    v->shot.since_look = 1e6f; /* his last turn no longer counts against the next framing */
}

void tc_viewer_toggle_closeup(tc_viewer *v) {
    REC_DOOR(TC_RD_CLOSEUP, 0, 0);
    if (v->playing) v->cam.closeup = !v->cam.closeup;
}

void tc_viewer_toggle_first_person(tc_viewer *v) {
    REC_DOOR(TC_RD_FIRST_PERSON, 0, 0);
    if (!v->playing || !v->game) return;
    tcv_camera_settle(v);
    v->cam.first_person = !v->cam.first_person;
    v->camera.yaw = TC_PI - v->game->main.player.heading; /* entering: looking the way he faces; leaving: behind him */
    v->camera.pitch = v->cam.first_person ? 0 : -TC_CAM_ELEVATION;
    v->cam.placed = false;
}

int tc_viewer_camera_shot(const tc_viewer *v) {
    const tc_game *p = v->game;
    int shot;
    if (!p || !p->use_ai || !p->main.has_driver || p->main.driver.camera < 0) return -1;
    shot = (int)tc_ai_other_dsgvar_float(&p->main.driver.ai, (uint32_t)p->main.driver.camera, TC_AI_CAMERA_SHOT_DSG);
    /* The sliding stages' start trigger (Totalski's YBA_GenD_DepartMap: once the skier is in his riding behaviour, the
     * camera's dsg39 := 5, then it removes itself) is not in the cast: the converter reduces it to the port's ski start
     * (PROC 6, tools/ttre/cast.py). Its write stands here: once he has ridden (his skiing card, type 2), the ski follow,
     * unless the scripts pick a shot of their own (5 or 6). Only there: the skier is the player (the cast's main alias). */
    if (v->ski_shot && shot != TC_CAM_SHOT_SKI && shot != TC_CAM_SHOT_FIXED) shot = TC_CAM_SHOT_SKI;
    return shot;
}

int tc_viewer_camera_situation(const tc_viewer *v) {
    return v->game ? tc_game_camera_situation(v->game) : -1;
}

static void set_look(tc_viewer *v, float sensitivity, bool invert_x, bool invert_y) {
    v->look_sensitivity = sensitivity > 0 ? fmaxf(0.25f, fminf(4, sensitivity)) : 1;
    v->invert_x = invert_x;
    v->invert_y = invert_y;
}

void tc_viewer_set_look(tc_viewer *v, float sensitivity, bool invert_x, bool invert_y) {
    REC_DOOR(TC_RD_SET_LOOK, (invert_x ? 1 : 0) | (invert_y ? 2 : 0), sensitivity);
    set_look(v, sensitivity, invert_x, invert_y);
}

void tc_viewer_step_look(tc_viewer *v, int dir) {
    float s = v->look_sensitivity * (dir > 0 ? 1.25f : 0.8f);
    REC_DOOR(TC_RD_STEP_LOOK, dir, 0);
    if (fabsf(s - 1) < 0.01f) s = 1; /* the steps land back on 1 exactly */
    set_look(v, s, v->invert_x, v->invert_y);
}

void tc_viewer_toggle_invert_y(tc_viewer *v) {
    REC_DOOR(TC_RD_INVERT_Y, 0, 0);
    v->invert_y = !v->invert_y;
}
