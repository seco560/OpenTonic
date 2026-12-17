/* The game session's lines and hint scenes (tc_game.h; docs/ENGINE.md "Speech", "Walkable scenes"). Moved out of
 * tc_viewer_speech.c on 2026-11-19 as it was; the text window stays the viewer's. */
#include "tc_internal.h"
#include <string.h>
#include "tonic/tc_game.h"

/* The line on show (GAM_0042cce0's game mode 2, GAM_00417a10): it starts when a perso's META 7 says so, its voice plays
 * and its text moves on; a fresh Jump, Action or Shoot ends it (the exe's own key, DAT_008bc3bc), whenever: with text on,
 * only the key does. Port: a line without text ends with its voice, and held Up / Down scroll the text once it is out
 * (DAT_008bc3b4, DAT_008bc3b8).
 * The Special Edition's lines are their speaker's own (tc_speech_data.perso_lines; docs/SE.md "Speech", read from
 * MAID3DVR.EXE): the game goes on, its script starts and stops them, and they are heard from where it is. Port: a fresh
 * press ends only one its script waits for (META 7; the original's does not). */
static void start_line(tc_game *g) {
    const tc_ai_globals *gl = &g->cast.globals;
    const tc_dialogue *d = &g->level->speech.dialogues[gl->speech - 1];
    tc_speech_start(&g->speech, d);
    g->speech_event = 0;
    if (!gl->speech_perso_lines) g->speech_held = true;
    if (d->voice == TC_DIALOGUE_VOICE_NONE) return;
    if (gl->speech_perso_lines && gl->speaker) {
        tc_sound_source from;
        memset(&from, 0, sizeof(from));
        from.emitter = gl->speaker->self_id;
        from.kind = TC_SOUND_OWN;
        from.serial = gl->speaker->sound_serial;
        tc_game_push_sound(g, d->voice, &from);
    } else
        tc_game_push_sound(g, d->voice, NULL);
}

static void end_line(tc_game *g) {
    tc_game_push_sound(g, TC_AI_VOICE_STOP, NULL);
    tc_speech_end(&g->speech);
    g->cast.globals.speech_phonemes = NULL;
}

/* The credits (docs/SE.md "Credits"): they roll over the scene, which goes on, and are nobody's line. Port: once they are
 * by, or at a fresh press, Ed goes back to the hub; what followed the original's menu is not read. */
#define AFTER_CREDITS "sud0"
#define CREDITS_SKIP_AFTER 1.0f /* s: the presses that hurried the pictures before them do not end them too */

static void roll_credits(tc_game *g, float dt, bool fresh) {
    tc_speech *s = &g->speech;
    tc_ed_ai *e = &g->main.driver;
    if (g->credits_over) {
        if (e->screen_covered && !e->events.level) e->events.level = AFTER_CREDITS;
        return;
    }
    if (!s->dialogue) tc_speech_start(s, &g->level->speech.dialogues[g->level->speech.credits - 1]);
    tc_speech_step(s, dt, 0);
    if (!s->scrolled_out && !(fresh && s->time > CREDITS_SKIP_AFTER)) return;
    tc_speech_end(s);
    g->credits_over = true;
    e->events.cover = true;
    e->screen_covered = false;
}

void tc_game_update_speech(tc_game *g, float dt, uint32_t held, bool fresh) {
    tc_speech *s = &g->speech;
    tc_ai_globals *gl;
    if (!g->has_cast) return;
    gl = &g->cast.globals;
    if (gl->credits_asked && g->level->speech.credits && g->phase != TC_GP_LOADING && g->phase != TC_GP_PENDING) {
        roll_credits(g, dt, fresh);
        return;
    }
    if (s->dialogue && g->speech_serial != gl->speech_serial) end_line(g); /* its speaker's script ended it */
    g->speech_serial = gl->speech_serial;
    if (!s->dialogue && gl->speech) {
        if (gl->speech > g->level->speech.dialogue_count) { tc_ai_speech_end(gl); return; }
        start_line(g);
        fresh = false; /* the press that set it off is not the one that ends it */
    }
    if (!s->dialogue) {
        if (g->speech_held && !(held & TC_GAME_SKIP_MASK)) g->speech_held = false;
        return;
    }
    {
        const tc_dialogue *d = s->dialogue;
        float length = d->rate ? (float)d->frames / (float)d->rate : 0;
        int scroll = ((held >> TC_VA_BACK) & 1u ? 1 : 0) - ((held >> TC_VA_FORWARD) & 1u ? 1 : 0);
        bool gone = !gl->speaker || !gl->speaker->active || gl->speaker->frozen || gl->speech_stop;
        bool dismissed = fresh && (!gl->speech_perso_lines || gl->speech_awaited);
        uint32_t frame;
        gl->speech_stop = false;
        tc_speech_step(s, dt, scroll);
        while (!gone && g->speech_event < d->event_count &&
               (float)d->events[g->speech_event].frame <= s->time * (float)d->rate)
            tc_ai_set_state(gl->speaker, d->events[g->speech_event++].state);
        frame = (uint32_t)(s->time * (float)d->rate);
        gl->speech_phonemes = frame < d->frames && d->phonemes ? &d->phonemes[3 * frame] : NULL;
        if (dismissed || gone || (!d->text && s->time >= length)) {
            /* a hint scene plays on at its own pace now: the speaker's waits pace its way out (Ed walking off, the
             * cover), as they do in the original */
            if (g->level->speech.has_arrival && gl->speaker) gl->speaker->brisk = false;
            end_line(g);
            tc_ai_speech_end(gl);
            g->scene_said = g->level->speech.has_arrival;
        }
    }
}

/* Port: a hint scene whose speaker is left in an empty behaviour after its line waits for the scene's Ed, who is gone, to
 * force it on (SpyCarota's B9): nothing will, so the cover and the level it would have gone to. */
void tc_game_update_scene(tc_game *g) {
    uint32_t i;
    if (!g->has_cast || !g->level->speech.has_arrival) return;
    for (i = 0; i < g->cast.count; i++) { /* its walks (SCNX): the behaviour that sends the scene's Ed sends Ed */
        const tc_cast_actor *a = &g->cast.actors[i];
        uint16_t k;
        if (!(a->entry->flags & TC_CAST_TALK) || !a->talking) continue;
        for (k = 0; k < g->level->speech.exit_count && k < 32; k++)
            if (a->ai->normal.behaviour == g->level->speech.exits[k].behaviour && !(g->scene_exits_done & (1u << k))) {
                g->scene_exits_done |= 1u << k;
                g->scene_exit = k;
            }
    }
    if (!g->scene_said) return;
    if (g->scene_leaving) {
        if (g->main.driver.screen_covered && !g->main.driver.events.level) g->main.driver.events.level = tc_level_after_cutscene(g->main.level_name);
        return;
    }
    for (i = 0; i < g->cast.count; i++) {
        const tc_cast_actor *a = &g->cast.actors[i];
        const tc_ai_behaviour *b;
        if (!(a->entry->flags & TC_CAST_TALK) || !a->talking) continue;
        b = &a->ai->model->behaviours[a->ai->normal.behaviour];
        if (b->script_count == 0 && b->schedule < 0 && tc_level_after_cutscene(g->main.level_name)) {
            g->scene_leaving = true;
            g->main.driver.events.cover = true;
            g->main.driver.screen_covered = false;
        }
    }
}

bool tc_game_talk_prompt(const tc_game *g) {
    uint32_t i;
    if (!g->has_cast || !g->cast.main || g->phase != TC_GP_PLAY || g->speech.dialogue) return false;
    for (i = 0; i < g->cast.count; i++) {
        const tc_cast_actor *a = &g->cast.actors[i];
        if (!(a->entry->flags & TC_CAST_TALK) || a->talking || !a->ai->active) continue;
        if (tc_cast_talk_reach(&g->cast, a, g->cast.main->position)) return true;
    }
    return false;
}
