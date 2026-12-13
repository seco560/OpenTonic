/* The level's cameras as the scripts drive them directly (docs/CAMERA.md "Cameras the scripts drive"): the exe's
 * camera module under PROC 156-199 (GAM_cineinfo_*, FUN_004a3130 the modes), as far as the scripts use it.
 *
 * Two ways of directing meet in the viewer. Retail's cast asks the fix camera's own script for a shot (its dsg39:
 * tc_cam.h TC_CAM_SHOT_*), and that script calls the module. The Special Edition's cast calls the module itself: it gives
 * the view to another camera standing in the level (PROC 161 ChangeCamera), or puts the main one somewhere (PROC 183,
 * META 30) and has it stay there (mode 3), or frames Ed with the guard he fights (mode 5). The primitives are the same
 * in both; Retail's cast just never calls these.
 *
 * This keeps what the calls leave behind; how it is shown (the player's say over it, the transitions) is the viewer's
 * (tc_viewer_camera.c). Times are on the module's own clock, which the cast advances. */
#ifndef TONIC_TC_CINE_H
#define TONIC_TC_CINE_H

#include <stdbool.h>
#include <stdint.h>

#include "tc_math.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The camera record's mode (+0x98; FUN_004a3130). */
enum {
    TC_CINE_FOLLOW = 0,  /* behind its target */
    TC_CINE_FREEZE = 1,
    TC_CINE_LOCKED = 2,  /* held at a place, turning to its target */
    TC_CINE_STAY = 3,    /* where it is, turning to its target */
    TC_CINE_PAIR = 5,    /* its target and a second perso, from the side */
    TC_CINE_WATCH = 6    /* where it is, turning to its target, without moving at all */
};
#define TC_CINE_INITIAL (-1) /* PROC 177's mode for "the one its record started with" */

/* One camera: the main one (tc_cine.main_camera) or a camera perso of the level (tc_ai_perso.camera). */
typedef struct tc_cine_camera {
    bool is_camera;          /* this perso is one (a tc_ai_perso that is not: false, everything else unused) */
    int16_t mode, initial_mode;
    int32_t target;          /* PROC 180: a perso id, 0 the main actor. The main camera's is tc_ai_globals.cam_target */
    int32_t second;          /* PROC 186: the other perso of the pair; 0 none */
    float pair_base, pair_ratio, pair_angle; /* PROC 187: +0x8C, +0x90, +0x94 (FUN_004a6d90) */
    /* Where the scripts put it (PROC 183) or sent it (META 30): it is, or will be, there at place_ms. */
    bool placed, glides;     /* glides: sent, not put */
    tc_vec3 place;
    uint32_t place_ms;
    uint32_t serial;         /* + 1 with every new mode or place: a new direction for the viewer */
} tc_cine_camera;

/* tc_ai_globals.cine: the one viewport. */
typedef struct tc_cine {
    int32_t owner;           /* PROC 161: the camera perso the viewport shows, 0 the main camera */
    uint32_t owner_serial;
    tc_cine_camera main_camera;
    uint32_t clock_ms;       /* the cast's (tc_cast begin_step) */
    bool has_eye;            /* host-fed: where the shown camera is (a camera told to stay stays there) */
    tc_vec3 eye;
} tc_cine;

/* Port: how long a camera sent to a place takes (META 30: its mechanics carry it, at a speed the port does not model).
 * The viewer's glide to a fixed shot has the same length. */
#define TC_CINE_GLIDE_MIN 0.5f      /* s */
#define TC_CINE_GLIDE_MAX 1.6f
#define TC_CINE_GLIDE_SPEED 15.0f   /* units/s */
float tc_cine_glide_time(float distance);

/* A level starts or restarts: the main camera follows and has the viewport. The cameras of the level's persos start
 * afresh with them (tc_cine_camera_reset). */
void tc_cine_reset(tc_cine *c);
void tc_cine_camera_reset(tc_cine_camera *cam, bool is_camera, int16_t initial_mode);

/* PROC 161: the viewport to that perso's camera, 0 the main one. */
void tc_cine_show(tc_cine *c, int32_t camera);
/* PROC 177. A camera told to stay without having just been put somewhere stays where it is: the main one at the eye, a
 * perso's where the perso stands (placed false). */
void tc_cine_set_mode(tc_cine *c, tc_cine_camera *cam, int16_t mode);
void tc_cine_set_target(tc_cine_camera *cam, int32_t perso);                    /* PROC 180 */
void tc_cine_set_second(tc_cine_camera *cam, int32_t perso);                    /* PROC 186 */
void tc_cine_set_pair(tc_cine_camera *cam, float base, float ratio, float angle); /* PROC 187 */
void tc_cine_put(tc_cine *c, tc_cine_camera *cam, tc_vec3 place);               /* PROC 183: at once */
/* META 30: on its way from `from`; returns the clock at which it arrives. */
uint32_t tc_cine_send(tc_cine *c, tc_cine_camera *cam, tc_vec3 from, tc_vec3 place);

/* Whether the camera stands at a place of its own now, rather than following: by its mode, or still on its way. */
bool tc_cine_stays(const tc_cine *c, const tc_cine_camera *cam);
/* Whether it frames its target with a second perso. */
bool tc_cine_pairs(const tc_cine_camera *cam);

/* The pair's framing (FUN_004a6b20's look point, FUN_004a6d90's distance): the point looked at between a and b, the
 * distance from it, and the direction from it to the camera (horizontal, unit). fov: the horizontal field of view.
 * False when the two stand in the same place. */
bool tc_cine_pair_view(const tc_cine_camera *cam, tc_vec3 a, tc_vec3 b, float fov, tc_vec3 *look, tc_vec3 *dir,
                       float *distance);

#ifdef __cplusplus
}
#endif
#endif
