"""The cast: the level persos whose own AI the core runs (.ttlv CAST chunk; reader core/src/tc_level.c, runtime
core/src/tc_cast.c). docs/NOTES.md "The cast".

Every level perso with an AI model runs its scripts in the original. The port runs them too, except:
  - the player, the fix persos (Ed, the camera: their own code paths) and the families in EXCLUDED_FAMILIES (the
    cheat-code reader, whose effects the port does not model; the camera directors run since 2026-11-13). World (the level's game flow:
    the collect-N rewards, north's fall height) runs since 2026-11-04; the respawn after a death stays the port's;
  - the persos the converter already reduced to data: the skier's start (PROC 6 deactivates the fix Ed), the light
    persos (PROC 283; .ttlv LAIS), Totalski's obstacles (.ttai TRIG), and on the skier's levels and the Special
    Edition's the portals and level changers (.ttai PORT). Since 2026-11-13 the portals Ed takes (the arches, the zone
    teleports, sud0's walk-in passages: portal_ids) and the other level changers (level_changer_ids) run in the cast.

Per perso the std game's activity fields are exported as the snapshot holds them (GAM_00428070 / GAM_PersoFrame_0042b520):
+0x14 hit points, +0x15 their maximum, +0x17 "dead" (PROC 5 cannot wake it), +0x18 active, +0x20 1 = re-initialised
when PROC 257 takes it out, +0x2A run the mechanics, +0x2B play the animation without mechanics, +0x2C the squared
activation radius (-1: always; else the AI runs only while the main actor's origin is closer).

CAST: u16 main_actor (the player's perso id: level perso k + 1, as perso nodes; Special Edition persos: SE_ID_BASE +
  k + 1), u16 n_families, u16 n_cast,
  u16 main_alias (the fix Ed's id where another perso is the player: the skier; he stands for the main actor; 0 none),
  u16 n_main_zones, u16 world (the World keyword's perso id, 0 none),
  n_main_zones x a zone as below (the main actor's ZDD zones, in his axes: they move with him)
  u16 n_ghosts, u16 0, n_ghosts x { u16 perso id, u16 fix role (its place on the fix's perso list: 1 the camera, 2 the
      cheat-code reader; 0 a level perso), f32 position[3], u32 size, size bytes = its dsgvars as a .ttai
      writes them (ai.perso_dsg_block) }: the persos the scripts name that do not run (one shared copy each)
  n_families x {
    u16 n_states, u16 n_anims
    n_states x { i16 next (-1 none), u16 frames, u8 speed (frames per second, 0: 30), u8 flags (1: only the listed
                 transitions), u8 repeats, u8 0, u16 anim (index in this family's anims, 0xFFFF none),
                 u16 n_transitions, u16 n_prohibited, u16 n_sounds, n_transitions x { u16 target, u16 via },
                 n_prohibited x u16, n_sounds x { u16 frame, u16 global sound event, u8 first, u8 period, u16 0 } }
    n_anims x { u16 n_channels, u16 n_frames, f32 frames per second (the A3D's own; the AI's state clock picks the
                frame), n_frames x n_channels x f32[12] channel -> perso (row-major 3x4), n_frames x n_channels x u16
                object shown (0xFFFF none) } }
  n_cast x {
    u16 perso id, u16 PRSO index (0xFFFF: not drawn), u16 family, u16 sector (0xFFFF none),
    u16 initial state, u8 hit points, u8 max, u8 active, u8 dead, u8 mechanics, u8 animation, u8 init type
      (std game +0x20: 1 starts again when removed; 0-2 start again on a restart even when removed, 3 and 4 only if not),
    u8 flags (1: may force the main actor, every retail perso but KEPT_OFF_MAIN's; 2: a save point, SAVE_POINTS; 4: on the engine's
      always-awake list, 8: on its run-first list: LevelData.engine_lists; 16: a scene's actor, SCENE; 32: TABLES;
      64: a spawnable template, SPAWN, out until instanced),
    u16 flags2 (1: a portal or level changer the cast runs, MOVES_MAIN: portal_ids, level_changer_ids; 2: a camera
      director, DIRECTOR; 4: it has dynamics, DYNAMICS; 8: a camera, its starting mode << 12, CAMERA), f32 radius2 (raw
      +0x2C), f32 world[12] (row-major 3x4),
    u16 n_zones, u16 0, [n_zones > 0: f32 inverse world[12]], n_zones x { u16 k (1-based ZDD zone of COND_13(Me, k, ..)),
      u16 n_prims, n_prims x { u32 kind (7 sphere: a centre, b.x radius; 8 box: a min, b max), f32 a[3], f32 b[3] } },
    u32 size, size bytes = a .ttai SCPT body (ai.py; buttons index the main actor's), padded to 4,
    [flags & 32: u32 size, size bytes = the STRS body then the VECS body its scripts index, padded to 4] }
A cast perso's PRSO entry carries a part for every object its family's animations show: those its initial animation
does not use come after the others, with channel 0xFFFF (the baked loop never draws them).
"""
import struct

from . import ai, se_ed

# Since 2026-11-13 the camera directors (GenD_Cam) run: they pick the camera's shots (docs/CAMERA.md "The directors'
# shots"). 'Camera': the fix camera's family (carota's IVP_Cam_Fixe, a level perso of it, writes nothing);
# the Special Edition's camera persos are exported as cameras, flag TC_CAST2_CAMERA.
EXCLUDED_FAMILIES = {'Camera', 'gen_cheatCode', 'gen_arche'}
# The main actor and the cast (docs/ARCHITECTURE.md stage 5, 2026-11-19): every retail cast perso may force the player's
# behaviour or reflex (PROC 237 / 238), write his dsgvars, place him and take the main character (PROC 4), as in the
# exe. Until 2026-11-19 only allow-listed ones might (MAY_FORCE_MAIN by family, MAY_FORCE_MAIN_MODELS, the portals and
# level changers, and from 2026-11-17 those whose forces were all in SAFE_MAIN_FORCES): a force the port could not finish
# would strand Ed, so the others were kept off him, silently. 86 persos of 15 levels still were (the spies' and Suzys'
# talk reflex R21, pyramide's sarcophagus teleports' walk B75, the drawbridges and target games' B32, BigBoss's tower,
# the ski levels' mines and stalagmites crashing the skier, B9 ...). Now core/tests/forcecheck.c reports: every perso
# whose scripts force the player, Ed set beside it and pressing Action, must take him and let him go (or not take him);
# one that holds him is a failing line, a gap to port, not a silent block.
#
# What the old lists recorded, kept as reading notes (each perso's force read and probed):
# - the levers (sud_mecalevier) and popcorn machines (distrib: Super Ed); World's fall height (north: z < -105 -> B60)
#   and the collect-N reward (B41); cavedoc's grille (Super Ed holding Action works it, dsg58 = 1), the corn cob boss
#   and the robot FRB_RoboBne (hold B15 + R4, B103; beaten, the robot ends Super Ed and gives power 7 by B76's dsg58);
#   the tornados (they write Ed's dsg33 = 1 and dsg84 = their push, which his flight B45 -> B74 takes as a velocity
#   change); carota's steered platform (leg_PFnouri: Action forces B47, B48 steers by dsg13, B49 gets off); the ski
#   levels' flow (genski: the finish writes the skier's dsg35 / 36 / 40 and the fix Ed's dsg148 = 3); the holes of
#   nothingness (ZOR_LesTrousDeNeantCestBonMangezEn: B15, then B60's fall and B73's cover); cavedoc's last door
#   (BEM_DocPorteFin); LeCanyon's wings (YAS_EnleveAilePasSM, SDO_ActiveLesAiles: B67 -> B63, then R15 + B26).
# - Ed's behaviours that hand him back by themselves: the hold B15 + R4 with its release B103 (the signposts, the typo
#   and thermometer explainers, the puzzles), B41 (the extra hit point's cheer), B51 / B80 (a button; the head
#   scratch), his damage B1 (hurt), B101 (knocked back), B34 (pushed aside), B78 (caught by the armoured guards), the
#   chameleons' B31 / B33 (docs/ENGINE.md "The chameleons") and R0, his play reflex. Indices into the fix Ed's model
#   (NewEd), the same on every retail level he plays.
# Kept off the main actor (instance name: why). Each is a gap forcecheck found, waiting for its port.
KEPT_OFF_MAIN = {
    # marmite's magnet switch: Action forces his B47, B48 then holds it (his dsg3 = 1: Jump and Shoot steer the
    # magnet); leaning it to let go (his dsg13, then Action) does not take in the port yet: he would hold it for good
    # (castcheck 2026-11-02; forcecheck 2026-11-19: B48, state 189)
    'JET_SwAimant': 'leaning the magnet to let go is not ported',
}
# Port choice (user, 2026-11-17): the two thermometer explainers wait for Jump alone; every other text prompt of the
# game (the signposts, marmite's and cock01's typo spies) takes Jump, Action or Shoot. Their ButtonJustPressed(jump)
# becomes the same Or of the three at export (widen_prompt_buttons).
PROMPT_ANY_BUTTON = {'HEG_ExpliqueBonusThermo'}  # the model of sud0's YAS_ExpliqueBonusThermo, cavedoc's DAM_ExpliqueThermoRamasse
# The save points (DFM_Save: within their radius they show the "saved" text, PROC 118, and take themselves out): port
# choice, Ed comes back where he stood when the last one fired, after dying (core tc_ed_ai; flag 2).
SAVE_POINTS = {'DFM_Save'}
HANDLED_PROCS = {6, 7, 8, 29, 283}
# The Special Edition's persos run their own scripts too, on all its levels (since 2026-12-11; from 2026-11-05 the
# outro's and the items only), translated to retail's numbering (ai.se_translate), with what they say of SE Ed turned into
# the retail Ed's (se_ed.py; docs/SE.md "The level persos run"). PROC 6 is a plain DeactivatePerso there.
# The outro is a scene: its removals and deactivations take wherever Ed is (TC_CAST_SCENE, no removal guard: its relay of
# characters, each taking itself out after its turn), and nobody there forces or writes him.
SE_SCENES = {'outro'}
# Totalski: SE Ed skis by his own behaviours (B52, R24); here the skier takes over by place (se.mode_zones), so its
# persos run but do not touch the main actor, whose behaviours are not the ones se_ed.py numbers.
SE_HANDS_OFF = {'totalski'}
SE_HANDLED_PROCS = {7, 8, 29, 283}
SE_SAVE_MODELS = {'ARG_Sauvegarde', 'JOB_Sauvegarde', 'POC_POC'}  # genplainenord: Proc_SaveGame within dsg0, then out
SCENE = 16  # entry flag: core tc_level.h TC_CAST_SCENE
MOVES_MAIN = 1  # entry flags2 (the u16 after flags): a portal or level changer (portal_ids, level_changer_ids); core
                # TC_CAST2_MOVES_MAIN
DYNAMICS = 4  # entry flags2: it has dynamics (_has_dynamics): the engine moves and places it; core TC_CAST2_DYNAMICS
CAMERA = 8  # entry flags2: a camera of the level's own (camera_mode), with the mode it starts in << 12; core TC_CAST2_CAMERA
DIRECTOR = 2  # entry flags2: a camera director (GenD_Cam: it picks the camera's shots); core TC_CAST2_DIRECTOR
TALK = 128  # entry flag (TC_CAST_TALK): a hint scene's speaker: asleep until Ed talks to it
# The hint scenes (docs/ENGINE.md "Walkable scenes"): a level of one speaker who tells the scene's own Ed a hint, then hands
# over to the main level. Port: Ed walks in himself, so the speaker runs (its ChangeLevel is the way out), and the scene's
# Ed is left out altogether.
SCENE_SPEAKERS = {'PAT_BarmanAstuce', 'PAT_EspionSpynorth', 'PAT_Fou_Grille', 'PAT_Mammouth_Astuce', 'PAT_Pharmacien_Astuce',
                  'PAT_EspionJournal'}
SCENE_ED = 'PAT_Ed_Map_Astuce'
SPAWN = 64  # entry flag (TC_CAST_SPAWN): a spawnable template (LevelData.spawnables), out until META 11 instances it
TABLES = 32  # entry flag (TC_CAST_TABLES): its scripts' strings and constant vectors follow them (the STRS and VECS
             # bodies of a .ttai), which the cast had none of before 2026-11-05 (every string and vector read as nothing)


def portal_ids(d):
    """The portals the cast runs (since 2026-11-13; docs/PORTALS.md "The arches run themselves"): the perso ids of the
    portal records ai.portals() makes for the fix Ed (the arches, the zone teleports, sud0's walk-in passages), on the
    retail levels he plays. Their own scripts capture him, cover the screen and move him (PROC 8 / 27 / 29, ChangeLevel),
    so they may force him (flag 1); the .ttai still has their records (flag 2: the cast runs it) for the simple
    controller, which runs no cast. Not the skier's levels (Totalski, skymap: ski_portals, the skier's start and finish
    stand-ins) nor the Special Edition's (se.py)."""
    cached = getattr(d, '_cast_portal_ids', None)
    if cached is not None:
        return cached
    out = set()
    player = d.player()
    fix_ed = d.perso_in_fix[0][0] if d.perso_in_fix else None
    if not d.se and player and player == fix_ed:
        try:
            out = {g[3] for g in ai.portals(ai.AI(d, player), {})}
        except Exception:
            out = set()
    d._cast_portal_ids = out
    return out


# Persos that change level or move the player (PROC 7 / 8 / 29) left out where the rest run (level_changer_ids): the hint
# scenes' "press Start" (any of Jump, Action, Shoot covers and leaves: the port's scenes start the speaker on Action).
LEVEL_CHANGERS_LEFT_OUT = {'NBD_TestAppuisurlatoucheStart'}


def level_changer_ids(d):
    """The level changers the cast runs (since 2026-11-13, after the portals; the Special Edition's since 2026-12-11: the
    two Docs, Land's last scene): on the levels the fix Ed plays (as portal_ids), every perso whose scripts change level or move the player (PROC 7 / 8 / 29; ChangeLevel,
    ChangeMapAtPosition, the teleport), but not a light perso (PROC 283: LAIS), the skier's start (PROC 6 on the fix Ed),
    the scene's Ed, an excluded family or LEVEL_CHANGERS_LEFT_OUT: Land's sub-map passages and its falls to BigBoss,
    the canyon's retry, pyramide's teleporters, cavedoc's Doc (after the robot: back to sud0 before his house), sud0's
    Doc (the trainings), Transit's spies, BigBoss's end, the game over. They may force the player (flag 1): their
    effect on him is what they are for."""
    cached = getattr(d, '_cast_level_changer_ids', None)
    if cached is not None:
        return cached
    out = set()
    player = d.player()
    fix = {x[0] for x in d.perso_in_fix if x and x[0]}
    fix_ed = d.perso_in_fix[0][0] if d.perso_in_fix else None
    if d.se or (player and player == fix_ed):
        for k, p in enumerate(d.persos()):
            if p.loc == player or p.loc in fix or not d.lv.ptr(p.loc, 0xC):
                continue
            names = d.perso_names(p.loc)
            if names[0] in EXCLUDED_FAMILIES or names[1] in LEVEL_CHANGERS_LEFT_OUT or names[1] == SCENE_ED \
                    or names[1] in SCENE_SPEAKERS:
                continue
            try:
                a = ai.AI(d, p.loc)
            except Exception:
                continue
            if a.behaviours and _calls(a, {7, 8, 29}) and not _calls(a, {6, 283}, frozenset(fix)):
                out.add(k + 1)
    d._cast_level_changer_ids = out
    return out


def _calls(a, procs, fix=frozenset()):
    """Whether its scripts call one of procs. PROC 6 (DeactivatePerso) counts only when it deactivates a fix perso (the
    skier's start: PROC_6(fix Ed)); on Me or another level perso it is the perso's own logic (cavedoc's platforms that
    fall apart, BEM_PFQuiSeDesagrege: B3 deactivates itself), which was left out before 2026-11-05."""
    def hit(n):
        if n.type != 4 or n.param not in procs:
            return False
        if n.param != 6:
            return True
        c = n.children[0] if n.children else None
        return c is not None and c.type == 24 and getattr(c, 'ref', None) in fix

    def walk(ns):
        return any(hit(n) or walk(n.children) for n in ns)
    return any(walk(s) for b in a.behaviours for s in b.scripts + ([b.schedule] if b.schedule else []))


def camera_mode(d, loc):
    """The mode (+0x98) a level perso's own camera record starts with (perso +0x10 -> cine, +4 -> the record), or None for a
    perso that is no camera. Only the Special Edition's scripts give the view to one (PROC 161 ChangeCamera); Retail's
    (carota's IVP_Cam_Fixe) are what is left of them, and stay out of its cast."""
    if not d.se or d.perso_names(loc)[0] != 'Camera':
        return None
    cine = d.lv.ptr(loc, 0x10)
    record = d.lv.ptr(cine, 4) if cine else None
    return d.un('i', record, 0x98)[0] if record else None


def select(d):
    """[(perso location, perso id, AI)] in level perso order, and {reason: count} of the persos left out."""
    lv = d.lv
    handled = SE_HANDLED_PROCS if d.se else HANDLED_PROCS
    player = d.player()
    fix = {x[0] for x in d.perso_in_fix if x and x[0]}
    skipped = {}
    triggers, gates = set(), set()
    if player:
        try:
            pa = ai.AI(d, player)
            triggers = {names for *_, names in ai.proximity_triggers(pa)}
            gates = {g[3] for g in ai.portals(pa, {})}  # perso ids (k + 1)
        except Exception:
            pass
    out = []
    run_portals = portal_ids(d) | level_changer_ids(d)
    for k, p in enumerate(d.persos()):
        if p.loc == player or p.loc in fix or not lv.ptr(p.loc, 0xC):
            continue
        names = d.perso_names(p.loc)
        reason = None
        if k + 1 in run_portals:  # the portals run themselves (portal_ids)
            try:
                a = ai.AI(d, p.loc)
            except Exception:
                a = None
            if a is not None and a.behaviours:
                out.append((p.loc, k + 1, a))
                continue
        try:
            a = ai.AI(d, p.loc)
        except Exception:
            a, reason = None, 'unreadable'
        if a is not None and not a.behaviours:
            reason = 'no behaviours'
        elif a is not None and names[0] in EXCLUDED_FAMILIES and camera_mode(d, p.loc) is None:
            reason = names[0]
        elif a is not None and names[:3:2] in triggers:
            reason = 'trigger (TRIG)'
        elif a is not None and k + 1 in gates:
            reason = 'portal (PORT)'
        elif a is not None and names[1] not in SCENE_SPEAKERS and _calls(a, handled, frozenset(fix)):
            reason = 'portal / level / light (PORT, LAIS)'
        if reason:
            skipped[reason] = skipped.get(reason, 0) + 1
            continue
        out.append((p.loc, k + 1, a))
    ids = d.perso_ids()
    for t in d.spawnables():  # the templates the scripts instance (SPAWN: inactive and undrawn until then)
        try:
            a = ai.AI(d, t.loc)
        except Exception:
            continue
        if a.behaviours and t.anim and t.objects:
            out.append((t.loc, ids[t.loc], a))
    return out, skipped


def object_list(d, loc):
    p3d = d.lv.ptr(loc)
    fam = d.lv.ptr(p3d, 0x14) if p3d else None
    return (d.lv.ptr(p3d, 0xC) or d.lv.ptr(p3d, 0x10) or (d.lv.ptr(fam, 0x1C) if fam else None)) if p3d else None


def family_anims(d, states):
    """{state animation key: Anim} for the family's distinct A3Ds (level.state_anim_keys)."""
    keys = d.state_anim_keys(states)
    out = {}
    for k in sorted(set(keys) - {-1}):
        try:
            a = d.read_se_anim(d.lv.ptr(states[k], 0xC)) if d.se else d.read_a3d(d.lv.ptr(d.lv.ptr(states[k], 0xC), 0x28))
            if a:
                out[k] = a
        except (IndexError, struct.error) as e:
            d.warnings.append(f'cast anim of state {k}: {e}')
    return keys, out


def load_cast_objects(d, perso, anims):
    """Load every object the family's animations show into perso.objects (level.Perso)."""
    ol = object_list(d, perso.loc)
    if ol:
        d.load_objects(perso, ol, {o for a in anims.values() for t in a.objects for o in t if o is not None})


def _states_block(d, a, keys, anim_index, sound_at):
    """sound_at: (where a sound reference is, the address it holds) -> the core's event (_sound_resolver)."""
    size, counter = (16, 0xA) if d.se else (20, 0xB)  # an animation event; its counter's start and reload (se_sound.py)
    lv, out = d.lv, b''
    for i, s in enumerate(a.states):
        nxt = lv.ptr(s, 0x28)
        ar = lv.ptr(s, 0xC)
        n_frames, ar_speed = d.anim_ref_frames(ar) if ar else (0, 0)
        speed = d.un('B', s, 0x3B)[0] or ar_speed
        flags, repeats = d.un('B', s, 0x3C)[0], d.un('B', s, 0x3A)[0]
        trans, prohib = [], []
        e = lv.ptr(s, 0x10)
        while e and len(trans) < 512:
            tgt, via = lv.ptr(e, 0xC), lv.ptr(e, 0x10)
            if tgt in a.state_index and via in a.state_index:
                trans.append((a.state_index[tgt], a.state_index[via]))
            e = lv.ptr(e)
        e = lv.ptr(s, 0x1C)
        while e and len(prohib) < 512:
            tgt = lv.ptr(e, 0xC)
            if tgt in a.state_index:
                prohib.append(a.state_index[tgt])
            e = lv.ptr(e)
        sounds = []
        ev = lv.ptr(ar, 8) if ar else None
        n_ev = d.un('I', ar, 0xC)[0] if ev else 0
        for k in range(n_ev if n_ev < 256 else 0):  # as ai.export's SNDS
            typ, value, frame = d.un('2IH', ev, size * k)
            first, period = d.un('2B', ev, size * k + counter)
            snd = sound_at((ev[0], ev[1] + size * k + 4), value) if typ == 0 and value else None
            if typ == 2:  # the launch (ai.launch_row): rides with the sounds as LAUNCH_EVENT | channel index
                snd = ai.launch_row(d, ar, value)
            if snd is not None and frame <= n_frames:
                sounds.append((frame, snd, first, period))
        anim = anim_index.get(keys[i], 0xFFFF)
        out += struct.pack('<hHBBBBHHHH', a.state_index.get(nxt, -1), n_frames, speed, flags, repeats, 0, anim,
                           len(trans), len(prohib), len(sounds))
        out += b''.join(struct.pack('<HH', *t) for t in trans) + b''.join(struct.pack('<H', x) for x in prohib)
        out += b''.join(struct.pack('<2H2BH', *r, 0) for r in sorted(sounds))
    return out


def _sound_resolver(d):
    """What names a level's sound references: (location, the address held there) -> the core's event, or None."""
    from . import se_sound, sfx
    if d.se:
        at = se_sound.level_ids(d)
        return lambda loc, held: at(sfx.mem_address(loc), held)
    table = sfx.level_snd(d.lv.name)
    return lambda loc, held: sfx.sound_at(table, loc, held)


def _anim_block(a):
    poses = [a.pose(f) for f in range(a.n_frames)]
    return (struct.pack('<HHf', len(a.chans), len(poses), float(a.fps))
            + b''.join(struct.pack('<12f', *m) for pose in poses for _, m in pose)
            + b''.join(struct.pack('<H', 0xFFFF if o is None else o) for pose in poses for o, _ in pose))


PORT_FREEZE = 0x8101  # a procedure number of the port's own (core tc_ai.c TC_AI_PROC_FREEZE): the target stays, a prop


def freeze_story_removals(a):
    """Port choice (user, 2026-11-02: "keep them around, even if just as temporary props"): a RemovePerso (PROC 257) under
    an If on a GlobalFlag (COND 90) or a save value (FUNC 93) is a story check (Doc and Suzy leave when flag 7, the port's
    all-on abilities, says Doc is rescued): it becomes PORT_FREEZE. Returns how many were rewritten."""
    count = 0

    def gated(cond):
        return any((x.type == 1 and x.param == 90) or (x.type == 3 and x.param == 93) for x in ai.walk_nodes([cond]))

    def walk(ns):
        nonlocal count
        for i, n in enumerate(ns):
            if n.type == 0 and n.param == 0 and n.children and gated(n.children[0]):
                for b in ns[i + 1:i + 3]:  # its Then and Else
                    if b.type == 0 and b.param in (1, 2):
                        for x in ai.walk_nodes([b]):
                            if x.type == 4 and x.param == 257:
                                x.param = PORT_FREEZE
                                count += 1
            walk(n.children)
    for b in a.behaviours:
        for sc in b.scripts + ([b.schedule] if b.schedule else []):
            walk(sc)
    return count


def _wait_then_check(a, behaviour):
    """cock01's SLY_CamOriente_SalleGardeArmure, B1 (the armour room's opening shot), ends: ... dsg39 := 255;
    If (guard.dsg12 == 1 And InBehaviour(Ed, his B102)) Then ForceBehaviour(Ed, his B103); Wait(100); dsg0 := 0;
    ChangeBehaviour(B0). The guard (SDO_GNPSauve) frees Ed after its line only if this camera is NOT in B1, and sets
    dsg12 when its line is done. A line dismissed between the camera's check and its B0 (100 ms, + the guard's tick:
    8 frames at 60, 13.42..13.53 s into the level) is freed by neither: Ed stays in his B102 for good (the user's
    recording 2026-11-19_201356). The scripts' own race, in the exe too. The fix: the Wait(100) before the check, so
    the check and the B0 are one tick: whoever comes second frees him. Returns how many were rewritten."""
    b = next((x for x in a.behaviours if not x.reflex and x.index == behaviour), None)
    count = 0

    def walk(ns):
        nonlocal count
        for i in range(len(ns) - 2):
            cond, then, wait = ns[i], ns[i + 1], ns[i + 2]
            if cond.type == 0 and cond.param == 0 and then.type == 0 and then.param == 1 and wait.type == 5 \
                    and wait.param == 29 and len(wait.children) == 1 and wait.children[0].type == 12 \
                    and wait.children[0].param == 100 \
                    and any(x.type == 1 and x.param == 56 for x in ai.walk_nodes(cond.children)) \
                    and any(x.type == 4 and x.param == 237 for x in ai.walk_nodes(then.children)):
                ns[i], ns[i + 1], ns[i + 2] = wait, cond, then  # siblings: their depths stay
                count += 1
                return
        for n in ns:
            walk(n.children)
    if b and b.schedule:
        walk(b.schedule)
    return count


# Workarounds in the levels' scripts for races the port runs into (port choice, for playability; not shown to happen in
# the exe: each stays until the port's real difference is found, docs/ENGINE.md "Speech"): (level, instance)
# -> (fix, its argument). Each checks the exact shape it rewrites and the export fails if it finds none, so a fix never
# lands on data it was not written for.
SCRIPT_FIXES = {
    ('cock01', 'SLY_CamOriente_SalleGardeArmure'): (_wait_then_check, 1),
}


def _forces_on(a, main_loc):
    """{behaviour location} the perso's ForceBehaviour / ForceReflex (PROC 237 / 238) hand the main actor: those naming
    him by the MainActor keyword (KW 5) or by his perso node (his location). The cast listing shows them."""
    out = set()
    for n in a.nodes():
        c = n.children
        if n.type == 4 and n.param in (237, 238) and len(c) == 2 and c[1].type == 32 and c[1].ref is not None:
            who = c[0]
            if (who.type == 0 and who.param == 5) or (who.type == 24 and who.ref == main_loc):
                out.add(c[1].ref)
    return out


def widen_prompt_buttons(a, main_ai):
    """PROMPT_ANY_BUTTON: each ButtonJustPressed (COND 10) of the main actor's jump button becomes Or(Or(jump, action),
    shoot), as the other prompts' scripts are written. Returns how many were rewritten."""
    refs = {}
    for n in main_ai.nodes():
        if n.type == 14 and n.ref is not None:
            name = ai.label(main_ai, n, {})
            for k in ('jump', 'action', 'shoot'):  # the lowest definition of each: the ones the signposts name
                if name == f'btn({k})' and (k not in refs or n.ref[1] < refs[k].ref[1]):
                    refs[k] = n
    if len(refs) < 3:
        return 0
    count = 0

    def pressed(k, depth):
        b = refs[k]
        return ai.Node(1, 10, depth, None, [ai.Node(14, b.param, depth + 1, b.ref, [], b.loc)])

    def walk(ns):
        nonlocal count
        for i, n in enumerate(ns):
            c = n.children
            if n.type == 1 and n.param == 10 and len(c) == 1 and c[0].type == 14 and c[0].ref is not None \
                    and c[0].ref[1] == refs['jump'].ref[1]:
                d = n.depth
                ns[i] = ai.Node(1, 1, d, None, [ai.Node(1, 1, d + 1, None, [pressed('jump', d + 2), pressed('action', d + 2)]),
                                                pressed('shoot', d + 1)])
                count += 1
            else:
                walk(c)
    for b in a.behaviours:
        for sc in b.scripts + ([b.schedule] if b.schedule else []):
            walk(sc)
    return count


def named_zones(cast):
    """{perso location: {k}}: the ZDD zones the cast's scripts test by naming their perso (COND_13(perso, k, ...)), its
    own scripts included: Totalski's start gate PAT_DEPARTESSAI names itself, not Me, and without its zone the race's
    clock never started."""
    out = {}
    for _, _, a in cast:
        for b in a.behaviours:
            for sc in b.scripts + ([b.schedule] if b.schedule else []):
                for n in ai.walk_nodes(sc):
                    c = n.children
                    if n.type == 1 and n.param == 13 and len(c) == 3 and c[0].type == 24 and c[0].ref and c[1].type == 12:
                        out.setdefault(c[0].ref, set()).add(c[1].param)
                    if n.type == 1 and n.param == 15 and len(c) == 2 and c[0].type == 24 and c[0].ref:
                        out.setdefault(c[0].ref, set()).add(ALL_ZONES)
    return out


ALL_ZONES = 0  # in named_zones' sets: COND 15 names the perso, so every ZDD zone of it counts
# Port choice: these models' COND 15 zones are not exported yet (their test stays false, as before 2026-11-14). sud0's
# catapult (doc_tapet): Ed on it 1 s -> it holds him, sets a fixed camera shot, starts Doc's tank and the inventory, then
# launches him (his B56: a (0, -20, 20) kick, the cover, B59). Never run or checked in the port; with its zone alone it
# would do the camera and the others and never launch him (its forces on him are not allowed): to look at as a whole.
ZONES_HELD = {'IVP_la_catapultapette_du_doc'}


def zones(d, loc, a, named=(), all_zones=True):
    """The ZDD zones its scripts test with COND_13(Me, k, ...) or PROC_80(list, k) (1-based k), every one when they test COND 15(Me, ..)
    (Cond_CollidePersoAllZDDWithPersoAllZDD, GAM_AnyZoneHolds_004202c0: any of its zones; the tornados' push, marmite's
    pressure plates, pyramide's breaking platforms; not with all_zones False: ZONES_HELD), and those the cast names it by (named: named_zones()[loc]): [(k,
    primitives)] (ai.zdd_zone: spheres and boxes in the perso's axes; triangle zones are left out)."""
    ks = set(named)
    for b in a.behaviours:
        for sc in b.scripts + ([b.schedule] if b.schedule else []):
            for n in ai.walk_nodes(sc):
                c = n.children
                if n.type == 1 and n.param == 13 and len(c) == 3 and c[0].type == 0 and c[0].param == 4 and c[1].type == 12:
                    ks.add(c[1].param)
                if n.type == 1 and n.param == 15 and len(c) == 2 and c[0].type == 0 and c[0].param == 4:
                    ks.add(ALL_ZONES)
                if n.type == 4 and n.param == 80 and len(c) == 2 and c[1].type == 12:
                    ks.add(c[1].param)
    if ALL_ZONES in ks:
        ks.discard(ALL_ZONES)
        if all_zones:
            ks.update(k for k in range(1, 9) if ai.zdd_zone(d, loc, k - 1))
    out = []
    for k in sorted(ks):
        prims = ai.zdd_zone(d, loc, k - 1) if k >= 1 else None
        if prims:
            out.append((k, prims[:8]))
    return out


# The Special Edition's persos are numbered from here (cast.chunk): the borrowed retail Ed's .ttai names persos in his
# donor level's numbering (2 = the camera, ...), and the two share the core's id space (tc_cast find). SE Ed's own
# references go to the main actor.
SE_ID_BASE = 0x2000


def se_numbers(d, retail_ed=None):
    """{perso location: id} of a Special Edition level: SE_ID_BASE + k + 1, the spawnables after the level's persos; what
    the retail Ed's scripts generate (his bee, his splash) has the id they name it by (retail_ed: se_ed.RetailEd)."""
    persos = d.persos()
    out = {p.loc: SE_ID_BASE + k + 1 for k, p in enumerate(persos)}
    generated = retail_ed.generated if retail_ed else {}
    for j, t in enumerate(d.spawnables()):
        out[t.loc] = generated.get(d.perso_names(t.loc)[2], SE_ID_BASE + len(persos) + 1 + j)
    return out


def chunk(d, cast, prso_index, family_cache, donor_head=None, retail_ed=None):
    """The CAST chunk's body, and a listing (lines). cast: select()'s list; prso_index: {perso location: PRSO index};
    family_cache: {family location: (keys, anims)} as load_cast_objects used them. donor_head: the first 8 bytes of a
    donor's CAST (se.donor_cast: the skier's main actor and alias, in the donor's numbering) for an SE level, retail_ed
    the Ed it borrows (se_ed.RetailEd)."""
    lv = d.lv
    behaviours = {}
    player = d.player()
    for owner in [player] + [loc for loc, _, _ in cast]:
        if not owner:
            continue
        try:
            o = ai.AI(d, owner)
        except Exception:
            continue
        for ref, name in o.beh_names.items():
            behaviours.setdefault(ref, int(name[1:]) | (0x10000 if name[0] == 'R' else 0))
    sound_at = _sound_resolver(d)
    persos = d.persos()
    spawn_locs = {t.loc for t in d.spawnables()}
    by_loc = {p.loc: p for p in persos + d.spawnables()}
    idx_of = se_numbers(d, retail_ed) if d.se else dict(d.perso_ids())
    # the SE: the retail donor Ed stands in SE Ed's place, whose behaviours, dsgvars and buttons become his (se_ed.py);
    # SE Ed's references are the main actor's: his own number, or the donor's (the skier's) with donor_head
    main_loc = d.perso_in_fix[0][0] if d.se and d.perso_in_fix else player
    main = idx_of.get(main_loc, 0)
    donor_alias = 0
    if d.se and donor_head:
        main, _, _, donor_alias = struct.unpack_from('<4H', donor_head)
    if d.se and main_loc:
        idx_of[main_loc] = main
    reader = None
    if retail_ed and d.lv.name.lower() not in SE_SCENES | SE_HANDS_OFF:
        reader = se_ed.Reader(d, retail_ed)
        behaviours.update(reader.behaviours)
    # the World keyword's perso: the engine's world perso (gpt -> 0x8c1744, LevelData.engine_lists), else the level's
    # World family perso
    world_loc = d.engine_lists()[2]
    world_id = idx_of.get(world_loc) or next((idx_of[p.loc] for p in persos if d.perso_names(p.loc)[0] == 'World'), 0)
    main_ai = ai.AI(d, player) if player else None
    main_buttons = ai.button_order(main_ai) if main_ai else {}
    # PROMPT_ANY_BUTTON: on the retail levels the fix Ed plays
    fix_ed_plays = not d.se and player is not None and bool(d.perso_in_fix) and player == d.perso_in_fix[0][0]
    main_names = dict(main_ai.beh_names) if main_ai and not d.se else {}  # the listing's "forces main" (his B / R names)
    zones_named = named_zones(cast)
    families, fam_blocks, entries, listing = {}, [], [], []
    cards, fam_cards = {}, []  # CMCS: the ID cards of the families' states (cast mechanics, core tc_cast_mec.c)
    fam_roots = []  # CMCS: each family's root motion (roots_block: its animations')
    sets, entry_sets = {}, []  # CMCS: the collide sets (collide_block: each perso's own), and each entry's
    always, first, _ = d.engine_lists()
    always, first = set(always), set(first)

    for loc, _, a in cast:
        pid = idx_of[loc]
        p3d = lv.ptr(loc)
        fam = lv.ptr(p3d, 0x14) if p3d else None
        if fam not in families:
            keys, anims = family_cache.get(fam) or family_anims(d, a.states)
            anim_index = {k: i for i, k in enumerate(sorted(anims))}
            fam_blocks.append(struct.pack('<HH', len(a.states), len(anims)) + _states_block(d, a, keys, anim_index, sound_at)
                              + b''.join(_anim_block(anims[k]) for k in sorted(anims)))
            families[fam] = len(families)
            row = []
            for st in a.states:  # State +0x30, as ai.export's STAT rows
                c = lv.ptr(st, 0x30)
                row.append(cards.setdefault(c, len(cards)) if d.mechanics_card(c) else 0xFFFF)
            fam_cards.append(row)
            fam_roots.append(roots_block(d, a.states, keys))
        cb = collide_block(d, loc, len(a.states))  # its own (2026-11-19: no perso stands for its family's)
        entry_sets.append(sets.setdefault(cb, len(sets)))
        frozen = freeze_story_removals(a)
        names = d.perso_names(loc)
        if fix_ed_plays and names[1] in PROMPT_ANY_BUTTON:
            widen_prompt_buttons(a, main_ai)
        fix = SCRIPT_FIXES.get((d.lv.name.lower(), names[2])) if not d.se else None
        if fix and not fix[0](a, fix[1]):
            raise ValueError(f'{d.lv.name}: script fix {fix[0].__name__} found nothing to rewrite in {names[2]}')
        for n in a.nodes():  # the level's own sounds (sfx.level_snd): resolved here, by the node's address
            if n.type == 34 and n.loc:
                n.event = sound_at(n.loc, n.param)
        if reader:
            main_buttons = reader.buttons(a)
            reader.translate(a)
        body, unresolved, tables = ai.export(a, None, behaviours, main_buttons, tables=True, perso_ids=idx_of)
        sg = lv.ptr(loc, 4)
        hp, hp_max, _, dead, active = d.un('5B', sg, 0x14) if sg else (0, 0, 0, 0, 1)
        init_type = d.un('I', sg, 0x20)[0] if sg else 0
        mech, anim, radius2 = d.un('2Bf', sg, 0x2A) if sg else (0, 1, -1.0)
        if d.se:  # the SE's std game ends before +0x2A (+0x28 = 6, then pointers): no activation radius nor these flags
            # (retail added them with SetActivity, PROC 17-22: docs/SE.md); every retail perso of the same name starts
            # with both on and no radius. The outro's stand where its scripts put them (as before 2026-12-11).
            mech, anim, radius2 = int(d.lv.name.lower() not in SE_SCENES), 1, -1.0
        # the state the baked loop shows (level.read_perso): Perso3dData +0, else +4 (the playing one)
        init_state = a.state_index.get(lv.ptr(p3d, 0) or lv.ptr(p3d, 4), 0) if p3d else 0
        sector = d.perso_sector(loc)
        world = by_loc[loc].world
        names = d.perso_names(loc)
        flags = 0 if names[2] in KEPT_OFF_MAIN else 1  # it may force the main actor (KEPT_OFF_MAIN)
        forced = _forces_on(a, player) if player and not d.se else set()
        if names[1] in SCENE_SPEAKERS:
            flags |= TALK
        if d.se:
            flags = SCENE if d.lv.name.lower() in SE_SCENES else flags if reader else 0
            if names[1] in SE_SAVE_MODELS and not flags & SCENE:  # as retail's DFM_Save
                flags |= 2
        if names[0] in SAVE_POINTS:
            flags |= 2
        if loc in always:
            flags |= 4  # the engine's always-awake list (LevelData.engine_lists)
        if loc in first:
            flags |= 8  # its run-first list
        if loc in spawn_locs:
            flags |= SPAWN
        flags |= TABLES
        zs = zones(d, loc, a, zones_named.get(loc, ()), names[1] not in ZONES_HELD)
        zone_block = struct.pack('<HH', len(zs), 0)
        if zs:
            zone_block += struct.pack('<12f', *ai.mat_inverse(world))
            for k, prims in zs:
                zone_block += struct.pack('<HH', k, len(prims)) + b''.join(struct.pack('<I3f3f', t, *x, *y) for t, x, y in prims)
        entries.append(struct.pack('<5H6B2BHf12f', pid, prso_index.get(loc, 0xFFFF), families[fam],
                                   0xFFFF if sector is None else sector, init_state, hp, hp_max, active, dead, mech,
                                   anim, init_type & 0xFF, flags, (MOVES_MAIN if pid in portal_ids(d) | level_changer_ids(d) else 0) |
                                   (DIRECTOR if names[0] == 'GenD_Cam' else 0) | (DYNAMICS if _has_dynamics(d, loc) else 0) |
                                   (0 if camera_mode(d, loc) is None else CAMERA | (camera_mode(d, loc) & 15) << 12),
                                   radius2, *world)
                       + zone_block + struct.pack('<I', len(body)) + body + b'\0' * (-len(body) % 4)
                       + struct.pack('<I', len(tables)) + tables + b'\0' * (-len(tables) % 4))
        listing.append(f'{pid:5d} {names[0]:24s} {names[2]:32s} family {families[fam]:3d} states {len(a.states):3d} '
                       f'prso {prso_index.get(loc, -1):4d} sector {sector} active {active} mech {mech} anim {anim} '
                       f'r2 {radius2:g}' + (' always' if flags & 4 else '') + (' first' if flags & 8 else '')
                       + (f' story removals kept {frozen}' if frozen else '')
                       + (' forces main ' + ' '.join(sorted({main_names.get(r, '?') for r in forced})) if forced else '')
                       + (' KEPT OFF MAIN' if not flags & 1 and not d.se else '')
                       + (f' unresolved {unresolved}' if unresolved else ''))
    # the main actor's own ZDD zones (spheres, boxes), for the cast's COND_13(Ed, k, Me): the machine in front of Ed
    zones_of = player or (main_loc if reader else None)  # SE Ed's own: zone 1, the one SE scripts test, is retail's
    main_zones = [(k, z[:8]) for k, z in ((k, ai.zdd_zone(d, zones_of, k - 1)) for k in range(1, 9)) if z] if zones_of else []
    zblock = struct.pack('<HH', len(main_zones), world_id) + b''.join(
        struct.pack('<HH', k, len(z)) + b''.join(struct.pack('<I3f3f', t, *x, *y) for t, x, y in z) for k, z in main_zones)
    # the persos the cast's scripts name that do not run (World, the camera, the excluded ones): one shared copy of their
    # dsgvars each, so what one script writes there the others read (cavedoc's HEG_Inventaire counts its jingle into
    # World's dsg26: without the copy the write was lost and the jingle replayed every few ticks)
    # where another perso is the player (the skier), the fix Ed stands for him: Counter34(fix Ed) is the main
    # character's hit points (FUNC_Counter34Etc_0049ad30, the global table): an alias of the main actor, not a ghost
    fix_ed = d.perso_in_fix[0][0] if d.perso_in_fix else None
    alias = donor_alias if d.se else idx_of.get(fix_ed, 0) if fix_ed and fix_ed != player else 0
    # ... whose dsgvars are still his own (Totalski's race: dsg148 / 149 / 150): retail writes his ghost too (core
    # tc_ai.h alias_dsg); the Special Edition's donor numbering keeps the old way
    running = {idx_of[loc] for loc, _, _ in cast} | {main} | ({alias} if d.se else set())
    named = set()
    for _, _, a in cast:
        for n in a.nodes():
            if n.type == 24 and n.ref in idx_of:
                named.add(idx_of[n.ref])
    ghosts = sorted(named - running)
    loc_of = {v: k for k, v in idx_of.items() if k in by_loc}
    # (the SE's camera: where the port's is, and none of its dsgvars are the retail camera's. The outro's as it was)
    fix_locs = [x[0] for x in d.perso_in_fix] if not d.se or reader else []
    gblock = struct.pack('<HH', len(ghosts), 0)
    for gid in ghosts:
        loc = loc_of[gid]
        dsg, _ = ai.perso_dsg_block(d, loc, idx_of)
        w = by_loc[loc].world
        role = fix_locs.index(loc) if loc in fix_locs[1:] else 0  # its place on the fix's list (core: fix_role)
        gblock += struct.pack('<HH3fI', gid, role, w[3], w[7], w[11], len(dsg)) + dsg
    head = struct.pack('<4H', main, len(fam_blocks), len(entries), alias) + zblock + gblock
    rows = []  # CMCS: each entry's collide set and its family's index (std game +0: what T22 nodes hold)
    for (loc, _, _), k in zip(cast, entry_sets):
        sg = lv.ptr(loc, 4)
        rows.append((k, d.un('I', sg)[0] & 0xFFFF if sg else 0xFFFF))
    if reader and reader.left_out:
        listing.append('SE Ed, no retail counterpart (se_ed.py), uses left out: '
                       + ', '.join(f'{k} x{n}' for k, n in reader.left_out.most_common()))
    return (head + b''.join(fam_blocks) + b''.join(entries), listing,
            mech_chunk(d, cards, fam_cards, fam_roots, list(sets), rows), probes_chunk(d, cast, idx_of))


def roots_block(d, states, keys):
    """A family's root motion (CMCS; the walkers of core tc_cast_mec.c): its animations', so its family's, as Ed's .ttai
    BODY (ai.py): u32 n_rows, n_rows x f32[3] (each A3D frame's own vector, units per animation frame in its axes),
    n_states x { u32 first row, u16 n_rows, u16 0 }. The Special Edition's too since 2026-11-22 (its frame +8 vector:
    ai.root_motion)."""
    roots = ai.root_motion(d, states, keys)
    rows, index = [], []
    for k in keys:
        r = roots.get(k, [])
        index.append((len(rows), len(r)))
        rows += r
    return (struct.pack('<I', len(rows)) + b''.join(struct.pack('<3f', *r) for r in rows)
            + b''.join(struct.pack('<IHH', first, cnt, 0) for first, cnt in index))


def collide_block(d, perso, n_states):
    """A perso's collide set (perso +0x14), all of it the perso's own (2026-11-19, docs/ARCHITECTURE.md stage 4: until
    2026-11-18 a cast family's first perso stood for all of it; sud0's tomato family took ZOR_CoulisDeTomate's none, so
    no tomato could be hit or hurt Ed): f32 radius (+0x36 set: one sphere at its origin of +0x30 x 0.5, DAT_004d2928,
    as MEC_SweepSphere_0043d480 sweeps it, in every state; 0 a point; -1 none: its ZDM bodies), u8 priority (+0x34),
    u8 meets persos (+0x35), u16 n_states, n_states x u16 body (0xFFFF none), u16 n_bodies, u16 0, n_bodies x { u16 n,
    u16 0, n x { f32 centre[3], f32 radius, u16 collide flags, u16 element type (7 sphere, 5 point), f32 rebound,
    f32 grip } } (ai.zdm_sets: its ZDM zones active per state; with +0x36, the one sphere), then ai.zde_block (its ZDE
    zones and their activation per state). Until 2026-11-19 the ZDM bodies were its family's, from a perso of it that
    had them: 40 cast persos of 13 retail levels walked on another's body (most have none of their own: pyramide's
    bonuses, carota's bean teeth, cock01's gears, sud0's generated mushrooms). The Special Edition's collide sets
    (2026-11-22, docs/ARCHITECTURE.md §5 step 1): the same lists and zones, its own tail (level.collide_tail: no
    single sphere)."""
    cs = d.lv.ptr(perso, 0x14)
    if cs:
        diameter, prio, meets, single, _ = d.collide_tail(cs)
        out = struct.pack('<f2B', max(diameter, 0.0) * 0.5 if single else -1.0, prio, 1 if meets else 0)
    else:
        out = struct.pack('<f2B', -1.0, 0, 0)
    bodies, per_state = ai.zdm_sets(d, perso, n_states)
    out += struct.pack(f'<H{n_states}H', n_states, *per_state) + struct.pack('<HH', len(bodies), 0)
    return out + b''.join(_body_block(zs) for zs in bodies) + ai.zde_block(d, perso, n_states)


def _body_block(zs):
    return struct.pack('<HH', len(zs), 0) + b''.join(struct.pack('<4f2H2f', *z[:4], z[4], z[5], z[6], z[7]) for z in zs)


PROBE = 30  # COND 30, CollideMovingZDM(zone, offset)


def probes_chunk(d, cast, idx_of):
    """CPRB: the whole ZDM lists of the persos whose scripts ask COND 30 (core tc_cast_mec.c tc_cast_probe): u16 n_sets,
    u16 0, n_sets x { u16 n_zones, u16 0, n_zones x { u16 n, u16 0, n parts as collide_block's bodies } }, u16 n_persos,
    u16 0, n_persos x { u16 perso id, u16 set }. None where nobody asks (every retail level)."""
    sets, rows = {}, []
    for loc, _, a in cast:
        if any(n.type == 1 and n.param == PROBE for n in a.nodes()):
            zones = ai.zdm_zones(d, d.lv.ptr(loc, 0x14))
            block = struct.pack('<HH', len(zones), 0) + b''.join(_body_block(zs) for zs in zones)
            rows.append((idx_of[loc], sets.setdefault(block, len(sets))))
    if not rows:
        return None
    return (struct.pack('<HH', len(sets), 0) + b''.join(sets) + struct.pack('<HH', len(rows), 0)
            + b''.join(struct.pack('<HH', *r) for r in rows))


def _has_dynamics(d, loc):
    """The perso has dynamics (Perso +8, its first pointer): without, GAM_MecFrame_0042b2b0 runs no mechanics for it and
    SetPositionFrom does not move it, whatever ID cards its family's states hold (a family is shared: north's grille,
    hives and fires have none, like carota's springs). The Special Edition's +8 is the record itself (three byte flags,
    then what Ed's holds), null for its arches, generators and save points."""
    dynam = d.lv.ptr(loc, 8)
    return bool(dynam and (d.se or d.lv.ptr(dynam)))


def mech_chunk(d, cards, fam_cards, roots=(), sets=(), rows=()):
    """CMCS (the cast's mechanics and collide sets; core tc_cast_mec.c, docs/ENGINE.md "Moving collision, read"; until
    2026-11-19 CMEC, whose bodies and zones were per family): u16 n_cards, u16 n_families (= CAST's), n_cards x { u32
    type (0-12), u32 n_words, n_words x u32 (the card after its type word, raw: as the .ttai CARD chunk) }, n_families x
    { u16 n_states, n_states x u16 card (0xFFFF none) }, then what is the families' (their states, cards and
    animations), and what is each perso's (its collide set):
    u16 n_families (= CAST's; 0: none), u16 0, n_families x roots_block,
    u16 n_sets, u16 0, n_sets x collide_block (the distinct ones: persos sharing a collide set share its block),
    u16 n_entries (= CAST's), u16 0, n_entries x { u16 collide set (0xFFFF none), u16 family index (std game +0: what
    T22 nodes hold; 0xFFFF none) }."""
    out = struct.pack('<HH', len(cards), len(fam_cards))
    for c in cards:
        t, words = d.mechanics_card(c)
        out += struct.pack(f'<II{len(words)}I', t, len(words), *words)
    for row in fam_cards:
        out += struct.pack(f'<H{len(row)}H', len(row), *row)
    out += struct.pack('<HH', len(roots), 0) + b''.join(roots)
    out += struct.pack('<HH', len(sets), 0) + b''.join(sets)
    out += struct.pack('<HH', len(rows), 0) + b''.join(struct.pack('<HH', k, f) for k, f in rows)
    return out
