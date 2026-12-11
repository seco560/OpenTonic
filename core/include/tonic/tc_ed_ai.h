/* Ed driven by his own AI: couples tc_ai (decisions, states) to the mechanics. Each frame the AI sees Ed's contacts,
 * buttons and the camera, then its motion requests go to the mechanics of the playing state's ID card:
 *   types 0 / 4 (ground, air; tc_mec_walk, the exe's FUN_004aa6af with its collide-and-move): ground speed = the
 *           state animation's root motion x its frame rate, or SetMoveDirection under mode 12; ProposalVecA = the
 *           jump's velocity; turns change the heading; the body is the state's ZDM spheres (.ttai BODY);
 *   type 5 (flight) and type 2 (the skier's board): tc_mec_fly / tc_mec_ski moved by tc_player.
 * Without spheres (a state that has none) the ground falls back to tc_player with the animation
 * stride x run_scale / walk_scale (the hand tuning from before the mechanics were decoded). */
#ifndef TONIC_TC_ED_AI_H
#define TONIC_TC_ED_AI_H
#include "tc_ai.h"
#include "tc_player.h"
#include "tc_mec.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the step asks of the host (the screen transitions, the camera, the level): set by tc_ed_ai_step, cleared by
 * the host once handled. Portals: docs/PORTALS.md. */
typedef struct tc_ed_ai_events {
    bool cover;                  /* start the cover transition (GameAction2, or a zone portal); then set screen_covered */
    bool teleported;             /* the player was moved within the level (PROC_8): start the reveal */
    bool restarted;              /* he started again (tc_ed_ai_restart) */
    bool camera_set;             /* ... and the camera put at `camera` */
    tc_vec3 camera;
    const char *level;           /* change level (ChangeLevel / PROC_29), lowercase; NULL none */
    const char *place;           /* PROC_29: arrive at the level perso of that instance name (tc_ai_place), else NULL */
    const char *camera_place;
} tc_ed_ai_events;

typedef struct tc_ed_ai {
    tc_player *player;           /* physics, owned by the caller */
    tc_ai_perso ai;
    int camera;                  /* index into ai.model->others of the camera perso, -1 none */
    /* Fallback only (a state without spheres): factors on the stride-derived ground speed, for run cycles (> 4 u/s at their own
     * frame rate: states 10, 25, 30, 96) and the rest (walks). Defaults 2 and 1. */
    float run_scale, walk_scale;
    /* His dynamics, the record every perso has (tc_mec.h): card_type (the playing state's ID card's type last frame,
     * TC_AI_NONE16 none), walk (types 0 / 4 when the .ttai has the state's collision spheres), fly, swim, ski, env,
     * env_depth, contacts (what the AI sees next frame). */
    tc_mec_dyn dyn;
    /* Host-set: who runs his mechanics (the cast's, as any actor's: tc_cast_main_mechanics), NULL: the shared step
     * (tc_mec_perso_step). Cleared by tc_ed_ai_init. */
    void (*mechanics)(void *user, const tc_mec_perso *x, float dt);
    void *mechanics_user;
    uint32_t placed_seen;        /* tc_player.placed after the last step: a placement since (the viewer's portal places,
                                    the free-fly drop) clears last frame's contacts, as the driver's own teleports do */
    float time;                  /* seconds since init */
    float *trigger_wake;         /* per model trigger (tc_ai_trigger): when it may fire again */
    uint32_t triggers_fired;     /* debug count */
    uint32_t restarts;           /* debug count: the port's respawns after dying (GameAction0) */
    /* Totalski / skymap: the skier starts in a behaviour that waits for Jump behind a text box (B2); with auto_start
     * (default on those levels) the driver presses Jump until that behaviour is left, so the ride starts at once. */
    bool auto_start;
    /* Host-set: the start text is on screen (the HUD), so the player presses Jump himself: no automatic press. While
     * auto_start is still set he is waiting behind the text. */
    bool wait_start;
    /* The takeover's first behaviours (tc_ai_model.start_chain): how many are still to come + 1 while it runs, 0 after.
     * Set at the start and at a restart; each step then forces the next, and the initial behaviour last. */
    uint8_t start_step;
    tc_mec_env env;
    /* Ed's sector (tc_sector.h): where his water is looked up, which triangles he collides with (tc_sectors_solid). Set the level's sectors with tc_ed_ai_set_sectors (NULL:
     * none, no water); each step moves it on through the portals, and looks it up again after the player was placed
     * (tc_player.placed changed: init, respawn, teleport). */
    const tc_sectors *sectors;
    tc_sector_track sector;
    bool stepping;               /* inside tc_ed_ai_step: his sector's solid row is set on the player's world */
    struct tc_collision *sight;  /* host-fed: FUNC 162's geometry (tc_game.sight), NULL: the player's world */
    uint8_t *solid_union;        /* his row and the row of the sector found below him, when they differ (set_solid) */
    /* Portals (.ttai PORT): the one in progress (-1 none), whether its fire condition has held, its next fire op and
     * when that may run; per portal whether the player has left its radius since it last captured him. */
    int portal;
    bool portal_firing;
    uint16_t portal_op;
    float portal_wait;
    uint8_t *portal_armed;
    /* Host-set: a cast runs (tc_main): the portals whose perso it runs (TC_AI_PORTAL_CAST) are its, not the driver's. */
    bool cast_portals;
    /* His walk into an arch (B66, the lead-in its capture forces, then B68: the walk up and the step in), from his
     * model's portal records (TC_AI_NONE16 none): the Action / Jump skip (tc_ed_ai_step) holds while he is in them. */
    uint16_t walk_in[2];
    bool screen_covered;         /* host -> driver: the cover transition has finished (GameState63) */
    bool host_restarts;          /* host-set: it runs tc_ed_ai_restart itself, at the frame's end, with the cast's
                                    (ai.restart_requested); else the step does */
    tc_ed_ai_events events;      /* driver -> host */
} tc_ed_ai;

tc_result tc_ed_ai_init(tc_ed_ai *e, const tc_ai_model *model, tc_player *player, const char *level_name);
/* The level's sectors (tc_level.sectors, must outlive the driver; NULL or empty: no sectors, so no water): Ed's sector
 * is looked up at once. */
void tc_ed_ai_set_sectors(tc_ed_ai *e, const tc_sectors *s);
/* Move Ed's sector on to where the player is now (each tc_ed_ai_step does it first): for a host that moves the player
 * itself (the viewer's simple controller). */
void tc_ed_ai_track_sector(tc_ed_ai *e);
void tc_ed_ai_free(tc_ed_ai *e);
/* inputs: 1 << TC_AI_IN_* held; stick -1..1 (y forward, 0 with a keyboard); camera: the eye position.
 * Runs the portals before the AI: capture when the player comes within a portal's radius (its guards holding), then its
 * fire ops once its condition holds (see events). */
void tc_ed_ai_step(tc_ed_ai *e, float dt, uint32_t inputs, float stick_x, float stick_y, tc_vec3 camera);
/* His part of a restart of the level (docs/ENGINE.md "Restarts"): his variables and the camera's back to the level's but
 * the kept ones, his start behaviour and reflex. dead (GameAction0): also at the checkpoint with his kept hit points,
 * then the reveal; else (a change of sub-map, PROC 8) the script that asked places him. */
void tc_ed_ai_restart(tc_ed_ai *e, bool dead);
/* The game's tick: Tonic Trouble ran at 30 frames per second and its scripts count on it. B89's air control, for
 * example, sets the vertical speed to 0.95 x vz + 0.1 x (ticks the jump is held) every tick: at 30 ticks a held jump
 * glides down, at 60 Ed keeps rising (docs/DECOMP.md "Jumps, air control and root motion"). Step Ed with this dt and
 * interpolate between ticks for drawing (tc_viewer does). */
#define TC_ED_AI_TICK (1.0f / 30)
/* Only the portals, for a host that moves the player itself (the viewer's simple controller): capture and fire as in
 * tc_ed_ai_step, the AI not stepped. */
void tc_ed_ai_run_portals(tc_ed_ai *e, float dt);

/* What to draw: the playing state's animation key (.ttlv Ed animation "s<key>"), the frame into it, and whether
 * it loops (blend the last frame into the first). */
uint16_t tc_ed_ai_anim(const tc_ed_ai *e);
/* Where to draw the model: tc_player_model_matrix, except on the skier's board (card type 2): the board's full
 * orientation (tilted with the slope), lifted along its up axis by the pose's drop, so the board rests on the
 * contact point instead of sinking into the snow; in flight (card type 5) the flight frame and swimming (type 1) the
 * swim frame, head first (tc_mec_fly_model_axes / tc_mec_swim_model_axes). */
tc_mat4 tc_ed_ai_model_matrix(const tc_ed_ai *e);
float tc_ed_ai_frame(const tc_ed_ai *e);
bool tc_ed_ai_loops(const tc_ed_ai *e);

#ifdef __cplusplus
}
#endif
#endif
