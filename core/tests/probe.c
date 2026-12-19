/* The probe (docs/ARCHITECTURE.md stage 1, docs/OVERVIEW.md "The probe"): a level played headless under a short script of
 * commands, printing what the named persos, Ed and the game do. It replaces the scratch probes each session used to
 * write (place Ed, press a button, print a perso's behaviour, state and hit points). Test-only stdio.
 *
 *   probe [-d DIR] LEVEL COMMAND...                 DIR: the converted levels (default ../files/out/ttlv)
 *   probe [-d DIR] -r FILE.ttrec SECONDS COMMAND... a recording played to SECONDS of its session, then the commands
 *   probe [-d DIR] -f SCRIPT [COMMAND...]           the words from a file first ('#' to the line's end: a comment)
 *   probe [-d DIR] -s FILE.ttsv COMMAND...          a saved game (tc_save.h) opened as the menus open it, then the commands
 *   probe [-d DIR] -n LEVEL COMMAND...              the level as the main menu's NEW GAME starts it (tc_save_start_new_game)
 *
 * A perso (P below) is an id, an instance name (PAT_Barman_Astuce01) or a family name (barman: its first perso), both
 * from LEVEL_cast.txt beside the level, any case; `ed` is Ed (his driver's AI). Time runs as a frontend's at 60 frames
 * a second (the game ticks at 30 inside), drawing each frame (the camera's sight reads the draw list). A level change
 * is followed, as the frontends do: the next level starts with the carry.
 *
 *   time       run S              S seconds                  frames N           N frames
 *              until P B S        until P's normal behaviour is B, at most S seconds
 *   Ed         place X Y Z        there (his heading kept)   heading R          radians, his front along (sin, -cos)
 *              near P [D]         D (1.5) in front of P, facing it              at P DX DY DZ      P's place + that
 *              face P             turned to P once           aim P | aim off    turned to P every frame
 *              portal K           into Ed's PORT portal K (half its radius in, facing in)
 *              car K              beside custom gameplay's car K, facing it
 *   input      hold A | release A held from now (A: jump action shoot lateral fast forward back left right, and the
 *                                 camera's lookleft lookright lookup lookdown: the arrow keys)
 *              tap A              held 6 frames, run         pulse A S          6 frames every S seconds (0: off)
 *              stick X Y          the move stick (-1..1, y forward)             free               all of the above off
 *              firstperson        first person on / off (the 0 key)
 *              walk X Y S         on foot to X Y, camera behind, for at most S seconds
 *              walkto P D S       on foot to where P is now, until within D, for at most S seconds
 *              sight P DX DY DZ   first person's look kept on P's place + that  sight off 0 0 0
 *   print      watch W | unwatch W   W: P, ed, game or camera: a line whenever its behaviours, state, hit points ... change
 *              every S            the watched lines every S seconds too (0: changes only)
 *              show W             one line now               info P             its static data (family, states, cards)
 *              list               every cast perso           skipped [P|all]    primitives the scripts skipped
 *                                                            (all: each perso that skipped any)
 *              portals            Ed's PORT portals: where, and the level they lead to
 *              rooms              the sectors scripts turned or moved, and the water surfaces not at their first height
 *              cars               custom gameplay's cars (tcx.h): where
 *   state      power MASK         the game's powers (0x... ok)                  value K V          save value K
 *              hp P N             hit points                 dsg P K            dsgvar K, as a float
 *              move P X Y Z       a cast perso put there, its sector kept (a set-up: where its scripts did not take it)
 *              setdsg P K V       dsgvar K = V (float)         force P B          its normal behaviour made B
 *   check      expect P KEY LOW HIGH WHAT   P's KEY is within LOW .. HIGH, or the run fails (exit 1) though it goes on;
 *                                 WHAT names it (one word). KEY: b r st frame (behaviour, reflex, state, its frame) rest hp active x y z,
 *                                 dsgK, d (how far from Ed along the ground), upz (its drawn z axis's height: 1
 *                                 upright, 0 on its side), light / lightfar / lit (its own light: on, its far, carried
 *                                 by this frame's lights), rippling (in the ripple table), afterimage (in the afterimage table); of any P: sectorN (the degrees
 *                                 scripts turned it), waterN (how far surface N is from its first height), ripples
 *                                 (the rings on the water), copies (the afterimage's copies)
 * Audits while a recording replays (-r), by environment: PROBE_CLIP=1 (the eye inside a drawn perso, or the near plane
 * in one; PROBE_CLIP_ALL=1 counts see-through ones too), PROBE_CAMCUT=1 (the eye pulled in at once, what lies between).
 * Any run: PROBE_SOUNDS=1 (the sounds each frame starts, custom gameplay's engine pitch and its prompt); PROBE_RIPPLES=1
 * (each ring put on the water, with Ed's place and speed); PROBE_AFTERIMAGE=1 (each perso into or out of the
 * afterimage, with its behaviour); a replay:
 * PROBE_TRACK=S (Ed's place, the eye and the moving cars every S seconds); PROBE_WATCH="W W ..." (watch these while it
 * replays, from PROBE_FROM seconds of the session on, PROBE_EVERY as `every`).
 * Exit 0, or 1 with the reason on a command it could not do. */
#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "tonic/tonic.h"

#define FRAME (1.0f / 60)
#define TAP_FRAMES 6
#define MAX_WORDS 4096
#define MAX_WATCH 16
#define MAX_NAMES 1024
#define ED (-1)
#define GAME (-2)
#define CAMERA (-3)

static uint8_t *read_file(const char *path, size_t *size) {
    FILE *f = fopen(path, "rb");
    uint8_t *data;
    long n;
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    n = ftell(f);
    fseek(f, 0, SEEK_SET);
    data = (uint8_t *)malloc(n > 0 ? (size_t)n + 1 : 1);
    if (data && fread(data, 1, (size_t)n, f) != (size_t)n) { free(data); data = NULL; }
    if (data) data[n > 0 ? n : 0] = 0;
    fclose(f);
    *size = (size_t)n;
    return data;
}

/* The level's file in folder, any case. */
static bool find_level(const char *folder, const char *level, const char *ext, char *path, size_t size) {
    DIR *d = opendir(folder);
    struct dirent *e;
    size_t n = strlen(level), m = strlen(ext);
    bool found = false;
    if (!d) return false;
    while (!found && (e = readdir(d))) {
        size_t i;
        if (strlen(e->d_name) != n + m) continue;
        for (i = 0; i < n && tolower((unsigned char)e->d_name[i]) == tolower((unsigned char)level[i]); i++) {}
        if (i == n && !strcmp(e->d_name + n, ext)) {
            snprintf(path, size, "%s/%s", folder, e->d_name);
            found = true;
        }
    }
    closedir(d);
    return found;
}

/* ---- The session: one level at a time ---- */

typedef struct name_row { int32_t id; char family[48], instance[64]; } name_row;

static struct {
    const char *dir;              /* the command line's */
    char folder[512];             /* the level's own: dir, or the other edition's beside it */
    char level_name[64];
    tc_level level;
    uint8_t *ai;
    size_t ai_size;
    tc_viewer v;
    bool live;
    name_row names[MAX_NAMES];
    uint32_t name_count;
    uint32_t frame;               /* frames since the probe began (every level) */
    double time;                  /* seconds since then (a recording's own dts, then 1/60 a frame) */
    /* input */
    bool held[TC_VA_COUNT];
    float pulse[TC_VA_COUNT];     /* seconds between presses, 0 off */
    float stick_x, stick_y;
    int32_t aim;                  /* perso id Ed keeps turned to, 0 none */
    int32_t sight;                /* perso id first person looks at (+ sight_off), 0 none */
    tc_vec3 sight_off;
    tc_vec3 walk_to;
    bool walking;
    /* print */
    int32_t watch[MAX_WATCH];     /* perso id, ED, GAME */
    char seen[MAX_WATCH][160];    /* the watched line's last state, to print on a change */
    uint32_t watch_count;
    float every;
} S;

static int fail(const char *why, const char *what) {
    printf("probe: %s%s%s\n", why, what ? ": " : "", what ? what : "");
    return 0;
}

static void load_names(void) {
    char path[640];
    size_t size;
    char *text, *line;
    S.name_count = 0;
    if (!find_level(S.folder, S.level_name, "_cast.txt", path, sizeof path) || !(text = (char *)read_file(path, &size))) return;
    for (line = strtok(text, "\n"); line && S.name_count < MAX_NAMES; line = strtok(NULL, "\n")) {
        name_row r;
        if (sscanf(line, " %d %47s %63s family", &r.id, r.family, r.instance) == 3) S.names[S.name_count++] = r;
    }
    free(text);
}

static bool same_name(const char *a, const char *b) {
    for (; *a && tolower((unsigned char)*a) == tolower((unsigned char)*b); a++, b++) {}
    return !*a && !*b;
}

static const char *instance_of(int32_t id) {
    uint32_t i;
    for (i = 0; i < S.name_count; i++) if (S.names[i].id == id) return S.names[i].instance;
    return "?";
}

static void unload_level(void) {
    if (S.live) tc_viewer_free(&S.v);
    S.live = false;
    free(S.ai);
    S.ai = NULL;
    tc_level_free(&S.level);
}

/* Where a level change leads, as the frontends read it: the level's folder, and its name without the edition an arch of
 * the custom layer puts before it ("retail:sud0", "se:sud0"; none: the folder Ed is in). */
static const char *level_folder(const char *level, char *folder, size_t size) {
    const char *name = strchr(level, ':');
    bool special = S.level.edition == TC_EDITION_SPECIAL, to_special = name ? !strncmp(level, "se:", 3) : special;
    snprintf(folder, size, "%s%s", S.folder, special == to_special ? "" : to_special ? "/../se/ttlv" : "/../../ttlv");
    return name ? name + 1 : level;
}

static int load_level(const char *folder, const char *name, const tc_viewer_carry *carry, uint32_t seed) {
    char path[640];
    size_t size;
    uint8_t *data, *hud;
    tc_viewer_desc desc;
    if (!find_level(folder, name, ".ttlv", path, sizeof path) || !(data = read_file(path, &size)))
        return fail("no such level", name);
    memset(&S.level, 0, sizeof S.level);
    if (tc_level_load(&S.level, data, size) != TC_OK) { free(data); return fail("the level doesn't load", path); }
    free(data);
    S.ai = NULL;
    S.ai_size = 0;
    if (find_level(folder, name, ".ttai", path, sizeof path)) S.ai = read_file(path, &S.ai_size);
    snprintf(S.level_name, sizeof S.level_name, "%s", name);
    memset(&desc, 0, sizeof desc);
    desc.level = &S.level;
    desc.ai_data = S.ai;
    desc.ai_size = S.ai_size;
    desc.level_name = S.level_name;
    desc.carry = carry;
    desc.seed = seed;
    if (tc_viewer_init(&S.v, &desc) != TC_OK) { unload_level(); return fail("no viewer for", name); }
    S.live = true;
    snprintf(S.folder, sizeof S.folder, "%s", folder);
    /* as the frontends: the HUD (its start texts hold Totalski's skier), a 16:9 window */
    snprintf(path, sizeof path, "%s/hud.tthd", folder);
    if ((hud = read_file(path, &size)) != NULL) { tc_viewer_set_hud(&S.v, hud, size); free(hud); }
    tc_viewer_set_aspect(&S.v, 16.0f / 9.0f);
    if (!S.v.playing && tc_viewer_can_play(&S.v)) tc_viewer_toggle_play(&S.v);
    load_names();
    printf("%7.2f level %s%s%s%s\n", S.time, name, carry ? " (from " : "", carry ? (carry->place[0] ? carry->place : "its start") : "",
           carry ? ")" : "");
    return 1;
}

static tc_cast *cast(void) { return (tc_cast *)tc_viewer_cast(&S.v); }
static tc_player *player(void) { return (tc_player *)tc_viewer_player(&S.v); }
static tc_ai_perso *ed_ai(void) {
    const tc_ed_ai *d = tc_viewer_driver(&S.v);
    return d ? (tc_ai_perso *)&d->ai : NULL;
}

static tc_cast_actor *actor(int32_t id) {
    tc_cast *c = cast();
    int32_t k;
    if (!c || id < 0 || (uint32_t)id >= c->id_count || (k = c->by_id[id]) < 0 || (uint32_t)k >= c->count) return NULL;
    return &c->actors[k];
}

/* A perso word: an id, an instance name, a family name (its first perso), ed; or game where allowed. 0: none. */
static int32_t resolve(const char *w, bool allow_game) {
    char *end;
    long n = strtol(w, &end, 10);
    uint32_t i;
    if (!strcmp(w, "ed")) return ED;
    if (allow_game && !strcmp(w, "game")) return GAME;
    if (allow_game && !strcmp(w, "camera")) return CAMERA;
    if (*w && !*end) return actor((int32_t)n) ? (int32_t)n : 0;
    for (i = 0; i < S.name_count; i++) if (same_name(S.names[i].instance, w) && actor(S.names[i].id)) return S.names[i].id;
    for (i = 0; i < S.name_count; i++) if (same_name(S.names[i].family, w) && actor(S.names[i].id)) return S.names[i].id;
    return 0;
}

static tc_ai_perso *ai_of(int32_t id) {
    tc_cast_actor *a;
    if (id == ED) return ed_ai();
    return (a = actor(id)) ? a->ai : NULL;
}

/* ---- Printing ---- */

static const char *phase_name(int p) {
    static const char *n[] = {"play", "cover", "black", "loading", "pending", "reveal"};
    return p >= 0 && p <= TC_GP_REVEAL ? n[p] : "?";
}

/* A behaviour index, "-" for none (0xFFFF: no reflex). */
static const char *beh(uint16_t b, char *buf) {
    if (b == 0xFFFF) return "-";
    snprintf(buf, 8, "%u", b);
    return buf;
}

/* The watched thing's state (what a change is) and its place (printed, not compared). */
static void describe(int32_t w, char *state, size_t n, char *where, size_t m) {
    tc_cast *c = cast();
    const tc_player *p = player();
    *where = 0;
    if (w == CAMERA) {
        const tc_camera *c = &S.v.camera;
        snprintf(state, n, "eye (%.3f %.3f %.3f) yaw %.4f pitch %.4f fov %.4f orbit %.3f%s%s%s%s", (double)c->position.x,
                 (double)c->position.y, (double)c->position.z, (double)c->yaw, (double)c->pitch, (double)c->vertical_fov,
                 (double)S.v.orbit_distance, S.v.director ? " director" : "", S.v.shot.on ? " shot" : "",
                 S.v.cam.closeup ? " close-up" : "", S.v.cam.first_person ? " first-person" : "");
        return;
    }
    if (w == GAME) {
        const tc_cine *cine = c ? &c->globals.cine : NULL;
        char camera[96] = "";
        if (cine && (cine->owner || cine->main_camera.serial > 1)) /* the cameras the scripts drive (tc_cine.h) */
            snprintf(camera, sizeof camera, " camera %s mode %d%s%s", cine->owner ? instance_of(cine->owner) : "main",
                     tc_cast_shown_camera(c) ? tc_cast_shown_camera(c)->mode : cine->main_camera.mode,
                     S.v.shot.cine.on ? S.v.shot.cine.pair ? " pair" : " place" : "", S.v.shot.pair_blocked > 0 ? " blocked" : "");
        snprintf(state, n, "speech %u cam_target %d main %d phase %s%s%s%s%s powers %#x value0 %d", c ? c->globals.speech : 0,
                 c ? c->globals.cam_target : 0, c ? c->globals.main_character : 0, phase_name((int)S.v.game->phase),
                 tc_viewer_directed(&S.v) ? " directed" : "", tc_viewer_fixed_shot(&S.v) ? " fixed-shot" : "",
                 tc_viewer_talk_prompt(&S.v) ? " talk-prompt" : "", camera, c ? (unsigned)c->globals.powers : 0u, c ? c->globals.values[0] : 0);
    } else if (w == ED) {
        const tc_ai_perso *e = ed_ai();
        if (!e) { snprintf(state, n, "(no AI)"); }
        else {
            char r[8];
            char alpha[24] = "";
            /* as drawn (tc_viewer_draw.c): his transparency counts while the default display (flag 8) is off */
            if (!e->display_flag8 && e->transparency != 255) snprintf(alpha, sizeof alpha, " alpha %u", (unsigned)e->transparency);
            snprintf(state, n, "B%u R%s st%u hp%d/%d %s%s forced_by %d%s", e->normal.behaviour, beh(e->reflex.behaviour, r), e->state,
                     e->hit_points, e->hit_points_max, e->contacts & TC_AI_CONTACT_GROUND ? "ground" : "air",
                     e->contacts & TC_AI_CONTACT_WALL ? "+wall" : "", e->forced_by, alpha);
        }
        if (p) snprintf(where, m, "at (%.2f %.2f %.2f) h %.2f sector %u", (double)p->position.x, (double)p->position.y,
                        (double)p->position.z, (double)p->heading, (unsigned)tc_viewer_main_sector(&S.v));
    } else {
        const tc_cast_actor *a = actor(w);
        char r[8];
        if (!a) { snprintf(state, n, "(gone)"); return; }
        tc_light L;
        bool lit = a->light && tc_cast_light(&S.v.game->cast, a, 1, &L);
        snprintf(state, n, "B%u R%s st%u hp%d/%d %s%s%s%s%s%s", a->ai->normal.behaviour, beh(a->ai->reflex.behaviour, r), a->ai->state,
                 a->ai->hit_points, a->ai->hit_points_max, a->ai->active ? "active" : "inactive", a->ai->dead ? " dead" : "",
                 a->ai->frozen ? " frozen" : "", a->awake ? "" : " asleep", a->talking ? " talking" : "",
                 a->light ? (lit ? " light" : " light-off") : "");
        if (p) {
            float dx = a->ai->position.x - p->position.x, dy = a->ai->position.y - p->position.y;
            snprintf(where, m, "at (%.2f %.2f %.2f) d %.2f dz %.2f", (double)a->ai->position.x, (double)a->ai->position.y,
                     (double)a->ai->position.z, (double)sqrtf(dx * dx + dy * dy), (double)(a->ai->position.z - p->position.z));
        }
    }
}

static void label(int32_t w, char *out, size_t n) {
    if (w == GAME) snprintf(out, n, "game");
    else if (w == CAMERA) snprintf(out, n, "camera");
    else if (w == ED) snprintf(out, n, "ed");
    else snprintf(out, n, "%d %s", w, instance_of(w));
}

static void print_line(int32_t w, const char *state, const char *where) {
    char l[96];
    label(w, l, sizeof l);
    printf("%7.2f [%s] %s%s%s\n", S.time, l, state, *where ? " | " : "", where);
}

static void show(int32_t w) {
    char state[160], where[128];
    describe(w, state, sizeof state, where, sizeof where);
    print_line(w, state, where);
}

/* After each frame: the watched lines that changed, or all of them on `every`'s beat. */
/* PROBE_RIPPLES=1: each ring as it is put on the water (tc_viewer_ripples), and Ed's place and the surface's height. */
static void report_ripples(void) {
    static float seen[TC_RIPPLE_RINGS];
    uint32_t k;
    if (!getenv("PROBE_RIPPLES")) return;
    for (k = 0; k < TC_RIPPLE_RINGS; k++) {
        float life = S.v.ripples.life_ms[k];
        if (life >= 0 && life > seen[k]) {
            const tc_player *p = player();
            printf("%7.2f ring %u at (%.2f %.2f %.2f)", S.time, k, (double)S.v.ripples.ring[k].x, (double)S.v.ripples.ring[k].y,
                   (double)S.v.ripples.ring[k].z);
            if (p) printf(", ed at (%.2f %.2f %.2f) speed %.2f", (double)p->position.x, (double)p->position.y,
                          (double)p->position.z, (double)tc_v3_length(p->velocity));
            printf("\n");
        }
        seen[k] = life;
    }
}

/* PROBE_AFTERIMAGE=1: each time a perso goes into or out of the afterimage table (PROC 291 / 292 with 1), with its
 * behaviour then. */
static void report_afterimage(void) {
    static bool was_ed;
    static uint8_t was[4096];
    const tc_cast *c = tc_viewer_cast(&S.v);
    const tc_ed_ai *d = tc_viewer_driver(&S.v);
    uint32_t i;
    if (!getenv("PROBE_AFTERIMAGE")) return;
    if (d && d->ai.afterimage != was_ed) {
        printf("%7.2f afterimage ed %s in B%u\n", S.time, d->ai.afterimage ? "on" : "off", (unsigned)d->ai.normal.behaviour);
        was_ed = d->ai.afterimage;
    }
    for (i = 0; c && i < c->count && i < sizeof was; i++) {
        const tc_ai_perso *a = c->actors[i].ai;
        if (!a || a->afterimage == was[i]) continue;
        printf("%7.2f afterimage perso %u %s in B%u\n", S.time, (unsigned)c->actors[i].entry->id, a->afterimage ? "on" : "off",
               (unsigned)a->normal.behaviour);
        was[i] = a->afterimage;
    }
}

static void report(void) {
    uint32_t i;
    report_ripples();
    report_afterimage();
    bool beat = S.every > 0 && S.frame % (uint32_t)fmaxf(1, roundf(S.every / FRAME)) == 0;
    for (i = 0; i < S.watch_count; i++) {
        char state[160], where[128];
        describe(S.watch[i], state, sizeof state, where, sizeof where);
        if (beat || strcmp(state, S.seen[i])) print_line(S.watch[i], state, where);
        snprintf(S.seen[i], sizeof S.seen[i], "%s", state);
    }
}

/* Its collide set's place in the level's (-1: none, or the main actor's own record). */
static int collide_index(const tc_cast_collide *k) {
    uint32_t i;
    for (i = 0; i < S.level.cast.collide_count; i++)
        if (k == &S.level.cast.collides[i]) return (int)i;
    return -1;
}

static void info(int32_t id) {
    const tc_cast_actor *a = actor(id);
    const tc_cast_entry *e = a->entry;
    const tc_cast_family *f = &S.level.cast.families[e->family];
    uint32_t s;
    printf("perso %d %s: family %u (type %d), %u states, initial state %u, sector %u, prso %d\n", id, instance_of(id), e->family,
           e->family_type == 0xFFFF ? -1 : (int)e->family_type, f->state_count, e->initial_state, e->sector,
           e->prso == 0xFFFF ? -1 : (int)e->prso);
    printf("  flags %#x flags2 %#x%s%s%s%s%s%s%s%s r2 %.1f hp %u/%u collide set %d: sphere %s%.2f prio %u meets %u, %u ZDD zones, "
           "%u ZDE zones\n",
           e->flags, e->flags2, e->flags & TC_CAST_MAY_FORCE_MAIN ? " may-force-main" : "", e->flags & TC_CAST_SAVE_POINT ? " save-point" : "",
           e->flags & TC_CAST_ALWAYS_AWAKE ? " always-awake" : "", e->flags & TC_CAST_RUN_FIRST ? " run-first" : "",
           e->flags & TC_CAST_TALK ? " talk" : "", e->flags & TC_CAST_SPAWN ? " spawn" : "",
           e->flags2 & TC_CAST2_MOVES_MAIN ? " moves-main" : "", e->flags2 & TC_CAST2_DIRECTOR ? " director" : "",
           (double)e->radius2, e->hit_points, e->hit_points_max,
           collide_index(e->collide),
           e->collide->radius < 0 ? "none (ZDM bodies) " : "", (double)e->collide->radius, e->collide->priority,
           e->collide->meets, e->zone_count, e->collide->zde.zone_count);
    printf("  AI: keep_off_main %d removal_guard %d read_only_for_cast %d forces_blocked %u removals_kept %u\n", a->ai->keep_off_main,
           a->ai->removal_guard, a->ai->read_only_for_cast, a->ai->forces_blocked, a->ai->removals_kept);
    for (s = 0; s < e->zone_count; s++) { /* its ZDD zones (InZone, PROC 80), in its placed axes */
        uint32_t k;
        for (k = 0; k < e->zones[s].count; k++)
            printf("  ZDD zone %u: kind %u (%.2f %.2f %.2f) (%.2f %.2f %.2f)\n", e->zones[s].index, e->zones[s].prims[k].kind,
                   (double)e->zones[s].prims[k].a.x, (double)e->zones[s].prims[k].a.y, (double)e->zones[s].prims[k].a.z,
                   (double)e->zones[s].prims[k].b.x, (double)e->zones[s].prims[k].b.y, (double)e->zones[s].prims[k].b.z);
    }
    for (s = 0; s < e->collide->zde.zone_count; s++) { /* where its zones are now: to aim at with `sight` */
        const tc_zde_zone *z = &e->collide->zde.zones[s];
        uint32_t k;
        if (!s) printf("  axes: x (%.2f %.2f %.2f) y (%.2f %.2f %.2f) z (%.2f %.2f %.2f)\n", (double)e->world.m[0], (double)e->world.m[4],
                       (double)e->world.m[8], (double)e->world.m[1], (double)e->world.m[5], (double)e->world.m[9],
                       (double)e->world.m[2], (double)e->world.m[6], (double)e->world.m[10]);
        for (k = z->first; k < z->first + z->count; k++) {
            const tc_zde_prim *q = &e->collide->zde.prims[k];
            printf("  zone %u%s: kind %u type %#x (%.2f %.2f %.2f) (%.2f %.2f %.2f)\n", s, z->part ? " part" : "", q->kind, q->type,
                   (double)q->a.x, (double)q->a.y, (double)q->a.z, (double)q->b.x, (double)q->b.y, (double)q->b.z);
        }
    }
    {
        const tc_perso_ways *ways = tc_ways_of(&S.level.ways, id);
        uint32_t w, k;
        for (w = 0; ways && w < ways->count; w++) {
            const tc_way *q = &S.level.ways.ways[ways->first + w];
            printf("  way %u:", w);
            for (k = 0; k < q->count; k++) {
                const tc_waypoint *at = &S.level.ways.waypoints[S.level.ways.points[q->first + k] - 1];
                printf(" (%.2f %.2f %.2f) r %.2f%s", (double)at->position.x, (double)at->position.y, (double)at->position.z,
                       (double)at->radius, at->father ? " on a perso" : "");
            }
            printf("\n");
        }
    }
    for (s = 0; s < f->state_count; s++) {
        uint16_t card = f->cards ? f->cards[s] : 0xFFFF;
        uint16_t body = e->collide->body && s < e->collide->state_count ? e->collide->body[s] : 0xFFFF;
        printf("  state %3u  card %5d type %3d  body %d", s, card == 0xFFFF ? -1 : card,
               card == 0xFFFF ? -1 : (int)S.level.cast.cards[card].type, body == 0xFFFF ? -1 : body);
        if (card != 0xFFFF) {
            const tc_ai_card *k = &S.level.cast.cards[card];
            uint32_t w;
            for (w = 0; w < k->word_count; w++) printf(" %g", tc_ai_card_f32(k, 4 + 4 * w));
        }
        printf("\n");
    }
}

static void list(void) {
    tc_cast *c = cast();
    uint32_t i;
    if (!c) { printf("(no cast)\n"); return; }
    for (i = 0; i < c->count; i++) {
        char state[160], where[128];
        describe(c->actors[i].entry->id, state, sizeof state, where, sizeof where);
        const tc_cast_entry *e = c->actors[i].entry;
        printf("  %4u %-32s %s%s%s%s | %s\n", e->id, instance_of(e->id), state, e->flags2 & TC_CAST2_MOVES_MAIN ? " moves-main" : "",
               e->flags2 & TC_CAST2_DIRECTOR ? " director" : "", e->flags & TC_CAST_TALK ? " talk" : "", where);
    }
}

static void skipped(int32_t id) {
    static uint32_t sum[10 * TC_AI_UNKNOWN_STRIDE];
    static const char *kinds[] = {"KW", "COND", "OP", "FUNC", "PROC", "META", "6", "7", "8", "FIELD"};
    const uint32_t *u = NULL;
    uint32_t k, n = 0;
    if (id) { const tc_ai_perso *ai = ai_of(id); u = ai ? ai->unknown : NULL; }
    else if (cast()) { tc_cast_unknown(cast(), sum); u = sum; }
    printf("skipped%s:", id ? "" : " by the cast");
    for (k = 0; u && k < 10 * TC_AI_UNKNOWN_STRIDE; k++)
        if (u[k]) { printf(" %s_%u(%u)", kinds[k / TC_AI_UNKNOWN_STRIDE], k % TC_AI_UNKNOWN_STRIDE, u[k]); n++; }
    printf("%s\n", n ? "" : " none");
}

/* Ed's portals (.ttai PORT: the stand-ins the driver runs; the arches that run themselves are cast persos, `list`'s
 * moves-main): where, how wide, and the level each goes to. */
static const tc_ai_model *ed_model(void) { const tc_ai_perso *e = ed_ai(); return e ? e->model : NULL; }

/* Where the scripts have put the level's sectors and water. */
static float turned(const tc_cast_moving_sector *m) { /* degrees from where it was made */
    const float *w = m->world.m;
    return acosf(fmaxf(-1, fminf(1, (w[0] + w[5] + w[10] - 1) / 2))) * 180 / TC_PI;
}

/* How far sector k is turned (degrees), 0 when no script turned it. */
static float sector_turned(uint32_t k) {
    const tc_cast *c = tc_viewer_cast(&S.v);
    uint32_t i;
    for (i = 0; c && i < c->moving_sector_count; i++) if (c->moving_sectors[i].sector == k) return turned(&c->moving_sectors[i]);
    return 0;
}

/* How far water surface k is from its first height. */
static float water_risen(uint32_t k) {
    const tc_cast *c = tc_viewer_cast(&S.v);
    return c && c->surface_z0 && k < c->surface_count ? c->globals.surface_z[k] - c->surface_z0[k] : 0;
}

static void rooms(void) {
    const tc_cast *c = tc_viewer_cast(&S.v);
    uint32_t i;
    for (i = 0; c && i < c->moving_sector_count; i++) {
        const tc_cast_moving_sector *m = &c->moving_sectors[i];
        const float *w = m->world.m;
        printf("  sector %u: turned %.1f degrees, moved (%.2f %.2f %.2f)%s%s\n", m->sector, turned(m), w[3], w[7], w[11],
               m->turning || m->moving ? ", on its way" : "", m->kept ? ", kept" : "");
    }
    for (i = 0; c && c->surface_z0 && i < c->surface_count; i++)
        if (water_risen(i) != 0) printf("  water %u: at %.2f, %+.2f from its first height\n", i, c->globals.surface_z[i], water_risen(i));
}

static void portals(void) {
    const tc_ai_model *m = ed_model();
    uint32_t k, o;
    if (!m || !m->portal_count) { printf("no PORT portals on %s\n", S.level_name); return; }
    for (k = 0; k < m->portal_count; k++) {
        const tc_ai_portal *q = &m->portals[k];
        printf("  portal %u: perso %u %s at (%.2f %.2f %.2f) radius %.2f%s fire %u", k, q->perso, instance_of(q->perso),
               (double)q->position.x, (double)q->position.y, (double)q->position.z, (double)q->radius, q->zone_count ? " (zone)" : "", q->fire);
        for (o = 0; o < (uint32_t)q->capture_count + q->fire_count; o++) {
            const tc_ai_portal_op *op = &q->ops[o];
            if (op->op == TC_AI_POP_LEVEL && op->b < m->name_count)
                printf(" -> %s%s%s", m->names[op->b], op->c < m->name_count ? " at " : "", op->c < m->name_count ? m->names[op->c] : "");
            if (op->op == TC_AI_POP_TELEPORT) printf(" -> (%.2f %.2f %.2f)", (double)op->v.x, (double)op->v.y, (double)op->v.z);
        }
        printf("\n");
    }
}

/* Custom gameplay's cars (tcx.h; core/src/custom): where each is. Nothing in a CUSTOM=0 build. */
static uint32_t car_count(void) { return S.v.game ? tcx_play_vehicle_count(S.v.game->custom) : 0; }
static bool car_at(uint32_t k, tc_vec3 *at, float *heading) {
#ifndef TC_NO_CUSTOM
    const tcx_vehicle *c = k < car_count() ? tcx_play_vehicle(S.v.game->custom, k) : NULL;
    if (!c) return false;
    *at = c->position;
    *heading = c->heading;
    return true;
#else
    (void)k, (void)at, (void)heading;
    return false;
#endif
}

static void cars(void) {
    uint32_t k;
    tc_vec3 at;
    float h;
    if (!car_count()) { printf("no cars on %s\n", S.level_name); return; }
    for (k = 0; k < car_count(); k++)
        if (car_at(k, &at, &h)) printf("  car %u at (%.2f %.2f %.2f) heading %.2f\n", k, (double)at.x, (double)at.y, (double)at.z, (double)h);
}

/* ---- Running ---- */

static float heading_to(tc_vec3 from, tc_vec3 to) { return atan2f(to.x - from.x, -(to.y - from.y)); }

/* One frontend frame: the inputs, the update, the draw; a level change followed. */
/* PROBE_SOUNDS=1: the sounds each frame starts (event, emitter), custom gameplay's engine pitch every half second, and
 * custom gameplay's prompt (tcx_prompt) when it changes. */
static void sound_audit(void) {
    static char last[128];
    const uint16_t *events;
    const tc_sound_source *src = tc_viewer_sound_sources(&S.v);
    uint32_t n = tc_viewer_sounds(&S.v, &events), i;
    const char *prompt = tcx_prompt(tc_viewer_custom(&S.v));
    for (i = 0; i < n; i++) {
        tc_sound_mix mix;
        bool heard = tc_viewer_sound_mix(&S.v, &src[i], 1, false, &mix);
        printf("%7.2f sound %u emitter %d kind %d gain %.2f/%.2f%s\n", S.time, events[i], src[i].emitter, src[i].kind,
               mix.left, mix.right, heard ? "" : " (silent)");
    }
    if (S.frame % 30 == 0) {
        tc_sound_source e;
        memset(&e, 0, sizeof(e));
        e.kind = TC_SOUND_OTHER;
        for (i = 0; i < 4; i++) {
            float p;
            e.emitter = TC_SOUND_EMITTER_CUSTOM - (int32_t)i;
            p = tc_viewer_sound_pitch(&S.v, &e);
            if (p > 0) {
                tc_sound_mix mix;
                tc_viewer_sound_mix(&S.v, &e, 1, false, &mix);
                printf("%7.2f emitter %u pitch %.2f gain %.2f\n", S.time, i, p, mix.left + mix.right);
            }
        }
    }
    if (strcmp(prompt ? prompt : "", last) != 0) {
        snprintf(last, sizeof last, "%s", prompt ? prompt : "");
        printf("%7.2f prompt \"%s\"\n", S.time, last);
    }
}

static int frame(void) {
    const tc_viewer_carry *pending;
    uint32_t a;
    tc_player *p = player();
    for (a = 0; a < TC_VA_COUNT; a++) {
        bool down = S.held[a];
        if (S.pulse[a] > 0) down = down || S.frame % (uint32_t)fmaxf(1, roundf(S.pulse[a] / FRAME)) < TAP_FRAMES;
        tc_viewer_set_action(&S.v, (tc_view_action)a, down);
    }
    tc_viewer_set_move_stick(&S.v, S.stick_x, S.stick_y);
    if (S.aim && p) {
        const tc_cast_actor *t = actor(S.aim);
        if (t) p->heading = heading_to(p->position, t->ai->position);
    }
    if (S.sight && p && actor(S.sight)) { /* from where his shots leave (tc_main.c launch_main: 1.30 up) */
        tc_vec3 to = tc_v3_add(actor(S.sight)->ai->position, S.sight_off), from = p->position;
        float dx = to.x - from.x, dy = to.y - from.y;
        S.v.camera.yaw = TC_PI - heading_to(from, to);
        S.v.camera.pitch = atan2f(to.z - (from.z + 1.3f), sqrtf(dx * dx + dy * dy));
    }
    if (S.walking && p) { /* the camera kept behind the way to go, as a player steers */
        S.v.camera.yaw = TC_PI - heading_to(p->position, S.walk_to);
        tc_viewer_set_action(&S.v, TC_VA_FORWARD, true);
    }
    tc_viewer_update(&S.v, FRAME);
    { uint32_t count, opaque; tc_viewer_draws(&S.v, &count, &opaque); }
    S.frame++;
    S.time += FRAME;
    report();
    if (getenv("PROBE_SOUNDS")) sound_audit();
    if ((pending = tc_viewer_pending_level(&S.v)) != NULL) {
        tc_viewer_carry carry = *pending;
        char folder[600];
        const char *name = level_folder(carry.level, folder, sizeof folder);
        printf("%7.2f level change -> %s (place %s)\n", S.time, carry.level, carry.place[0] ? carry.place : "its start");
        unload_level();
        if (!load_level(folder, name, &carry, S.frame)) return 0;
        S.aim = 0;
    }
    return 1;
}

static int run_frames(uint32_t n) {
    uint32_t i;
    for (i = 0; i < n; i++) if (!frame()) return 0;
    return 1;
}

/* Ed on foot to x y (his own steps: what is in the way is in the way), for at most that long. */
static int walk(float x, float y, float seconds, float stop) {
    uint32_t i, n = (uint32_t)lroundf(seconds / FRAME);
    char level[sizeof S.level_name];
    memcpy(level, S.level_name, sizeof level);
    S.walk_to = tc_v3(x, y, 0);
    S.walking = true;
    for (i = 0; i < n && !strcmp(S.level_name, level); i++) {
        const tc_player *p = player();
        if (!p || hypotf(p->position.x - x, p->position.y - y) < stop) break;
        if (!frame()) return 0;
    }
    S.walking = false;
    tc_viewer_set_action(&S.v, TC_VA_FORWARD, false);
    return 1;
}

static int action_of(const char *w) {
    static const struct { const char *name; tc_view_action a; } t[] = {
        {"jump", TC_VA_JUMP}, {"action", TC_VA_ACTION}, {"shoot", TC_VA_SHOOT}, {"lateral", TC_VA_LATERAL}, {"fast", TC_VA_FAST},
        {"forward", TC_VA_FORWARD}, {"back", TC_VA_BACK}, {"left", TC_VA_LEFT}, {"right", TC_VA_RIGHT},
        {"lookleft", TC_VA_LOOK_LEFT}, {"lookright", TC_VA_LOOK_RIGHT}, {"lookup", TC_VA_LOOK_UP}, {"lookdown", TC_VA_LOOK_DOWN}};
    uint32_t i;
    for (i = 0; i < sizeof t / sizeof t[0]; i++) if (!strcmp(w, t[i].name)) return (int)t[i].a;
    return -1;
}

static void place_ed(tc_vec3 at, float heading) {
    tc_player *p = player();
    if (p) tc_player_teleport(p, at, heading);
}

/* ---- The script ---- */

static char *words[MAX_WORDS];
static int word_count, at_word;

static const char *next(void) { return at_word < word_count ? words[at_word++] : NULL; }
static int need(int n, const char *cmd) {
    if (at_word + n > word_count) return fail("too few words after", cmd);
    return 1;
}
static float num(void) { return (float)strtod(next(), NULL); }

static int perso_word(const char *cmd, bool allow_ed, bool allow_game, int32_t *out) {
    const char *w = next();
    *out = resolve(w, allow_game);
    if (!*out || (*out == ED && !allow_ed)) {
        printf("probe: %s: no such perso here: %s\n", cmd, w);
        return 0;
    }
    if ((*out == GAME || *out == CAMERA) && !S.v.game) return fail("no game on", S.level_name);
    if (*out == ED && !ed_ai() && strcmp(cmd, "watch") && strcmp(cmd, "show") && strcmp(cmd, "unwatch")) return fail("Ed has no AI on", S.level_name);
    return 1;
}

static int failed_checks;

/* expect P KEY LOW HIGH WHAT, P read: one line, ok or FAIL. */
static int expect(int32_t id) {
    const tc_ai_perso *ai = ai_of(id);
    const tc_player *p = player();
    const char *key = next(), *what;
    tc_vec3 at = id == ED && p ? p->position : ai->position;
    float low = num(), high = num(), v;
    bool ok;
    char l[96];
    what = next();
    if (!strcmp(key, "b")) v = ai->normal.behaviour;
    else if (!strcmp(key, "r")) v = ai->reflex.behaviour;
    else if (!strcmp(key, "st")) v = ai->state;
    else if (!strcmp(key, "frame")) v = ai->state_frame;
    else if (!strcmp(key, "rest") && id >= 0) v = tc_cast_at_rest(actor(id));
    else if (!strcmp(key, "hp")) v = (float)ai->hit_points;
    else if (!strcmp(key, "active")) v = ai->active && !ai->frozen && !ai->dead;
    else if (!strcmp(key, "x")) v = at.x;
    else if (!strcmp(key, "y")) v = at.y;
    else if (!strcmp(key, "z")) v = at.z;
    else if (!strcmp(key, "d") && p) v = hypotf(at.x - p->position.x, at.y - p->position.y);
    else if (!strcmp(key, "upz") && id >= 0) { /* its drawn z axis's height (1 upright, 0 on its side) */
        tc_mat34 w;
        const tc_cast_anim *an;
        tc_sample sm;
        const tc_cast_actor *a = actor(id);
        if (!a || !tc_cast_pose(&S.v.game->cast, a, 1, &w, &an, &sm)) return fail("expect upz: not posed", key);
        v = w.m[10] / tc_v3_length(tc_v3(w.m[2], w.m[6], w.m[10]));
    } else if ((!strcmp(key, "light") || !strcmp(key, "lightfar") || !strcmp(key, "lit")) && id >= 0) {
        /* its own light (tc_cast_light): on (1 / 0), its far now, or whether this frame's lights carry it (1 / 0) */
        tc_light L;
        bool on = tc_cast_light(&S.v.game->cast, actor(id), 1, &L);
        v = !strcmp(key, "light") ? (float)on : !strcmp(key, "lightfar") ? (on ? L.far_range : -1) : 0;
        if (on && !strcmp(key, "lit")) {
            static tc_view_frame f;
            uint32_t k;
            tc_viewer_frame(&S.v, 1, &f);
            for (k = 0; k < f.light_count && !v; k++)
                v = f.lights[k].position[0] == L.position.x && f.lights[k].position[1] == L.position.y &&
                    f.lights[k].position[3] == (float)L.type;
        }
    } else if (!strncmp(key, "dsg", 3)) v = tc_ai_dsgvar_float(ai, (uint32_t)atoi(key + 3));
    else if (!strncmp(key, "sector", 6)) v = sector_turned((uint32_t)atoi(key + 6));
    else if (!strncmp(key, "water", 5)) v = water_risen((uint32_t)atoi(key + 5));
    else if (!strcmp(key, "ripples")) { /* the rings on the water now (tc_viewer_ripples), any perso's */
        uint32_t k;
        for (k = 0, v = 0; k < TC_RIPPLE_RINGS; k++) v += S.v.ripples.life_ms[k] >= 0;
    } else if (!strcmp(key, "rippling")) v = ai && ai->ripples; /* in the ripple table (PROC 291 / 292 with 2) */
    else if (!strcmp(key, "afterimage")) v = ai && ai->afterimage; /* in the afterimage table (PROC 291 / 292 with 1) */
    else if (!strcmp(key, "copies")) { /* the afterimage's copies now, any perso's */
        uint32_t k;
        for (k = 0, v = 0; k < TC_AFTERIMAGE_POOL; k++) v += S.v.afterimage.copy[k].life >= 0;
    }
    else return fail("expect has no key", key);
    ok = v >= low && v <= high;
    if (!ok) failed_checks++;
    label(id, l, sizeof l);
    printf("%7.2f %s %s: %s %s = %g (%g .. %g)\n", S.time, ok ? "ok  " : "FAIL", what, l, key, (double)v, (double)low, (double)high);
    return 1;
}

static int command(const char *cmd) {
    static const struct { const char *name; int args; } arity[] = {
        {"run", 1}, {"frames", 1}, {"until", 3}, {"place", 3}, {"walk", 3}, {"walkto", 3}, {"heading", 1}, {"near", 1}, {"at", 4}, {"face", 1}, {"aim", 1},
        {"hold", 1}, {"release", 1}, {"tap", 1}, {"pulse", 2}, {"stick", 2}, {"free", 0}, {"watch", 1}, {"unwatch", 1},
        {"every", 1}, {"show", 1}, {"info", 1}, {"list", 0}, {"skipped", 0}, {"power", 1}, {"value", 2}, {"hp", 2},
        {"dsg", 2}, {"setdsg", 3}, {"force", 2}, {"move", 4}, {"portals", 0}, {"rooms", 0}, {"portal", 1}, {"cars", 0}, {"car", 1},
        {"firstperson", 0}, {"sight", 4}, {"expect", 5}, {"skiaim", 4}};
    uint32_t i;
    int32_t id;
    tc_player *p = player();
    for (i = 0; i < sizeof arity / sizeof arity[0] && strcmp(arity[i].name, cmd); i++) {}
    if (i == sizeof arity / sizeof arity[0]) return fail("unknown command", cmd);
    if (!need(arity[i].args, cmd)) return 0;

    if (!strcmp(cmd, "firstperson")) { tc_viewer_toggle_first_person(&S.v); return 1; }
    if (!strcmp(cmd, "sight")) {
        const char *w = next();
        S.sight = strcmp(w, "off") ? resolve(w, false) : 0;
        S.sight_off.x = num(), S.sight_off.y = num(), S.sight_off.z = num();
        return S.sight > 0 || !strcmp(w, "off") ? 1 : fail("no such perso here", w);
    }
    if (!strcmp(cmd, "run")) return run_frames((uint32_t)lroundf(num() / FRAME));
    if (!strcmp(cmd, "walk")) { float x = num(), y = num(); return walk(x, y, num(), 0.15f); }
    if (!strcmp(cmd, "walkto")) { /* to where the perso is now, until within d */
        const tc_cast_actor *a;
        float d, sec;
        if (!perso_word(cmd, false, false, &id)) return 0;
        d = num(), sec = num();
        if (!(a = actor(id)) || !a->ai) return fail("walkto: not a cast perso", NULL);
        return walk(a->ai->position.x, a->ai->position.y, sec, d);
    }
    if (!strcmp(cmd, "frames")) return run_frames((uint32_t)atoi(next()));
    if (!strcmp(cmd, "until")) {
        uint32_t b, n, k;
        if (!perso_word(cmd, true, false, &id)) return 0;
        b = (uint32_t)atoi(next());
        n = (uint32_t)lroundf(num() / FRAME);
        for (k = 0; k < n; k++) {
            const tc_ai_perso *ai = ai_of(id);
            if (ai && ai->normal.behaviour == b) break;
            if (!frame()) return 0;
        }
        printf("%7.2f until: %s B%u\n", S.time, k < n ? "reached" : "NOT reached, gave up at", b);
        return 1;
    }
    if (!strcmp(cmd, "place")) {
        float x = num(), y = num(), z = num();
        place_ed(tc_v3(x, y, z), p ? p->heading : 0);
        return 1;
    }
    if (!strcmp(cmd, "heading")) { float h = num(); if (p) p->heading = h; return 1; }
    if (!strcmp(cmd, "skiaim")) { /* skiaim X Y Z RISE: Ed's next ski take-off lands there (as a spring star's aim op) */
        tc_ed_ai *e = (tc_ed_ai *)tc_viewer_driver(&S.v);
        tc_vec3 at;
        float rise;
        at.x = num(); at.y = num(); at.z = num(); rise = num();
        if (!e) return fail("no driver on", S.level_name);
        e->dyn.aim = at;
        e->dyn.aim_rise = rise;
        e->dyn.aim_time = 2;
        return 1;
    }
    if (!strcmp(cmd, "near") || !strcmp(cmd, "at") || !strcmp(cmd, "face") || !strcmp(cmd, "aim")) {
        const tc_cast_actor *a;
        if (!strcmp(cmd, "aim") && !strcmp(words[at_word], "off")) { at_word++; S.aim = 0; return 1; }
        if (!perso_word(cmd, false, false, &id)) return 0;
        a = actor(id);
        if (!p) return fail("no Ed to move on", S.level_name);
        if (!strcmp(cmd, "near")) {
            float d = 1.5f, h = a->ai->heading;
            tc_vec3 to;
            char *end;
            if (at_word < word_count) { float x = (float)strtod(words[at_word], &end); if (!*end) { d = x; at_word++; } }
            to = tc_v3_add(a->ai->position, tc_v3(sinf(h) * d, -cosf(h) * d, 0.3f));
            place_ed(to, heading_to(to, a->ai->position));
        } else if (!strcmp(cmd, "at")) {
            float x = num(), y = num(), z = num();
            tc_vec3 to = tc_v3_add(a->ai->position, tc_v3(x, y, z));
            place_ed(to, p->heading);
        } else if (!strcmp(cmd, "face")) p->heading = heading_to(p->position, a->ai->position);
        else S.aim = id;
        return 1;
    }
    if (!strcmp(cmd, "hold") || !strcmp(cmd, "release") || !strcmp(cmd, "tap") || !strcmp(cmd, "pulse")) {
        const char *w = next();
        int a = action_of(w);
        if (a < 0) return fail("no such action (jump action shoot lateral fast forward back left right)", w);
        if (!strcmp(cmd, "pulse")) { S.pulse[a] = num(); return 1; }
        if (!strcmp(cmd, "tap")) {
            bool was = S.held[a];
            S.held[a] = true;
            if (!run_frames(TAP_FRAMES)) return 0;
            S.held[a] = was;
            return 1;
        }
        S.held[a] = !strcmp(cmd, "hold");
        return 1;
    }
    if (!strcmp(cmd, "stick")) { S.stick_x = num(); S.stick_y = num(); return 1; }
    if (!strcmp(cmd, "free")) {
        memset(S.held, 0, sizeof S.held);
        memset(S.pulse, 0, sizeof S.pulse);
        S.stick_x = S.stick_y = 0;
        S.aim = 0;
        return 1;
    }
    if (!strcmp(cmd, "watch") || !strcmp(cmd, "unwatch") || !strcmp(cmd, "show")) {
        if (!strcmp(cmd, "unwatch") && !strcmp(words[at_word], "all")) { at_word++; S.watch_count = 0; return 1; }
        if (!perso_word(cmd, true, true, &id)) return 0;
        if (!strcmp(cmd, "show")) { show(id); return 1; }
        for (i = 0; i < S.watch_count && S.watch[i] != id; i++) {}
        if (!strcmp(cmd, "unwatch")) {
            if (i < S.watch_count) {
                memmove(&S.watch[i], &S.watch[i + 1], (S.watch_count - i - 1) * sizeof S.watch[0]);
                memmove(&S.seen[i], &S.seen[i + 1], (S.watch_count - i - 1) * sizeof S.seen[0]);
                S.watch_count--;
            }
            return 1;
        }
        if (i == S.watch_count) {
            char where[128];
            if (S.watch_count == MAX_WATCH) return fail("too many watches", NULL);
            S.watch[S.watch_count] = id;
            describe(id, S.seen[S.watch_count], sizeof S.seen[0], where, sizeof where);
            print_line(id, S.seen[S.watch_count], where);
            S.watch_count++;
        }
        return 1;
    }
    if (!strcmp(cmd, "every")) { S.every = num(); return 1; }
    if (!strcmp(cmd, "info")) { if (!perso_word(cmd, false, false, &id)) return 0; info(id); return 1; }
    if (!strcmp(cmd, "list")) { list(); return 1; }
    if (!strcmp(cmd, "portals")) { portals(); return 1; }
    if (!strcmp(cmd, "rooms")) { rooms(); return 1; }
    if (!strcmp(cmd, "cars")) { cars(); return 1; }
    if (!strcmp(cmd, "car")) { /* beside custom gameplay's car K, on its left, facing it (Action gets in) */
        tc_vec3 at, to;
        float h;
        if (!car_at((uint32_t)atoi(next()), &at, &h)) return fail("no such car (see cars)", words[at_word - 1]);
        to = tc_v3_add(at, tc_v3(-cosf(h) * 2.0f, -sinf(h) * 2.0f, 0.5f));
        place_ed(to, heading_to(to, at));
        return 1;
    }
    if (!strcmp(cmd, "portal")) { /* half its radius in on its way in, facing in (replaycheck's placing) */
        const tc_ai_model *m = ed_model();
        uint32_t k = (uint32_t)atoi(next());
        const tc_ai_portal *q;
        if (!m || k >= m->portal_count) return fail("no such portal (see portals)", words[at_word - 1]);
        q = &m->portals[k];
        place_ed(tc_v3_add(q->position, tc_v3(-q->rows[1] * q->radius * 0.5f, -q->rows[4] * q->radius * 0.5f, 0.3f)),
                 atan2f(q->rows[1], -q->rows[4]));
        return 1;
    }
    if (!strcmp(cmd, "skipped")) {
        id = 0;
        if (at_word < word_count && !strcmp(words[at_word], "all")) { /* every perso that skipped something */
            const tc_cast *c = cast();
            next();
            for (i = 0; c && i < c->count; i++) {
                const uint32_t *u = c->actors[i].ai ? c->actors[i].ai->unknown : NULL;
                uint32_t k;
                for (k = 0; u && k < 10 * TC_AI_UNKNOWN_STRIDE && !u[k]; k++) {}
                if (!u || k == 10 * TC_AI_UNKNOWN_STRIDE) continue;
                printf("%d %s ", (int)c->actors[i].entry->id, instance_of((int32_t)c->actors[i].entry->id));
                skipped((int32_t)c->actors[i].entry->id);
            }
            return 1;
        }
        if (at_word < word_count && resolve(words[at_word], false)) id = resolve(next(), false);
        skipped(id);
        return 1;
    }
    if (!cast()) return fail("no cast on", S.level_name);
    if (!strcmp(cmd, "power")) { cast()->globals.powers = (uint16_t)strtol(next(), NULL, 0); return 1; }
    if (!strcmp(cmd, "value")) {
        int k = atoi(next()), val = atoi(next());
        if (k < 0 || k >= 31) return fail("save values are 0-30", NULL);
        cast()->globals.values[k] = (int16_t)val;
        return 1;
    }
    if (!perso_word(cmd, true, false, &id)) return 0;
    if (!strcmp(cmd, "expect")) return expect(id);
    if (!strcmp(cmd, "hp")) { ai_of(id)->hit_points = atoi(next()); return 1; }
    if (!strcmp(cmd, "dsg")) {
        uint32_t k = (uint32_t)atoi(next());
        char l[96];
        label(id, l, sizeof l);
        printf("%7.2f [%s] dsg%u = %g\n", S.time, l, k, (double)tc_ai_dsgvar_float(ai_of(id), k));
        return 1;
    }
    if (!strcmp(cmd, "force")) { tc_ai_force_behaviour(ai_of(id), (uint16_t)atoi(next())); return 1; }
    if (!strcmp(cmd, "move")) { /* a cast perso there, its sector kept (a test's set-up: where its scripts did not take it) */
        tc_cast_actor *a = actor(id);
        tc_vec3 to;
        to.x = num(), to.y = num(), to.z = num();
        if (!a || id == ED) return fail("move takes a cast perso", cmd);
        a->ai->position = to;
        a->position_prev = a->ai->position;
        a->sector.position = a->ai->position;
        return 1;
    }
    /* setdsg */
    { uint32_t k = (uint32_t)atoi(next()); tc_ai_dsgvar_set_float(ai_of(id), k, num()); }
    return 1;
}

/* Words from a script file: whitespace-separated, '#' to the line's end a comment. */
static int read_script(const char *path) {
    size_t size;
    char *text = (char *)read_file(path, &size), *c;
    if (!text) return fail("can't read", path);
    for (c = text; *c;) {
        if (*c == '#') { while (*c && *c != '\n') *c++ = ' '; continue; }
        c++;
    }
    for (c = strtok(text, " \t\r\n"); c && word_count < MAX_WORDS; c = strtok(NULL, " \t\r\n")) words[word_count++] = c;
    return 1; /* text stays: the words point into it */
}

/* PROBE_CLIP=1 (a recording's replay): every frame, the eye against the drawn persos (Ed's own parts left out): the near
 * plane in one of their triangles (within 0.09, camcheck's CLIP_NEAR) or the eye inside one (an odd count of crossings
 * on each of three rays, 30 long). Each run of such frames is printed once: when, how long, which perso. */
static struct { int32_t who; int kind; double since; uint32_t frames; } S_clip = {-9, 0, 0, 0};

static tc_vec3 clip_xform(const tc_mat4 *m, const float *p) {
    const float *a = m->m;
    return tc_v3(a[0] * p[0] + a[4] * p[1] + a[8] * p[2] + a[12], a[1] * p[0] + a[5] * p[1] + a[9] * p[2] + a[13],
                 a[2] * p[0] + a[6] * p[1] + a[10] * p[2] + a[14]);
}

static bool clip_ray(tc_vec3 o, tc_vec3 d, tc_vec3 a, tc_vec3 b, tc_vec3 c) {
    tc_vec3 e1 = tc_v3_sub(b, a), e2 = tc_v3_sub(c, a), p = tc_v3_cross(d, e2), sv, q;
    float det = tc_v3_dot(e1, p), inv, u, w, t;
    if (fabsf(det) < 1e-12f) return false;
    inv = 1 / det;
    sv = tc_v3_sub(o, a);
    u = tc_v3_dot(sv, p) * inv;
    if (u < 0 || u > 1) return false;
    q = tc_v3_cross(sv, e1);
    w = tc_v3_dot(d, q) * inv;
    if (w < 0 || u + w > 1) return false;
    t = tc_v3_dot(e2, q) * inv;
    return t > 0 && t <= 1;
}

static void clip_flush(void) {
    char l[96];
    if (S_clip.who == -9) return;
    if (S_clip.frames >= 2) {
        label(S_clip.who, l, sizeof l);
        printf("%7.2f clip: eye %s%s [%s] for %u frames\n", S_clip.since, S_clip.kind % 10 == 2 ? "INSIDE" : "near plane in",
               S_clip.kind >= 10 ? " see-through" : "", l, (unsigned)S_clip.frames);
    }
    S_clip.who = -9;
}

/* PROBE_CAMCUT=1: the eye's distance to Ed's head (tc_cam.pivot) falling by over a third and over 1 unit in one frame
 * (a cut in), not during a director's shot, with the perso drawn between the head and the old eye, if any. */
static struct { float last; bool have; } S_cut;

static void cut_audit(void) {
    const tc_viewer *v = &S.v;
    float d = tc_v3_distance(v->camera.position, v->cam.pivot);
    if (S_cut.have && !tc_viewer_directed(v) && d < S_cut.last - 1.0f && d < S_cut.last * 0.67f) {
        uint32_t count, opaque, i, k;
        const tc_view_draw *draws = tc_viewer_draws(&S.v, &count, &opaque);
        tc_vec3 head = v->cam.pivot, far = tc_v3_add(head, tc_v3_scale(tc_v3_normalize(tc_v3_sub(v->camera.position, head)), S_cut.last));
        int32_t who = -9;
        const char *what = "nothing drawn";
        for (i = 0; i < count && who == -9; i++) {
            const tc_view_draw *dr = &draws[i];
            const tc_mesh *m = tc_viewer_mesh(v, dr->mesh);
            uint32_t pi = 0, first = v->perso_first;
            if (!m || dr->mesh >= v->ed_first || (dr->flags & (TC_FLAG_BILLBOARD | TC_FLAG_WATER))) continue;
            for (k = dr->first_index; k + 2 < dr->first_index + dr->index_count && k + 2 < m->index_count; k += 3)
                if (clip_ray(head, tc_v3_sub(far, head), clip_xform(&dr->model, m->vertices[m->indices[k]].position),
                             clip_xform(&dr->model, m->vertices[m->indices[k + 1]].position),
                             clip_xform(&dr->model, m->vertices[m->indices[k + 2]].position))) break;
            if (k + 2 >= dr->first_index + dr->index_count || k + 2 >= m->index_count) continue;
            if (dr->mesh < v->perso_first) { what = "level"; continue; }
            while (pi < v->level->perso_count && first + v->level->persos[pi].part_count <= dr->mesh)
                first += v->level->persos[pi].part_count, pi++;
            {
                const tc_cast_actor *a = cast() ? tc_cast_actor_of(cast(), pi) : NULL;
                who = a ? a->entry->id : 100000 + (int32_t)pi;
                what = dr->flags & TC_FLAG_TRANSPARENT ? "perso (see-through)" : "perso";
            }
        }
        if (who != -9) {
            char l[96];
            label(who, l, sizeof l);
            printf("%7.2f cut: eye %.2f -> %.2f from Ed's head, %s [%s] between\n", S.time, (double)S_cut.last, (double)d, what, l);
        } else printf("%7.2f cut: eye %.2f -> %.2f from Ed's head, %s between\n", S.time, (double)S_cut.last, (double)d, what);
    }
    S_cut.last = d, S_cut.have = true;
}

static void clip_audit(void) {
    uint32_t count, opaque, i, k, r;
    const tc_view_draw *draws = tc_viewer_draws(&S.v, &count, &opaque);
    const tc_viewer *v = &S.v;
    const tc_cast *c = cast();
    tc_vec3 eye = v->camera.position;
    static const float dirs[3][3] = {{30, 0, 0}, {0.37f * 30, 0.9f * 30, 0.22f * 30}, {-0.41f * 30, 0.24f * 30, 0.88f * 30}};
    int32_t who = -9;
    int kind = 0;
    for (i = 0; i < count && kind % 10 < 2; i++) {
        const tc_view_draw *d = &draws[i];
        const tc_mesh *m = tc_viewer_mesh(v, d->mesh);
        uint32_t odd[3] = {0, 0, 0}, pi = 0, first = v->perso_first;
        float near = 1e9f;
        tc_vec3 at = tc_v3(d->model.m[12], d->model.m[13], d->model.m[14]);
        if (!m || d->mesh < v->perso_first || d->mesh >= v->ed_first) continue;
        if (d->flags & (TC_FLAG_BILLBOARD | TC_FLAG_WATER)) continue;
        if ((d->flags & TC_FLAG_TRANSPARENT) && !getenv("PROBE_CLIP_ALL")) continue;
        if (tc_v3_distance(at, eye) > 40) continue;
        for (k = d->first_index; k + 2 < d->first_index + d->index_count && k + 2 < m->index_count; k += 3) {
            tc_vec3 a = clip_xform(&d->model, m->vertices[m->indices[k]].position);
            tc_vec3 b = clip_xform(&d->model, m->vertices[m->indices[k + 1]].position);
            tc_vec3 q = clip_xform(&d->model, m->vertices[m->indices[k + 2]].position);
            near = fminf(near, tc_v3_distance(tc_closest_point_on_triangle(a, b, q, eye), eye));
            for (r = 0; r < 3; r++) odd[r] += clip_ray(eye, tc_v3(dirs[r][0], dirs[r][1], dirs[r][2]), a, b, q);
        }
        while (pi < v->level->perso_count && first + v->level->persos[pi].part_count <= d->mesh)
            first += v->level->persos[pi].part_count, pi++;
        if ((odd[0] & 1) && (odd[1] & 1) && (odd[2] & 1)) kind = 2;
        else if (near < 0.09f && kind % 10 < 1) kind = 1;
        else continue;
        {
            const tc_cast_actor *a = c ? tc_cast_actor_of(c, pi) : NULL;
            who = a ? a->entry->id : 100000 + (int32_t)pi;
            if (d->flags & TC_FLAG_TRANSPARENT) kind += 10; /* see-through (alpha): the camera's tests leave these out */
        }
    }
    if (kind && who == S_clip.who && kind == S_clip.kind) { S_clip.frames++; return; }
    clip_flush();
    if (kind) { S_clip.who = who; S_clip.kind = kind; S_clip.since = S.time; S_clip.frames = 1; }
}

/* A recording's session played up to `seconds` (its segments' run times summed), with the segment's own level and carry. */
static int start_from_recording(const char *path, float seconds) {
    static tc_replay r;
    size_t size;
    uint8_t *data = read_file(path, &size);
    double before = 0;
    uint32_t seg;
    float dt;
    char folder[600];
    if (!data) return fail("can't read", path);
    if (tc_replay_open(&r, data, size) != TC_OK) return fail("not a recording this build reads", path);
    for (seg = 0; seg + 1 < r.segment_count && before + r.segments[seg].seconds < seconds; seg++) before += r.segments[seg].seconds;
    if (!r.segment_count) return fail("no levels in", path);
    S.time = before; /* the session's clock: the timeline's (replay timeline) for this segment is S.time - before */
    {
        const tc_replay_segment *s = &r.segments[seg];
        if (s->edition) snprintf(folder, sizeof folder, "%s/../se/ttlv", S.dir);
        else snprintf(folder, sizeof folder, "%s", S.dir);
        tc_replay_prepare(&r, seg);
        if (!load_level(folder, s->level, s->has_carry ? &s->carry : NULL, s->seed)) return 0;
    }
    tc_replay_begin(&r, seg, &S.v, false);
    while (before + r.time < seconds && tc_replay_step(&r, &dt)) {
        S.frame++, S.time += dt;
        if (getenv("PROBE_WATCH") && S.time >= (getenv("PROBE_FROM") ? atof(getenv("PROBE_FROM")) : 0)) {
            if (!S.watch_count) { /* the words, once: persos of this segment's level */
                char list[256], *w;
                snprintf(list, sizeof list, "%s", getenv("PROBE_WATCH"));
                for (w = strtok(list, " ,"); w && S.watch_count < MAX_WATCH; w = strtok(NULL, " ,")) {
                    int32_t id = resolve(w, true);
                    if (id) S.watch[S.watch_count++] = id;
                }
            }
            if (getenv("PROBE_EVERY")) S.every = (float)atof(getenv("PROBE_EVERY"));
            report();
        }
        if (getenv("PROBE_CLIP")) clip_audit();
        if (getenv("PROBE_CAMCUT")) cut_audit();
        if (getenv("PROBE_SOUNDS")) sound_audit();
        if (getenv("PROBE_TRACK") && fmodf((float)r.time, (float)atof(getenv("PROBE_TRACK"))) < dt) {
            const tc_player *p = tc_viewer_player(&S.v);
            uint32_t k;
            if (p) printf("%7.2f track ed (%.1f %.1f %.1f) eye (%.1f %.1f %.1f)\n", S.time, p->position.x, p->position.y,
                          p->position.z, S.v.camera.position.x, S.v.camera.position.y, S.v.camera.position.z);
            for (k = 0; k < car_count(); k++) { /* the cars that move */
                const tcx_vehicle *c = tcx_play_vehicle(S.v.game->custom, k);
                if (tc_v3_length(c->velocity) > 1)
                    printf("%7.2f track car %u (%.1f %.1f %.1f) speed %.1f up (%.2f %.2f %.2f) %s\n", S.time, k, c->position.x,
                           c->position.y, c->position.z, tc_v3_length(c->velocity), c->up.x, c->up.y, c->up.z,
                           c->grounded ? "grounded" : "in the air");
            }
        }
    }
    if (getenv("PROBE_CLIP")) clip_flush();
    tc_viewer_release_all(&S.v);
    printf("%7.2f recording %s: level %u (%s) at %.2f s of it\n", S.time, path, seg, r.segments[seg].level, r.time);
    return 1;
}

/* A saved game opened as the frontends open it: its level-saved table installed, its level with its carry. */
static int start_from_save(const char *path) {
    static tc_save_game game;
    size_t size;
    uint8_t *data = read_file(path, &size);
    char folder[600];
    if (!data) return fail("can't read", path);
    if (tc_save_read(data, size, &game) != TC_OK) { free(data); return fail("not a saved game this build reads", path); }
    free(data);
    if (game.info.edition) snprintf(folder, sizeof folder, "%s/../se/ttlv", S.dir);
    else snprintf(folder, sizeof folder, "%s", S.dir);
    return load_level(folder, game.info.level, &game.carry, 0);
}

/* A level as the main menu's NEW GAME starts it: a new game's progress as its carry. */
static int start_new_game(const char *level) {
    static tc_viewer_carry carry;
    tc_save_start_new_game(&carry, level);
    return load_level(S.dir, level, &carry, 0);
}

int main(int argc, char **argv) {
    int i = 1, ok = 1;
    bool new_game = false;
    const char *recording = NULL, *script = NULL, *save = NULL;
    float rec_seconds = 0;
    setvbuf(stdout, NULL, _IONBF, 0);
    S.dir = "../files/out/ttlv";
    while (i < argc && argv[i][0] == '-') {
        if (!strcmp(argv[i], "-d") && i + 1 < argc) { S.dir = argv[i + 1]; i += 2; }
        else if (!strcmp(argv[i], "-r") && i + 2 < argc) { recording = argv[i + 1]; rec_seconds = (float)atof(argv[i + 2]); i += 3; }
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) { script = argv[i + 1]; i += 2; }
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) { save = argv[i + 1]; i += 2; }
        else if (!strcmp(argv[i], "-n")) { new_game = true; i++; }
        else break;
    }
    if (script && !read_script(script)) return 1;
    for (; i < argc && word_count < MAX_WORDS; i++) words[word_count++] = argv[i];
    if (!recording && !save && word_count == 0) {
        printf("usage: probe [-d DIR] [-n] LEVEL COMMAND... | probe [-d DIR] -r FILE.ttrec SECONDS COMMAND... | probe -s FILE.ttsv\n"
               "       COMMAND... | probe -f SCRIPT   (-n: as NEW GAME starts it)\n"
               "       (the commands: the head of core/tests/probe.c, or docs/OVERVIEW.md \"The probe\")\n");
        return 1;
    }
    if (recording) ok = start_from_recording(recording, rec_seconds);
    else if (save) ok = start_from_save(save);
    else if (new_game) ok = start_new_game(next());
    else ok = load_level(S.dir, next(), NULL, 0);
    while (ok && at_word < word_count) ok = command(next());
    unload_level();
    return ok && !failed_checks ? 0 : 1;
}
