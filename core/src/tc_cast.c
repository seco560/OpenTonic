#include "tc_internal.h"
#include <ctype.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "tonic/tc_cast.h"
#include "tonic/tc_alloc.h"
#include "tonic/tc_player.h"
#include "tonic/tc_obstacle.h"
#include "tonic/tc_collision.h"
#include "tc_prof_hooks.h"

void tc_cast_rules_for(tc_cast_rules *r, uint8_t edition) {
    bool se = edition == TC_EDITION_SPECIAL;
    r->removal_guard = !se;
    r->main_zone_rise = se ? TC_AI_SE_ZONE_RISE : 0;
    r->pushing = se;
    r->riders_after_carrier = se;
    r->keep_off_main = true;
    r->brisk_speakers = true;
    r->camera_read_only = true;
}

bool tc_cast_is_main_id(const tc_cast *c, int32_t id) {
    return id == c->main_id || (c->level && c->level->cast.main_alias && id == c->level->cast.main_alias);
}

static tc_ai_perso *cast_find(void *user, int32_t id) {
    tc_cast *c = (tc_cast *)user;
    if (tc_cast_is_main_id(c, id)) return c->main;
    if (id <= 0 || (uint32_t)id >= c->id_count || c->by_id[id] < 0) return NULL;
    if ((uint32_t)c->by_id[id] >= c->count) return &c->ghosts[c->by_id[id] - (int32_t)c->count].ai;
    return c->actors[c->by_id[id]].ai;
}

/* The live persos one by one (the ZDE conditions): the active actors (not frozen), then the main actor. */
static tc_ai_perso *cast_each(void *user, uint32_t k) {
    tc_cast *c = (tc_cast *)user;
    uint32_t i;
    for (i = 0; i < c->count; i++) {
        tc_ai_perso *p = c->actors[i].ai;
        if (!p->model || !p->active || p->frozen) continue;
        if (k-- == 0) return p;
    }
    return k == 0 && c->main && c->main->active ? c->main : NULL; /* not Ed while a chameleon plays (his B57) */
}

static bool near_place(tc_vec3 a, tc_vec3 b) {
    float dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy <= TC_CAST_TALK_REACH * TC_CAST_TALK_REACH && fabsf(a.z - b.z) <= TC_CAST_TALK_RISE;
}

bool tc_cast_talk_reach(const tc_cast *c, const tc_cast_actor *a, tc_vec3 at) {
    if (c->level->speech.has_arrival && near_place(at, c->level->speech.arrival)) return true;
    return near_place(at, a->ai->position);
}

tc_cast_actor *tc_cast_character(const tc_cast *c) {
    int32_t id = c ? c->globals.main_character : 0;
    int32_t k;
    if (id <= 0 || tc_cast_is_main_id(c, id) || (uint32_t)id >= c->id_count || (k = c->by_id[id]) < 0 || (uint32_t)k >= c->count)
        return NULL;
    return c->actors[k].ai->model ? &c->actors[k] : NULL;
}

/* Where the main character is, for the others' frames: his, or the chameleon's that holds the player (its sector too:
 * the exe wakes the sectors round the main character's, GAM_00428490). */
static tc_vec3 main_place(const tc_cast *c, uint16_t *sector) {
    const tc_cast_actor *a = tc_cast_character(c);
    if (a) {
        if (sector && a->sector.sector != TC_SECTOR_NONE) *sector = a->sector.sector;
        return a->ai->position;
    }
    return c->main ? c->main->position : tc_v3(0, 0, 0);
}

/* ---- sounds (tc_sound.h) ---- */

/* The main actor under any of his ids (his own, the alias the fix Ed has): one emitter, so that a loop he started is
 * the one a stop naming him ends, whoever's script asked. */
int32_t tc_cast_sound_emitter(const tc_cast *c, int32_t emitter) {
    if (emitter > 0 && tc_cast_is_main_id(c, emitter)) return TC_SOUND_EMITTER_MAIN;
    return emitter;
}

/* A sound nobody can ever hear: its emitter is no perso of this level (the table is made once, at the load), or one
 * without a sector in a level that has them and never to get one (a ghost). tc_cast_sound_place gives such a sound
 * volume 0 for good; a loop of it would hold a voice until the level changes. */
bool tc_cast_sound_lost(const tc_cast *c, const tc_sound_source *s) {
    int32_t k;
    if (s->kind == TC_SOUND_FLAT || s->emitter == TC_SOUND_EMITTER_MAIN || s->emitter == TC_SOUND_EMITTER_POINT ||
        tc_cast_sound_emitter(c, s->emitter) == TC_SOUND_EMITTER_MAIN)
        return false;
    if (s->emitter <= 0 || (uint32_t)s->emitter >= c->id_count || (k = c->by_id[s->emitter]) < 0) return true;
    return (uint32_t)k >= c->count && c->sectors && c->sectors->count;
}

int tc_cast_sound_place(const tc_cast *c, const tc_sound_source *s, const tc_sound_listener *l, int *pan, int *dolby) {
    const tc_ai_perso *q = NULL;
    const tc_sound_rolloff *own = NULL;
    uint16_t sector = TC_SECTOR_NONE;
    bool main = false;
    int32_t k;
    *pan = 64, *dolby = 0; /* SND_004044e0 with -1: pan 0x40, rear 0 */
    if (s->kind == TC_SOUND_FLAT) return 127; /* no object: SND_004044e0 with -1 (2D, as asked) */
    if (s->emitter == TC_SOUND_EMITTER_MAIN || tc_cast_is_main_id(c, s->emitter)) {
        q = c->main, main = true;
    } else if (s->emitter > 0 && (uint32_t)s->emitter < c->id_count && (k = c->by_id[s->emitter]) >= 0) {
        if ((uint32_t)k < c->count) {
            q = c->actors[k].ai;
            sector = c->actors[k].sector.sector;
        } else
            q = &c->ghosts[k - (int32_t)c->count].ai;
    }
    if (!q) return 0; /* no such perso: nothing to hear */
    if (s->kind == TC_SOUND_OWN && (q->sound_serial != s->serial || q->frozen)) return -1; /* deactivated or removed since
                                                                                         (or kept as the guard's prop) */
    if (!l->valid) return 127;
    /* the micro's test (0x422860): the main actor always; a perso without a sector never (in a level with sectors: the
     * ghosts, a perso the port could not place); another in the listener's sector, or one whose sector is not on the
     * listener sector's sound list with value 0. Unheard: the driver skips the micro, volume 0, centred */
    if (!main && sector == TC_SECTOR_NONE && c->sectors && c->sectors->count) return 0;
    if (!main && sector != TC_SECTOR_NONE && l->sector != TC_SECTOR_NONE && sector != l->sector && c->sectors &&
        l->sector < c->sectors->count) {
        const tc_sector *ls = &c->sectors->sectors[l->sector];
        uint16_t i;
        for (i = 0; i < ls->sound_muted_count; i++)
            if (ls->sound_muted[i] == sector) return 0; /* the micro is skipped: volume 0, centred */
    }
    if (s->kind == TC_SOUND_OWN) /* type A's +0x30 callback (0x42dad0): perso +0x40, its id's (the template's) */
        own = tc_level_sound_rolloff(c->level, main ? c->main_id : s->emitter);
    {
        tc_vec3 off = tc_v3_sub(q->position, l->position);
        int vol = tc_sound_volume(tc_sound_distance(off), own);
        *pan = tc_sound_pan(off, l->right);
        *dolby = tc_sound_dolby(off, l->front);
        return vol;
    }
}

/* A sound one of the actor's AI started this tick, with where it sounds from; the throttle (TC_CAST_SOUNDS_PER_TICK)
 * counts the audible ones. */
static void report_sound(tc_cast *c, tc_cast_actor *a, tc_ai_perso *p, uint32_t k) {
    tc_sound_source src;
    const tc_ai_perso *q;
    uint16_t e = p->sounds[k];
    int vol, pan, dolby;
    memset(&src, 0, sizeof(src));
    src.kind = p->sound_kind[k];
    src.emitter = p->sound_emitter[k] ? p->sound_emitter[k] : p->self_id;
    q = src.emitter == p->self_id ? p : cast_find(c, src.emitter);
    if (tc_cast_sound_emitter(c, src.emitter) == TC_SOUND_EMITTER_MAIN) { /* on the main actor: his one emitter */
        src.emitter = TC_SOUND_EMITTER_MAIN;
        if (c->main) q = c->main;
    }
    src.serial = q ? q->sound_serial : 0;
    if (q && q->frozen && src.kind == TC_SOUND_OWN) { /* a prop the removal guard keeps for an inactive or removed perso:
                                                         the exe's would neither animate nor sound (BUGS.md 13: cavedoc's
                                                         popcorn, deactivated after its 3 s scene, laughed on for ever) */
        c->sounds_dropped++;
        return;
    }
    if (c->sounds_out_count >= TC_AI_MAX_SOUNDS) {
        c->sounds_dropped++;
        return;
    }
    vol = tc_cast_sound_place(c, &src, &c->listener, &pan, &dolby);
    if (vol < 0) return;
    if (vol >= TC_SOUND_AUDIBLE) {
        if (c->audible_out >= TC_CAST_SOUNDS_PER_TICK ||
            (e == a->last_sound && p->time_ms - a->last_sound_ms < TC_CAST_SOUND_GAP_MS)) {
            c->sounds_dropped++;
            return;
        }
        c->audible_out++;
        a->last_sound = e;
        a->last_sound_ms = p->time_ms;
    }
    c->sources_out[c->sounds_out_count] = src;
    c->sounds_out[c->sounds_out_count++] = e;
}

static tc_vec3 rotate_z(float heading, tc_vec3 v);
static tc_result start_actor(tc_cast *c, tc_cast_actor *a);

/* GAM_00436910 case 2: the generator's animation reached its launch (TC_AI_LAUNCH_EVENT) on channel `ch`. Its generated
 * object (META 11's, waiting inactive) is put on the channel (FUN_0047c950: the generator's world matrix times the
 * channel's), activated (GAM_Objinit_004199f0) and its mechanics started (DNM_CardTypeInit, request 0x15) with the launch
 * vector META 11 gave it. The link is cleared (FUN_00452900(link, 0)). Port: the instance's heading is the channel's
 * front's (its -Y) about Z. */
static void launch(tc_cast *c, tc_cast_actor *a, uint32_t ch) {
    tc_cast_actor *g;
    tc_mat34 w, m;
    const tc_cast_anim *an;
    tc_sample sm;
    tc_vec3 front, at, launch_v;
    if (a->generated < 0 || (uint32_t)a->generated >= c->count) return;
    g = &c->actors[a->generated];
    a->generated = -1;
    if (!g->ai->model || g->ai->dead || g->ai->active) return;
    if (!tc_cast_pose(c, a, 0, &w, &an, &sm) || ch >= an->channel_count) return;
    m = tc_m34_mul(&w, &an->transforms[(size_t)sm.s0 * an->channel_count + ch]);
    at = tc_v3(m.m[3], m.m[7], m.m[11]);
    front = tc_v3(-m.m[1], -m.m[5], 0);
    launch_v = tc_v3_length(g->ai->velocity) > 0 ? g->ai->velocity : tc_v3(0, 0, 0); /* rotated with the generator's
                                                                                    heading at the spawn (cast_spawn) */
    g->ai->active = true;
    g->ai->position = g->position_prev = at;
    if (tc_v3_length(front) > 1e-4f) g->ai->heading = atan2f(front.x, -front.y);
    g->rot_prev = tc_v3(0, 0, g->ai->heading);
    g->dyn->velocity = g->ai->velocity = launch_v;
    g->sector.sector = a->sector.sector;
    g->sector.position = at;
}

static tc_vec3 rotate_z(float heading, tc_vec3 v) {
    float co = cosf(heading), si = sinf(heading);
    return tc_v3(co * v.x - si * v.y, si * v.x + co * v.y, v.z);
}

static tc_result start_actor(tc_cast *c, tc_cast_actor *a);

void tc_cast_launch_main(tc_cast *c, const tc_mat34 *m) {
    tc_cast_actor *a = c ? c->main_actor : NULL, *g;
    tc_vec3 x, y, z, at, v;
    const float *pr;
    if (!a || a->generated < 0 || (uint32_t)a->generated >= c->count) return;
    g = &c->actors[a->generated];
    a->generated = -1;
    if (!g->ai->model || g->ai->dead || g->ai->active) return;
    x = tc_v3_normalize(tc_v3(m->m[0], m->m[4], m->m[8])); /* the channel's axes (Ed's bones carry a little scale) */
    y = tc_v3_normalize(tc_v3(m->m[1], m->m[5], m->m[9]));
    z = tc_v3_normalize(tc_v3(m->m[2], m->m[6], m->m[10]));
    at = tc_v3(m->m[3], m->m[7], m->m[11]);
    pr = g->ai->motion.proposal; /* META 11's vector (AI_00488070), in the instance's axes, which are the channel's now */
    v = tc_v3_add(tc_v3_add(tc_v3_scale(x, pr[1]), tc_v3_scale(y, pr[2])), tc_v3_scale(z, pr[3]));
    g->ai->active = true;
    g->ai->position = g->position_prev = at;
    if (y.x * y.x + y.y * y.y > 1e-8f) g->ai->heading = atan2f(-y.x, y.y); /* its front, -Y, about Z */
    g->rot_prev = tc_v3(0, 0, g->ai->heading);
    g->dyn->velocity = g->ai->velocity = v;
    g->sector.sector = c->main_sector;
    g->sector.position = at;
}

/* META 11's instancing (GAM_Always_004259a0): the template's actor (TC_CAST_SPAWN). While its last instance is still out,
 * that one again, where it is (the generator's +0x30 object: META_SpawnInState_0049f190 reuses it); else it starts
 * afresh at the generator's place and heading, in its sector, inactive (GAM_Always ends with GAM_00423d40(.., 0)) and
 * linked to its generator (a->generated), until the generator's animation launches it (launch above, and
 * tc_cast_launch_main for the main actor; docs/ENGINE.md "Launching generated objects"). Port: one instance per
 * template, and the launch vector becomes its velocity too (its scripts read Velocity at once: the bee's B2 aims its
 * wall probe along it). Before 2026-11-14 the main actor's bee started at once, level along his heading, from a guessed
 * mouth (1.7 up, 0.5 in front). */
static tc_ai_perso *cast_spawn(void *user, int32_t id, const tc_ai_perso *by, tc_vec3 launch) {
    tc_cast *c = (tc_cast *)user;
    tc_cast_actor *a;
    int32_t k;
    if (id <= 0 || (uint32_t)id >= c->id_count || (k = c->by_id[id]) < 0 || (uint32_t)k >= c->count) return NULL;
    a = &c->actors[k];
    if (!(a->entry->flags & TC_CAST_SPAWN) || !a->ai->model) return NULL;
    if (a->ai->active && !a->ai->frozen) return a->ai;
    {
        uint16_t serial = a->ai->sound_serial; /* a new instance: the old one's own sounds stop (GAM_Always_00425c50) */
        tc_ai_free(a->ai);
        if (start_actor(c, a) != TC_OK) { memset(a->ai, 0, sizeof(*a->ai)); return NULL; }
        a->ai->sound_serial = (uint16_t)(serial + 1);
    }
    a->ai->active = false; /* the exe's instance waits, inactive, for its generator's launch (above) */
    a->ai->position = by->position;
    a->ai->heading = by->heading;
    a->position_prev = a->ai->position;
    a->rot_prev = tc_v3(0, 0, by->heading);
    a->dyn->velocity = rotate_z(by->heading, launch);
    a->ai->velocity = a->dyn->velocity;
    a->sector.sector = c->main_sector;
    a->sector.position = a->ai->position;
    if (by == c->main && c->main_actor) c->main_actor->generated = k; /* his link (perso +0x30) */
    else { /* another generator: its sector, and its link to the instance (perso +0x30) */
        uint32_t i;
        for (i = 0; i < c->count; i++)
            if (c->actors[i].ai == by) {
                a->sector.sector = c->actors[i].sector.sector;
                c->actors[i].generated = k;
                break;
            }
    }
    c->spawned++;
    return a->ai;
}

/* A family's states as tc_ai states (no mechanics, no root motion, no bodies: the cast does not move). */
static bool family_states(tc_cast *c, uint32_t k) {
    const tc_cast_family *f = &c->level->cast.families[k];
    uint32_t i, j, n = 0;
    tc_ai_state *st;
    for (i = 0; i < f->state_count; i++) n += f->states[i].sound_count;
    st = c->states[k] = (tc_ai_state *)tc_calloc(f->state_count ? f->state_count : 1, sizeof(tc_ai_state));
    c->sounds[k] = (tc_ai_sound *)tc_calloc(n ? n : 1, sizeof(tc_ai_sound));
    if (!st || !c->sounds[k]) return false;
    c->sound_count[k] = n;
    n = 0;
    for (i = 0; i < f->state_count; i++) {
        const tc_cast_state *s = &f->states[i];
        tc_ai_state *d = &st[i];
        d->next = s->next;
        d->frames = s->frames;
        d->speed = s->speed;
        d->flags = s->flags;
        d->repeats = s->repeats;
        d->anim = s->anim;
        d->card = d->spheres = d->water_points = TC_AI_NONE16;
        if (f->root_first) { /* CMEC's root motion (the actors' models borrow it; their bodies are their collide sets':
                                tc_cast_mec.c) */
            d->root_first = f->root_first[i];
            d->root_count = f->root_rows[i];
        }
        d->sound_first = n;
        d->sound_count = s->sound_count;
        for (j = 0; j < s->sound_count; j++, n++) {
            c->sounds[k][n].frame = s->sounds[j].frame;
            c->sounds[k][n].event = s->sounds[j].event;
            c->sounds[k][n].first = s->sounds[j].first;
            c->sounds[k][n].period = s->sounds[j].period;
        }
        if (s->transition_count) {
            d->transitions = (tc_ai_transition *)tc_calloc(s->transition_count, sizeof(tc_ai_transition));
            if (!d->transitions) return false;
            for (j = 0; j < s->transition_count; j++) {
                d->transitions[j].target = s->transitions[2 * j];
                d->transitions[j].via = s->transitions[2 * j + 1];
            }
            d->transition_count = s->transition_count;
        }
        d->prohibited = s->prohibited; /* the level's, borrowed */
        d->prohibited_count = s->prohibited_count;
    }
    return true;
}

static void detach(tc_ai_model *m) { /* the borrowed family arrays, before tc_ai_model_free */
    memset(&m->zde, 0, sizeof(m->zde));
    m->states = NULL;
    m->state_count = 0;
    m->root = NULL;
    m->root_count = 0;
    m->sphere_sets = NULL;
    m->sphere_set_count = 0;
    m->sounds = NULL;
    m->sound_count = 0;
}

/* ---- The level's saved values ----
 * Read: a dsgvar's info names how the game saves it (tc_ai_dsgvar.save). The level-saved ones go to the level's own file
 * on the way out of a level (GAM_00421500: "<level>.sav") and come back on the way in (GAM_004219e0), and a map's
 * re-initialisation does not put them back to their first values (their init flag is 1, the others' 4). A bonus's
 * dsg0 is one: it sets it to 0 when taken, and its first rule takes it out again when it starts with 0.
 * Port: the files are a table in memory, for the run (tc_cast_level_saves_clear starts a new one): the port has no save
 * games yet. Only the actors' variables are kept (not the ghosts'). */
typedef struct level_save {
    uint32_t level;              /* hash of the edition and the level's name */
    uint16_t perso, var;
    uint8_t size, bytes[12];
} level_save;
static level_save *g_saves;
static uint32_t g_save_count, g_save_room;

void tc_cast_level_saves_clear(void) {
    tc_free(g_saves);
    g_saves = NULL;
    g_save_count = g_save_room = 0;
}

static uint32_t level_key(const tc_cast *c) {
    const char *s = c->main ? c->main->level_name : NULL;
    uint32_t h = 2166136261u ^ (c->level ? c->level->edition : 0);
    for (; s && *s; s++) h = (h ^ (uint32_t)tolower((unsigned char)*s)) * 16777619u;
    return h;
}

static level_save *find_save(uint32_t level, uint16_t perso, uint16_t var) {
    uint32_t i;
    for (i = 0; i < g_save_count; i++)
        if (g_saves[i].level == level && g_saves[i].perso == perso && g_saves[i].var == var) return &g_saves[i];
    return NULL;
}

/* The value's place in the table, made if it has none; NULL: out of memory, it is not kept. */
static level_save *place_save(uint32_t level, uint16_t perso, uint16_t var) {
    level_save *s = find_save(level, perso, var);
    if (s) return s;
    if (g_save_count == g_save_room) {
        uint32_t room = g_save_room ? g_save_room * 2 : 256;
        level_save *more = (level_save *)tc_calloc(room, sizeof(*more));
        if (!more) return NULL;
        if (g_saves) memcpy(more, g_saves, g_save_count * sizeof(*more));
        tc_free(g_saves);
        g_saves = more;
        g_save_room = room;
    }
    s = &g_saves[g_save_count++];
    s->level = level;
    s->perso = perso;
    s->var = var;
    return s;
}

/* A perso's std game flag "removed" (+0x17), saved like a dsgvar for those the game takes out for good
 * (GAM_00423af0: std game +0x20 = 4). */
#define SAVE_REMOVED 0xFFFFu

/* A kept sector's place (TC_AI_SECTOR_KEEP), saved as a perso's variables are: this number for the perso, and its matrix
 * in SECTOR_ROWS variables, a row (three floats and one) each. */
#define SAVE_SECTORS 0xFFFEu
#define SECTOR_ROWS 4

static const tc_mat34 AT_ORIGIN = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}};

/* The sector's record, made (at its origin) if it has none; NULL: the table is full. */
static tc_cast_moving_sector *moving_sector(tc_cast *c, uint16_t sector) {
    tc_cast_moving_sector *m;
    uint32_t i;
    for (i = 0; i < c->moving_sector_count; i++)
        if (c->moving_sectors[i].sector == sector) return &c->moving_sectors[i];
    if (c->moving_sector_count >= TC_CAST_MAX_MOVING_SECTORS) return NULL;
    m = &c->moving_sectors[c->moving_sector_count++];
    memset(m, 0, sizeof *m);
    m->sector = sector;
    m->world = AT_ORIGIN;
    return m;
}

static void save_sectors(uint32_t level, const tc_cast *c) {
    uint32_t i;
    uint16_t row;
    for (i = 0; i < c->moving_sector_count; i++) {
        const tc_cast_moving_sector *m = &c->moving_sectors[i];
        for (row = 0; m->kept && row < SECTOR_ROWS; row++) {
            level_save *s = place_save(level, SAVE_SECTORS, (uint16_t)(m->sector * SECTOR_ROWS + row));
            if (!s) return;
            s->size = 3 * sizeof(float);
            memcpy(s->bytes, &m->world.m[3 * row], s->size);
        }
    }
}

static void load_sectors(tc_cast *c) {
    uint32_t i, level = level_key(c);
    for (i = 0; i < g_save_count; i++) {
        const level_save *s = &g_saves[i];
        tc_cast_moving_sector *m;
        if (s->level != level || s->perso != SAVE_SECTORS || s->size != 3 * sizeof(float)) continue;
        if ((m = moving_sector(c, s->var / SECTOR_ROWS)) == NULL) return;
        memcpy(&m->world.m[3 * (s->var % SECTOR_ROWS)], s->bytes, s->size);
        m->kept = m->restored = true;
    }
}

static void save_actor(uint32_t level, const tc_cast_actor *a) {
    const tc_ai_dsg_def *d = &a->model.dsg;
    level_save *s;
    uint16_t k;
    if (!a->ai->model || !a->ai->dsg) return;
    if (a->entry->init_type == TC_CAST_INIT_ONCE_EVER && (s = place_save(level, a->entry->id, SAVE_REMOVED)) != NULL) {
        s->size = 1;
        s->bytes[0] = a->ai->dead;
    }
    for (k = 0; d->vars && k < d->count; k++) {
        int w = tc_ai_dsg_width(d->vars[k].type);
        if (!(d->vars[k].save & TC_AI_DSG_SAVE_LEVEL) || d->vars[k].offset + (uint32_t)w > d->size) continue;
        if ((s = place_save(level, a->entry->id, k)) == NULL) return;
        s->size = (uint8_t)w;
        memcpy(s->bytes, a->ai->dsg + d->vars[k].offset, (size_t)w);
    }
}

uint32_t tc_cast_level_saves_count(void) { return g_save_count; }

bool tc_cast_level_saves_get(uint32_t i, tc_cast_level_value *out) {
    const level_save *s = i < g_save_count ? &g_saves[i] : NULL;
    if (!s) return false;
    out->level = s->level;
    out->perso = s->perso;
    out->var = s->var;
    out->size = s->size;
    memcpy(out->bytes, s->bytes, sizeof(out->bytes));
    return true;
}

bool tc_cast_level_saves_put(const tc_cast_level_value *v) {
    level_save *s = place_save(v->level, v->perso, v->var);
    if (!s) return false;
    s->size = v->size <= sizeof(s->bytes) ? v->size : (uint8_t)sizeof(s->bytes);
    memcpy(s->bytes, v->bytes, s->size);
    return true;
}

void tc_cast_level_save(const tc_cast *c) {
    uint32_t i, level = level_key(c);
    for (i = 0; i < c->count; i++) save_actor(level, &c->actors[i]);
    save_sectors(level, c);
}

/* An actor's start: what an earlier visit left in its level-saved variables. */
static void load_actor(const tc_cast *c, tc_cast_actor *a) {
    const tc_ai_dsg_def *d = &a->model.dsg;
    const level_save *removed;
    uint32_t level;
    uint16_t k;
    if (!g_save_count || !a->ai->dsg) return;
    level = level_key(c);
    removed = find_save(level, a->entry->id, SAVE_REMOVED);
    if (removed && removed->bytes[0] && a->entry->init_type == TC_CAST_INIT_ONCE_EVER) {
        a->ai->dead = true;
        a->ai->active = false;
    }
    for (k = 0; d->vars && k < d->count; k++) {
        const level_save *s;
        if (!(d->vars[k].save & TC_AI_DSG_SAVE_LEVEL)) continue;
        s = find_save(level, a->entry->id, k);
        if (!s || s->size != tc_ai_dsg_width(d->vars[k].type) || d->vars[k].offset + s->size > d->size) continue;
        /* only a value the visit changed marks it: most of these persos are story characters whose saved flags never
         * moved, and for them the removal guard stays as it was on the first visit */
        if (memcmp(a->ai->dsg + d->vars[k].offset, s->bytes, s->size) != 0) a->ai->level_restored = true;
        memcpy(a->ai->dsg + d->vars[k].offset, s->bytes, s->size);
    }
}

/* The AI's start (tc_ai_init) with the cast's links and the entry's std game. */
static tc_result init_actor(tc_cast *c, tc_cast_actor *a) {
    const tc_cast_entry *e = a->entry;
    tc_ai_perso *p = a->ai;
    tc_result r = tc_ai_init(p, &a->model);
    if (r != TC_OK) return r;
    p->find = cast_find;
    p->find_user = c;
    p->main_actor = c->main_id;
    p->self_id = e->id;
    p->globals = &c->globals;
    p->level_name = c->main ? c->main->level_name : NULL; /* LevelIs (COND 62): the level, as for the main actor */
    p->world_id = c->level->cast.world;
    tc_cine_camera_reset(&p->camera, (a->entry->flags2 & TC_CAST2_CAMERA) != 0, TC_CAST2_CAMERA_MODE(a->entry->flags2));
    p->ways = c->level->ways.waypoint_count ? &c->level->ways : NULL;
    p->own_ways = tc_ways_of(&c->level->ways, e->id);
    p->each = cast_each;
    p->spawn = cast_spawn;
    p->probe = e->probes ? tc_cast_probe : NULL;
    p->family_type = e->family_type;
    p->active = e->active != 0 && !(e->flags & TC_CAST_SPAWN); /* a template: out until instanced (cast_spawn) */
    p->dead = e->dead != 0;
    p->reinit = e->init_type == TC_CAST_INIT_ON_REMOVAL;
    /* the port's switches on this perso, by the level's rules (tc_cast_rules) */
    p->keep_off_main = c->rules.keep_off_main && !(e->flags & TC_CAST_MAY_FORCE_MAIN);
    p->zones_of = e;
    p->brisk = c->rules.brisk_speakers && (e->flags & TC_CAST_TALK) != 0;
    p->removal_guard = c->rules.removal_guard && !(e->flags & (TC_CAST_SCENE | TC_CAST_SPAWN | TC_CAST_TALK));
    p->main_zone_rise = c->rules.main_zone_rise;
    p->run_mechanics = e->mechanics;
    p->run_animation = e->animation;
    p->radius2 = e->radius2;
    p->hit_points = p->hit_points_init = e->hit_points;
    p->hit_points_max = p->hit_points_max_init = e->hit_points_max;
    p->position = tc_v3(e->world.m[3], e->world.m[7], e->world.m[11]);
    p->heading = a->heading0;
    p->zone_placed = true;
    p->zone_place = p->position;
    p->zone_heading = p->heading;
    c->rng = c->rng * 1103515245u + 12345u;
    p->rng = c->rng;
    p->time_ms = c->main ? c->main->time_ms : p->time_ms;
    a->state_prev = p->state;
    a->frame_prev = p->state_frame;
    a->position_prev = p->position;
    a->rot_prev = tc_v3(0, 0, p->heading);
    memset(a->dyn, 0, sizeof(*a->dyn));
    a->dyn->card_type = 0xFFFF;
    tc_mec_walk_reset(&a->dyn->walk);
    a->sector.sector = e->sector;
    a->sector.position = p->position;
    a->sector.placed = 0;
    return TC_OK;
}

/* ... and what an earlier visit to the level left in it. */
static tc_result start_actor(tc_cast *c, tc_cast_actor *a) {
    tc_result r = init_actor(c, a);
    a->light_joined = false; /* from its start: its light waits for its first tick again */
    if (r == TC_OK) load_actor(c, a);
    return r;
}

/* The main actor's links the cast gives him (tc_cast_init). */
/* Ed's family number: 0, as it always was in the port (playtested). A 2026-12-11 change to 1 was reverted on 2026-12-12:
 * with it SE guards no longer took his blows. */
#define ED_FAMILY 0

static void link_main(tc_cast *c, tc_ai_perso *main) {
    const tc_level *l = c->level;
    main->family_type = ED_FAMILY;
    main->find = cast_find;
    main->find_user = c;
    main->self_id = c->main_id;
    main->globals = &c->globals;
    main->world_id = l->cast.world;
    main->ways = l->ways.waypoint_count ? &l->ways : NULL;
    main->own_ways = tc_ways_of(&l->ways, c->main_id);
    main->each = cast_each;
    main->spawn = cast_spawn;
    if (l->cast.main_zones.zone_count) {
        main->zones_of = &l->cast.main_zones;
        main->zones_follow = true;
    }
}

void tc_cast_detach_main(tc_cast *c) {
    uint32_t i;
    if (!c || !c->main) return;
    for (i = 0; i < c->ghost_count; i++) {
        tc_cast_ghost_perso *g = &c->ghosts[i];
        uint8_t *own;
        if (g->main_other < 0) continue;
        /* his copy goes with him: the ghost keeps the values in memory of its own (the layout stays borrowed) */
        own = (uint8_t *)tc_alloc(g->model.dsg.size ? g->model.dsg.size : 1);
        if (own && g->ai.dsg) memcpy(own, g->ai.dsg, g->model.dsg.size);
        else if (own) memset(own, 0, g->model.dsg.size ? g->model.dsg.size : 1);
        g->ai.dsg = own;
        g->main_other = TC_CAST_GHOST_OWN_MEMORY;
    }
    if (c->main->find_user == c) {
        c->main->find = NULL;
        c->main->find_user = NULL;
        c->main->globals = NULL;
        c->main->ways = NULL;
        c->main->own_ways = NULL;
        c->main->each = NULL;
        c->main->spawn = NULL;
        c->main->zones_of = NULL;
        c->main->zones_follow = false;
    }
    c->main = NULL;
}

/* Where the fix Ed stands for the main actor (CAST main_alias), his dsgvars are his ghost's (tc_ai.h alias_dsg). */
static void link_alias(tc_cast *c) {
    int32_t id = c->level->cast.main_alias, k;
    if (!c->main) return;
    c->main->alias_id = 0;
    c->main->alias_dsg = NULL;
    if (id <= 0 || (uint32_t)id >= c->id_count || (k = c->by_id[id]) < (int32_t)c->count ||
        (uint32_t)(k - (int32_t)c->count) >= c->ghost_count) return;
    c->main->alias_id = id;
    c->main->alias_dsg = &c->ghosts[k - (int32_t)c->count].ai;
}

void tc_cast_attach_main(tc_cast *c, tc_ai_perso *ai, tc_mec_dyn *dyn, tc_player *body, tc_brain brain) {
    tc_cast_actor *a;
    if (!c || !c->actors) return;
    a = &c->actors[c->count];
    if (c->main_actor != a) { /* his record, once */
        tc_cast_entry *e = &c->main_entry;
        memset(e, 0, sizeof(*e));
        e->id = (uint16_t)c->main_id;
        e->prso = e->family = 0xFFFF;
        e->family_type = ED_FAMILY;
        e->sector = TC_SECTOR_NONE;
        e->active = e->mechanics = e->animation = 1;
        e->flags = TC_CAST_ALWAYS_AWAKE;
        e->radius2 = -1;
        e->world = c->level->ed.start;
        c->main_collide = tc_cast_no_collide;
        c->main_collide.priority = c->level->pcol.main_priority;
        c->main_collide.meets = (c->level->pcol.main_flags & TC_PCOL_MEETS_PERSOS) != 0;
        e->collide = &c->main_collide;
        a->entry = e;
        a->sector.sector = TC_SECTOR_NONE;
        a->generated = -1;
        c->main_actor = a;
    }
    a->ai = ai;
    a->dyn = dyn;
    a->body = body;
    a->has_body = a->capsule = true;
    a->brain = brain;
}

void tc_cast_set_main(tc_cast *c, tc_ai_perso *main) {
    uint32_t i, k;
    if (!c) return;
    if (c->main && c->main != main) tc_cast_detach_main(c);
    c->main = main;
    if (!main) return;
    link_main(c, main);
    /* the ghosts he keeps a copy of (the camera) share his copy again, as tc_cast_init sets them up */
    for (i = 0; i < c->ghost_count; i++) {
        tc_cast_ghost_perso *g = &c->ghosts[i];
        if (g->main_other != TC_CAST_GHOST_OWN_MEMORY || !main->model) continue;
        for (k = 0; k < main->model->other_count; k++) {
            const tc_ai_other *o = &main->model->others[k];
            if (o->id != g->ai.self_id || !main->other_dsg) continue;
            tc_free(g->ai.dsg);
            g->ai.dsg = main->other_dsg[k];
            g->model.dsg = o->dsg;
            g->ai.position = main->other_positions[k];
            g->ai.read_only_for_cast = c->rules.camera_read_only && o->role == 1;
            g->main_other = (int32_t)k;
            break;
        }
    }    link_alias(c);
}

tc_result tc_cast_init(tc_cast *c, const tc_level *l, tc_ai_perso *main) {
    const tc_cast_data *d = &l->cast;
    uint32_t i, j, n = 0;
    memset(c, 0, sizeof(*c));
    c->globals.powers = TC_AI_POWERS_ALL; /* port: every power from the start (tc_ai.h) */
    tc_cine_reset(&c->globals.cine);
    c->globals.pick_checkpoint = true; /* the level's arrival saves (GAM_Initeng_0040de70's "Auto save") */
    c->globals.lives = 3; /* a new game's (the user, 2026-11-12; the exe's start value is not read); a level change carries them */
    c->globals.inv = d->inv; /* the inventory objects (PROC 142, FUNC 95-97) */
    c->globals.inv_count = d->inv_count;
    c->level = l;
    tc_cast_rules_for(&c->rules, l->edition);
    c->main = main;
    c->main_id = d->main_actor;
    c->rng = 0xCA57u;
    c->main_carrier = -1;
    if (main) link_main(c, main);
    if (!d->count) return TC_OK;
    c->states = (tc_ai_state **)tc_calloc(d->family_count ? d->family_count : 1, sizeof(*c->states));
    c->sounds = (tc_ai_sound **)tc_calloc(d->family_count ? d->family_count : 1, sizeof(*c->sounds));
    c->sound_count = (uint32_t *)tc_calloc(d->family_count ? d->family_count : 1, sizeof(uint32_t));
    c->actors = (tc_cast_actor *)tc_calloc(d->count + 1u, sizeof(tc_cast_actor)); /* + the main character's (main_actor) */
    c->by_prso = (int32_t *)tc_calloc(l->perso_count ? l->perso_count : 1, sizeof(int32_t));
    c->prso_off = (uint8_t *)tc_calloc(l->perso_count ? l->perso_count : 1, 1);
    for (i = 0; i < d->count; i++) if (d->entries[i].id + 1u > c->id_count) c->id_count = d->entries[i].id + 1u;
    for (i = 0; i < d->ghost_count; i++) if (d->ghosts[i].id + 1u > c->id_count) c->id_count = d->ghosts[i].id + 1u;
    c->ghosts = (tc_cast_ghost_perso *)tc_calloc(d->ghost_count ? d->ghost_count : 1, sizeof(tc_cast_ghost_perso));
    if (!c->ghosts) goto oom;
    c->by_id = (int32_t *)tc_calloc(c->id_count ? c->id_count : 1, sizeof(int32_t));
    if (!c->states || !c->sounds || !c->sound_count || !c->actors || !c->by_prso || !c->prso_off || !c->by_id) goto oom;
    for (i = 0; i <= d->count; i++) { /* their own records (the main character's: his, tc_cast_attach_main) */
        c->actors[i].ai = &c->actors[i].own_ai;
        c->actors[i].dyn = &c->actors[i].own_dyn;
        c->actors[i].body = &c->actors[i].own_body;
    }
    for (i = 0; i < c->id_count; i++) c->by_id[i] = -1;
    for (i = 0; i < l->perso_count; i++) c->by_prso[i] = -1;
    for (i = 0; i < d->family_count; i++)
        if (!family_states(c, i)) goto oom;
    for (i = 0; i < d->count; i++) {
        const tc_cast_entry *e = &d->entries[i];
        const tc_cast_family *f;
        tc_cast_actor *a = &c->actors[n];
        tc_result r;
        if (!e->size || e->family >= d->family_count) continue;
        f = &d->families[e->family];
        r = tc_ai_model_load_scripts(&a->model, e->scripts, e->size);
        if (r == TC_ERR_OUT_OF_MEMORY) goto oom;
        if (r != TC_OK) continue; /* unreadable scripts: left out */
        if (e->tables_size && (r = tc_ai_model_load_tables(&a->model, e->tables, e->tables_size)) != TC_OK) {
            tc_ai_model_free(&a->model);
            if (r == TC_ERR_OUT_OF_MEMORY) goto oom;
            continue;
        }
        a->model.states = c->states[e->family];
        a->model.root = c->level->cast.families[e->family].root;
        a->model.root_count = c->level->cast.families[e->family].root_count;
        a->model.zde = e->collide->zde; /* its collide set's: each perso's own */
        a->model.state_count = f->state_count;
        a->model.initial_state = e->initial_state < f->state_count ? e->initial_state : 0;
        a->model.sounds = c->sounds[e->family];
        a->model.sound_count = c->sound_count[e->family];
        a->entry = e;
        a->generated = -1;
        a->heading0 = tc_heading_of(&e->world);
        if ((r = start_actor(c, a)) != TC_OK) {
            detach(&a->model);
            tc_ai_model_free(&a->model);
            if (r == TC_ERR_OUT_OF_MEMORY) goto oom;
            continue;
        }
        for (j = 0; j < l->perso_light_count && !a->light; j++)
            if (l->perso_lights[j].perso == e->id) a->light = &l->perso_lights[j];
        if (a->light) {
            a->light_far = a->light->light.far_range, a->light_step = a->light->pulse_step;
            a->light_on = a->light->light.on != 0;
            memcpy(a->light_color, a->light->light.color, sizeof(a->light_color));
        }
        c->by_id[e->id] = (int32_t)n;
        if (e->prso < l->perso_count) c->by_prso[e->prso] = (int32_t)n;
        n++;
    }
    c->count = n;
    load_sectors(c); /* the turned rooms an earlier visit left */
    for (i = 0; i < d->ghost_count; i++) { /* after the actors: their ids map past count */
        const struct tc_cast_ghost *g = &d->ghosts[i];
        tc_cast_ghost_perso *gp = &c->ghosts[c->ghost_count];
        tc_result r;
        uint32_t k;
        gp->main_other = -1;
        /* one the main actor keeps a copy of (the camera: his driver feeds its live eye there; the skier's fix game
         * perso): share his copy, so the cast and he see the same */
        for (k = 0; main && main->model && k < main->model->other_count; k++)
            if (main->model->others[k].id == g->id) gp->main_other = (int32_t)k;
        r = tc_ai_model_load_dsg(&gp->model, g->dsg, g->size);
        if (r == TC_ERR_OUT_OF_MEMORY) goto oom;
        if (r != TC_OK || (r = tc_ai_init(&gp->ai, &gp->model)) != TC_OK) {
            tc_ai_model_free(&gp->model);
            if (r == TC_ERR_OUT_OF_MEMORY) goto oom;
            continue;
        }
        gp->ai.position = g->position;
        if (gp->main_other >= 0) { /* his memory and layout instead of its own */
            const tc_ai_other *o = &main->model->others[gp->main_other];
            tc_free(gp->ai.dsg);
            gp->ai.dsg = main->other_dsg[gp->main_other];
            tc_ai_model_free(&gp->model);
            gp->model.dsg = o->dsg;  /* borrowed: detached before the free */
            gp->ai.position = main->other_positions[gp->main_other];
            gp->ai.read_only_for_cast = c->rules.camera_read_only && o->role == 1; /* the camera */
        }
        gp->fix_role = g->fix_role;
        gp->ai.self_id = g->id;
        gp->ai.main_actor = c->main_id;
        gp->ai.world_id = d->world;
        gp->ai.find = cast_find;
        gp->ai.find_user = c;
        if (g->id < c->id_count && c->by_id[g->id] < 0) c->by_id[g->id] = (int32_t)(c->count + c->ghost_count);
        c->ghost_count++;
    }
    link_alias(c);
    return TC_OK;
oom:
    c->count = n;
    tc_cast_free(c);
    return TC_ERR_OUT_OF_MEMORY;
}

void tc_cast_free(tc_cast *c) {
    uint32_t i, k;
    if (!c) return;
    if (c->surface_z0 && c->sectors && c->sectors->surface_count == c->surface_count) /* the level's water as it loaded */
        memcpy((float *)c->sectors->surface_z, c->surface_z0, sizeof(float) * c->surface_count);
    tc_free(c->surface_z0);
    c->surface_z0 = NULL;
    tc_free(c->alias_saved);
    c->alias_saved = NULL;
    for (i = 0; c->actors && i < c->count; i++) {
        tc_ai_free(c->actors[i].ai);
        detach(&c->actors[i].model);
        tc_ai_model_free(&c->actors[i].model);
    }
    for (i = 0; c->ghosts && i < c->ghost_count; i++) {
        if (c->ghosts[i].main_other >= 0) { /* borrowed from the main actor */
            c->ghosts[i].ai.dsg = NULL;
            memset(&c->ghosts[i].model.dsg, 0, sizeof(c->ghosts[i].model.dsg));
        } else if (c->ghosts[i].main_other == TC_CAST_GHOST_OWN_MEMORY) { /* its memory, his model's layout */
            memset(&c->ghosts[i].model.dsg, 0, sizeof(c->ghosts[i].model.dsg));
        }
        tc_ai_free(&c->ghosts[i].ai);
        tc_ai_model_free(&c->ghosts[i].model);
    }
    tc_free(c->ghosts);
    for (i = 0; c->states && i < c->level->cast.family_count; i++) {
        if (!c->states[i]) continue;
        for (k = 0; k < c->level->cast.families[i].state_count; k++) tc_free(c->states[i][k].transitions);
        tc_free(c->states[i]);
    }
    for (i = 0; c->sounds && i < c->level->cast.family_count; i++) tc_free(c->sounds[i]);
    if (c->main && c->main->find_user == c) {
        c->main->find = NULL;
        c->main->find_user = NULL;
        c->main->globals = NULL;
        c->main->ways = NULL;
        c->main->own_ways = NULL;
        c->main->each = NULL;
        c->main->spawn = NULL;
        c->main->zones_of = NULL;
        c->main->zones_follow = false;
    }
    tc_free(c->states);
    tc_free(c->sounds);
    tc_free(c->sound_count);
    tc_free(c->actors);
    tc_free(c->by_id);
    tc_free(c->by_prso);
    tc_free(c->prso_off);
    memset(c, 0, sizeof(*c));
}

/* GAM_0042a8d0 from GAM_PlayAnim_Update_00415c00, before the AI: a playing animation with root motion this frame writes its
 * direction and length into the proposal ([7..9], [10]). The go-to meta-actions (Pursuit, RunAway, GoToWP ...) drop the
 * direction and keep that speed, so a perso chases at its run cycle's pace: the scripts set no speed of their own. A zero
 * row leaves the proposal as it was. */
static void root_to_proposal(tc_ai_perso *p) {
    const tc_ai_state *st = &p->model->states[p->state];
    float *pr = p->motion.proposal, len;
    tc_vec3 row;
    if (!st->root_count || p->state_ended) return; /* held at its end: no frame passes (tc_mec_root_motion) */
    row = p->model->root[st->root_first + (p->state_frame > 0 ? (uint32_t)p->state_frame % st->root_count : 0)];
    row = tc_v3_scale(row, (float)p->frame_rate); /* units per animation frame -> per second, as ground_wanted */
    if ((len = tc_v3_length(row)) == 0) return;
    pr[7] = row.x / len, pr[8] = row.y / len, pr[9] = row.z / len;
    pr[10] = len;
}

/* AI_00488010 SetPositionFrom on an actor (its own PROC 27, or another's PROC 27 / 8: tc_ai_perso.place_requested): one
 * with dynamics (AI_00492010 / AI_00491f80 return without: carota's spring on its platform stays there, whatever place
 * IVP_plate_forme1 gives it) is put there, off its carrier, its contacts kept
 * (GAM_00428ea0), its sector looked up again (the exe's two calls put it 0.5 higher, then at the place: DAT_004d2cc0 =
 * -0.5, DAT_004d2cc8 = 0.5). The activation (GAM_Objinit_004199f0) is the interpreter's. */
static void place_actor(tc_cast *c, tc_cast_actor *a, tc_vec3 at, const tc_sectors *s) {
    tc_ai_perso *p = a->ai;
    if (!(a->entry->flags2 & TC_CAST2_DYNAMICS)) return;
    p->parent = 0;
    p->position = a->position_prev = at;
    if (a->has_body && a->body) {
        a->body->position = at;
        a->body->velocity = tc_v3(0, 0, 0);
        a->body->placed++;
    }
    a->dyn->velocity = tc_v3(0, 0, 0);
    { /* the exe's placement (FUN_004a7a2b, FUN_004a82ac) sets the position and its snapshots but leaves the contact report
       * alone: a grounded type 12 glides on at its height. Cleared until 2026-12-15, carota's red carrots
       * (JET_DieuKRot*), which PROC 27 puts back inside their pen, fell through the floor for good there */
        tc_mec_walk w = a->dyn->walk;
        tc_mec_walk_reset(&a->dyn->walk);
        a->dyn->walk.report = w.report;
        a->dyn->walk.report_prev = w.report_prev;
        a->dyn->walk.ground_normal = w.ground_normal;
        a->dyn->walk.ground_grip = w.ground_grip;
    }
    if (s && a->sector.sector != TC_SECTOR_NONE) tc_sector_place(&a->sector, s, at);
    c->placed++;
}

/* One perso's frame (GAM_00428070 for a marked perso): awake when the main character's sector or its activity list
 * (+0x64) holds it (GAM_00428490), or it is on the engine's always-awake list (0x8c172c, marked every frame by the
 * main loop at 0x428a8f); then its AI within the activation radius, its animation (docs/ENGINE.md). */
/* What its scripts asked of its light this step (PROC 126-128), taken. */
static void take_light(tc_cast_actor *a) {
    tc_ai_perso *p = a->ai;
    if (p->light_state >= 0 && a->light) a->light_on = p->light_state != 0;
    if (p->light_colored && a->light) memcpy(a->light_color, p->light_color, sizeof(a->light_color));
    p->light_state = -1;
    p->light_colored = false;
}

/* A pulsing light, a frame (0x434890): its far grows by the step and turns back past its largest or below 0. Port: a
 * tick of the cast is the exe's frame. */
static void pulse_light(tc_cast_actor *a) {
    float far;
    if (!a->light || !a->light->pulse || !a->light_on) return;
    far = a->light_far + a->light_step;
    if (far > a->light->pulse_max || far < 0) {
        a->light_step = -a->light_step;
        far += 2 * a->light_step;
    }
    a->light_far = far;
}

bool tc_cast_light(const tc_cast *c, const tc_cast_actor *a, float t, tc_light *out) {
    const tc_ai_perso *p = a ? a->ai : NULL;
    tc_vec3 pos, axis;
    (void)c;
    if (!p || !p->active || !a->light_joined || !a->light_on) return false;
    *out = a->light->light;
    out->on = 1;
    memcpy(out->color, a->light_color, sizeof(out->color));
    if (a->light->pulse) out->near_range = 0, out->far_range = a->light_far;
    t = fminf(1, fmaxf(0, t));
    pos = tc_v3_add(a->position_prev, tc_v3_scale(tc_v3_sub(p->position, a->position_prev), t));
    out->position = tc_v3_add(pos, tc_v3_rotate(tc_v3(0, 0, p->heading), a->light->offset));
    axis = tc_v3(a->entry->world.m[2], a->entry->world.m[6], a->entry->world.m[10]);
    out->direction = tc_v3_normalize(tc_v3_rotate(tc_v3(0, 0, p->heading - a->heading0), axis));
    return true;
}

static void step_actor(tc_cast *c, tc_cast_actor *a, float dt, const tc_sectors *s, uint16_t main_sector,
                       tc_vec3 main_pos) {
    uint32_t k;
    {
        tc_ai_perso *p = a->ai;
        bool think, animate, was_active, holding, moves;
        float d2;
        a->state_prev = p->state;
        a->frame_prev = p->state_frame;
        a->position_prev = p->position;
        a->rot_prev = a->dyn->tilted ? a->dyn->rot : tc_v3(0, 0, p->heading);
        a->thought = false;
        pulse_light(a);
        if (p->reinit_requested) { /* PROC 257 on a perso that comes back (std game +0x20 = 1): from its start, out */
            uint16_t serial = p->sound_serial; /* its stopped sounds stay stopped */
            tc_ai_free(p);
            if (start_actor(c, a) != TC_OK) { memset(p, 0, sizeof(*p)); return; }
            p->active = false;
            p->sound_serial = serial;
        }
        if (p->place_requested) { /* another perso's SetPositionFrom, since its last step */
            p->place_requested = false;
            place_actor(c, a, p->place_at, s);
        }
        if (c->main) p->screen_covered = c->main->screen_covered; /* GameState63: the engine's */
        if (!p->model || !p->active) { a->awake = false; return; }
        /* port (2026-11-17, the user's north lock): the perso that holds the main actor (he is in the fix Ed's hold B15
         * or its wait B102, by its force) stays awake until it lets him go. north's lift (KEV_Plate_Forme_Joyeuse) holds
         * Ed while its camera shot looks into another sector; asleep there, it never reached its release (B103 after
         * 6.5 s) and Ed stood still for good. Awake only: whether it thinks is still the exe's radius test below (the lift
         * holds with radius "always"). Until 2026-11-18 it thought too, whatever the radius, and north's zone teleports
         * (KEV_ChangementSousMap, radius 4) looped: after the teleport Ed's own B63 puts him in B102 (dsg142 == 1, R34
         * frees him 1.5 s later), so the teleport perso, 70 units away, still "held" him, saw GameState63 true and teleported
         * him again, for good (the user's recording 2026-11-18_103949) */
        holding = c->main && c->main != p && c->main->forced_by == (int32_t)a->entry->id &&
                  (c->main->normal.behaviour == 15 || c->main->normal.behaviour == 102);
        a->awake = holding || (a->entry->flags & TC_CAST_ALWAYS_AWAKE) || !s || main_sector == TC_SECTOR_NONE ||
                   a->sector.sector == TC_SECTOR_NONE || tc_sectors_active(s, main_sector, a->sector.sector);
        if (!a->awake) return;
        c->awake++;
        d2 = tc_v3_length_sq(tc_v3_sub(p->position, main_pos));
        p->main_distance2 = d2;
        p->time_ms = c->main ? c->main->time_ms : p->time_ms + (uint32_t)(dt * 1000 + 0.5f);
        if (d2 <= TC_CAST_NEAR * TC_CAST_NEAR) p->near_main_ms = p->time_ms ? p->time_ms : 1;
        p->world = c->sight ? c->sight : c->world; /* FUNC 162's probe: the static world as drawn */
        think = (p->radius2 < 0 || p->radius2 > d2) && !p->frozen; /* GAM_PersoFrame_0042b520; frozen: a prop */
        if ((a->entry->flags & TC_CAST_TALK) && !a->talking) { /* port: its scene waits for him */
            a->talking = c->talk_press && tc_cast_talk_reach(c, a, main_pos);
            think = think && a->talking;
        }
        animate = p->run_mechanics || p->run_animation;
        was_active = p->active && !p->frozen;
        /* a prop (the removal guard's stand-in for a perso the exe deactivated or removed) does not move: the exe steps
         * neither. cock01's skaters (PAT_FrigoPatineur*) deactivate themselves in their first schedule, after which it set
         * them going (GoToWaypoint, GoOverWay): kept as props, their mechanics carried them along that move for good,
         * through the walls (the user's recording 2026-11-20_023738); the tape shows them only once activated (29 s) */
        moves = p->run_mechanics && !p->frozen && (a->entry->flags2 & TC_CAST2_DYNAMICS) != 0; /* GAM_MecFrame_0042b2b0 */
        if (moves && p->model->state_count) root_to_proposal(p);
        tc_ai_step_parts(p, dt, think, animate);
        if (p->run_mechanics || p->run_animation) a->posed = true; /* after its AI, as the exe poses it */
        if (p->launch_channel >= 0) launch(c, a, (uint32_t)p->launch_channel); /* its animation's launch event */
        /* saved: here (it took itself out, or the removal guard kept it: a save point's radius may exceed TC_CAST_NEAR) */
        if (was_active && (!p->active || p->frozen) && (a->entry->flags & TC_CAST_SAVE_POINT) && c->main) {
            c->globals.pick_checkpoint = true;
            c->globals.save_serial++;
        }
        /* the game's requests (the engine states the scripts set): the cover, a level change */
        if (p->cover_requested) p->cover_requested = false, c->game_cover = true;
        if (p->change_level >= 0) {
            const tc_ai_model *m = p->model;
            if ((uint32_t)p->change_level < m->string_count) {
                c->game_level = m->strings[p->change_level];
                c->game_place = (uint32_t)p->change_place < m->string_count ? m->strings[p->change_place] : NULL;
                c->game_camera_place = (uint32_t)p->change_camera_place < m->string_count ? m->strings[p->change_camera_place]
                                                                                       : NULL;
            }
            p->change_level = p->change_place = p->change_camera_place = -1;
        }
        if (p->motion.teleport_set) place_actor(c, a, p->motion.teleport, s); /* its own SetPositionFrom */
        a->thought = think;
        a->light_joined |= think && a->light;
        take_light(a);
        c->thinking += think;
        if (moves && !p->frozen && !tc_cast_mechanics(c, a, dt)) { /* (frozen by this very step: from now on); port: turning
                                                                  * in place stands in for the others */
            if (p->motion.heading_set) p->heading = p->motion.heading;
            else if (p->motion.turning) p->heading += p->motion.turn_speed * dt;
        }
        if (s && a->sector.sector != TC_SECTOR_NONE && (p->position.x != a->sector.position.x ||
                                                       p->position.y != a->sector.position.y ||
                                                       p->position.z != a->sector.position.z))
            tc_sector_move(&a->sector, s, p->position); /* GAM_0042c810: through the portals it crossed */
        for (k = 0; k < p->sound_count; k++)
            report_sound(c, a, p, k);
    }
}

/* tc_obstacle.mass: a walker's, where the level's rules push (tc_cast_rules.pushing: its playing state's card, +4;
 * 0x51b342). */
static float pushable_mass(const tc_cast *c, const tc_cast_actor *a) {
    const tc_cast_family *f = &c->level->cast.families[a->entry->family];
    uint16_t k = f->cards && a->ai->state < f->state_count ? f->cards[a->ai->state] : 0xFFFF;
    const tc_ai_card *card = k != 0xFFFF ? &c->level->cast.cards[k] : NULL;
    if (!c->rules.pushing || !card || (card->type != 0 && card->type != 4)) return 0;
    return tc_ai_card_f32(card, 4);
}

/* Its obstacle (tc_obstacle.h) where it is now: its state animation's current frame at its matrix; not met while it is
 * out or dead (FUN_0043c640) or not drawn. */
static void pose_obstacle(tc_cast *c, tc_cast_actor *a) {
    tc_obstacle *ob = a->obstacle;
    tc_mat34 w;
    const tc_cast_anim *an;
    tc_sample sm;
    if (!ob) return;
    if (!tc_cast_pose(c, a, 1, &w, &an, &sm)) {
        ob->live = false;
        return;
    }
    ob->live = a->ai->active && !a->ai->dead;
    ob->sector = a->sector.sector;
    ob->zone_mask = tc_obstacle_zone_mask(ob, a->ai->state); /* its ZDR zones of the playing state */
    ob->mass = pushable_mass(c, a);
    ob->velocity = a->dyn->velocity;
    tc_obstacle_pose(ob, &w, &an->transforms[(size_t)sm.s0 * an->channel_count], &an->shown[(size_t)sm.s0 * an->channel_count],
                     an->channel_count);
}

/* Its part zones (tc_ai_perso.part_pose) where its state animation's current frame shows their objects, as its obstacle
 * is posed; none while it is out or not drawn. */
static void pose_part_zones(const tc_cast *c, tc_cast_actor *a) {
    tc_ai_perso *p = a->ai;
    const tc_zde_set *z;
    const tc_cast_anim *an;
    tc_mat34 w;
    tc_sample sm;
    uint32_t ch;
    uint16_t k;
    if (!p->part_pose) return;
    p->part_shown = 0;
    if (!tc_cast_pose(c, a, 1, &w, &an, &sm)) return;
    z = &p->model->zde;
    for (k = 0; k < z->zone_count && k < 32; k++)
        for (ch = 0; z->zones[k].part && ch < an->channel_count; ch++) {
            size_t at = (size_t)sm.s0 * an->channel_count + ch;
            if (an->shown[at] != z->zones[k].object) continue;
            p->part_pose[k] = tc_m34_mul(&w, &an->transforms[at]);
            p->part_shown |= 1u << k;
            break;
        }
}

/* Where its collision is now: its obstacle and its part zones. */
static void pose_actor(tc_cast *c, tc_cast_actor *a) {
    pose_obstacle(c, a);
    pose_part_zones(c, a);
}

static void begin_step(tc_cast *c) {
    uint32_t i;
    c->sounds_out_count = 0;
    c->audible_out = 0;
    c->awake = c->thinking = 0;
    for (i = 0; i < c->count; i++) /* the zones each hit test sees this tick: the states the tick began in (tc_ai.h) */
        c->actors[i].ai->zone_state = (uint16_t)(c->actors[i].ai->state + 1u);
    if (c->main) c->main->zone_state = (uint16_t)(c->main->state + 1u);
    for (i = 0; i < c->ghost_count; i++) { /* the shared ones: where the main actor's host says they are (the camera's
                                              * eye), the camera where the scripts' shot put it (tc_cast_set_scripts_eye) */
        tc_cast_ghost_perso *g = &c->ghosts[i];
        if (g->main_other >= 0 && c->main && c->main->other_positions)
            g->ai.position = g->ai.shown_position = c->main->other_positions[g->main_other];
        if (g->ai.read_only_for_cast && c->has_scripts_eye) g->ai.position = c->scripts_eye;
    }
}

/* The persos hung under another (PROC 12 / 13, tc_ai_perso.parent): each moved and turned as its parent was since it was
 * last followed. Port: once, at the tick's end, about the vertical axis (the exe's tree carries the whole matrix; the
 * parents the scripts name only turn about it), in the level's order, so a parent's parent should come first. A walker
 * that stands on something rides that instead (its integrator re-parents it, tc_mec_walk.carrier). */
static void follow_parents(tc_cast *c) {
    uint32_t i;
    for (i = 0; i < c->count; i++) {
        tc_cast_actor *a = &c->actors[i];
        tc_ai_perso *p = a->ai;
        const tc_ai_perso *q;
        tc_vec3 d;
        float turn;
        if (!p->model || p->parent <= 0) continue;
        q = cast_find(c, p->parent);
        if (!q || !q->model || p->standing_on > 0) {
            p->parent = 0;
            continue;
        }
        turn = q->heading - p->parent_heading;
        d = tc_v3_sub(p->position, p->parent_at);
        d = tc_v3(d.x * cosf(turn) - d.y * sinf(turn), d.x * sinf(turn) + d.y * cosf(turn), d.z);
        d = tc_v3_add(q->position, d);
        p->parent_at = q->position;
        p->parent_heading = q->heading;
        if (turn == 0 && d.x == p->position.x && d.y == p->position.y && d.z == p->position.z) continue;
        p->position = d;
        p->heading += turn;
        if (c->sectors && a->sector.sector != TC_SECTOR_NONE) tc_sector_move(&a->sector, c->sectors, p->position);
        pose_actor(c, a);
    }
}

/* The exe's order (docs/ENGINE.md "The frame"): the run-first list (0x8c1738, GAM_004287b0: the platforms, lifts,
 * crates) before the dynamic world's walk (GAM_00428550). Port: in level perso order (the exe walks the list's order).
 * The first part of tc_cast_tick, so what the main character stands on has moved before him. */
static void keep_alias(tc_cast *c);

static void step_first(tc_cast *c, float dt, const tc_sectors *s, uint16_t main_sector) {
    uint32_t i;
    tc_vec3 main_pos;
    keep_alias(c); /* once, before the first tick */
    c->main_sector = main_sector;
    c->globals.cine.clock_ms += (uint32_t)lroundf(1000 * dt);
    begin_step(c);
    c->sectors = s;
    main_pos = main_place(c, &main_sector);
    for (i = 0; i < c->count; i++)
        if (c->actors[i].entry->flags & TC_CAST_RUN_FIRST) {
            step_actor(c, &c->actors[i], dt, s, main_sector, main_pos);
            pose_actor(c, &c->actors[i]);
        }
}

const tc_mat34 *tc_cast_sector_matrix(const tc_cast *c, uint16_t sector) {
    uint32_t i;
    for (i = 0; i < c->moving_sector_count; i++)
        if (c->moving_sectors[i].sector == sector) return &c->moving_sectors[i].world;
    return NULL;
}

/* This tick's ActivatePerso / DeactivatePerso of persos not in the cast (tc_ai_globals.activation_orders): their
 * collision and drawing on or off, as GAM_Objinit_004199f0 / 00419a10 set std game +0x18 (activation does nothing to a
 * dead one). Only those with an obstacle (PCOL) are known by id here; one without any collision is left drawn. */
static void take_activations(tc_cast *c) {
    tc_ai_globals *g = &c->globals;
    uint32_t i;
    for (i = 0; i < g->activation_order_count; i++) {
        int32_t id = g->activation_orders[i] < 0 ? -g->activation_orders[i] : g->activation_orders[i];
        tc_obstacle *ob = tc_obstacles_find(c->obstacles, id);
        if (!ob || (ob->flags & TC_PCOL_CAST)) continue;
        if (g->activation_orders[i] > 0 && (ob->flags & TC_PCOL_DEAD)) continue;
        ob->live = g->activation_orders[i] > 0;
        if (ob->data->prso < c->level->perso_count) c->prso_off[ob->data->prso] = !ob->live;
    }
    g->activation_order_count = 0;
}

/* The exe's table of moving sectors: this tick's orders (tc_ai_globals.sector_orders), then each record's step, as the
 * frame does after the persos (GAM_00429d00, from 0x428a69's step 7). Port: the sector's static triangles follow
 * (tc_collision_move_sector); the persos standing in it do not yet (GAM_004299e0 moves those of its character list that
 * are flagged or stand on it). */
static void move_sectors(tc_cast *c, float dt) {
    tc_ai_globals *g = &c->globals;
    float ms = dt * 1000;
    uint32_t i;
    for (i = 0; i < g->sector_order_count; i++) {
        const tc_ai_sector_order *o = &g->sector_orders[i];
        tc_cast_moving_sector *m = moving_sector(c, o->sector); /* GAM_0042a000 / GAM_00429ef0: a new record, while there is room */
        if (!m) continue;
        if (o->kind == TC_AI_SECTOR_KEEP) m->kept = true;
        else if (o->kind == TC_AI_SECTOR_TURN) { /* GAM_0042a100: the axis and pivot, then GAM_00429e80 */
            m->axis = o->a;
            m->pivot = o->b;
            m->angle_target = m->angle + o->angle;
            m->rate = o->ms ? o->angle / (float)o->ms : o->angle;
            m->turning = true;
        } else { /* GAM_0042a350 (to a place) / GAM_0042a270 (by a vector) -> GAM_0042a1c0 */
            tc_vec3 at = tc_v3(m->world.m[3], m->world.m[7], m->world.m[11]);
            tc_vec3 by = o->kind == TC_AI_SECTOR_TO ? tc_v3_sub(o->a, at) : o->a;
            m->target = tc_v3_add(at, by);
            m->velocity = o->ms ? tc_v3_scale(by, 1.0f / (float)o->ms) : by; /* DAT_004d2248 = 1; no time: the whole of it */
            m->moving = true;
        }
    }
    g->sector_order_count = 0;
    for (i = 0; i < c->moving_sector_count; i++) {
        tc_cast_moving_sector *m = &c->moving_sectors[i];
        bool changed = m->restored;
        m->restored = false;
        if (m->turning) { /* this frame's share of the angle, the last one what is left */
            float left = m->angle_target - m->angle, step = ms * m->rate;
            tc_vec3 a = m->axis;
            float len = tc_v3_length(a);
            if (left < 0 ? step <= left : left <= step) { step = left; m->turning = false; }
            m->angle += step;
            if (len > 1e-6f && step != 0) { /* x -> R (x - pivot) + pivot, before the matrix it has (GAM_00429b40) */
                float co = cosf(step), si = sinf(step), t = 1 - co;
                tc_mat34 r, w = m->world;
                a = tc_v3_scale(a, 1 / len);
                r.m[0] = t * a.x * a.x + co;       r.m[1] = t * a.x * a.y - si * a.z; r.m[2] = t * a.x * a.z + si * a.y;
                r.m[4] = t * a.x * a.y + si * a.z; r.m[5] = t * a.y * a.y + co;       r.m[6] = t * a.y * a.z - si * a.x;
                r.m[8] = t * a.x * a.z - si * a.y; r.m[9] = t * a.y * a.z + si * a.x; r.m[10] = t * a.z * a.z + co;
                r.m[3] = r.m[7] = r.m[11] = 0;
                {
                    tc_vec3 back = tc_m34_vector(&r, m->pivot);
                    r.m[3] = m->pivot.x - back.x; r.m[7] = m->pivot.y - back.y; r.m[11] = m->pivot.z - back.z;
                }
                m->world = tc_m34_mul(&r, &w);
                changed = true;
            }
        }
        if (m->moving) { /* towards the target while it is still ahead, then on it */
            tc_vec3 at = tc_v3(m->world.m[3], m->world.m[7], m->world.m[11]), left = tc_v3_sub(m->target, at), step = left;
            if (tc_v3_dot(m->velocity, left) > 0) step = tc_v3_scale(m->velocity, ms);
            else m->moving = false;
            m->world.m[3] += step.x; m->world.m[7] += step.y; m->world.m[11] += step.z;
            changed = true;
        }
        if (changed && c->world) tc_collision_move_sector(c->world, m->sector, &m->world);
    }
}

/* The exe's SrfMove table (GAM_00429610: the target and a constant rate per ms, the whole change in one frame without a
 * time; GAM_00429520 each frame: on by the rate, held at the target once it passes it). The heights are the level's
 * (tc_sectors.surface_z, written in place: its persos' water, the viewer's water planes and drawn surfaces read them). */
static void move_surfaces(tc_cast *c, float dt, const tc_sectors *s) {
    tc_ai_globals *g = &c->globals;
    float ms = dt * 1000, *z = s ? (float *)s->surface_z : NULL; /* the level's, moved in place */
    uint32_t i, k;
    if (z && !c->surface_z0 && s->surface_count) { /* the heights it loaded with (the viewer's drawn surfaces' offset) */
        if ((c->surface_z0 = (float *)tc_alloc(sizeof(float) * s->surface_count)) != NULL) {
            memcpy(c->surface_z0, s->surface_z, sizeof(float) * s->surface_count);
            c->surface_count = s->surface_count;
        }
    }
    g->surface_z = s ? s->surface_z : NULL;
    g->surface_count = s ? s->surface_count : 0;
    for (i = 0; i < g->surface_order_count; i++) {
        const tc_ai_surface_order *o = &g->surface_orders[i];
        float now, target;
        if (!z || o->surface >= s->surface_count) continue;
        now = z[o->surface];
        if (o->kind == TC_AI_SURFACE_ADD) { z[o->surface] = now + o->value; continue; }
        target = o->kind == TC_AI_SURFACE_TO ? o->value : now + o->value;
        for (k = 0; k < c->moving_surface_count && c->moving_surfaces[k].surface != o->surface; k++) {}
        if (k == c->moving_surface_count) {
            if (k >= TC_CAST_MAX_MOVING_SECTORS) continue;
            c->moving_surface_count++;
            c->moving_surfaces[k].surface = o->surface;
        }
        c->moving_surfaces[k].moving = true;
        c->moving_surfaces[k].target = target;
        c->moving_surfaces[k].rate = o->ms ? (target - now) / (float)o->ms : target - now;
    }
    g->surface_order_count = 0;
    for (i = 0; z && i < c->moving_surface_count; i++) {
        float *h, r = c->moving_surfaces[i].rate, t = c->moving_surfaces[i].target;
        if (!c->moving_surfaces[i].moving) continue;
        h = &z[c->moving_surfaces[i].surface];
        *h += ms * r;
        if (r < 0 ? *h < t : *h > t) { *h = t; c->moving_surfaces[i].moving = false; }
        if (r == 0) c->moving_surfaces[i].moving = false;
    }
}

/* The exe's frame round the main character (docs/ENGINE.md "The frame"): the run-first list, then the dynamic world's
 * walk in tree order (GAM_00428550), where he is a perso like the others, run at his own place in it. The cast's ids
 * are the walk's positions (level perso k + 1: tools/ttre/cast.py), his main_id: the persos before him run on where he
 * was last tick, those after him on where he is now (each perso measures him when it runs: GAM_0042a680). Until
 * 2026-11-13 he ran between the passes, before all the others (port). Riding a perso (tc_ai_perso.carried_by), he is
 * that perso's child in the tree, so he runs right after it: until 2026-12-18 he ran at his own place, before a carrier
 * of a higher id (all of the Special Edition's, which has no run-first list), and rode a tick behind, sunk into its floor
 * (SE cavedoc's cage lift: 18-25 cm, which a fast lift's top threw him out of). Where the level's rules say so
 * (tc_cast_rules.riders_after_carrier: why Retail's are not, yet). */
/* The main character's actor by its brain (tc_brain.h): a tick, and the sector it is in. */
static void main_brain_tick(tc_cast *c, float dt) {
    const tc_brain *b = c->main_actor ? &c->main_actor->brain : NULL;
    if (b && b->ops && b->ops->tick) b->ops->tick(b->self, dt);
}

static uint16_t main_brain_sector(const tc_cast *c) {
    const tc_brain *b = c->main_actor ? &c->main_actor->brain : NULL;
    return b && b->ops && b->ops->sector ? b->ops->sector(b->self) : TC_SECTOR_NONE;
}

void tc_cast_tick(tc_cast *c, float dt, const tc_sectors *s) {
    double prof = TC_PROF_BEGIN();
    uint16_t sector;
    tc_vec3 main_pos;
    uint32_t i;
    bool stepped = false, carrier_ahead;
    const tc_cast_actor *carrier;
    int32_t k;
    step_first(c, dt, s, main_brain_sector(c));
    /* riding a perso that runs later in the walk, he runs right after it (its child in the exe's tree) */
    k = c->main && c->main->carried_by > c->main_id && (uint32_t)c->main->carried_by < c->id_count
            ? c->by_id[c->main->carried_by] : -1;
    carrier = k >= 0 && (uint32_t)k < c->count ? &c->actors[k] : NULL;
    carrier_ahead = carrier && !(carrier->entry->flags & TC_CAST_RUN_FIRST) && c->rules.riders_after_carrier;
    TC_PROF_END(TC_PZ_CAST_FIRST, prof);
    prof = TC_PROF_BEGIN();
    c->sectors = s;
    sector = main_brain_sector(c);
    main_pos = main_place(c, &sector);
    for (i = 0; i < c->count; i++) {
        tc_cast_actor *a = &c->actors[i];
        if (a->entry->flags & TC_CAST_RUN_FIRST) continue;
        if (!stepped && a->entry->id > c->main_id && !carrier_ahead) { /* his place in the walk */
            TC_PROF_END(TC_PZ_CAST_REST, prof);
            main_brain_tick(c, dt);
            stepped = true;
            prof = TC_PROF_BEGIN();
            sector = main_brain_sector(c);
            main_pos = main_place(c, &sector);
        }
        step_actor(c, a, dt, s, sector, main_pos);
        pose_actor(c, a);
        if (carrier_ahead && a->entry->id == c->main->carried_by) carrier_ahead = false;
    }
    TC_PROF_END(TC_PZ_CAST_REST, prof);
    if (!stepped) main_brain_tick(c, dt); /* the last of the walk */
    follow_parents(c);
    take_activations(c);
    move_sectors(c, dt);
    move_surfaces(c, dt, s);
}

void tc_cast_set_obstacles(tc_cast *c, struct tc_obstacles *o) {
    uint32_t i;
    c->obstacles = o;
    for (i = 0; i < c->count; i++) {
        tc_cast_actor *a = &c->actors[i];
        a->obstacle = o ? tc_obstacles_find(o, a->entry->id) : NULL;
        if (a->obstacle && !(a->obstacle->flags & TC_PCOL_CAST)) a->obstacle = NULL; /* posed once, by the export */
        pose_actor(c, a);
    }
}

uint8_t *tc_cast_fix_dsg(tc_cast *c, uint16_t role, uint32_t *size) {
    uint32_t i;
    for (i = 0; role && i < c->ghost_count; i++)
        if (c->ghosts[i].fix_role == role && c->ghosts[i].ai.dsg && c->ghosts[i].model.dsg.size) {
            *size = c->ghosts[i].model.dsg.size;
            return c->ghosts[i].ai.dsg;
        }
    *size = 0;
    return NULL;
}

bool tc_cast_hit_points(const tc_cast *c, int32_t id, int32_t *points, int32_t *max) {
    tc_ai_perso *q = c && c->by_id ? cast_find((void *)c, id) : (c && id == c->main_id ? c->main : NULL);
    if (!q) return false;
    *points = q->hit_points;
    *max = q->hit_points_max;
    return true;
}

bool tc_cast_position(const tc_cast *c, int32_t id, tc_vec3 *out) {
    tc_ai_perso *q = c && c->by_id ? cast_find((void *)c, id) : (c && id == c->main_id ? c->main : NULL);
    if (!q) return false;
    *out = q->position;
    return true;
}

bool tc_cast_drawn_position(const tc_cast *c, int32_t id, float t, tc_vec3 *out) {
    const tc_cast_actor *a;
    if (!c || !c->by_id || id <= 0 || (uint32_t)id >= c->id_count || tc_cast_is_main_id(c, id) || c->by_id[id] < 0 ||
        (uint32_t)c->by_id[id] >= c->count)
        return tc_cast_position(c, id, out);
    a = &c->actors[c->by_id[id]];
    t = fminf(1, fmaxf(0, t));
    *out = tc_v3_add(a->position_prev, tc_v3_scale(tc_v3_sub(a->ai->position, a->position_prev), t));
    return true;
}

bool tc_cast_placed_position(const tc_cast *c, int32_t id, tc_vec3 *out) {
    uint32_t i;
    for (i = 0; c && i < c->level->cast.ghost_count; i++)
        if (c->level->cast.ghosts[i].id == id) { *out = c->level->cast.ghosts[i].position; return true; }
    for (i = 0; c && i < c->level->cast.count; i++)
        if (c->level->cast.entries[i].id == id) {
            const tc_mat34 *w = &c->level->cast.entries[i].world;
            *out = tc_v3(w->m[3], w->m[7], w->m[11]);
            return true;
        }
    return false;
}

const tc_cine_camera *tc_cast_shown_camera(const tc_cast *c) {
    int32_t id = c->globals.cine.owner;
    const tc_ai_perso *p;
    if (id <= 0 || (uint32_t)id >= c->id_count || c->by_id[id] < 0 || (uint32_t)c->by_id[id] >= c->count) return NULL;
    p = c->actors[c->by_id[id]].ai;
    return p && p->camera.is_camera ? &p->camera : NULL;
}

bool tc_cast_perso_off(const tc_cast *c, uint32_t prso) {
    return c && c->prso_off && c->level && prso < c->level->perso_count && c->prso_off[prso];
}

const tc_cast_actor *tc_cast_actor_of(const tc_cast *c, uint32_t prso) {
    if (!c || !c->by_prso || prso >= c->level->perso_count || c->by_prso[prso] < 0) return NULL;
    return &c->actors[c->by_prso[prso]];
}

bool tc_cast_at_rest(const tc_cast_actor *a) {
    return a && a->ai && !a->posed && !a->ai->run_mechanics && !a->ai->run_animation;
}

/* MAID3DVR.EXE 0x439760: of the speaker's mouth objects the one nearest to the line's phonemes now, the first byte
 * deciding, the others between equals; `object` when there is nothing to say or it is another channel. */
static uint16_t mouth_object(const tc_cast *c, const tc_cast_actor *a, const tc_cast_anim *an, uint32_t ch, uint16_t object) {
    const uint8_t *said = c->globals.speech_phonemes;
    const tc_speech_data *sp = &c->level->speech;
    const tc_mouth *m = NULL;
    const tc_cast_family *f = &c->level->cast.families[a->entry->family];
    size_t anim = (size_t)(an - f->anims);
    int best = INT_MAX;
    uint32_t k, b;
    if (!said || said[0] == TC_PHONEME_NONE || c->globals.speaker != a->ai) return object;
    for (k = 0; k < sp->mouth_count && !m; k++)
        if (sp->mouths[k].perso == a->entry->id) m = &sp->mouths[k];
    if (!m || anim >= m->anim_count || m->channels[anim] != ch) return object;
    for (k = 0; k < m->object_count; k++) {
        int far = 0;
        for (b = 0; b < 3; b++) far = far * 256 + abs((int)m->objects[k].phoneme[b] - (int)said[b]);
        if (far < best) best = far, object = m->objects[k].object;
    }
    return object;
}

uint16_t tc_cast_shown_object(const tc_cast *c, const tc_cast_actor *a, const tc_cast_anim *an, tc_sample s, uint32_t ch) {
    uint16_t object = an->shown[(size_t)s.s0 * an->channel_count + ch];
    if (object == TC_HIDDEN) return object;
    return tc_ai_swapped_object(a->ai, mouth_object(c, a, an, ch, object));
}

bool tc_cast_pose(const tc_cast *c, const tc_cast_actor *a, float t, tc_mat34 *world, const tc_cast_anim **anim,
                  tc_sample *s) {
    const tc_ai_perso *p = a->ai;
    const tc_cast_family *f;
    const tc_ai_state *st;
    const tc_cast_anim *an;
    float frame;
    uint32_t n, s0;
    if (!p->model || !p->active || !p->model->state_count) return false;
    f = &c->level->cast.families[a->entry->family];
    st = &p->model->states[p->state];
    if (st->anim >= f->anim_count) return false;
    an = &f->anims[st->anim];
    n = an->frame_count;
    if (!n || !an->channel_count) return false;
    frame = p->state_frame;
    if (a->state_prev == p->state && p->state_frame >= a->frame_prev) frame = a->frame_prev + (p->state_frame - a->frame_prev) * t;
    s0 = frame > 0 ? (uint32_t)frame : 0;
    s->blend = frame - (float)s0;
    if (s0 >= n || tc_cast_at_rest(a)) { s0 = n - 1; s->blend = 0; }
    s->s0 = s0;
    s->s1 = s0 + 1 < n ? s0 + 1 : (st->next == (int16_t)p->state ? 0 : n - 1);
    *anim = an;
    /* The placement turned about Z by the heading's change (local -Y = the front, along (sin h, -cos h)), where its
     * mechanics put it (between the last two ticks); tilted ones (type 7 under a rider, type 9 rolling) by their whole turn
     * relative to the placement's heading; a type 7 that has turned by its turn alone (tc_mec_dyn.rot_set). */
    *world = a->entry->world;
    {
        tc_vec3 rot = a->dyn->tilted ? a->dyn->rot : tc_v3(0, 0, p->heading), r0 = a->rot_prev, pos, col;
        tc_vec3 back = tc_v3(0, 0, -a->heading0);
        int k;
        rot = tc_v3_add(r0, tc_v3_scale(tc_v3_sub(rot, r0), t));
        pos = tc_v3_add(a->position_prev, tc_v3_scale(tc_v3_sub(p->position, a->position_prev), t));
        for (k = 0; k < 3; k++) { /* the matrix's columns: its axes */
            col = tc_v3(a->entry->world.m[k], a->entry->world.m[4 + k], a->entry->world.m[8 + k]);
            if (a->dyn->rot_set) /* the turn alone, the placement's axes gone (as the exe's type 7); its scale kept */
                col = tc_v3_scale(tc_v3_rotate(rot, tc_v3(k == 0, k == 1, k == 2)), tc_v3_length(col));
            else
                col = rot.x == 0 && rot.y == 0 ? tc_v3_rotate(tc_v3(0, 0, rot.z - a->heading0), col)
                                               : tc_v3_rotate(rot, tc_v3_rotate(back, col));
            world->m[k] = col.x, world->m[4 + k] = col.y, world->m[8 + k] = col.z;
        }
        world->m[3] = pos.x;
        world->m[7] = pos.y;
        world->m[11] = pos.z;
    }
    return true;
}

/* The fix Ed's variables as the level's start has them (the ski levels, where he is not the player: main_alias). */
static void keep_alias(tc_cast *c) {
    const tc_ai_perso *g = c->main ? c->main->alias_dsg : NULL;
    if (c->alias_saved || !g || !g->model || !g->dsg || !g->model->dsg.size) return;
    c->alias_saved = (uint8_t *)tc_alloc(g->model->dsg.size);
    if (!c->alias_saved) return;
    memcpy(c->alias_saved, g->dsg, g->model->dsg.size);
    c->alias_saved_size = g->model->dsg.size;
}

/* The kept variables (TC_AI_DSG_KEPT) back over a fresh start's initial values, from `was`. */
static void keep_vars(tc_cast_actor *a, const uint8_t *was) {
    const tc_ai_dsg_def *d = &a->model.dsg;
    uint16_t k;
    for (k = 0; d->vars && k < d->count; k++) {
        uint32_t at = d->vars[k].offset, w = (uint32_t)tc_ai_dsg_width(d->vars[k].type);
        if (!(d->vars[k].save & TC_AI_DSG_KEPT) || at + w > d->size) continue;
        /* as load_actor: its own saved state, moved on, may take it out past the removal guard */
        if ((d->vars[k].save & TC_AI_DSG_SAVE_LEVEL) && memcmp(a->ai->dsg + at, was + at, w) != 0) a->ai->level_restored = true;
        memcpy(a->ai->dsg + at, was + at, w);
    }
}

/* GAM_Objinit_00419f20 (reason 4) on one actor: from its start, where it was placed (its matrix is one of the save
 * module's values with the restart's flag, 0x20: SAI_004812b0), its variables initial but the kept ones; one of
 * TC_CAST_INIT_ONCE or above that was removed stays out. */
static void restart_actor(tc_cast *c, tc_cast_actor *a) {
    tc_ai_perso *p = a->ai;
    bool removed = p->dead || (p->frozen && !p->frozen_inactive); /* frozen: the removal guard's stand-in for it */
    uint16_t serial = p->sound_serial;
    uint8_t *was = p->dsg; /* kept past the AI's end */
    if (!p->model || (a->entry->flags & (TC_CAST_TALK | TC_CAST_SCENE))) return; /* the port's scenes run on */
    if (removed && a->entry->init_type >= TC_CAST_INIT_ONCE) return;
    p->dsg = NULL;
    tc_ai_free(p);
    if (init_actor(c, a) != TC_OK) {
        memset(p, 0, sizeof(*p));
    } else {
        if (was) keep_vars(a, was);
        p->sound_serial = (uint16_t)(serial + 1); /* its sounds stop (GAM_Objinit_00419e50: every channel does) */
    }
    tc_free(was);
    a->generated = -1;
    a->talking = false;
}

/* GAM_0042a0b0: the sectors the scripts moved, back where the level has them. Port choice: a kept one (the Special
 * Edition's) stays as it is, as the level-saved variables of the persos that turned it do: its puzzle is solved. */
static void restart_sectors(tc_cast *c) {
    uint32_t i, n = 0;
    for (i = 0; i < c->moving_sector_count; i++)
        if (c->moving_sectors[i].kept) c->moving_sectors[n++] = c->moving_sectors[i];
        else if (c->world) tc_collision_move_sector(c->world, c->moving_sectors[i].sector, &AT_ORIGIN);
    c->moving_sector_count = n;
    c->globals.sector_order_count = 0;
}

void tc_cast_restart(tc_cast *c) {
    uint32_t i;
    /* The ski levels' retry: the fix Ed's stage (dsg148, 3 at the finish) must not be the finish's any more when World
     * starts again and tests it. Port: his player-saved variables go back to the level's start; only where the fix Ed is
     * not the player himself. The exe keeps them (their init word is 0), so what puts the stage back there is **open**. */
    if (c->alias_saved && c->main && c->main->alias_dsg && c->main->alias_dsg->model && c->main->alias_dsg->dsg &&
        c->main->alias_dsg->model->dsg.size == c->alias_saved_size) {
        const tc_ai_dsg_def *d = &c->main->alias_dsg->model->dsg;
        uint16_t k;
        for (k = 0; d->vars && k < d->count; k++) {
            uint32_t w = (uint32_t)tc_ai_dsg_width(d->vars[k].type);
            if ((d->vars[k].save & TC_AI_DSG_SAVE_PLAYER) && d->vars[k].offset + w <= d->size)
                memcpy(c->main->alias_dsg->dsg + d->vars[k].offset, c->alias_saved + d->vars[k].offset, w);
        }
    }
    restart_sectors(c);
    for (i = 0; c->obstacles && i < c->obstacles->count; i++) { /* the persos not in the cast as they were placed */
        tc_obstacle *ob = &c->obstacles->items[i];
        if (ob->flags & TC_PCOL_CAST) continue;
        ob->live = (ob->flags & TC_PCOL_ACTIVE) && !(ob->flags & TC_PCOL_DEAD);
        if (ob->data->prso < c->level->perso_count) c->prso_off[ob->data->prso] = 0;
    }
    c->globals.activation_order_count = 0;
    /* the engine's cinematic camera, as a level starts: no shot's target nor lens outlives the scene that asked for it */
    c->globals.cam_mode = 0, c->globals.cam_perso = c->globals.cam_target = 0, c->globals.cam_focal = 0;
    tc_cine_reset(&c->globals.cine);
    for (i = 0; i < c->count; i++) restart_actor(c, &c->actors[i]);
    for (i = 0; i < c->ghost_count; i++) { /* the level's own; the fix's camera is the main actor's (tc_ed_ai_restart) */
        tc_cast_ghost_perso *g = &c->ghosts[i];
        if (g->fix_role == 0 && g->main_other == -1) tc_ai_dsg_restart(&g->model.dsg, g->ai.dsg);
    }
}

/* GAM_00423e80's look through one sector's markers: the nearest of each kind so far. */
static void nearest_spots(const tc_level *l, uint16_t sector, tc_vec3 at, const tc_level_spot *best[2], float d2[2]) {
    uint32_t i;
    for (i = 0; i < l->spot_count; i++) {
        const tc_level_spot *s = &l->spots[i];
        int k = s->kind == TC_SPOT_CAMERA;
        float d = tc_v3_length_sq(tc_v3_sub(s->position, at));
        if (s->sector != sector || (best[k] && d >= d2[k])) continue;
        best[k] = s;
        d2[k] = d;
    }
}

void tc_cast_pick_checkpoint(tc_cast *c, const tc_sectors *s, uint16_t sector, tc_vec3 at, float heading) {
    const tc_level_spot *best[2] = {NULL, NULL};
    float d2[2] = {0, 0};
    uint16_t k;
    tc_ai_globals *g = &c->globals;
    if (!c->level->spot_count) { /* port: a level without markers (the SE's, an imported one): where he stands */
        g->has_checkpoint = true, g->has_checkpoint_camera = false;
        g->checkpoint = at;
        g->checkpoint_heading = heading;
        return;
    }
    if (!s || sector >= s->count) return;
    nearest_spots(c->level, sector, at, best, d2);
    if (!best[0] || !best[1]) /* else also the sectors its activity list holds (+0x64) */
        for (k = 0; k < s->sectors[sector].active_count; k++)
            nearest_spots(c->level, s->sectors[sector].active[k], at, best, d2);
    if (!best[0] || !best[1]) return; /* none near: as the last save left it */
    g->has_checkpoint = g->has_checkpoint_camera = true;
    g->checkpoint = best[0]->position;
    g->checkpoint_heading = best[0]->heading;
    g->checkpoint_camera = best[1]->position;
}

void tc_cast_unknown(const tc_cast *c, uint32_t *out) {
    uint32_t i, k;
    memset(out, 0, 10 * TC_AI_UNKNOWN_STRIDE * sizeof(uint32_t));
    for (i = 0; i < c->count; i++)
        if (c->actors[i].ai->unknown)
            for (k = 0; k < 10 * TC_AI_UNKNOWN_STRIDE; k++) out[k] += c->actors[i].ai->unknown[k];
}

void tc_cast_set_scripts_eye(tc_cast *c, bool on, tc_vec3 at) {
    c->has_scripts_eye = on;
    c->scripts_eye = on ? at : tc_v3(0, 0, 0);
}
