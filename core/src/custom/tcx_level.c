/* Custom gameplay's level data (tcx.h): the custom layer's chunks of a .ttlv. */
#include "../tc_internal.h"
#include <string.h>
#include "../tc_reader.h"
#include "tcx_course.h"

/* A VEHI record's paints (tcx_vehicle.h). Parts beyond TCX_VEHICLE_MAX_PAINTED and paints beyond TCX_VEHICLE_MAX_PAINTS
 * are read past; a part not in its perso, or a texture not in the level, leaves the car in what it is made with. */
static void read_paints(tcx_vehicle_data *d, const tc_level *level, reader *r) {
    uint32_t parts = rd_u16(r), paints = rd_u16(r), p, k;
    bool ok = d->prso < level->perso_count;
    d->paint = rd_u16(r);
    (void)rd_u16(r);
    for (k = 0; k < parts && !r->error; k++) {
        uint16_t part = rd_u16(r);
        if (ok && part >= level->persos[d->prso].part_count) ok = false;
        if (k < TCX_VEHICLE_MAX_PAINTED) d->painted[k] = part;
    }
    if (parts & 1) (void)rd_u16(r); /* padding to 4 */
    for (p = 0; p < paints && !r->error; p++)
        for (k = 0; k < parts && !r->error; k++) {
            int32_t t = rd_i32(r);
            if (t < -1 || t >= (int32_t)level->texture_count) ok = false;
            if (p < TCX_VEHICLE_MAX_PAINTS && k < TCX_VEHICLE_MAX_PAINTED) d->paint_texture[p][k] = t;
        }
    d->painted_count = ok ? (uint16_t)(parts < TCX_VEHICLE_MAX_PAINTED ? parts : TCX_VEHICLE_MAX_PAINTED) : 0;
    d->paint_count = ok ? (uint16_t)(paints < TCX_VEHICLE_MAX_PAINTS ? paints : TCX_VEHICLE_MAX_PAINTS) : 0;
    if (d->paint != TCX_VEHICLE_RANDOM_PAINT && d->paint >= d->paint_count) d->paint = TCX_VEHICLE_RANDOM_PAINT;
}

/* .ttlv VEHI (tcx_vehicle.h; tools/ttre/vehicle.py). A record whose perso or wheel channels are not in PRSO is dropped. */
static void read_vehicles(tcx_level *x, const tc_level *level, reader *r) {
    uint32_t n = rd_u16(r), i, k, kept = 0;
    (void)rd_u16(r);
    x->vehicles = (tcx_vehicle_data *)rd_array(r, n, sizeof(tcx_vehicle_data), 32);
    if (!x->vehicles) return;
    for (i = 0; i < n && !r->error; i++) {
        tcx_vehicle_data *d = &x->vehicles[kept];
        uint16_t wheels, len;
        bool ok;
        memset(d, 0, sizeof(*d));
        d->prso = rd_u16(r);
        d->collision_id = rd_u16(r);
        d->box_lo.x = rd_f32(r), d->box_lo.y = rd_f32(r), d->box_lo.z = rd_f32(r);
        d->box_hi.x = rd_f32(r), d->box_hi.y = rd_f32(r), d->box_hi.z = rd_f32(r);
        wheels = rd_u16(r);
        (void)rd_u16(r);
        ok = d->prso < level->perso_count;
        for (k = 0; k < wheels && !r->error; k++) {
            tcx_vehicle_wheel w;
            w.channel = rd_u16(r);
            w.steers = rd_u8(r) != 0;
            (void)rd_u8(r);
            w.centre.x = rd_f32(r), w.centre.y = rd_f32(r), w.centre.z = rd_f32(r);
            w.radius = rd_f32(r);
            if (ok && w.channel >= level->persos[d->prso].channel_count) ok = false;
            if (d->wheel_count < TCX_VEHICLE_MAX_WHEELS) d->wheels[d->wheel_count++] = w;
        }
        d->seat.x = rd_f32(r), d->seat.y = rd_f32(r), d->seat.z = rd_f32(r);
        d->rider_scale = rd_f32(r);
        if (!(d->rider_scale > 0.01f && d->rider_scale < 10)) d->rider_scale = 1;
        len = rd_u16(r);
        for (k = 0; k < len && !r->error; k++) {
            uint8_t ch = rd_u8(r);
            if (k + 1 < sizeof(d->name)) d->name[k] = (char)ch;
        }
        if ((r->offset & 3) && len) r->offset += 4 - (r->offset & 3); /* records are padded to 4 */
        read_paints(d, level, r);
        if (ok) kept++;
    }
    x->vehicle_count = kept;
}

/* .ttlv PEDS (tools/ttre/custom.py PEDESTRIANS): u16 n, u16 0, n x { u16 perso, u16 0, f32 walking speed, turn, scale,
 * x, y, lift (custom.py ped_fit) }. One whose perso is not in PRSO, or has no samples, is dropped. */
static void read_peds(tcx_level *x, const tc_level *level, reader *r) {
    uint32_t n = rd_u16(r), i, kept = 0;
    (void)rd_u16(r);
    tc_free(x->peds);
    x->ped_count = 0;
    if (!(x->peds = (tcx_ped_data *)rd_array(r, n, sizeof(tcx_ped_data), 28))) return;
    for (i = 0; i < n && !r->error; i++) {
        tcx_ped_data *d = &x->peds[kept];
        d->prso = rd_u16(r);
        (void)rd_u16(r);
        d->speed = rd_f32(r);
        d->turn = rd_f32(r);
        d->scale = rd_f32(r);
        d->x = rd_f32(r), d->y = rd_f32(r), d->lift = rd_f32(r);
        if (d->prso < level->perso_count && level->persos[d->prso].sample_count && d->speed > 0 && d->speed < 20 &&
            d->scale > 0.01f && d->scale <= 1)
            kept++;
    }
    x->ped_count = kept;
}

/* .ttlv RACE (custom.py RACES): u16 the marker's perso (0xFFFF none), u16 n, 3 f32 the marker's fit (custom.py ped_fit:
 * its middle x, y, its foot under its origin), n x 3 f32 the checkpoints (the start first, the finish last). Fewer than
 * two: none. */
static void read_race(tcx_level *x, const tc_level *level, reader *r) {
    uint32_t n, i;
    x->race_marker = rd_u16(r);
    n = rd_u16(r);
    if (x->race_marker != 0xFFFF && x->race_marker >= level->perso_count) x->race_marker = 0xFFFF;
    tc_free(x->race);
    x->race_count = 0;
    x->race_marker_x = rd_f32(r), x->race_marker_y = rd_f32(r), x->race_marker_lift = rd_f32(r);
    if (!(x->race = (tc_vec3 *)rd_array(r, n, sizeof(tc_vec3), 12))) return;
    for (i = 0; i < n && !r->error; i++) x->race[i].x = rd_f32(r), x->race[i].y = rd_f32(r), x->race[i].z = rd_f32(r);
    x->race_count = n >= 2 ? n : 0;
}

tc_result tcx_level_read(tc_level *level, const char tag[4], const uint8_t *data, size_t size) {
    reader rr = {data, size, 0, TC_OK}, *r = &rr;
    tcx_level *x = level->custom;
    bool ski = memcmp(tag, "SKIA", 4) == 0, water = memcmp(tag, "WATR", 4) == 0;
    bool peds = memcmp(tag, "PEDS", 4) == 0, race = memcmp(tag, "RACE", 4) == 0;
    if (!ski && !water && !peds && !race && memcmp(tag, "VEHI", 4) != 0) return TC_OK;
    if (!x && !(x = level->custom = (tcx_level *)tc_calloc(1, sizeof(*x)))) return TC_ERR_OUT_OF_MEMORY;
    if (peds || race) {
        if (peds) read_peds(x, level, r);
        else read_race(x, level, r);
        if (r->error == TC_ERR_OUT_OF_MEMORY) return r->error;
        return r->error || r->offset != r->size ? TC_ERR_STALE : TC_OK;
    }
    if (water) { /* .ttlv WATR (tools/ttre/import_gltf.py --sea): f32 the sea's height */
        x->water = rd_f32(r);
        x->has_water = isfinite(x->water);
        return r->error || r->offset != r->size ? TC_ERR_STALE : TC_OK;
    }
    if (ski) { /* .ttlv SKIA (tools/ttre/ssx.py): f32 cruise speed, f32 push[, f32 air gravity scale (since 2026-11-14)
                * [, f32 drag from, f32 drag (since 2026-11-16)]] */
        x->ski_cruise = rd_f32(r);
        x->ski_push = rd_f32(r);
        x->ski_air_gravity = r->size >= 12 ? rd_f32(r) : 1;
        x->ski_drag_from = r->size >= 20 ? rd_f32(r) : 0;
        x->ski_drag = r->size >= 20 ? rd_f32(r) : 0;
        if (!(x->ski_drag_from > 0 && x->ski_drag > 0 && x->ski_drag < 100)) x->ski_drag_from = x->ski_drag = 0;
        if (!(x->ski_cruise > 0 && x->ski_cruise < 1000 && x->ski_push > 0 && x->ski_push < 1000))
            x->ski_cruise = x->ski_push = 0;
        if (!(x->ski_air_gravity > 0 && x->ski_air_gravity <= 1)) x->ski_air_gravity = 1;
        return r->error || r->offset != r->size ? TC_ERR_STALE : TC_OK;
    }
    tc_free(x->vehicles);
    x->vehicles = NULL;
    x->vehicle_count = 0;
    read_vehicles(x, level, r);
    if (r->error == TC_ERR_OUT_OF_MEMORY) return r->error;
    return r->error || r->offset != r->size ? TC_ERR_STALE : TC_OK;
}

void tcx_level_free(tcx_level *x) {
    if (!x) return;
    tc_free(x->vehicles);
    tc_free(x->peds);
    tc_free(x->race);
    tc_free(x);
}

bool tcx_mesh_model(const tc_mesh *mesh, tc_vec3 eye, tc_mat4 *model) {
    if (!(mesh->surface.flags & TCX_FLAG_ROUND_CAMERA)) return false;
    *model = tc_mat4_identity();
    model->m[12] = eye.x, model->m[13] = eye.y, model->m[14] = eye.z;
    return true;
}

void tcx_ski_tick(const tcx_play *x, const tcx_level *l, tc_mec_ski *ski, tc_vec3 position, tc_vec3 velocity,
                  uint32_t contacts, const tc_ai_card *card) {
    tc_vec3 front;
    float along, k, speed, mass = card ? tc_ai_card_f32(card, 4) : 0;
    bool snow = (contacts & (TC_AI_CONTACT_GROUND | TC_AI_CONTACT_SLOPE | TC_AI_CONTACT_WALL)) != 0;
    if (!(mass > 0)) return;
    if (snow) tcx_course_boost(tcx_play_course(x), ski, position, velocity, mass);
    if (!l || !(l->ski_cruise > 0)) return;
    ski->wall_ride = true;
    speed = tc_v3_length(velocity);
    if (snow && l->ski_drag > 0 && speed > l->ski_drag_from) /* a drag on the excess over drag_from */
        ski->force = tc_v3_add(ski->force, tc_v3_scale(velocity, -mass * l->ski_drag * (speed - l->ski_drag_from) / speed));
    if (!snow) {
        /* off the snow: lift part of his weight (the card's: g x +0x34, x +0x40 when the probe finds no ground near;
         * every level's air has g 9.81); nothing to push against */
        float weight = mass * 9.81f * tc_ai_card_f32(card, 0x34) * (ski->near_ground ? 1 : tc_ai_card_f32(card, 0x40));
        if (l->ski_air_gravity < 1 && weight > 0)
            ski->force = tc_v3_add(ski->force, tc_v3(0, 0, weight * (1 - l->ski_air_gravity)));
        return;
    }
    if (!(contacts & (TC_AI_CONTACT_GROUND | TC_AI_CONTACT_SLOPE))) return; /* against a wall only: no push either */
    front = tc_v3_scale(ski->y, -1);
    along = tc_v3_dot(velocity, front);
    if (along >= l->ski_cruise) return;
    k = fminf(1, (l->ski_cruise - along) / (0.5f * l->ski_cruise));
    ski->force = tc_v3_add(ski->force, tc_v3_scale(front, mass * l->ski_push * k));
}
