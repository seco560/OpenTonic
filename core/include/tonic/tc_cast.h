/* The cast: the level persos whose own AI runs (.ttlv CAST, tools/ttre/cast.py; docs/NOTES.md "The cast"). Each perso
 * runs its scripts with tc_ai, its family's states drive its animation, and they all share one id space with the
 * main actor (Ed, or the skier): dsgvars, positions, behaviours and hit points of the others are the live ones
 * (tc_ai_perso.find).
 *
 * Per tick, as the exe's GAM_00428070 / GAM_PersoFrame_0042b520 (read), each active perso
 *   - is awake while its sector is the main actor's or in that sector's activity list (+0x64; tc_sectors_active);
 *   - thinks (runs its AI) while its activation radius holds: std game +0x2C -1, or above the squared distance between
 *     its origin and the main actor's (PROC 17-22 set it; the pickups and most props sleep until Ed comes close);
 *   - plays its state's animation while its mechanics or animation flag is set (+0x2A / +0x2B).
 * Their mechanics run for card types 0, 4, 6, 7, 10, 12 (tc_cast_mec.c; docs/ENGINE.md "Moving collision, read", "Walkers",
 * "Perso motion"), and their own collision (tc_obstacle.h) is posed where they are after each step.
 * Port choices, not the exe: with other card types (8, 9) the persos with the mechanics flag turn in place by the AI's
 * turn requests; at most TC_CAST_SOUNDS_PER_TICK audible sounds a tick (the throttle). Every sound is reported with where it
 * sounds from (tc_sound.h): the frontends place it from the camera, as the exe's micro hears it. */
#ifndef TONIC_TC_CAST_H
#define TONIC_TC_CAST_H
#include "tc_ai.h"
#include "tc_anim.h"
#include "tc_sector.h"
#include "tc_mec.h"
#include "tc_player.h"
#include "tc_brain.h"

#ifdef __cplusplus
extern "C" {
#endif

#define TC_CAST_NEAR 10.0f         /* the removal guard's reach (tc_ai_perso.removal_guard): the pickups are taken within it */
#define TC_CAST_SOUNDS_PER_TICK 4  /* port: at most this many audible cast sounds a tick (heard from tc_cast.listener at
                                      TC_SOUND_AUDIBLE or more), and the same one from the same perso not again within
                                      TC_CAST_SOUND_GAP_MS (a script that replays one every tick must not flood the mixer).
                                      The inaudible ones go on (a loop is heard once its emitter comes near) */
#define TC_CAST_SOUND_GAP_MS 250u
#define TC_CAST_TALK_REACH 7.0f    /* port: how near a speaker Action talks to it, along the ground: the bar's counter keeps Ed
                                      5.8 off the barman, SpyCarota's ledge 6 */
#define TC_CAST_TALK_RISE 3.0f     /* ... and within this height of it. In a hint scene the place its own Ed stands (the
                                      arrival, where Ed starts) is a talking place too: the mammoth stands on its ledge 51
                                      away and 23 up, and comes to that place itself (user, 2026-11-18: "the Press to talk
                                      zone should be down on the ground, NOT up where the elephant is") */

/* An actor's mechanics: the perso's dynamics (tc_mec.h). */
typedef tc_mec_dyn tc_cast_dyn;

/* A sector the scripts move (the exe's table DAT_005212f4, 0x48 a record: GAM_0042a000). world: its matrix, the identity
 * where the export has it (port: the exe's is the sector SuperObject's own, the identity in the levels looked at).
 * Translation (GAM_0042a1c0, stepped by GAM_00429d00): velocity per ms towards target; turn (GAM_00429e80, GAM_00429b40):
 * about axis through pivot, angle towards angle_target at rate per ms. */
#define TC_CAST_MAX_MOVING_SECTORS 16
typedef struct tc_cast_moving_sector {
    uint16_t sector;
    tc_mat34 world;
    bool moving, turning;
    bool kept;                   /* TC_AI_SECTOR_KEEP: its place is one of the level's saved values */
    bool restored;               /* back from an earlier visit: the collision has yet to be moved there */
    tc_vec3 velocity, target;
    tc_vec3 axis, pivot;
    float angle, angle_target, rate;
} tc_cast_moving_sector;

typedef struct tc_cast_actor {
    const tc_cast_entry *entry;
    tc_ai_model model;           /* its scripts; the states are its family's (owned by tc_cast) */
    tc_ai_perso *ai;             /* its AI: own_ai, or (the main character's actor) his driver's */
    tc_ai_perso own_ai;
    float heading0;              /* the placement's (entry->world) */
    bool awake, thought;         /* last tick: its sector awake; its AI ran */
    uint16_t state_prev;         /* the tick before: for drawing between ticks */
    float frame_prev;
    uint16_t last_sound;         /* the throttle */
    uint32_t last_sound_ms;
    struct tc_obstacle *obstacle; /* its own collision (tc_obstacle.h), posed after each of its steps; NULL none */
    tc_cast_dyn *dyn;            /* its dynamics: own_dyn, or (the main character's actor) his driver's */
    tc_cast_dyn own_dyn;
    tc_sector_track sector;      /* the sector it is in now (GAM_0042c810 moves a perso with mechanics through the
                                    portals every frame); placed at its snapshot sector */
    tc_vec3 position_prev;       /* the tick before: for drawing between ticks */
    int32_t generated;           /* its generated object waiting for the launch (the perso's +0x30 link, META 11): an
                                    actor index, -1 none */
    tc_vec3 rot_prev;
    bool posed;                  /* its channels have been posed once: a step ended with its mechanics or animation on.
                                    Until then, with both off, it shows its state's last frame (tc_cast_at_rest) */
    bool talking;                /* TC_CAST_TALK: the main actor spoke to it: its scripts run */
    /* Its physics as the shared mechanics see it (tc_mec_perso: the card types Ed's code brought, 1 2 5 8 11), made at
     * their first step; position, heading and velocity are the AI's and dyn's, copied in and out round the step. The main
     * character's is his player (tc_main.player), his capsule: a perso with one falls back on it where it has no body. */
    tc_player *body;
    tc_player own_body;
    bool has_body;
    bool capsule;
    /* What steps it in the walk instead of its scripts (tc_brain.h): the main character's actor's is his driver (tc_main.c,
     * through tc_cast_attach_main); ops NULL: its own scripts, as every other actor's. */
    tc_brain brain;
    /* Its own light (tc_level.perso_lights), NULL none; a pulsing one's far and step now (the MSLight's, 0x434890).
     * light_joined: its scripts have run once. The exe puts the light on its sector's list from the perso's own update
     * (0x4278a0 -> 0x426e00), so a perso that has never run lights nothing, whatever the snapshot's state (Land's storm
     * persos are on there and asleep until Ed comes near: their first tick turns them off). */
    const tc_perso_light *light;
    float light_far, light_step;
    bool light_joined;
    bool light_on;               /* the GLI light's state, from the level's, then as its scripts set it */
    float light_color[4];
} tc_cast_actor;


/* A perso the scripts name that does not run (World, the camera ...): its dsgvars, one copy for all. */
typedef struct tc_cast_ghost_perso {
    tc_ai_model model;
    tc_ai_perso ai;
    int32_t main_other;          /* the main actor keeps a copy of it (the camera, the fix game perso): index into his
                                    model's others, whose memory and fed position this ghost shares; -1 its own;
                                    TC_CAST_GHOST_OWN_MEMORY: its own memory, his model's layout (tc_cast_detach_main) */
    uint16_t fix_role;           /* the level's ghost record's (tc_cast_ghost.fix_role): 0 a level perso */
} tc_cast_ghost_perso;
#define TC_CAST_GHOST_OWN_MEMORY (-2)

/* The port's rules for a level's cast: where it departs from the exe as read, or where the two editions are run
 * differently, in one place (docs/UNTANGLE.md "U1", with the decisions each row waits on). tc_cast_init fills it from the
 * level (tc_cast_rules_for); nothing else in the cast or the interpreter asks which edition a level is. A row's comment
 * says what it does, why, and its value per edition; "exe" marks the value that does what the exe does. */
typedef struct tc_cast_rules {
    /* A perso's RemovePerso / DeactivatePerso of another (PROC 257 / 6) takes it out only when the main actor was near it
     * lately (tc_ai_perso.removal_guard, TC_AI_REMOVAL_MS): a pickup goes, a story check that would empty the level of
     * something the port's all-powers start already "did" leaves a frozen prop. Not for scenes, the spawned or speakers,
     * and never in the game's own story (tc_ai_globals.real_story). Retail: on (level select starts with every power).
     * SE: off (exe): no SE script removes a perso for a power alone (docs/SE.md "Story"). */
    bool removal_guard;
    /* Zone tests (COND 13, 15, PROC 80) see the main actor's origin this much higher (tc_ai_perso.main_zone_rise).
     * Retail: 0 (exe). SE: TC_AI_SE_ZONE_RISE: its zones sit for the SE Ed's resting height, and Retail's Ed plays the SE
     * levels (docs/SE.md "Zones and the retail Ed"). A workaround of the donor Ed, not a choice between behaviours. */
    float main_zone_rise;
    /* Walkers (card types 0 and 4) can be pushed: their obstacle carries their card's mass (+4; tc_obstacle.mass).
     * Retail: off (exe: Retail's exe has no pushing). SE: on (exe: MAID3DVR.EXE 0x51b342). */
    bool pushing;
    /* The main actor riding a perso later in the walk runs right after it, as its child in the exe's tree, not at his own
     * place (tc_cast_tick, tc_ai_perso.carried_by). SE: on (exe; cavedoc's cage lift rode him a tick behind, sunk into its
     * floor). Retail: off: it moves rides already played and accepted (the user's recording 2026-12-18_071652: retail sud0
     * and cavedoc drifted). Waits on the user. */
    bool riders_after_carrier;
    /* A perso the export marks as kept off the main actor (tools/ttre/cast.py KEPT_OFF_MAIN, today marmite's magnet
     * switch) may not force his behaviours nor write his dsgvars (tc_ai_perso.keep_off_main). Both: on (port). */
    bool keep_off_main;
    /* A hint scene's speakers (TC_CAST_TALK) cut their META 29 waits short: the scene's camera pauses, with no camera
     * to wait for (tc_ai_perso.brisk). Both: on (port). */
    bool brisk_speakers;
    /* The camera's copy that the main actor's scripts read (a ghost with his memory, role 1) is not written by the cast,
     * but for its shot (TC_AI_CAMERA_SHOT_DSG): the cutscene triggers' camera modes would hold him
     * (tc_ai_perso.read_only_for_cast). Both: on (port). */
    bool camera_read_only;
} tc_cast_rules;
/* The rules a level of this edition (tc_level.edition) is run by. */
void tc_cast_rules_for(tc_cast_rules *r, uint8_t edition);

typedef struct tc_cast {
    const tc_level *level;
    tc_cast_rules rules;         /* the port's rules for this level (tc_cast_rules_for its edition) */
    uint32_t count;
    tc_cast_actor *actors;
    tc_ai_state **states;        /* per family */
    tc_ai_sound **sounds;
    uint32_t *sound_count;
    uint32_t ghost_count;
    tc_cast_ghost_perso *ghosts;
    int32_t *by_id;              /* perso id -> actor index (< count), count + ghost index, -1 */
    uint32_t id_count;
    int32_t *by_prso;            /* tc_level.persos index -> actor index, -1 */
    uint8_t *prso_off;           /* tc_level.persos index -> 1: a perso not in the cast that a script turned off
                                  * (tc_ai_globals.activation_orders): not drawn, its obstacle not met */
    tc_ai_perso *main;
    int32_t main_id;
    /* The main character as an actor of the cast (actors[count], past the counted ones: no loop over the cast meets
     * him; tc_cast_tick steps him at his place in the walk): his AI, dynamics and physics are his driver's
     * (tc_cast_attach_main), his record main_entry (his id, no family: his states, cards and bodies are his model's).
     * NULL: none attached. */
    tc_cast_actor *main_actor;
    tc_cast_entry main_entry;
    tc_cast_collide main_collide; /* main_entry's: his collide set's priority and +0x35 (PCOL), no bodies (his model's) */
    uint8_t *alias_saved;        /* the fix Ed's dsgvars at the level's start, where he stands for the main actor (the ski
                                    levels): his player-saved ones go back to these at a restart (tc_cast_restart) */
    uint32_t alias_saved_size;
    tc_ai_globals globals;
    uint16_t sounds_out[TC_AI_MAX_SOUNDS]; /* this step's sound events (global indices) */
    tc_sound_source sources_out[TC_AI_MAX_SOUNDS]; /* where each sounds from (tc_sound.h) */
    uint8_t sounds_out_count;
    uint8_t audible_out;         /* of them, heard from the listener (the throttle's count) */
    tc_sound_listener listener;  /* host-fed: the camera's micro, last frame's (the exe places its micro at the frame's
                                    start, before the camera moves): the throttle counts the sounds heard from it */
    uint32_t awake, thinking;    /* last step's counts */
    uint32_t sounds_dropped;     /* by the throttle, in all */
    uint32_t rng;
    struct tc_obstacles *obstacles; /* the perso obstacles its actors pose (tc_cast_set_obstacles), NULL none */
    struct tc_collision *world;  /* host-fed: the static world (and its obstacles) the actors' own sweeps meet, NULL none */
    struct tc_collision *sight;  /* host-fed: FUNC 162's geometry (tc_game.sight), NULL: world */
    const tc_sectors *sectors;   /* the tick's (tc_cast_tick): an actor sweeps its own sector's collide list */
    int32_t main_carrier;        /* host-fed: the perso the main actor rides (tc_mec_walk.carrier), -1 none */
    bool has_scripts_eye;        /* host-fed (tc_cast_set_scripts_eye): where the cast sees the camera perso */
    tc_vec3 scripts_eye;
    uint16_t main_sector;        /* the main actor's sector, as the last step got it (a spawn by him starts there) */
    uint32_t spawned;            /* diagnostics: META 11's instances */
    uint32_t placed;             /* diagnostics: SetPositionFrom placements of actors (PROC 27 / 8) */
    bool talk_press;             /* host-fed: a fresh Action this tick (TC_CAST_TALK) */
    /* The game's requests of the host from the actors' scripts this tick (the engine states they set): GameAction2 starts
     * the cover; ChangeLevel / PROC 29 change level (lowercase as the scripts give it; NULL none), with PROC 29's arrival
     * place and camera place (level persos by instance name; NULL none). The host clears them. */
    bool game_cover;
    const char *game_level, *game_place, *game_camera_place;
    float main_mass;             /* host-fed: his mass (his card's +4): what he weighs on what he rides (FUN_004c32f6) */
    tc_cast_moving_sector moving_sectors[TC_CAST_MAX_MOVING_SECTORS]; /* in the order the scripts first moved them */
    uint32_t moving_sector_count;
    /* The water surfaces' heights (tc_ai_surface_order): the level's tc_sectors.surface_z are moved in place (the swim
     * physics, the water planes and the drawn surfaces read them there); their heights at the load, and the moves. */
    float *surface_z0;
    uint16_t surface_count;
    struct { uint16_t surface; bool moving; float target, rate; } moving_surfaces[TC_CAST_MAX_MOVING_SECTORS];
    uint32_t moving_surface_count;
} tc_cast;

/* Where a started sound is heard from l (tc_sound.h): its volume 0..127, *pan and *dolby 0..127, or -1 when it is to
 * stop (a TC_SOUND_OWN sound whose perso was deactivated or removed since: its sound_serial moved on). The emitter's
 * position is its perso's now; the main actor (TC_SOUND_EMITTER_MAIN or his id) is always heard, at his own position; a
 * perso whose sector is not known is not (volume 0), as the exe's callback (0x422860) has it. */
int tc_cast_sound_place(const tc_cast *c, const tc_sound_source *s, const tc_sound_listener *l, int *pan, int *dolby);
/* Whether perso `id` is the main actor (Ed): his own id, or the fix Ed's where another perso is the player (the ski
 * levels' skier: CAST main_alias, who stands for him in everything but his dsgvars, tc_ai.h alias_dsg). The one test of
 * "his ids" (docs/ARCHITECTURE.md stage 3: until 2026-11-19 each lookup repeated it). */
bool tc_cast_is_main_id(const tc_cast *c, int32_t id);
/* The camera the scripts gave the view to (PROC 161), or NULL: the main one's (tc_ai_globals.cine). */
const tc_cine_camera *tc_cast_shown_camera(const tc_cast *c);
/* `emitter` as the sources name it: TC_SOUND_EMITTER_MAIN for the main actor under any of his ids. */
int32_t tc_cast_sound_emitter(const tc_cast *c, int32_t emitter);
/* True: nobody can ever hear this sound (its emitter is no perso of the level, or a ghost in a level with sectors): not
 * to be started, and stopped if it plays (tc_viewer_sound_mix says so). */
bool tc_cast_sound_lost(const tc_cast *c, const tc_sound_source *s);

/* main: the main actor's AI (it gets the cast's lookup; must outlive the cast). Levels without a CAST chunk give an
 * empty cast (count 0). */
tc_result tc_cast_init(tc_cast *c, const tc_level *level, tc_ai_perso *main);
void tc_cast_free(tc_cast *c);
/* The main actor is about to be freed or replaced (the Special Edition's walk / ski switch, tc_viewer play_mode_zones
 * re-creates Ed's driver with the other model): the ghosts sharing his memory keep a copy of their own, his links to the
 * cast are cleared. tc_cast_set_main then gives the cast its new main actor (the links tc_cast_init sets, and the ghosts
 * he keeps a copy of share his again). */
void tc_cast_detach_main(tc_cast *c);
void tc_cast_set_main(tc_cast *c, tc_ai_perso *main);
/* One tick of the game (TC_ED_AI_TICK), the exe's frame (docs/ENGINE.md "The frame"); the clock is the main actor's
 * (main->time_ms), s the level's sectors (NULL: everything is awake). The run-first persos, then
 * the dynamic world's walk in tree order with the main character's actor stepped by its brain (tick: tc_brain.h) at his
 * own place in it (main_id: the persos before him in the walk run first), each perso from his sector (his: the brain's)
 * and position as they are when it runs; then the moved sectors. The main character's actor must be attached
 * (tc_cast_attach_main). */
void tc_cast_tick(tc_cast *c, float dt, const tc_sectors *s);
/* The main character as the cast's actor (tc_main.h): his AI, his dynamics and his physics (his capsule, tc_player) are
 * his driver's, and the brain the cast steps him by (his driver's tick and sector; tc_brain.h); his record: his id,
 * always awake, his own collide set (the level's PCOL main). Again after his driver is made anew (the Special Edition's
 * walk / ski switch) and when his brain changes (riding a character); a cast without actors has none. */
void tc_cast_attach_main(tc_cast *c, tc_ai_perso *ai, tc_mec_dyn *dyn, tc_player *body, tc_brain brain);
/* His mechanics for this step, the cast's as any actor's (his driver's step calls it in place of its own: tc_ed_ai's
 * mechanics hook): by his state's card, the walkers with a body, 6, 7, 10 and 12 through the cast's integrators (his
 * physics copied in and out), the rest through the shared step (tc_mec_perso_step: 1 2 5 8 11, his capsule). x: his
 * driver's view of the step. */
void tc_cast_main_mechanics(tc_cast *c, const tc_mec_perso *x, float dt);
/* The actor's mechanics for this tick, after its AI (GAM_MecFrame_0042b2b0: the queued requests through the state's
 * card type's request handler, then its integrator). Card types 6 (MoveLift), 7 (pushed and floating things), the
 * walkers 0 / 4 / 12 and the projectiles 10 are ported (docs/ENGINE.md "Moving collision, read", "Walkers",
 * "Shooting"); with another card, or none, it turns in place as before (port).
 * Returns whether it ran a card type's mechanics. */
bool tc_cast_mechanics(tc_cast *c, tc_cast_actor *a, float dt);
/* tc_ai_perso.probe of the cast (user: the tc_cast): COND 30. */
bool tc_cast_probe(void *user, const tc_ai_perso *p, int32_t zone, tc_vec3 offset);
/* The perso obstacles (tc_obstacle.h) its actors pose where they are after each step; NULL: none. Poses them now. */
struct tc_obstacles;
void tc_cast_set_obstacles(tc_cast *c, struct tc_obstacles *o);
/* Where perso `id` is now (an actor, a ghost, the main actor), or where the level data places it (a ghost or an
 * actor's CAST record: the camera's snapshot position); false when the cast does not know it. */
bool tc_cast_position(const tc_cast *c, int32_t id, tc_vec3 *out);
/* ... as drawn: an actor between its last two ticks (t: 0 the tick before, 1 the last; tc_cast_pose's), anything else as
 * tc_cast_position. What the camera looks at (a shot on another perso): its last tick's place stepped at 30 Hz under a
 * 120 Hz frame, and the moving perso shook on screen (the green bean, cavedoc's boulder and Doc; 2026-11-17). */
bool tc_cast_drawn_position(const tc_cast *c, int32_t id, float t, tc_vec3 *out);
/* Perso `id`'s hit points and their maximum (a boss's life bar: tc_hud.h); false when the cast does not run it. */
bool tc_cast_hit_points(const tc_cast *c, int32_t id, int32_t *points, int32_t *max);
/* The dsgvars of the fix perso at that place on the fix's list (2: the cheat-code reader, whose dsg26 counts towards the
 * thermometers' next reward) as the cast holds them, and their size; NULL when the level names none. The exe keeps the
 * fix persos for the whole game: the host carries them from level to level (tc_viewer_carry.fix_dsg) and saves them. */
uint8_t *tc_cast_fix_dsg(tc_cast *c, uint16_t role, uint32_t *size);
bool tc_cast_placed_position(const tc_cast *c, int32_t id, tc_vec3 *out);
/* Where the cast's persos see the camera perso (its ghost: InPersoContext(camera, GetPosition)) from the next step on:
 * the eye the scripts' fixed shot put it at, while the player's own turn of the shown camera or his taking it back
 * keeps the shown eye elsewhere (tc_viewer_shot.scripts_eye). on false: the shown eye again, as the main actor's copy
 * has it (his driver feeds it the shown eye, left as it was: writing the shot's eye there broke the camera's tracking,
 * commit 5bd89b5). */
void tc_cast_set_scripts_eye(tc_cast *c, bool on, tc_vec3 at);
/* The matrix of a sector the scripts have moved (the identity: where the export has it), NULL for one they have not.
 * The static world's triangles follow it (c->world); the host draws the sector's geometry with it. */
const tc_mat34 *tc_cast_sector_matrix(const tc_cast *c, uint16_t sector);
/* The actor that draws level perso `prso` (tc_level.persos index), or NULL. */
const tc_cast_actor *tc_cast_actor_of(const tc_cast *c, uint32_t prso);
/* Level perso `prso`, not in the cast, is turned off by a script (DeactivatePerso): not drawn. */
bool tc_cast_perso_off(const tc_cast *c, uint32_t prso);
/* How to draw an actor, t (0..1) into the time since the last tick: its world matrix and its state animation with the
 * sample. false: not drawn (inactive, or no animation). */
/* Actor a's own light now (the Special Edition's perso lights; docs/SE.md "Perso lights"), t as tc_cast_pose's: false
 * when it has none, it is off, its scripts have not run yet (light_joined) or the perso is out of the world. Its place: the perso's, plus its offset turned with it;
 * a parallel one shines along the perso's own third axis (the light's matrix is the perso's). */
bool tc_cast_light(const tc_cast *c, const tc_cast_actor *a, float t, tc_light *out);
/* Whether the actor shows its state's last frame: never posed, its mechanics and animation both off. The exe's perso frame
 * then plays that frame (GAM_00428070 -> GAM_00417810 -> GAM_PlayAnim_00415500 at n_frames - 1): carota's carrots,
 * whose first script turns both off, show their state 0's end (buried); a one-frame arch its one frame
 * (docs/ENGINE.md "Never posed"). tc_cast_pose. */
bool tc_cast_at_rest(const tc_cast_actor *a);
bool tc_cast_pose(const tc_cast *c, const tc_cast_actor *a, float t, tc_mat34 *world, const tc_cast_anim **anim,
                  tc_sample *s);
/* The object the actor shows on channel ch at the sample: its animation's, but for what its scripts swapped (PROC 100) and
 * for its mouth while it says a line (tc_mouth). TC_HIDDEN: nothing. */
uint16_t tc_cast_shown_object(const tc_cast *c, const tc_cast_actor *a, const tc_cast_anim *an, tc_sample s, uint32_t ch);
/* The main actor's animation reached its launch (TC_AI_LAUNCH_EVENT; his blowpipe, channel id 88): the object his META 11
 * made waits for it, inactive, as any generator's does; it now leaves from `at` (the channel's world matrix: his model
 * matrix, tilted in flight, times the channel's), with its launch vector in the channel's axes. Nothing waiting: no-op. */
void tc_cast_launch_main(tc_cast *c, const tc_mat34 *at);
/* Diagnostics: the primitives the cast's scripts skipped, summed (as tc_ai_perso.unknown, 10 * TC_AI_UNKNOWN_STRIDE). */
void tc_cast_unknown(const tc_cast *c, uint32_t *out);
/* The cast perso that is the main character now (PROC 4 Proc_SetMainActor: a chameleon holds the player; docs/ENGINE.md
 * "The chameleons"), NULL while it is Ed. The host's camera follows it, its sector is drawn and wakes the others. */
tc_cast_actor *tc_cast_character(const tc_cast *c);
/* Whether the main character at `at` is where Action talks to the speaker a (TC_CAST_TALK): within TC_CAST_TALK_REACH
 * along the ground and TC_CAST_TALK_RISE in height of it, or, in a hint scene, of the arrival place. */
bool tc_cast_talk_reach(const tc_cast *c, const tc_cast_actor *a, tc_vec3 at);
/* A restart of the level (GAM_Initeng_0040ec50 / 0040ea30: engine state 9 after a death or the ski levels' retry, 0x1B on
 * a change of sub-map): every perso from its start but those removed for good, the moved sectors back; the host restarts
 * the main actor (tc_ed_ai_restart). docs/ENGINE.md "Restarts". Until 2026-12-10 only the undrawn ones came back, and a
 * change of sub-map restarted nothing. */
void tc_cast_restart(tc_cast *c);
/* GAM_00423e80: the markers (tc_level.spots) nearest to the main actor, in his sector `sector` (and, with one of the two
 * missing there, the sectors awake from it), become the checkpoint. Without both it stays as it was. */
void tc_cast_pick_checkpoint(tc_cast *c, const tc_sectors *s, uint16_t sector, tc_vec3 at, float heading);
/* The level's saved values (tc_ai_dsgvar.save & TC_AI_DSG_SAVE_LEVEL: a pickup's "still here"): the exe writes them to
 * the level's own file on the way out of a level and reads them on the way in. Port: kept in memory for the run.
 * tc_cast_level_save on the way out (the actors' current values); an actor's start takes them back; a new run clears. */
void tc_cast_level_save(const tc_cast *c);
void tc_cast_level_saves_clear(void);
/* The table itself, for a save game's file (tc_save.h): one entry per actor's level-saved variable, `level` a hash of the
 * edition and the level's name. get: false past the end. put: adds or replaces one (false: out of memory). */
typedef struct tc_cast_level_value { uint32_t level; uint16_t perso, var; uint8_t size, bytes[12]; } tc_cast_level_value;
uint32_t tc_cast_level_saves_count(void);
bool tc_cast_level_saves_get(uint32_t i, tc_cast_level_value *out);
bool tc_cast_level_saves_put(const tc_cast_level_value *v);

#ifdef __cplusplus
}
#endif
#endif
