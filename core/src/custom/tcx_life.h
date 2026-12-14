/* What makes a city of an imported level (the user, 2026-12-14: "make it feel a bit less dead"): custom gameplay, ours
 * alone (tcx.h), on the levels with cars or a sea (LibertyCity2001). docs/ENGINE.md "Vehicles" has the whole of it.
 *
 *   sounds     the car Ed drives: its engine (a loop whose pitch follows a five-gear rev counter), its tyres sliding,
 *              its landings and knocks, its horn (Shoot, held); the sea, as loud as there is open water round him;
 *              birds by day and crickets at dusk, now and then somewhere near; a splash where a car goes into the sea
 *   radio      Lateral while driving: the next station (the game's own tracks, Tonic Trouble's and the Special
 *              Edition's), then off; its name shown a moment
 *   stunts     a jump of over TCX_STUNT_AIR in the air and TCX_STUNT_DISTANCE along: its time, length and turns shown
 *   race       driving into the marker at the start (.ttlv RACE): through its checkpoints to the finish, the clock
 *              running, the best time kept as a course's (tcx_events.record_ms)
 *   peds       the pedestrians of .ttlv PEDS (tcx_peds.c)
 *   dusk       N (tc_viewer_next_daylight): the fog, the sky and the light of dusk, eased in and out
 *
 * The events are events.tsv rows the custom layer adds (tools/ttre/custom.py CITY_SOUNDS, in this order), from
 * TCX_SOUND_BASE: the frontends play them as the game's own. None of it touches the cars' physics or Ed's: a recording
 * replays the same. */
#ifndef TONIC_TCX_LIFE_H
#define TONIC_TCX_LIFE_H
#include "tonic/custom/tcx.h"

#define TCX_SOUND_BASE 0xF000u     /* above every row of sfx.py and se_sound.py (they keep below 0xF000) */
enum {
    TCX_SND_ENGINE, TCX_SND_SCREECH, TCX_SND_SEA, TCX_SND_HORN, TCX_SND_LAND, TCX_SND_KNOCK, TCX_SND_SPLASH,
    TCX_SND_BIRD, TCX_SND_BIRD_LAST = TCX_SND_BIRD + 3, TCX_SND_CRICKET, TCX_SND_CRICKET_LAST = TCX_SND_CRICKET + 1,
    TCX_SND_CHECKPOINT, TCX_SND_FINISH, TCX_SND_STUNT, TCX_SND_BUMP, TCX_SND_RADIO_OFF, TCX_SND_RADIO
};
#define TCX_RADIO_STATIONS 11      /* rows TCX_SND_RADIO .. + 10: 'music' rows, custom.py RADIO */

/* The emitters (tcx_sound_place's k): the car's (the one Ed drives), the sea's; the rest play from a place. */
enum { TCX_EMIT_ENGINE, TCX_EMIT_SCREECH, TCX_EMIT_SEA, TCX_EMIT_HORN, TCX_EMIT_CAR, TCX_EMIT_COUNT };

#define TCX_STUNT_AIR 1.2f         /* s: a hop (0.94 s at TCX_VEHICLE_HOP) doesn't count, a hop off a ledge may */
#define TCX_STUNT_DISTANCE 15.0f
#define TCX_NOTICE_TIME 3.0f       /* s a notice shows (tcx_prompt) */
#define TCX_RACE_TELL 30.0f        /* within this of the start, not racing: what it is (a notice) */
#define TCX_RACE_GROW_FROM 60.0f   /* the marker grows beyond this far from Ed, as far over as it is ... */
#define TCX_RACE_GROW_MAX 6.0f     /* ... to at most this many times its size */
#define TCX_RACE_REACH 9.0f        /* a checkpoint is through within this, along the ground (and 8 up or down) */
#define TCX_DUSK_FADE 3.0f         /* s from day to dusk and back */

/* What a frame of the city is given (tcx_play.c). */
typedef struct tcx_life_frame {
    tc_vec3 main;                  /* Ed, or the car he drives */
    tc_vec3 main_velocity;
    const tcx_vehicle *car;        /* the car he drives (NULL: on foot, or getting in or out) */
    float throttle;                /* his keys, driving */
    bool handbrake;
    bool horn;                     /* Shoot held, driving */
    bool radio;                    /* Lateral pressed (a fresh press), driving */
    bool active;                   /* playing: not held back, not paused */
    uint32_t record_ms;            /* the race's best time so far (the app's), 0 none */
} tcx_life_frame;

typedef struct tcx_life tcx_life;
struct tcx_peds;

/* NULL: the level has no cars and no sea (nothing of this), or out of memory. */
tcx_life *tcx_life_create(const tc_level *level, tc_collision *world, uint32_t variety);
void tcx_life_free(tcx_life *l);
/* step: the frame's seconds (0 paused). Sounds to start go into out (out->sounds), a race's new best into
 * out->record_ms. */
void tcx_life_update(tcx_life *l, const tcx_life_frame *f, float step, tcx_events *out);
bool tcx_life_sound_place(const tcx_life *l, uint32_t k, tc_vec3 *at, float *gain, float *pitch);
bool tcx_life_perso_pose(const tcx_life *l, uint32_t perso, tc_mat34 *world, float *clock);
const char *tcx_life_notice(const tcx_life *l);
uint32_t tcx_life_hud_slots(const tcx_life *l, tc_ai_hud_slot *slots, uint32_t max, uint32_t record_ms);
void tcx_life_frame_look(const tcx_life *l, struct tc_view_frame *frame);
bool tcx_life_next_daylight(tcx_life *l);
/* A HUD clock slot (tcx_play.c): text 5 this run's, 6 the record, as a course's. */
tc_ai_hud_slot tcx_hud_clock(uint16_t text, float y, int32_t ms);

/* ---- pedestrians (tcx_peds.c) ---- */
#define TCX_PED_COUNT 24           /* walking at once, round Ed (fewer when PEDS has fewer) */
#define TCX_PED_NEAR 22.0f        /* placed this far from Ed at least ... */
#define TCX_PED_FAR 65.0f          /* ... and at most; taken away beyond TCX_PED_GONE */
#define TCX_PED_GONE 90.0f
#define TCX_PED_FLEE_SPEED 5.5f
#define TCX_PED_FLEE_FROM 12.0f    /* a car this near, coming at them faster than 4 u/s */
#define TCX_PED_STEP 0.12f         /* the most a walker steps up or down: it keeps to its pavement (a kerb is more) */

typedef struct tcx_peds tcx_peds;
tcx_peds *tcx_peds_create(const tc_level *level, tc_collision *world, uint32_t seed);
void tcx_peds_free(tcx_peds *p);
/* knocked: set to how many it knocked over this frame (each a bump sound at bumped_at). */
void tcx_peds_update(tcx_peds *p, tc_vec3 main, const tcx_vehicle *car, float water, float step, uint32_t *knocked,
                     tc_vec3 *bumped_at);
bool tcx_peds_pose(const tcx_peds *p, uint32_t perso, tc_mat34 *world, float *clock);
#endif
