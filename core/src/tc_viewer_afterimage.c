/* The afterimage (docs/ENGINE.md "Mode291 / 292"; GAM_004149f0, read 2026-12-19): copies of a perso's parts, as posed,
 * left behind it and fading. The exe, each drawn frame: for each perso of its table of 4 (GAM_00414980 / 004149c0, PROC
 * 291 / 292 with 1), from the last, each of its channel objects (kinds 0xB / 0x14 of the p3d +0x164 list) is copied
 * into a pool of 200 (DAT_008bb940, 12 bytes each: the copy, its life), the free entry looked for downwards from where
 * the last search stopped (199 at the frame's start; entry 0 is never taken: `0 < i`), with its global matrix, at its
 * transparency x 0.769 (DAT_004d2090), life 6 - 1 (DAT_004d9f88). Then every entry with life >= 0 is drawn (flags
 * 0xFFFFFFF7, the LOD distance scale DAT_004de1b4 at 0 meanwhile), its transparency halved (DAT_004d2084) and its life
 * counted down: 6 draws, 0.769 .. 0.024 of the part's.
 * Port: stepped with the game's ticks, not drawn frames (the exe's frame was its tick, about 30 a second); a copy is a
 * draw as build_draws makes it (tc_view_draw), its halving eased across the tick so it fades at any frame rate; every
 * perso with the flag (tc_ai_perso.afterimage), not 4 at most; the persos' models have one LOD here. */
#include <math.h>
#include <string.h>

#include "tc_viewer_internal.h"

#define AFTERIMAGE_ALPHA 0.769231f /* DAT_004d2090 */
#define AFTERIMAGE_FADE 0.5f       /* DAT_004d2084, a tick */

static void reset(tc_viewer_afterimage *A, uint32_t tick) {
    uint32_t k;
    for (k = 0; k < TC_AFTERIMAGE_POOL; k++) A->copy[k].life = -1;
    A->tick = tick;
    A->started = true;
}

/* At build_draws' start: the ticks since the last list age the copies; true when one has passed (copies are made). */
bool tcv_afterimage_begin(tc_viewer *v) {
    tc_viewer_afterimage *A = &v->afterimage;
    uint32_t ticks, k;
    A->keeping = false;
    A->drawn = 0;
    if (!v->game || !v->playing) return false;
    if (!A->started) reset(A, v->game->tick_serial);
    ticks = v->game->tick_serial - A->tick;
    A->tick = v->game->tick_serial;
    if (ticks == 0) return false;
    if (ticks > TC_AFTERIMAGE_LIFE) ticks = TC_AFTERIMAGE_LIFE;
    for (k = 0; k < TC_AFTERIMAGE_POOL; k++) {
        tc_viewer_afterimage_copy *c = &A->copy[k];
        if (c->life < 0) continue;
        c->life -= (int32_t)ticks;
        c->alpha *= powf(AFTERIMAGE_FADE, (float)ticks);
    }
    A->next = TC_AFTERIMAGE_POOL - 1;
    return true;
}

/* A draw add_draw just made for a perso being copied (A->keeping): into the pool's next free entry. */
void tcv_afterimage_keep(tc_viewer *v, const tc_view_draw *d, int32_t lit_sector) {
    tc_viewer_afterimage *A = &v->afterimage;
    tc_viewer_afterimage_copy *c;
    int32_t i = (int32_t)A->next;
    while (i >= 0 && A->copy[i].life >= 0) i--;
    if (i < 0) i = 0;
    A->next = (uint32_t)i;
    if (i <= 0) return; /* full (and entry 0, as the exe's `0 < i`) */
    c = &A->copy[i];
    c->draw = *d;
    c->lit_sector = lit_sector;
    c->alpha = d->alpha * AFTERIMAGE_ALPHA;
    c->life = TC_AFTERIMAGE_LIFE - 1;
}

/* Copy k as this frame draws it (t: 0..1 into the tick), its lights those of its sector now; false: a free entry. */
bool tcv_afterimage_draw(const tc_viewer *v, uint32_t k, float t, tc_view_draw *out) {
    const tc_viewer_afterimage_copy *c = &v->afterimage.copy[k];
    const tc_mesh *m;
    uint32_t j;
    if (c->life < 0 || c->draw.mesh >= v->mesh_count || !(m = v->meshes[c->draw.mesh])) return false;
    *out = c->draw;
    out->flags |= TC_FLAG_AFTERIMAGE;
    out->alpha = c->alpha * powf(AFTERIMAGE_FADE, fminf(fmaxf(t, 0), 1));
    memcpy(out->ambient, m->surface.ambient, sizeof(out->ambient));
    out->light_first = out->light_extra = 0;
    if (c->lit_sector >= 0 && v->sector_lit && v->sectors && (uint32_t)c->lit_sector < v->sectors->count) {
        const struct tc_viewer_char_lit *lit = &v->sector_lit[c->lit_sector];
        out->light_first = lit->first;
        out->light_extra = lit->count;
        for (j = 0; j < 3; j++) out->ambient[j] += lit->ambient[j] * out->diffuse[j];
    }
    return out->alpha > 0;
}

uint32_t tcv_afterimage_count(const tc_viewer *v) {
    uint32_t k, n = 0;
    for (k = 0; k < TC_AFTERIMAGE_POOL; k++) n += v->afterimage.copy[k].life >= 0;
    return n;
}
