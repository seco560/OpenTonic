/* The level viewer's platform-independent half, shared by every frontend (Swift/Metal, SDL3, later Vita): the
 * free-fly and orbit cameras, held actions -> camera motion and Ed's inputs, the play session (collision, Ed's
 * controller or his AI), Ed's clip and its playback rate, the viewer settings and their title readout, and per frame
 * the list of meshes to draw with their matrix and texture. The frontend keeps the window, key codes -> actions, the
 * GPU (meshes uploaded once in tc_viewer_mesh order, then drawn from tc_viewer_draws), file and texture loading,
 * audio. See docs/VIEWER_CORE.md. */
#ifndef TONIC_TC_VIEWER_H
#define TONIC_TC_VIEWER_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "tc_math.h"
#include "tc_cam.h"
#include "tc_level.h"
#include "tc_player.h"
#include "tc_transition.h"
#include "tc_speech.h"
#include "tc_debug.h"
#include "tc_hud.h"
#include "tc_game.h"
#include "tc_particles.h"
#include "tc_menu.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the frontend's key bindings map to: tc_view_action (tc_game.h, the game's inputs). */

typedef struct tc_view_stats { uint32_t meshes, persos, parts, triangles; } tc_view_stats;

/* One mesh to draw this frame: indices [first_index, first_index + index_count) of it (all of them, unless a sector
 * mode draws only some sectors' part of a static mesh). */
typedef struct tc_view_draw {
    uint32_t mesh;        /* tc_viewer_mesh index */
    int32_t texture;      /* level texture at this frame (animated textures stepped), -1 = untextured */
    uint32_t flags;       /* the surface's TC_FLAG_* */
    uint32_t first_index, index_count;
    tc_mat4 model;
    float ambient[3], diffuse[3]; /* the surface's material (tc_surface), for TC_VL_GAME */
    /* Drawn under the water effect (the shaders' lift, underwater tint and wobble, GLIGLOU_00442da0 / 00442ce0 /
     * 00442ae0) below the plane z = water_z, under either lighting option; 0: not. See TC_VIEW_UNDERWATER_ALL. */
    uint32_t underwater;
    float water_z;
    /* TC_VL_GAME: lights of this draw alone, after the frame's: tc_view_frame.lights[light_count + light_first ..],
     * light_extra of them (a sector's characters' lights, tc_sector.char_lights; 0 on retail levels). Its sector's
     * ambient lights are in `ambient` already (ambient + G x diffuse is one sum). */
    uint32_t light_first, light_extra;
    /* 1, or a perso's transparency (SetTransparency 0..255 / 255 while its display is not the default one: PROC 203 /
     * 204 / 205, the SuperObject's +0x3C): below 1 it is drawn with the blended ones, its alpha times this (the exe's
     * material-alpha presets, docs/DECOMP.md). Fades: cavedoc's rubies, the crumbling platforms, north's swings. */
    float alpha;
} tc_view_draw;

/* The water plane of a sector whose first environment is already water (FUN_00451e80: z 9000, everything below it). */
#define TC_VIEW_UNDERWATER_ALL 9000.0f

/* Which sectors are drawn (tc_sector.h), all from Ed's sector: his sector and the sectors of its list (the default: the
 * game's way of drawing, FUN_00451d80, sky included), every sector (the Tonic Viewer's view: the whole level at once),
 * or his sector alone (debug: which one he is in). Levels without sectors draw everything. */
typedef enum tc_view_sectors { TC_VS_SECTOR, TC_VS_ALL, TC_VS_ALONE, TC_VS_COUNT } tc_view_sectors;

/* How the level is lit: the original's formula (docs/DECOMP.md "Vertex colour") with the lights and fog of the sector the
 * frame is drawn from (Ed's; the default), or the port's earlier look (radiosity x 255 / 128, a key light on persos,
 * neutral skies, the level's most common fog), for comparing (L). Levels without .ttlv LITE have only the latter. */
typedef enum tc_view_lighting { TC_VL_GAME, TC_VL_PORT, TC_VL_COUNT } tc_view_lighting;

/* The lights of a frame (TC_VL_GAME), in world space: spherical and parallel ones (hotspots are not read yet, ambient
 * ones are summed into tc_view_frame.ambient_light). A frame drawn from a sector gets its lights; when Ed's sector
 * changes, the old sector's fade out and the new one's in over TC_VIEW_LIGHT_FADE seconds (the original switches at
 * once), the fog too. At most TC_VIEW_MAX_LIGHTS (the most in one sector: 21, Totalski). Per vertex (the shaders):
 *   spherical: when the object's centre (tc_vertex.centre) is within far and the vertex nearer than far, facing it:
 *              colour x N.L, x (far^2 - d^2) / (far^2 - near^2) beyond near;
 *   parallel:  colour x -N.direction where positive;
 *   light = min(1, (radiosity x 255 / 256 + the lights) x diffuse + ambient + ambient_light x diffuse) x 512 / 255).
 * A draw can have lights of its own after these (tc_view_draw.light_first): the Special Edition's static lights, which
 * reach characters and water only (tc_sector.char_lights; docs/SE.md "Lighting"). Its vertices are their own centres. */
#define TC_VIEW_MAX_LIGHTS 48
#define TC_VIEW_LIGHT_FADE 0.5f
/* The sector the frame's lights and fog come from is the camera's, as the original's frame routine picks it: walked
 * through the portals from Ed's sector, from his head to the camera, every frame (no tracking of its own to drift).
 * Effect lights (a channel below 0 or above 1: the designers' darkeners at -10, the +5 / -5 pairs, north's +7) are never
 * faded: part of one turns the radiosity into colour casts (only the strongest channel left), so they switch at once,
 * as in the original. */
typedef struct tc_view_light {
    float position[4];        /* xyz; w: tc_light_type (TC_LIGHT_SPHERICAL or TC_LIGHT_PARALLEL) */
    float direction[4];       /* parallel: xyz the way it shines; w: near (spherical) */
    float color[4];           /* rgb x its fade (0..1); w: far (spherical) */
} tc_view_light;

/* Shading values for one frame; each frontend packs them into its own uniform layout. */
typedef struct tc_view_frame {
    tc_mat4 view_projection;
    tc_vec3 light_direction;  /* normalize(0.4, -0.3, 0.85) */
    float ambient;            /* 0.45 */
    float time;               /* animation clock (UV scroll) */
    float baked_scale;        /* vertex colour (0..1) -> light factor: 255/128, see level.RADIOSITY_ONE */
    uint32_t light_set;       /* baked set shown, blended towards light_next by light_blend (0..1: the original's */
    uint32_t light_next;      /* lerp of the radiosity, FUN_00449860); shaders fall back to set 0 per vertex */
    float light_blend;
    float gamma;              /* display gamma, 1 = unchanged */
    bool fog_on;
    float fog_near, fog_far;  /* 0 when the level has no fog */
    float fog_color[3];
    tc_vec3 eye, cam_right, cam_up;  /* camera axes, for billboards */
    float clear_color[3];     /* the fog colour with fog (the horizon fades into it), else (0.08, 0.09, 0.14) */
    uint32_t lighting;        /* tc_view_lighting */
    float fog_strength;       /* the fog's share, 0..1 (fading in or out with a sector change); 1 in TC_VL_PORT */
    float ambient_light[3];   /* TC_VL_GAME: the ambient lights' sum (G) */
    float sky_light[3];       /* TC_VL_GAME: the sky's light under the formula, for the water's sheen (day / night);
                                 TC_VL_PORT: 1 */
    uint32_t special_water;   /* the Special Edition's water effect, not retail's (the shaders; docs/SE.md "Water") */
    uint32_t light_count;     /* lights[0 .. light_count): every draw's; those after: some draws' (tc_view_draw) */
    tc_view_light lights[TC_VIEW_MAX_LIGHTS];
} tc_view_frame;

/* What to draw over the frame (docs/PORTALS.md): a screen transition, black, or the loading screen. */
/* How long the loading screen shows its bar filling (tc_game.h). */
#define TC_VIEWER_LOADING_SECONDS TC_GAME_LOADING_SECONDS
/* PICTURE: a picture the level's scripts show (PROC 210 DisplayVignetteDuring: the SE outro's credits), the game held
 * meanwhile, over black; laid out as the loading screen's vignette (4:3, centred), without the bar. */
/* SPRITE: the texture's own colours and alpha on the quad (corners, uv): the gunsight (tc_viewer_crosshair). */
typedef enum tc_view_overlay_kind {
    TC_VO_NONE, TC_VO_MASK, TC_VO_LOGO, TC_VO_BLACK, TC_VO_LOADING, TC_VO_PICTURE, TC_VO_SPRITE
} tc_view_overlay_kind;
typedef struct tc_view_overlay {
    tc_view_overlay_kind kind;
    int32_t texture;          /* MASK / LOGO: tc_viewer_effect_texture index */
    float threshold;          /* MASK: a full-viewport black quad where the mask's alpha <= threshold (0..1) */
    float corners[4][2];      /* LOGO: the texture on this quad, viewport units (0..1, y down), triangles 0 1 2 and */
    float uv[4][2];           /*       1 3 2, black tinted by the texture's alpha, over the frame */
    float progress;           /* LOADING: the bar, 0..1 */
    const char *level;        /* LOADING: the level coming ("bar"); its vignette is Vignette/Level/<level>.png */
    const char *picture;      /* PICTURE: Vignette/<picture>.png, next to the level's folder ("Credits/Credit06": the
                                 script's name with '/' and no extension; match the case loosely) */
} tc_view_overlay;

/* The text window of the line a character is saying (tc_speech.h): `rgba`, TC_SPEECH_PANEL_W x _H, straight alpha, over the
 * frame in rect (x0, y0, x1, y1: viewport units, y down). version changes when the picture does. */
typedef struct tc_view_speech_panel {
    const uint8_t *rgba;
    uint32_t width, height, version;
    float rect[4];
} tc_view_speech_panel;

/* A level change through a portal: what the next level's viewer needs (tc_viewer_desc.carry): the game's carry. */
typedef tc_game_carry tc_viewer_carry;
#define TC_VIEWER_CARRY_DSG TC_GAME_CARRY_DSG
#define TC_VIEWER_CARRY_FIX_DSG TC_GAME_CARRY_FIX_DSG

typedef struct tc_recorder tc_recorder; /* tc_rec.h */

typedef struct tc_viewer_desc {
    const tc_level *level;    /* loaded by the frontend; must outlive the viewer */
    const void *ai_data;      /* the .ttai next to the .ttlv (written by `tools.ttre level-ttai`), or NULL */
    size_t ai_size;
    const char *level_name;   /* "bar": the AI's per-level settings (copied) */
    const tc_viewer_carry *carry; /* arriving through a portal (tc_viewer_pending_level of the last level), or NULL */
    uint32_t seed;            /* random effects of the screen transitions */
    tc_recorder *recorder;    /* records this viewer as a segment of its session (tc_rec.h), or NULL; outlives it */
} tc_viewer_desc;

/* The scripted shot in progress (the camera's shots 2, 4, 6, 7, 8 as the cast picks them; docs/CAMERA.md "The fixed
 * shot", "The directors' shots"). Port (the user, 2026-11-13: "make it possible to move around the custom camera"): the
 * player's turn of it (look_yaw, look_rise) is kept while it lasts: the fixed and rail eyes orbit their look point by
 * it, the directors' follows add it to their direction; a new shot starts from none.
 * Port (the user, 2026-11-16: "don't let custom camera scripts take over if the user has already moved the camera"):
 * the shots that frame Ed (the follows 2, 7, 8, the rail, a fixed shot looking at him) are hints the player may
 * override; the override lasts the directed stretch (docs/CAMERA.md "Player and directors"). The reveals (a fixed shot
 * looking at another perso or a place: the bridge coming down) still take the camera. */
typedef struct tc_viewer_shot {
    bool on;                  /* a scripted shot is on */
    bool released;            /* the player took the camera back from it (a fresh Jump, Action or Shoot: 4, 6) */
    bool overridden;          /* the player holds the camera for the rest of this directed stretch: the framings don't
                                 take it (a reveal still does) */
    bool in_stretch;          /* a director's shot (2, 4, 6, 7, 8) is or was just on (gaps under TC_VIEW_STRETCH_GAP) */
    float stretch_gap;        /* s since the last frame of a director's shot */
    float since_look;         /* s since the player last turned the camera (any mode; TC_VIEW_TURN_MIN) */
    float turn_sum;           /* rad he turned lately (decaying: tc_viewer_camera.c TC_VIEW_TURN_TIME) */
    bool reveal;              /* the eye shot on looks at something other than Ed */
    float entry_orbit;        /* the zoom (tc_viewer.orbit_distance) and close-up when the eye shot started: the wheel */
    bool entry_closeup;       /* and 5 dolly its eye from there */
    bool glides;              /* the fixed shot moves to its place (dsg89 1) ... */
    tc_vec3 glide_from;       /* ... from here (the camera when it began) */
    float glide_t, glide_time;
    int32_t look_perso;       /* the fixed shot looks at this perso (not Ed: a reveal's), 0 none */
    /* Port (the user, 2026-11-16: "if the transition between two angles is too harsh ... animate between them"): a
     * switch into or out of a fixed or rail eye (the original cuts) is animated from the view shown before, when the two
     * are near and nothing is between them (tc_viewer_camera.c "The transition"); else it stays a cut. */
    bool blend_want;          /* this frame's update switched eye: blend if it may */
    bool blending;
    float blend_t, blend_time;
    tc_camera blend_from;     /* the view shown when it began */
    float live_yaw, shown_yaw; /* the yaw the camera's own state holds (the follow's) and the one shown last frame */
    tc_vec3 live_position;
    int seen;                 /* the shot and its signature (its place, rail, distance or axis) last frame: a change */
    tc_vec3 sig;              /* gives the camera to the scripts again */
    tc_vec3 eye, look;        /* the fixed and rail shots' eye and look point */
    bool axis_flip;           /* shot 7: dsg100 turned round at its start (dsg104) */
    bool mirror_state;        /* shot 8: dsg109 (1: along the mirror) */
    float mirror_since;       /* ... and how long Ed has faced the other way (s) */
    float look_yaw, look_rise;
    float good_yaw, good_rise; /* the last turn of a fixed or rail eye that left it TC_VIEW_SLIDE_NEAR of room */
    bool good_fits;           /* ... there was one this shot */
    float pull;               /* what walls take off a turned or zoomed fixed or rail eye's distance (look_from) */
    bool has_cur;             /* the eye shown last frame (cur_eye): a turned eye moves from it */
    tc_vec3 cur_eye;
    /* The camera where the scripts' fixed shot puts it, as the cast's persos read it (tc_cast_set_scripts_eye): the
     * shot's own eye while it is shown (without the player's turn), else (he took the camera back, or held it when the
     * shot began) a glide of its own to the place, as the exe's camera goes there whatever the player does. cock01's
     * SDO_GNPSActive waits for the camera within 0.2 of its place (B15, B16) before it lets Ed go: the player looking
     * round in that shot held Ed for good (the user's recording 2026-11-20_023738). */
    /* What the cameras the scripts drive ask for this frame (tc_cine.h; tc_viewer_camera.c cine_shot): the shot it
     * comes to, in the terms above (the fixed shot, or the follow on an axis). */
    struct tc_viewer_cine_shot {
        bool on;
        bool pair;            /* Ed and a second perso, from the side (mode 5); else an eye at a place */
        bool glides;
        tc_vec3 place;
        int32_t target;       /* what it looks at: a perso, 0 Ed */
        tc_vec3 sig;          /* which direction of the scripts it is */
    } cine;
    /* The main camera following somebody else than Ed (cine_shot): whom (0 nobody), the side of him it is on, how far. */
    int32_t other;
    tc_vec3 other_dir;
    float other_distance;
    tc_vec3 pair_shift;       /* the follow's pivot off Ed towards the other perso (eased) */
    float pair_blocked;       /* s left of the plain follow, the view from the side having been blocked */
    bool scripts_on;
    tc_vec3 scripts_eye, scripts_from, scripts_place;
    float scripts_t, scripts_time;
} tc_viewer_shot;

/* The ripples round persos in water (tc_viewer_ripples.c; docs/ENGINE.md "Mode291 / 292": GAM_00414330): the exe's
 * table of 4 persos (tc_ai_perso.ripples) and its pool of 30 rings, stepped with the game's ticks and drawn with the
 * particles (tc_viewer_particles). */
#define TC_RIPPLE_SLOTS 4
#define TC_RIPPLE_RINGS 30
#define TC_RIPPLE_TRAIL 16 /* places a tick apart: 0.5 s back, the average speed (GAM_0042b5b0) */
typedef struct tc_viewer_ripples {
    bool started;
    uint32_t tick;                        /* the game's tick_serial last seen */
    const struct tc_ai_perso *perso[TC_RIPPLE_SLOTS]; /* NULL: free */
    float timer_ms[TC_RIPPLE_SLOTS];      /* to the next ring (-1 when put in: at once) */
    tc_vec3 trail[TC_RIPPLE_SLOTS][TC_RIPPLE_TRAIL];
    uint32_t trail_count[TC_RIPPLE_SLOTS], trail_next[TC_RIPPLE_SLOTS];
    tc_vec3 ring[TC_RIPPLE_RINGS];        /* its centre, on the surface */
    float life_ms[TC_RIPPLE_RINGS];       /* 1500 down to 0; < 0: free */
} tc_viewer_ripples;

/* The afterimage (tc_viewer_afterimage.c; docs/ENGINE.md "Mode291 / 292": GAM_004149f0): each game tick, a copy of each
 * part a perso in it (tc_ai_perso.afterimage) is drawn with, as posed then, into a pool of 200 (the exe's, entry 0
 * never used), at its alpha x 0.769, halved each tick and kept 6 ticks. */
#define TC_AFTERIMAGE_POOL 200
#define TC_AFTERIMAGE_LIFE 6
typedef struct tc_viewer_afterimage_copy {
    tc_view_draw draw;  /* as add_draw made it (its lights refreshed when drawn) */
    int32_t lit_sector; /* the sector whose characters' lights it had; -1 none */
    float alpha;        /* its alpha now (the part's x 0.769, halved each tick) */
    int32_t life;       /* TC_AFTERIMAGE_LIFE - 1 down to 0; < 0: free */
} tc_viewer_afterimage_copy;
typedef struct tc_viewer_afterimage {
    bool started;
    uint32_t tick;      /* the game's tick_serial last seen */
    bool keeping;       /* build_draws: this perso's draws are copied (it is in the table and a tick has passed) */
    uint32_t next;      /* the pool's entry the next copy is looked for from, down (199 each tick) */
    uint32_t drawn;     /* copies in the last draw list */
    tc_viewer_afterimage_copy copy[TC_AFTERIMAGE_POOL];
} tc_viewer_afterimage;

typedef struct tc_viewer_light tc_viewer_light; /* private: the light persos' AI */
typedef struct tc_viewer_tape tc_viewer_tape;   /* private: an original demo tape in progress (tc_viewer_play_tape) */

/* Fields are readable; change them through the functions below so every frontend behaves the same. */
typedef struct tc_viewer {
    const tc_level *level;
    tc_camera camera;
    tc_view_stats stats;      /* drawable statics, animated persos and their parts, their triangles */
    tc_result ai_result;      /* loading desc->ai_data: TC_OK, or why Ed has no AI (worth a log line): tc_game.ai_result */

    /* Settings. */
    bool paused;              /* animation clock and Ed's AI stopped */
    /* Paused while playing (tc_viewer_toggle_pause, tc_replay_pause): the camera turns round Ed, who stands, and comes back
     * on resuming. */
    bool inspecting;
    tc_camera inspect_camera; /* what comes back */
    tc_cam inspect_cam;
    float inspect_orbit;
    float animation_speed;    /* viewer-only playback rate for comparing against the original; 1 = engine speed */
    float animation_time;     /* seconds */
    /* Baked lighting (light_set_count sets per vertex: 3 in sud0 and Land). light_set is shown, blending towards
     * light_next by light_blend while a change runs (light_rate sets per second, on to light_target; 0 = none). The
     * level's light persos (sud0's day / night cycle, Land's lightning) change it with SetLightSet while
     * light_scripted; a number key picks a set and stops following them, 0 follows them again. */
    uint32_t light_set, light_set_count, light_next, light_target;
    float light_blend, light_rate;
    bool light_scripted;
    tc_viewer_light *light;   /* NULL: the level has no light persos */
    float gamma;
    bool has_fog, fog_enabled;  /* the level's fog (.ttlv LEVL) and its toggle */
    float fog_near, fog_far, fog_color[3];
    /* TC_VL_GAME (tc_view_lighting): per tc_level light, its share (0..1) while the lights fade with Ed's sector; the
     * fog of his sector's env at the camera, faded the same way (sector_fog_strength 0: none); per baked set, the mean
     * light of the sky's vertices under the formula (1 without a sky), for the water's sheen. */
    tc_view_lighting lighting;
    float *light_weight;
    uint8_t *light_wanted;
    uint8_t *light_instant;   /* per light: an effect light (a channel < 0 or > 1), switched at once, never faded */
    uint16_t light_sector;    /* the sector the lights and fog come from: the camera's (the original's choice) */
    /* The characters' lights this frame (tc_sector.char_lights): per sector its share of char_lights and its ambient
     * lights' sum, NULL on levels without any. draw_lit: what add_draw gives the draws being added (NULL: nothing). */
    struct tc_viewer_char_lit *sector_lit;
    const struct tc_viewer_char_lit *draw_lit;
    float draw_alpha;         /* the alpha add_draw gives its draws (tc_view_draw.alpha): 1 but for a see-through perso */
    tc_view_light char_lights[TC_VIEW_MAX_LIGHTS];
    uint32_t char_light_count;
    bool lights_started;      /* the first update sets the weights and the fog at once */
    float sector_fog_near, sector_fog_far, sector_fog_color[3], sector_fog_strength;
    bool has_sector_fog;      /* a sector has fog in sight (near < 10000; the engine's default is 20000) */
    float sky_light[3][3];

    /* Input. */
    uint32_t held;            /* 1 << tc_view_action */
    float mouse_dx, mouse_dy; /* accumulated since the last update */
    float move_x, move_y;     /* left stick, x right, y forward, 0 in the dead zone (tc_viewer_set_move_stick) */
    float look_x, look_y;     /* right stick after the dead zone, x right, y up (tc_viewer_set_look_stick) */
    float fly_speed;          /* free-fly units per second (x4 with TC_VA_FAST) */
    float turn_speed;         /* radians per second (look keys, the right stick at full push), x look_sensitivity */
    float look_sensitivity;   /* x the mouse's 0.003 rad per point and turn_speed; 1 = default (tc_viewer_set_look) */
    bool invert_x, invert_y;  /* look input reversed: x turns the other way, y looks down for up */

    /* Play mode: the default when the level has Ed, collision and an idle clip. */
    tc_game *game;            /* the game session (tc_game.h); NULL: free-fly only */
    bool playing;
    tc_cam cam;               /* the play camera's state (tc_cam.h) */
    float orbit_distance;     /* the play camera's distance behind Ed (TC_CAM_DISTANCE; the wheel zooms it) */
    bool has_exit_camera;     /* where the camera was when play mode was last left */
    tc_vec3 exit_camera;
    int ed_clip;              /* index into level->ed.anims, -1 none */
    int ed_state;             /* simple controller: tc_anim_state of ed_clip, -1 = restart the clip */
    float ed_phase;           /* samples into ed_clip */
    bool ed_loop;
    tc_mat4 ed_pose;          /* Ed's model matrix this frame, between the game's main.pose_prev and main.pose_cur */
    /* The skier has ridden: the camera's shot is the ski follow (stands for the start trigger, tc_viewer_camera_shot);
     * until a mode zone hands Ed back to walking (tc_game.walk_serial, last seen: walk_seen). */
    bool ski_shot;
    uint32_t walk_seen;
    uint32_t rng;             /* without a game: the light persos' seeds (tc_game.rng with one) */

    /* Portals and screen transitions: the game's (tc_game.phase); their textures. */
    const char **effects;     /* distinct effect texture paths (relative to the level folder) */
    uint32_t effect_count;
    int32_t crosshair_effect; /* the gunsight's index among the effects (TC_VIEWER_CROSSHAIR_TEXTURE), -1 none */
    uint8_t *spawn_prso;      /* per level perso: 1 = a spawnable template's (TC_CAST_SPAWN): drawn only as an instance */
    int walk_in;              /* simple controller at a portal: 1 the step-in clip, 2 the cover and the portal firing */
    int walk_clip;            /* the step-in clip (state 228's animation), -1 none */
    uint32_t ed_draw_count;   /* Ed's parts in the last tc_viewer_draws (0: hidden, e.g. stepped into a portal) */

    /* The level's scripted shots (the cast's tc_ai_globals; docs/SE.md "The outro"; its pictures are the game's,
     * tc_game.picture). The director's shot: camera mode 6 on a target (the outro's POC_Actor1): the eye stays put (at
     * the camera perso's place in the level data when it has one), turned to the target, the scripts' focal as the
     * field of view; Ed's inputs are held back while it lasts (the SE parks its Ed: B21). Port: a fresh Jump, Action or
     * Shoot ends it (the follow camera again, the player's field of view), until the scripts set the mode again. */
    uint32_t director_serial;
    uint32_t skip_held;       /* last frame's Jump / Action / Shoot, for the fresh presses (TC_GAME_SKIP_MASK) */
    bool director;            /* the shot is on */
    bool director_released;   /* the player ended it (until the next camera write) */
    tc_vec3 director_eye;
    float director_saved_fov; /* the player's vertical field of view, back when the shot ends */
    /* The fixed shot (the camera's shot 6, its B8 -> B7: an arch's waypoint while Ed walks in, a passage's far end, the
     * ski finish; docs/CAMERA.md "The fixed shot"): where the eye is, the point it looks at, whether it is on. Port (the
     * user, 2026-11-13: the free camera while Ed walks into a portal): turning the camera (looked: the look keys, the
     * right stick, the mouse this frame) gives it back to the player, the follow round Ed, and so does a fresh Jump,
     * Action or Shoot, until the scripts pick the shot or another place again. */
    tc_viewer_shot shot;      /* the scripted shot's state (2, 4, 6, 7, 8: docs/CAMERA.md "The directors' shots") */
    bool looked;
    float look_yaw_frame, look_rise_frame; /* the player's turn this frame (tc_cam_look's yaw and rise) */

    /* Sectors (tc_sector.h; none: the level has no SECT and everything is drawn). The main character's sector is the
     * game's (tc_game_main). */
    const tc_sectors *sectors;
    tc_view_sectors sector_mode;
    uint8_t *sector_shown;        /* this frame's TC_SHOWN_* per sector */
    float *sector_water;          /* this frame's water plane per sector (tc_view_draw.water_z), NAN: no water effect */
    uint32_t *mesh_ranges;        /* per tc_viewer_mesh: first and count of its index ranges in `ranges` (count 0: one */
    tc_sector_range *ranges;      /* whole, drawn always: persos, Ed; static meshes and the pieces have them) */
    uint32_t range_count, range_cap;

    /* Mesh table and this frame's draw list. */
    const tc_mesh **meshes;
    uint8_t *mesh_water;          /* per static mesh: 1 = a water surface (TC_FLAG_WATER on its draws) */
    int16_t *mesh_surface;        /* per static mesh: the water surface it is (sectors' surface_z index), -1 none */
    float *surface_z0;            /* the surfaces' heights as loaded: a water mesh is drawn moved by now - this */
    int16_t *piece_surface;       /* the same per transparent piece (lazily made, by its own vertices) */
    uint32_t mesh_count, perso_first, ed_first;
    tc_view_draw *draws, *blended;
    uint32_t draw_cap, blended_cap;
    uint32_t draw_count;          /* the last tc_viewer_draws' count (the camera's sight test reads its persos) */
    float *mesh_sphere;           /* per mesh: centre xyz and radius of its vertex bounds (mesh space); lazily made */
    uint16_t *mesh_perso;         /* per mesh, with mesh_sphere: the perso a part belongs to (its index + 1; 0: not a
                                   * perso's): the camera's sight takes a perso's parts as one */
    uint32_t sight_skip_lo, sight_skip_hi; /* the camera's perso tests leave out these meshes (a scripted shot's own look
                                    perso, its pivot inside it while a turned eye is placed; lo == hi: none) */
    /* Transparent statics drawn as pieces (TC_VIEW_PIECE_SIZE cells), so they sort back to front: the pieces follow
     * Ed's parts in the mesh table, piece_origin[k] = the static mesh piece k came from, split[i] = 1 when static
     * mesh i is drawn as its pieces. mesh_centre / mesh_extent: per transparent mesh, the centre and half size of its
     * vertex bounds (mesh space): blended draws sort by the box's farthest view depth (sort_blended). */
    tc_mesh *pieces;
    uint32_t *piece_origin;
    uint8_t *split;
    tc_vec3 *mesh_centre, *mesh_extent;
    uint32_t piece_first, piece_count, piece_cap;
    /* this frame's blended draws' sort (tc_viewer_draw.c sort_blended): their keys, 2 x the cap (a merge's two
     * halves), and the draws in their new order */
    struct tc_blend_key *blended_keys;
    tc_view_draw *blended_sorted;
    uint32_t blended_depth_cap;
    /* Culling (port: the levels without sectors, tc_viewer_set_aspect): the draws the camera can see, out of `draws`
     * (which stays whole: the camera's sight test reads it). cull_aspect 0: nothing culled. */
    float cull_aspect;
    bool cull_off;            /* tc_viewer_set_culling(v, false) */
    tc_view_draw *culled;
    uint32_t culled_cap;
    uint32_t culled_count;    /* draws of `draws` left out whole by the last tc_viewer_draws */
    uint32_t culled_cells;    /* cells left out of the draws it kept */
    /* Cells (levels without sectors): a wide opaque static's triangles sorted into squares of the ground, each with its
     * bounding sphere, so culling draws only the runs of it in view. mesh_cells: per static mesh, its first cell and how
     * many (0: drawn whole); celled: per static mesh, its copy with the indices in cell order, which tc_viewer_mesh
     * gives in place of the level's (the same vertices: all its triangles, in another order). */
    struct tc_viewer_cell *cells;
    uint32_t cell_count, cell_cap;
    uint32_t *mesh_cells;
    tc_mesh *celled;
    /* Occlusion culling (port: the levels without sectors; tc_viewer_set_occlusion, src/tc_viewer_occlusion.c): after
     * the culling above, what is in view but wholly behind the level's solid statics is left out too. */
    bool occlusion_off;       /* tc_viewer_set_occlusion(v, false) */
    struct tc_viewer_occ *occ;
    float *mesh_box;          /* per mesh: its vertex bounds, lo xyz and hi xyz (mesh space) */
    uint32_t occluded_count;  /* draws of `draws` left out whole as hidden by the last tc_viewer_draws */
    uint32_t occluded_cells;  /* cells left out as hidden */
    uint32_t occluder_tris;   /* triangles it drew into its depth picture */

    /* The debug menu (tc_debug.h; F4). While it is open the game holds, as under a scripted picture, and the held
     * actions move the menu instead (tc_viewer_toggle_debug). The HUD is the game's (tc_game.hud). */
    tc_debug debug;

    tc_recorder *rec;             /* tc_viewer_desc.recorder */
    tc_viewer_tape *tape;         /* an original demo playing (tc_viewer_play_tape), NULL none */

    /* The game menu is over the game (tc_viewer_set_game_menu): paused, the camera drifting round Ed from the view
     * it was paused on, turning game_menu_turn (+-1) a way, rising and falling (game_menu_phase); through the play camera, so
     * against the level's surfaces as ever. */
    bool game_menu;
    float game_menu_time, game_menu_turn, game_menu_phase;
    float game_menu_hud;         /* the HUD's slides behind the game menu: time not yet ticked (tc_hud_slide, 1/30 s) */

    /* Particles (tc_particles.h; docs/ENGINE.md "Particles"): stepped with the game's ticks (tick_serial last seen),
     * drawn between them (tc_viewer_particles). */
    tc_particles particles;
    bool has_particles;
    uint32_t particle_tick;
    tc_particle_vertex *particle_vertices;
    uint32_t particle_capacity;
    tc_particle_batch particle_batches[TC_PARTICLE_MAX_BATCHES + 1]; /* + the ripples' */
    tc_viewer_ripples ripples;
    tc_viewer_afterimage afterimage;
} tc_viewer;

/* Sets up the start camera (the middle of the level), the play session (with Ed's AI when ai_data loads) and
 * starts in play mode when there is one. TC_ERR_OUT_OF_MEMORY leaves the viewer empty (tc_viewer_free is safe). */
tc_result tc_viewer_init(tc_viewer *v, const tc_viewer_desc *desc);
void tc_viewer_free(tc_viewer *v);

/* Every drawable mesh, numbered once: the level's statics, each perso's parts, Ed's parts, then the pieces of the
 * transparent statics (TC_VIEW_PIECE_SIZE). Upload them in this order; empty meshes keep their number but are never
 * drawn, and a split static is drawn as its pieces instead. */
uint32_t tc_viewer_mesh_count(const tc_viewer *v);
const tc_mesh *tc_viewer_mesh(const tc_viewer *v, uint32_t i);

/* Input. Frontends map their key codes and gamepad buttons to actions; focus lost: release_all (sticks too). Mouse
 * deltas in points. */
void tc_viewer_set_action(tc_viewer *v, tc_view_action a, bool down);
void tc_viewer_release_all(tc_viewer *v);
void tc_viewer_mouse_look(tc_viewer *v, float dx, float dy);
/* Gamepad sticks, raw -1..1 each frame, inside a radial dead zone of TC_VIEWER_STICK_DEAD_ZONE read as 0. Move: x
 * right, y forward (up on the stick), passed on as is outside the dead zone. With Ed's AI it is the game's own stick:
 * the scripts have their own thresholds (directions beyond 0.2 / 0.3, as the original's DirectInput axes), make it
 * camera-relative, and its magnitude sets the pace from a walk to a run; the simple controller and free-fly take it as
 * a camera-relative direction, as WASD. Look: x right, y up, rescaled to 0..1 past the dead zone (a slight push turns
 * slowly); turns the camera at up to turn_speed, as the arrow keys. */
#define TC_VIEWER_STICK_DEAD_ZONE 0.15f
void tc_viewer_set_move_stick(tc_viewer *v, float x, float y);
void tc_viewer_set_look_stick(tc_viewer *v, float x, float y);

/* One frame: look, free-fly or Ed (AI or simple controller) with the orbit camera, Ed's clip, animation clock. */
void tc_viewer_update(tc_viewer *v, float dt);

/* Plays an original demo tape (tc_tape.h, a whole Demos/<level>/DemoNNN.sav; copied) on this level, straight after
 * tc_viewer_init: from now on tc_viewer_update shows the tape, with Ed's AI, the cast's and the mechanics stopped and
 * the inputs ignored. false: not a tape, or not one of this level (no retail play session, or its objects don't
 * match the level's persos). docs/RECORDING.md "The original demos". */
bool tc_viewer_play_tape(tc_viewer *v, const void *data, size_t size);
/* The tape has been played to its end (true from then on; the last frame stays up). */
bool tc_viewer_tape_done(const tc_viewer *v);
/* This frame's draws: opaque ones first, then [opaque_count, count) with TC_FLAG_TRANSPARENT, to draw after
 * everything opaque without depth writes, back to front: by the distance of each mesh's centre from the camera,
 * farthest first (ties keep the list's order). The original sorts its blended elements by depth too
 * (GliDX6vr.dll's xSendListToViewport walks depth buckets). The .ttlv holds one mesh per material for the whole
 * level, so transparent statics are cut into pieces of TC_VIEW_PIECE_SIZE cells (by triangle centroid) at init.
 * Storage is the viewer's, valid until the next call. */
#define TC_VIEW_PIECE_SIZE 16.0f
/* Port (the user's, 2026-11-14): a custom-gameplay car (tcx_perso_pose; LibertyCity2001's, some 94 thousand triangles
 * each) is not drawn while the camera is more than this far above it: from up there it is a few pixels, and from the
 * air nothing hides the cars (occlusion culling can't help). */
#define TC_VIEW_CAR_HIDE_HEIGHT 100.0f
/* And from this far from the camera on it is drawn as its far model (TCX_PART_FAR), when the level holds one. */
#define TC_VIEW_CAR_FAR 40.0f
const tc_view_draw *tc_viewer_draws(tc_viewer *v, uint32_t *count, uint32_t *opaque_count);
/* The drawable's width / height, before tc_viewer_draws. On a level without sectors (the imported ones: nothing else
 * says what is in sight) tc_viewer_draws then leaves out the draws whose bounds are wholly outside the camera's view:
 * a bounding sphere against the four sides of the frustum at this aspect and a plane through the eye (no far plane).
 * Never billboards (the shaders turn them) nor Ed. Not called (or 0): nothing is left out. Port: the original's
 * levels all have sectors, and those are left alone. */
void tc_viewer_set_aspect(tc_viewer *v, float aspect);
/* Culling on (the default) or off, for comparing (tc_viewer_set_aspect). */
void tc_viewer_set_culling(tc_viewer *v, bool on);
/* Occlusion culling on (the default) or off, for comparing. With the culling of tc_viewer_set_aspect (and only then: a
 * level without sectors, an aspect set, culling on), tc_viewer_draws also leaves out what is inside the view but wholly
 * hidden behind the level's solid geometry: each frame it draws the nearest big triangles of the opaque statics into a
 * small depth picture on the CPU and tests every draw's bounding box (every cell's of a wide static) against it. Never
 * billboards nor Ed. tc_viewer.occluded_count / occluded_cells / occluder_tris say what the last frame did. */
void tc_viewer_set_occlusion(tc_viewer *v, bool on);
bool tc_viewer_occlusion(const tc_viewer *v);
void tc_viewer_frame(const tc_viewer *v, float aspect, tc_view_frame *out);

/* A simple round shadow under Ed (a stand-in until the game's own is read): where straight down from him meets the
 * ground, within TC_VIEW_SHADOW_REACH. With his height above it the disc shrinks (to 35 % by 6 units up: a jump
 * shows), lightens and softens, gone at the reach. false while not playing, with none of Ed drawn (call after
 * tc_viewer_draws), while swimming, over nothing or over a wall-steep face. */
#define TC_VIEW_SHADOW_REACH 12.0f
typedef struct tc_view_shadow {
    tc_vec3 position, normal; /* on the ground, its normal (facing up) */
    float radius;
    float alpha;              /* darkness in the middle, 0..1 */
    float inner;              /* share of the radius at full darkness; the rest fades to the rim */
} tc_view_shadow;
bool tc_viewer_shadow(const tc_viewer *v, tc_view_shadow *out);

/* This frame's particles (tc_particles.h; docs/ENGINE.md "Particles": Totalski's snow, Land's rain, marmite's spray,
 * Ed's bubbles): triangles in world space, facing the camera, in batches of one texture (a level texture, -1: none,
 * white) and blend (additive: src alpha + one; else src alpha / one minus src alpha). Draw them after the transparent
 * draws, depth-tested without writing depth, fogged as the level (by view depth), the vertex colour times the texture,
 * the display gamma as the level's. Once a frame, after tc_viewer_update; valid until the next call. 0: none. */
uint32_t tc_viewer_particles(tc_viewer *v, const tc_particle_vertex **vertices, uint32_t *vertex_count,
                             const tc_particle_batch **batches);

/* Screen transitions and portals. Load the effect textures once (paths relative to the level folder, as the level's
 * textures); each frame draw the overlay over the 3D frame. When tc_viewer_pending_level returns non-NULL (after the
 * loading screen), load that level and start its viewer with the carry (copy it first: it is freed with this one). */
uint32_t tc_viewer_effect_count(const tc_viewer *v);
const char *tc_viewer_effect_texture(const tc_viewer *v, uint32_t i);
void tc_viewer_overlay(const tc_viewer *v, tc_view_overlay *out);
const tc_viewer_carry *tc_viewer_pending_level(const tc_viewer *v);
/* Sound events started by the last tc_viewer_update (global event indices: audio/sfx/events.tsv, written by
 * tools/ttre/sfx.py: play, loop or stop a file). */
uint32_t tc_viewer_sounds(const tc_viewer *v, const uint16_t **events);
/* Where each of them sounds from (parallel to tc_viewer_sounds' events; docs/ENGINE.md "3D sound"). */
const tc_sound_source *tc_viewer_sound_sources(const tc_viewer *v);
/* A sound's gains now, heard from the camera as the original's micro hears it, through its mixer (tc_sound_gains): its
 * event's resource volume (events.tsv, 0..1) times the 3D volume, pan and rear value of where it sounds from; dolby: the
 * Dolby Surround option (the original's sound menu; off by default). false: it is to stop, or not to start (a perso's
 * own sound, the perso deactivated or removed since; a sound nobody can ever hear: tc_cast_sound_lost). The frontends call it when a sound starts, and every frame for the sounds whose event
 * follows its emitter (events.tsv's follow column) while they play. */
bool tc_viewer_sound_mix(const tc_viewer *v, const tc_sound_source *s, float event_volume, bool dolby, tc_sound_mix *out);
/* A sound's pitch now (1: as recorded), for custom gameplay's emitters (TC_SOUND_EMITTER_CUSTOM: a car's engine rising
 * with its speed); 0 for every other: its voice keeps the pitch it started with. The frontends ask when it starts and,
 * as with tc_viewer_sound_mix, every frame while it follows its emitter. */
float tc_viewer_sound_pitch(const tc_viewer *v, const tc_sound_source *s);

/* Settings (keys in the Swift and SDL frontends in brackets). */
void tc_viewer_step_speed(tc_viewer *v, int dir);   /* [ ]: 1/4, 1/3, 1/2, 2/3, 3/4, 1, 1.5, 2 */
/* P. Playing, the look inputs and the wheel still move the camera round Ed; resuming puts it back. */
void tc_viewer_toggle_pause(tc_viewer *v);
/* The game menu (Esc, Start; tc_menu.h TC_MS_GAME) opened over the game or closed: the game holds while it is open (the
 * exe's in-game menu does), the camera drifts slowly round Ed, starting from the very view the game was paused on, against the level as the
 * play camera is; closing gives the game and the camera back as they were. Photo mode is tc_viewer_toggle_pause. */
void tc_viewer_set_game_menu(tc_viewer *v, bool on);
/* What the inventory shows (tc_menu_set_inventory): the game's save values and powers, the level's name and edition,
 * Ed's sector's name. inv->valid false without a game or its cast (the pages show no counts). */
void tc_viewer_inventory(const tc_viewer *v, tc_inventory *inv);
/* That camera, for a frontend that isn't calling tc_viewer_update (a paused playback, tc_replay_pause). */
void tc_viewer_paused_look(tc_viewer *v, float dt);
void tc_viewer_set_light_set(tc_viewer *v, uint32_t n);  /* 1-9: that set, held; ignored past light_set_count */
void tc_viewer_follow_light(tc_viewer *v);   /* 0: the level's light persos set the light again (if it has any) */
void tc_viewer_step_gamma(tc_viewer *v, bool up);   /* - =: x1.1, 0.5-2.5 */
/* The menu's display options at once (tc_options, tc_menu.h): gamma (0.5-2.5), the animation speed (the nearest of
 * tc_viewer_step_speed's steps), the fog on or off, the lighting (tc_view_lighting; levels without the original's keep
 * the port's). Recorded as one setting, so a replay shows what the run showed. */
void tc_viewer_set_view(tc_viewer *v, float gamma, float animation_speed, bool fog, uint32_t lighting);
/* Counts the game's requests to save (the scripts' SaveGame, PROC 118, and the save points taking themselves out):
 * a frontend saves the game when it changes (tc_save.h). 0 on levels without a cast. */
uint32_t tc_viewer_save_serial(const tc_viewer *v);
void tc_viewer_step_fov(tc_viewer *v, int dir);     /* , .: 5 degree steps of the horizontal at 4:3 (86 default), 50-120 */
/* The menus' field of view (tc_options.fov), in the same measure and range; during a cutscene's own shot it is kept
 * for when the shot ends. tc_viewer_fov: the player's now (after , . : what the options should say). */
void tc_viewer_set_fov(tc_viewer *v, float degrees);
float tc_viewer_fov(const tc_viewer *v);
void tc_viewer_toggle_fog(tc_viewer *v);            /* G */
/* N: the next time of day, where custom gameplay has one (an imported city: day, dusk; tcx_next_daylight). false:
 * nothing changed. */
bool tc_viewer_next_daylight(tc_viewer *v);
void tc_viewer_cycle_lighting(tc_viewer *v);        /* L: the original's lighting <-> the port's earlier one */
void tc_viewer_cycle_sectors(tc_viewer *v);         /* K: Ed's sector + its list (default) -> all -> his alone -> ... */
/* The main character's sector (tc_game_main: Ed's, a chameleon's while one holds the player) (TC_SECTOR_NONE: none);
 * tc_sectors_name for its name. */
uint16_t tc_viewer_main_sector(const tc_viewer *v);
/* Wheel notches (positive = up): orbit zoom while playing, fly speed in free-fly; x1.1 per notch. */
void tc_viewer_wheel(tc_viewer *v, float notches);
/* The play camera (tc_cam.h, docs/CAMERA.md): the look input turns it round Ed (and up / down); it stays while he stands
 * and eases back behind him once he moves and the player leaves it alone. Recentre: behind him at the default height (X,
 * the middle mouse button, the pad's L2). Close-up: the original's Numpad 5 preset, on / off. Nothing outside play mode. */
void tc_viewer_recenter_camera(tc_viewer *v);
void tc_viewer_toggle_closeup(tc_viewer *v);         /* 5 (number row or numpad) */
/* 0 (number row or numpad), the pad's L3: first person at Ed's head, looking with the mouse / stick; Ed stands (his
 * movement inputs are held back) and is not drawn. Again: back to the follow, behind him. */
void tc_viewer_toggle_first_person(tc_viewer *v);
/* What Ed's scripts tell the camera he is doing (the camera perso's dsg40, docs/CAMERA.md: 0 normal, 10 swimming, 11
 * dying, 12 flight, 13 stick mode, 15 landing, 16 jumping, ...); -1 without his AI. */
int tc_viewer_camera_situation(const tc_viewer *v);
/* What the level's scripts tell the camera to shoot (its dsg39, tc_cam.h TC_CAM_SHOT_*: 5 the ski follow, 6 a fixed
 * place); -1 without his AI. */
int tc_viewer_camera_shot(const tc_viewer *v);
/* Look settings, for mouse, keys and stick alike; the frontends keep them (a new viewer starts at 1, not inverted).
 * sensitivity is clamped to 0.25..4. */
void tc_viewer_set_look(tc_viewer *v, float sensitivity, bool invert_x, bool invert_y);
void tc_viewer_step_look(tc_viewer *v, int dir);      /* ; ': x1.25 steps, 0.25-4 */
void tc_viewer_toggle_invert_y(tc_viewer *v);         /* Y */
/* Tab: enter/leave play mode. Entering puts the orbit camera behind Ed; leaving keeps the camera where it is.
 * Re-entering after flying more than 1 unit away drops Ed onto the ground below the camera, facing the view. */
void tc_viewer_toggle_play(tc_viewer *v);
/* I: Ed's own AI <-> the simple controller (levels with a .ttai). */
void tc_viewer_toggle_ai(tc_viewer *v);
/* The director's shot (tc_viewer.director) is on: the camera is the level's, Ed waits. */
bool tc_viewer_directed(const tc_viewer *v);
/* Where this frame is drawn between the game's last two ticks (0 the one before, 1 the last; tc_cast_pose's t, the
 * shots' aim at a perso: tc_cast_drawn_position); 1 outside play. */
float tc_viewer_tick_fraction(const tc_viewer *v);
/* The fixed shot (tc_viewer.fixed) is on: the camera is at the place the level's scripts gave it. */
bool tc_viewer_fixed_shot(const tc_viewer *v);
bool tc_viewer_can_play(const tc_viewer *v);   /* the level has a play session (Tab works) */
/* Custom gameplay in play (core/include/tonic/custom/tcx.h: not the game's; its cars, Ed's ride), NULL: none. */
struct tcx_play;
const struct tcx_play *tc_viewer_custom(const tc_viewer *v);
bool tc_viewer_has_ai(const tc_viewer *v);     /* ... with Ed's AI */
bool tc_viewer_ai_active(const tc_viewer *v);  /* playing with the AI: its status changes every frame */
/* The status line changes by itself (the AI is active, or the light persos change the light): refresh it often. */
bool tc_viewer_status_live(const tc_viewer *v);
/* Ed's physics state, NULL without a play session. */
const tc_player *tc_viewer_player(const tc_viewer *v);
/* A Special Edition level that switches walking / skiing (tc_ai_mode_zone): TC_AI_MODE_SKI while the skier's model
 * drives Ed, TC_AI_MODE_WALK otherwise (and on every other level). */
unsigned tc_viewer_play_mode(const tc_viewer *v);
/* Ed's AI driver in play (its behaviour, state, portal progress), for headless checks; NULL without one. */
const struct tc_ed_ai *tc_viewer_driver(const tc_viewer *v);
/* The text window this frame, or a hint scene's prompt, for a viewport of this aspect (width / height). False: none. */
bool tc_viewer_speech_panel(tc_viewer *v, float aspect, tc_view_speech_panel *out);
/* Ed is within reach of a hint scene's speaker who is waiting for him: Action talks (the panel shows the prompt). */
bool tc_viewer_talk_prompt(const tc_viewer *v);
/* The debug menu (tc_debug.h): the game's progress flags, who uses them, switches. Open, the game holds and the held
 * actions drive the menu: forward / back or look up / down (or the left stick) choose a row, left / right change it,
 * Jump or Action switch it, Fast makes a save value's steps 10. "Reload the level" leaves through
 * tc_viewer_pending_level, as a portal back into the same level with the progress as set. */
void tc_viewer_toggle_debug(tc_viewer *v);
bool tc_viewer_debug_open(const tc_viewer *v);
/* The survey the menu shows beside each flag: the bytes of progress.ttpg from the levels' folder (copied). Without it
 * the menu works and says the survey is missing. */
tc_result tc_viewer_set_survey(tc_viewer *v, const void *data, size_t size);
/* The menu's picture this frame for a viewport of this aspect, TC_DEBUG_PANEL_W x _H, drawn as the speech panel is
 * (over everything else). False: closed. */
bool tc_viewer_debug_panel(tc_viewer *v, float aspect, tc_view_speech_panel *out);
/* The game's HUD (tc_hud.h; docs/ENGINE.md "The HUD"). tc_viewer_set_hud: the bytes of hud.tthd from the levels'
 * folder (copied); without it there is no HUD. tc_viewer_hud: this frame's quads over the atlas (`rgba`, straight
 * alpha, never changes once set: upload it once), for a viewport of this aspect; drawn over the frame, under the
 * speech and debug panels. False: nothing to draw. */
typedef struct tc_view_hud {
    const uint8_t *rgba;
    uint32_t width, height;
    const tc_hud_quad *quads;
    uint32_t count;
} tc_view_hud;
tc_result tc_viewer_set_hud(tc_viewer *v, const void *data, size_t size);
bool tc_viewer_hud(tc_viewer *v, float aspect, tc_view_hud *out);
/* The standard HUD's auto-hide (tc_hud.auto_hide; the game's other mode, on one of its F keys): an element shows for five
 * seconds when its value changes, then slides out; off (the default, the game's): it stays. A display setting (the
 * frontends keep it across levels: H, the pad's D-pad right); recordings don't carry it. */
void tc_viewer_set_hud_auto_hide(tc_viewer *v, bool on);
bool tc_viewer_hud_auto_hide(const tc_viewer *v);
/* Custom gameplay (tcx.h; the user, 2026-12-12): the best time (ms) of this level's course (the SSX courses' clock,
 * shown under the run's from the second run on). The app keeps it between plays and hands it in after tc_viewer_init
 * (0: none yet); a run that beats it (or the first) is taken back once with tc_viewer_take_course_record. Shown only:
 * recordings don't carry it. */
void tc_viewer_set_course_record(tc_viewer *v, uint32_t ms);
bool tc_viewer_take_course_record(tc_viewer *v, uint32_t *ms);
/* The sliding stages (Totalski, skymap) begin behind "Press 'Jump' to start". Without the HUD nothing shows it, and the
 * driver presses Jump itself (tc_ed_ai.auto_start, a stand-in); with the HUD the skier waits for the player, as in the
 * game. tc_viewer_set_hud turns the wait on (retail levels); a recording keeps it (a replay begins with it off). */
void tc_viewer_hud_waits(tc_viewer *v, bool on);
/* The line on show, or NULL. */
const tc_dialogue *tc_viewer_speech(const tc_viewer *v);
/* The level persos running their own AI while playing (tc_cast.h), or NULL (no CAST chunk, no Ed AI). */
struct tc_cast;
const struct tc_cast *tc_viewer_cast(const tc_viewer *v);
/* The gunsight in first person while Ed is in a shooting behaviour (one whose scripts fire with META 11,
 * Action_ExecuteActionAndGenerateObject: his stick mode B29, B69, flying B45 ...): a TC_VO_SPRITE quad in the middle of
 * the viewport (aspect = width / height), drawn over the frame after tc_viewer_overlay's. False: none this frame. The
 * original's stick mode shows text 7 of its 3D font FontFix3D (Ed's B29 rule 2, Proc_DisplayString) whose glyph is
 * this texture, gen_viseur (inferred: the font is not read); the port draws the texture itself. */
#define TC_VIEWER_CROSSHAIR_TEXTURE "../Textures/gen_viseur/gen_viseur_nz.png"
#define TC_VIEWER_CROSSHAIR_SIZE 0.09f /* its height, a share of the viewport's (port) */
bool tc_viewer_crosshair(const tc_viewer *v, float aspect, tc_view_overlay *out);

/* The adjustable settings both title bars show (UTF-8):
 * "anim 1.00×, gamma 1.00, FOV 86°<extra>[, look 125 %][, invert X|Y|XY][, light 1/2|1→2[ held]][, fog on|off]
 * [, old lighting][, sector sctX[ alone]][, free-fly][, simple controller][, close-up][, first person][, scripted camera][, driving N km/h][, paused]" (look / invert: when not the
 * default; light: the set shown, or the change running; held = a number key's pick in a level with light persos;
 * sector: Ed's, unless all sectors are drawn; the modes only when not the default: playing as Ed with his AI, the
 * camera's normal distance). extra (NULL = none) is the frontend's own settings, e.g. ", AA 4x".
 * Returns the length snprintf would have written. */
size_t tc_viewer_status(const tc_viewer *v, const char *extra, char *out, size_t size);

#ifdef __cplusplus
}
#endif
#endif
