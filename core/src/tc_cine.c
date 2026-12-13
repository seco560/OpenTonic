#include "tonic/tc_cine.h"

#include <math.h>
#include <string.h>

/* A place counts as "where it was just put" for the mode that follows it in the same script for this long (the calls come
 * in the same frame, or the one after the glide ends). */
#define PLACE_FRESH_MS 100u

float tc_cine_glide_time(float distance) {
    return fmaxf(TC_CINE_GLIDE_MIN, fminf(TC_CINE_GLIDE_MAX, distance / TC_CINE_GLIDE_SPEED));
}

void tc_cine_reset(tc_cine *c) {
    uint32_t clock = c->clock_ms, owner = c->owner_serial, direction = c->main_camera.serial;
    memset(c, 0, sizeof *c);
    tc_cine_camera_reset(&c->main_camera, true, TC_CINE_FOLLOW);
    c->clock_ms = clock;
    c->owner_serial = owner + 1; /* the serials go on: a change is a change, restart or not */
    c->main_camera.serial = direction + 1;
}

void tc_cine_camera_reset(tc_cine_camera *cam, bool is_camera, int16_t initial_mode) {
    memset(cam, 0, sizeof *cam);
    cam->is_camera = is_camera;
    cam->mode = cam->initial_mode = initial_mode;
}

void tc_cine_show(tc_cine *c, int32_t camera) {
    if (c->owner == camera) return; /* already the viewport's: nothing */
    c->owner = camera;
    c->owner_serial++;
}

static bool mode_stays(int16_t mode) {
    return mode == TC_CINE_FREEZE || mode == TC_CINE_LOCKED || mode == TC_CINE_STAY || mode == TC_CINE_WATCH;
}

/* Put somewhere just now, or on its way there. */
static bool place_fresh(const tc_cine *c, const tc_cine_camera *cam) {
    return cam->placed && (int32_t)(c->clock_ms - cam->place_ms) <= (int32_t)PLACE_FRESH_MS;
}

void tc_cine_set_mode(tc_cine *c, tc_cine_camera *cam, int16_t mode) {
    if (mode == TC_CINE_INITIAL) mode = cam->initial_mode;
    if (mode == cam->mode) return;
    if (mode_stays(mode) && !mode_stays(cam->mode) && !place_fresh(c, cam)) {
        cam->glides = false;
        cam->placed = cam == &c->main_camera && c->has_eye;
        cam->place = c->eye;
        cam->place_ms = c->clock_ms;
    }
    cam->mode = mode;
    cam->serial++;
}

/* No new direction: the same shot looks elsewhere. */
void tc_cine_set_target(tc_cine_camera *cam, int32_t perso) { cam->target = perso; }

void tc_cine_set_second(tc_cine_camera *cam, int32_t perso) { cam->second = perso; }

void tc_cine_set_pair(tc_cine_camera *cam, float base, float ratio, float angle) {
    cam->pair_base = base, cam->pair_ratio = ratio, cam->pair_angle = angle;
}

static void place(tc_cine_camera *cam, tc_vec3 at, uint32_t when, bool glides) {
    if (!cam->placed || cam->glides != glides || tc_v3_distance(cam->place, at) > 1e-3f) cam->serial++;
    cam->placed = true;
    cam->glides = glides;
    cam->place = at;
    cam->place_ms = when;
}

void tc_cine_put(tc_cine *c, tc_cine_camera *cam, tc_vec3 at) { place(cam, at, c->clock_ms, false); }

uint32_t tc_cine_send(tc_cine *c, tc_cine_camera *cam, tc_vec3 from, tc_vec3 at) {
    place(cam, at, c->clock_ms + (uint32_t)(1000 * tc_cine_glide_time(tc_v3_distance(from, at))), true);
    return cam->place_ms;
}

bool tc_cine_stays(const tc_cine *c, const tc_cine_camera *cam) {
    return mode_stays(cam->mode) || (cam->glides && place_fresh(c, cam));
}

bool tc_cine_pairs(const tc_cine_camera *cam) {
    return cam->mode == TC_CINE_PAIR && cam->second != 0 && cam->pair_ratio > 0 && cam->pair_ratio < 1;
}

bool tc_cine_pair_view(const tc_cine_camera *cam, tc_vec3 a, tc_vec3 b, float fov, tc_vec3 *look, tc_vec3 *dir,
                       float *distance) {
    float r = cam->pair_ratio, co = cosf(cam->pair_angle), si = sinf(cam->pair_angle), half = tanf(fov / 2), base, length;
    tc_vec3 d;
    *look = tc_v3_add(a, tc_v3_scale(tc_v3_sub(b, a), r));
    d = tc_v3_sub(a, *look);
    length = tc_v3_length(d);
    d.z = 0;
    if (tc_v3_length(d) < 1e-3f || !(half > 1e-3f)) return false;
    d = tc_v3_normalize(d);
    *dir = tc_v3(d.x * co - d.y * si, d.x * si + d.y * co, 0);
    base = (r <= 0.5f ? 1 / r - 1 : 1) * length + cam->pair_base; /* the farther of the two from the look point, and room */
    *distance = (co + si / half) * base;
    return isfinite(*distance) && *distance > 0;
}
