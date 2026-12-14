/* Custom gameplay: things Tonic Trouble never had, ours alone (docs/ENGINE.md "Custom gameplay"). Everything of it lives in
 * core/src/custom and core/include/tonic/custom, named tcx_*: nothing here is read from the exe or the game's data, and
 * none of the game's own code depends on it. This header is the one seam: the only calls the rest of the core makes into
 * it (grep "tcx_" in tc_viewer*.c / tc_level.c to see every place).
 *
 * `make CUSTOM=0` builds the core without it (TC_NO_CUSTOM: core/src/custom left out, the calls below inline no-ops, the
 * custom layer's chunks skipped), into build-nocustom: its checkall shows the game doesn't lean on any of it.
 *
 * So far: the cars of the imported levels (tcx_vehicle.h: a toy car Ed drives; the user, 2026-11-12) and their seas
 * (WATR: back on dry land out of them, 2026-12-14), and what makes a city of one (tcx_life.h, 2026-12-14: the car's
 * sounds, a sea and birds to hear, a car radio, stunts, a checkpoint race, pedestrians, dusk); skies drawn round
 * the camera (TCX_FLAG_ROUND_CAMERA: the SSX courses'); the skier on those courses (tcx_ski_tick: a cruise push, a
 * lighter fall, a drag at speed, riding up steep faces); their ends (.ttai CRSE, 2026-11-16: the finish field with
 * its prompt and the way back, a boost out of a dip, invisible walls) and start text (tcx_hud_slot). */
#ifndef TONIC_TCX_H
#define TONIC_TCX_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "../tc_level.h"
#include "../tc_player.h"
#include "../tc_cam.h"
#include "../tc_mec.h"
#include "../tc_main.h"
#include "../tc_sound.h"
#include "tcx_vehicle.h"

#ifdef __cplusplus
extern "C" {
#endif

/* A tc_surface flag of the custom layer (above the game's TC_FLAG_*; the renderers test their own bits only): the mesh is a sky drawn round the
 * camera, its vertices relative to the eye (SSX Tricky's skies are: tools/ttre/ssx.py add_sky; Tonic Trouble's are
 * level geometry). Without the custom layer it stays where its vertices are: round the origin. */
#define TCX_FLAG_ROUND_CAMERA (1u << 8)
/* A car's part with this bit in its object is the far model of the part without it (tools/ttre/vehicle.py: a few
 * thousand triangles for the whole car instead of some 94 thousand), drawn in its place from TC_VIEW_CAR_FAR on. No
 * sample shows such an object, so nothing but the cars' drawing (tc_viewer_draw.c) ever draws one. */
#define TCX_PART_FAR 0x4000u

/* The custom layer's data in a level (tc_level.custom; NULL: none). */
typedef struct tcx_level {
    uint32_t vehicle_count;          /* .ttlv VEHI (tcx_vehicle.h) */
    tcx_vehicle_data *vehicles;
    float ski_cruise, ski_push;      /* .ttlv SKIA (tcx_ski_tick); 0: none */
    float ski_air_gravity;           /* SKIA's third value: off the snow his gravity times this (1: as the card has it) */
    float ski_drag_from, ski_drag;   /* SKIA's fourth and fifth (since 2026-11-16): faster than drag_from (u/s) on the
                                        snow, a drag of ski_drag per second on the excess; 0: none */
    bool has_water;                  /* .ttlv WATR (tools/ttre/import_gltf.py --sea): the level's sea, f32 its height */
    float water;
    uint32_t ped_count;              /* .ttlv PEDS (tools/ttre/custom.py PEDESTRIANS): who walks the pavements */
    tcx_ped_data *peds;
    uint32_t race_count;             /* .ttlv RACE (custom.py RACES): the checkpoints, the start first, the finish last */
    tc_vec3 *race;
    uint16_t race_marker;            /* the perso that marks the next one (0xFFFF none) */
    float race_marker_x, race_marker_y, race_marker_lift; /* its first pose's middle and how far its foot is below its
                                                             origin (model units: custom.py ped_fit) */
} tcx_level;

/* What the host is told to play this frame: up to TCX_MAX_SOUNDS (tc_game_push_sound). Custom gameplay's own emitters
 * (TC_SOUND_EMITTER_CUSTOM - k) are placed by tcx_sound_place every frame. */
#define TCX_MAX_SOUNDS 8
typedef struct tcx_sound {
    uint16_t event;                  /* an events.tsv row: TCX_SOUND_BASE + a TCX_SND_* (tcx_life.h) */
    tc_sound_source source;
} tcx_sound;

/* A play session's custom gameplay (opaque; tc_viewer_custom). */
typedef struct tcx_play tcx_play;
struct tc_obstacles;

/* What the host (tc_viewer) lends it each frame. */
typedef struct tcx_host {
    tc_player *player;               /* Ed's physics state: where he is */
    uint32_t held;                   /* 1 << tc_view_action */
    float move_x, move_y;            /* the left stick */
    bool paused;
    bool held_back;                  /* the game holds Ed (a line, the director's shot, the pause's look round) */
    bool may_start;                  /* a new action may start (playing, not first person, no level change, Ed main) */
    bool at_start;                   /* the skier waits at the start for the player's Jump (.ttai AUTO 2, the HUD on) */
    bool covered;                    /* the screen is covered (the host's cover is done) */
    uint32_t record_ms;              /* the course's best time, kept by the app between plays (tc_viewer_set_course_record);
                                        0: none yet */
} tcx_host;

/* What a frame asks of the host. */
typedef struct tcx_events {
    bool cover;                      /* cover the screen now (Shoot in a course's finish) */
    const char *level;               /* covered: on to this level (NULL: none) ... */
    const char *place, *camera_place; /* ... Ed and the camera at these places of it */
    uint32_t record_ms;              /* a run just reached the finish faster than record_ms (or the first): its time, ms */
    uint32_t sound_count;            /* sounds to start this frame */
    tcx_sound sounds[TCX_MAX_SOUNDS];
} tcx_events;

/* The prompt in a course's finish (tcx_prompt), and its key: Shoot, not Action, which slows the skier down (the user,
 * 2026-11-16: a player braking to look round in the field was taken back; it was "Press Action to Go Back"). */
#define TCX_FINISH_PROMPT "Press Shoot to Go Back"

#ifndef TC_NO_CUSTOM

/* .ttlv chunks of the custom layer (tag "VEHI"); the rest of the loader only finds them. Not TC_OK: a layout mismatch
 * (TC_ERR_STALE) or out of memory. */
tc_result tcx_level_read(tc_level *level, const char tag[4], const uint8_t *data, size_t size);
void tcx_level_free(tcx_level *l);

/* A level mesh the custom layer places itself (TCX_FLAG_ROUND_CAMERA): its model matrix for a camera at eye. false:
 * the mesh stays where it is. */
bool tcx_mesh_model(const tc_mesh *mesh, tc_vec3 eye, tc_mat4 *model);

/* Before a tick of the skier's mechanics (Ed on a type 2 card), on a level with SKIA (the SSX Tricky courses): on the
 * ground and slower along the board than ski_cruise (u/s), a push along its front of up to ski_push (u/s^2), fading out
 * over the upper half of that speed. SSX's riders propel themselves over the flats and dips their courses are built
 * with; Tonic Trouble's skier has gravity only (his slopes never level out), and sat still on them. Off the snow (no
 * contact last tick) his weight is lightened to ski_air_gravity of the card's (factor +0x34, times +0x40 clear of the
 * ground, as tc_mec_ski_velocity): SSX's gaps are built for its riders' long jumps (user, 2026-11-14). On the snow
 * faster than ski_drag_from, a drag (user, 2026-11-16: "a smidge slower"). The board rides steep faces
 * (tc_mec_ski.wall_ride: pipes, ramps' lips). In a course's boost (x, .ttai CRSE: Alaska's dip before its finish), on
 * the snow, a push up the boost's path to its speed. Added to the board's force list, which the integrator takes with
 * this tick. l NULL or no SKIA: nothing but the boost. */
void tcx_ski_tick(const tcx_play *x, const tcx_level *l, tc_mec_ski *ski, tc_vec3 position, tc_vec3 velocity,
                  uint32_t contacts, const tc_ai_card *card);

/* Made with the play session (NULL: the level has nothing custom, or out of memory); every call below takes NULL.
 * ai_data: the level's .ttai (its CRSE chunk: a course's end; NULL none). A course's invisible walls go into world
 * (tc_collision_add). variety: what the cars' random paints are picked by (the host's: a different number each play
 * gives different paints). */
tcx_play *tcx_play_create(const tc_level *level, const void *ai_data, size_t ai_size, tc_collision *world,
                          struct tc_obstacles *obstacles, uint32_t perso_first, uint32_t variety);
void tcx_play_free(tcx_play *x);
/* A frame, before the main character's: the cars move (the one Ed drives by the player's keys, the others coast), their
 * collision posed where they are; Action within reach of one gets Ed in. true: he just got in: the host hands the main
 * character's slot to the car (tc_main_take(m, tcx_character(), x)), whose frames (from this one on) hop him in, drive,
 * and hop him out on Action, giving the slot back when he lands.
 * A course's finish (CRSE): Ed in its field shows the prompt (tcx_prompt); Shoot there asks for the cover (out->cover),
 * and once the host says the screen is covered, the level and places the way back leads to (out->level ...).
 * A course's clock (the user, 2026-12-12: a timer on the SSX courses, the record shown from the second run on): it runs
 * from the player's Jump at the start (without a start: from the first frame; held back or paused, it stops) until he first reaches the finish
 * field; then out->record_ms when that beats h->record_ms. */
bool tcx_update(tcx_play *x, const tcx_host *h, float dt, tcx_events *out);
/* Under a level's water (WATR; the imports' seas, which have no collision: the tunnels and seabeds under them stay
 * walkable) by TCX_WATER_SINK, with no roof over him (tcx_sunk), Ed is put back on the last dry ground he stood on
 * (tcx_dry), from tcx_update; the cars do the same themselves (TCX_VEHICLE_SINK). */
#define TCX_WATER_SINK 1.2f
/* The prompt to show this frame (TCX_FINISH_PROMPT), NULL none. */
const char *tcx_prompt(const tcx_play *x);
/* The HUD text slots to show this frame, at most max (returns how many): the start text (the game's "Press 'Jump' to
 * start", as Totalski's scripts show it: blinking, in a window; a string, its font left to the host: FontLips), and on a
 * course the clocks as the game shows the wild canyon's (skymap's WSki, Proc_DisplayChrono): this run's at y -2.8 (text
 * 5, IA_CHRONOVALUE, whose font they take) and the record below it at y -3.2 (text 6, IA_CHRONOVALUE2), once there is one. */
uint32_t tcx_hud_slots(const tcx_play *x, tc_ai_hud_slot *slots, uint32_t max);
/* The car Ed is in, as the main character: its brain (tc_brain.h: frame, camera_target, status, abort; self: the
 * tcx_play), for tc_main_take. */
const tc_brain_ops *tcx_character(void);
/* The Action held now was its own (getting in or out): keep it from Ed's scripts until let go. */
bool tcx_holds_action(const tcx_play *x);
/* The same for Shoot (a course's finish). */
bool tcx_holds_shoot(const tcx_play *x);
/* The cars' collision on or off while the camera moves (the cars don't block the camera). */
void tcx_camera_obstacles(tcx_play *x, bool on);
/* A level perso it moves itself (a car): its world matrix now, and a channel's transform (channel -> perso). */
bool tcx_perso_pose(const tcx_play *x, uint32_t perso, tc_mat34 *world);
tc_mat34 tcx_perso_channel(const tcx_play *x, uint32_t perso, uint16_t channel);
/* The texture part `part` of level perso `perso` is drawn with this play: a car's paint (tcx_vehicle.h), else `texture`
 * (the part's own). */
int32_t tcx_part_texture(const tcx_play *x, uint32_t perso, uint32_t part, int32_t texture);
/* A tc_viewer_mesh the camera's sight test leaves out. */
bool tcx_sight_skips(const tcx_play *x, uint32_t mesh);

/* Custom gameplay's sound emitter k (tc_sound_source.emitter TC_SOUND_EMITTER_CUSTOM - k): where it is, its loudness
 * (0..1, times the event's) and its pitch (1: as recorded). false: it is silent now (the host stops its voice). */
bool tcx_sound_place(const tcx_play *x, uint32_t k, tc_vec3 *at, float *gain, float *pitch);
/* A level perso custom gameplay animates itself (a pedestrian, the race's marker): the time its own animation is at
 * (drawn as the level's persos are, at that time, posed by tcx_perso_pose). false: none of those. */
bool tcx_perso_clock(const tcx_play *x, uint32_t perso, float *t);
/* The frame's look (dusk, tcx_life.h): its fog, sky and brightness changed. */
struct tc_view_frame;
void tcx_frame_look(const tcx_play *x, struct tc_view_frame *frame);
/* The next time of day (N, tc_viewer_next_daylight): day, dusk. false: the level has none to change. */
bool tcx_next_daylight(tcx_play *x);

/* For checks: a course's end (.ttai CRSE: where its racing line ends, in its finish field). false: none. */
bool tcx_course_end(const tcx_play *x, tc_vec3 *end);
/* For checks and frontends: the cars in play and Ed's ride. */
uint32_t tcx_play_vehicle_count(const tcx_play *x);
const tcx_vehicle *tcx_play_vehicle(const tcx_play *x, uint32_t i);
const tcx_ride *tcx_play_ride(const tcx_play *x);
/* Car i's paint this play (an index into its paints), TCX_VEHICLE_RANDOM_PAINT: it has none. */
uint16_t tcx_play_vehicle_paint(const tcx_play *x, uint32_t i);

#else /* TC_NO_CUSTOM: none of it */

static inline tc_result tcx_level_read(tc_level *level, const char tag[4], const uint8_t *data, size_t size) {
    (void)level, (void)tag, (void)data, (void)size;
    return TC_OK;
}
static inline void tcx_level_free(tcx_level *l) { (void)l; }
static inline bool tcx_mesh_model(const tc_mesh *mesh, tc_vec3 eye, tc_mat4 *model) {
    (void)mesh, (void)eye, (void)model;
    return false;
}
static inline void tcx_ski_tick(const tcx_play *x, const tcx_level *l, tc_mec_ski *ski, tc_vec3 position,
                                tc_vec3 velocity, uint32_t contacts, const tc_ai_card *card) {
    (void)x, (void)l, (void)ski, (void)position, (void)velocity, (void)contacts, (void)card;
}
static inline tcx_play *tcx_play_create(const tc_level *level, const void *ai_data, size_t ai_size, tc_collision *world,
                                        struct tc_obstacles *obstacles, uint32_t perso_first, uint32_t variety) {
    (void)level, (void)ai_data, (void)ai_size, (void)world, (void)obstacles, (void)perso_first, (void)variety;
    return NULL;
}
static inline void tcx_play_free(tcx_play *x) { (void)x; }
static inline bool tcx_update(tcx_play *x, const tcx_host *h, float dt, tcx_events *out) {
    (void)x, (void)h, (void)dt;
    out->cover = false;
    out->level = out->place = out->camera_place = NULL;
    out->record_ms = 0;
    out->sound_count = 0;
    return false;
}
static inline const char *tcx_prompt(const tcx_play *x) { (void)x; return NULL; }
static inline uint32_t tcx_hud_slots(const tcx_play *x, tc_ai_hud_slot *slots, uint32_t max) {
    (void)x, (void)slots, (void)max;
    return 0;
}
static inline const tc_brain_ops *tcx_character(void) { return NULL; }
static inline bool tcx_holds_action(const tcx_play *x) { (void)x; return false; }
static inline bool tcx_holds_shoot(const tcx_play *x) { (void)x; return false; }
static inline void tcx_camera_obstacles(tcx_play *x, bool on) { (void)x, (void)on; }
static inline bool tcx_perso_pose(const tcx_play *x, uint32_t perso, tc_mat34 *world) {
    (void)x, (void)perso, (void)world;
    return false;
}
static inline tc_mat34 tcx_perso_channel(const tcx_play *x, uint32_t perso, uint16_t channel) {
    tc_mat34 m = {{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}};
    (void)x, (void)perso, (void)channel;
    return m;
}
static inline bool tcx_sight_skips(const tcx_play *x, uint32_t mesh) { (void)x, (void)mesh; return false; }
static inline int32_t tcx_part_texture(const tcx_play *x, uint32_t perso, uint32_t part, int32_t texture) {
    (void)x, (void)perso, (void)part;
    return texture;
}
static inline bool tcx_course_end(const tcx_play *x, tc_vec3 *end) { (void)x, (void)end; return false; }
static inline uint32_t tcx_play_vehicle_count(const tcx_play *x) { (void)x; return 0; }
static inline const tcx_vehicle *tcx_play_vehicle(const tcx_play *x, uint32_t i) { (void)x, (void)i; return NULL; }
static inline const tcx_ride *tcx_play_ride(const tcx_play *x) { (void)x; return NULL; }
static inline uint16_t tcx_play_vehicle_paint(const tcx_play *x, uint32_t i) { (void)x, (void)i; return 0xFFFFu; }
static inline bool tcx_sound_place(const tcx_play *x, uint32_t k, tc_vec3 *at, float *gain, float *pitch) {
    (void)x, (void)k, (void)at, (void)gain, (void)pitch;
    return false;
}
static inline bool tcx_perso_clock(const tcx_play *x, uint32_t perso, float *t) { (void)x, (void)perso, (void)t; return false; }
struct tc_view_frame;
static inline void tcx_frame_look(const tcx_play *x, struct tc_view_frame *frame) { (void)x, (void)frame; }
static inline bool tcx_next_daylight(tcx_play *x) { (void)x; return false; }

#endif

#ifdef __cplusplus
}
#endif
#endif
