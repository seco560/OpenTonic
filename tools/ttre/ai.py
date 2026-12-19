"""Tonic Trouble AI scripts: read a perso's behaviours and print them as indented trees.

Layout (see docs/NOTES.md "AI scripts"): perso +0xC brain -> +0 mind -> +0 AI model = {ptr normal behaviour list,
ptr reflex list, ptr dsgVar defs, ...}; list = {ptr array, u32 n}; behaviour = 12 bytes {ptr scripts (ptr[n] -> nodes),
ptr schedule (null, or ptr -> {ptr nodes}), u32 n_scripts}; script = 8-byte nodes {u32 param, u8, u8, u8 depth, u8 type} in
pre-order (a node's children follow it with depth + 1); depth 0 ends the script.

Primitive names are placeholders (COND_12, PROC_200, ...) until the exe's tables are decoded; tools/exe/ai_names.tsv
(optional, "<kind><TAB><index><TAB><name>") overrides them.
"""
import collections
import os
import math
import struct
import zlib
from dataclasses import dataclass, field

from . import chunks

NODE_TYPES = {
    0: 'KEYWORD', 1: 'COND', 2: 'OP', 3: 'FUNC', 4: 'PROC', 5: 'META', 9: 'FIELD', 11: 'DSGVAR', 12: 'INT',
    13: 'REAL', 14: 'BUTTON', 16: 'VECTOR', 17: 'MASK', 20: 'STRING', 24: 'PERSO', 25: 'REF25', 30: 'T30',
    31: 'REF31', 32: 'BEHAVIOUR', 33: 'CHANNEL', 34: 'T34', 37: 'REF37',
}
KINDS = {0: 'KW', 1: 'COND', 2: 'OP', 3: 'FUNC', 4: 'PROC', 5: 'META', 9: 'FIELD'}  # indexed primitives


@dataclass
class Node:
    type: int
    param: int
    depth: int
    ref: tuple = None  # resolved pointer target (sna, offset), if the param is a relocated pointer
    children: list = field(default_factory=list)
    loc: tuple = None  # where the node is (sna, offset): the .snd tables name sound references by address
    event: int = None  # T34: the core's sound event, when the converter resolved it (cast.py: the level's own sounds)


def walk_nodes(nodes):
    """Every node of these trees, depth first."""
    for n in nodes:
        yield n
        yield from walk_nodes(n.children)


@dataclass
class Behaviour:
    index: int
    reflex: bool
    scripts: list            # [Node roots per script]
    schedule: list = None    # roots of the schedule script, or None


def load_names(path='tools/exe/ai_names.tsv', se_path='tools/exe/se_ai_map.tsv'):
    """(kind, retail index) -> name: this project's (ai_names.tsv), else the Special Edition exe's own script name for
    that primitive (se_ai_map.tsv, tools/exe/se_names.py; e.g. Proc_SkiTurnLeft). A project name marked as a guess
    ("Overhang?") gives way to an SE name matched by code (confidence code / code+order: Cond_CollideWithAttic)."""
    names, sure = {}, set()
    if os.path.exists(se_path):
        for line in open(se_path, encoding='utf-8'):
            f = line.rstrip('\n').split('\t')
            if len(f) >= 7 and not line.startswith('#') and f[1].isdigit() and f[3]:
                names[(f[0], int(f[1]))] = f[3]
                if f[6] in ('code', 'code+order', 'read'):
                    sure.add((f[0], int(f[1])))
    if os.path.exists(path):
        for line in open(path, encoding='utf-8'):
            if line.strip() and not line.startswith('#'):
                kind, idx, name = line.rstrip('\n').split('\t')[:3]
                if not (name.endswith('?') and (kind, int(idx)) in sure):
                    names[(kind, int(idx))] = name
    return names


class AI:
    def __init__(self, data, perso):
        """data: level.LevelData; perso: the perso's location (e.g. data.perso_in_fix[0][0] for Ed)."""
        self.d, self.lv, self.perso = data, data.lv, perso
        lv = self.lv
        brain = lv.ptr(perso, 0xC)
        mind = lv.ptr(brain) if brain else None
        self.model = lv.ptr(mind) if mind else None
        p3d = lv.ptr(perso)
        fam = lv.ptr(p3d, 0x14) if p3d else None
        self.states = data.family_states(fam) if fam else []
        self.state_index = {s: i for i, s in enumerate(self.states)}
        self.behaviours = []
        self.beh_names = {}  # behaviour location -> 'B<k>' / 'R<k>' (listing labels)
        self.buttons = None  # Buttons, built from the first button node the listing meets
        for off, reflex in ((0, False), (4, True)):
            lst = lv.ptr(self.model, off) if self.model else None
            arr = lv.ptr(lst) if lst else None
            n = data.un('I', lst, 4)[0] if lst else 0
            for i in range(n if arr else 0):
                self.beh_names[(arr[0], arr[1] + 12 * i)] = f'{"R" if reflex else "B"}{i}'
                sc, sched = lv.ptr(arr, 12 * i), lv.ptr(arr, 12 * i + 4)
                ns = data.un('I', arr, 12 * i + 8)[0]
                scripts = [self.script(lv.ptr(sc, 4 * k)) for k in range(ns if sc else 0)]
                sched = lv.ptr(sched) if sched else None  # schedule: ptr -> {ptr nodes}
                self.behaviours.append(Behaviour(i, reflex, scripts, self.script(sched) if sched else None))

    def start_behaviour(self):
        """The normal behaviour the perso starts in (mind +4 -> intelligence +8, its current behaviour in the snapshot),
        as a Behaviour, or None."""
        mind = self.lv.ptr(self.lv.ptr(self.perso, 0xC))
        intel = self.lv.ptr(mind, 4) if mind else None
        cur = self.lv.ptr(intel, 8) if intel else None
        name = self.beh_names.get(cur, '')
        return next((b for b in self.behaviours if not b.reflex and name == f'B{b.index}'), None)

    def script(self, loc):
        """Script location -> list of root Nodes (tree built from depths)."""
        if loc is None:
            return []
        roots, stack, o = [], [], 0
        while o < 0x40000:
            param, _, _, depth, typ = self.d.un('IBBBB', loc, o)
            if depth == 0:
                break
            if self.d.se:  # the Special Edition's numbering -> retail's (se_translate)
                typ, param = se_translate(typ, param)
            n = Node(typ, param, depth, self.lv.ptr(loc, o), loc=(loc[0], loc[1] + o))
            while stack and stack[-1].depth >= depth:
                stack.pop()
            (stack[-1].children if stack else roots).append(n)
            stack.append(n)
            o += 8
        return roots

    def nodes(self):
        """Every node of every script (normal, reflex, schedules)."""
        def walk(ns):
            for n in ns:
                yield n
                yield from walk(n.children)
        for b in self.behaviours:
            for s in b.scripts + ([b.schedule] if b.schedule else []):
                yield from walk(s)


SE_MAP_PATH = 'tools/exe/se_ai_map.tsv'
SE_NODE_TYPES = {18: 33}  # the SE's channel (module) reference is node type 18; retail's 33
_se_map = None


_se_texts = None


def se_text_index(k):
    """The Special Edition's text number k (its GAME.DSC's string files in order: Menus.txt, Game.txt, CdtStd.txt,
    CdtNme.txt, SaveName.txt) -> retail game.dsb's record of the same name (what the core's texts are, hud.tthd); None
    for a name retail has not (the SE's own strings: not exported yet)."""
    global _se_texts
    if _se_texts is None:
        import re
        from . import hud
        from .sna import find_file
        base = find_file('files/sources/se/GAMEDATA/TEXTS')
        names = []
        for f in ('Menus.txt', 'Game.txt', 'CdtStd.txt', 'CdtNme.txt', 'SaveName.txt'):
            path = next((os.path.join(d, e) for d in (os.path.join(base, 'ENGLISH'), base) if os.path.isdir(d)
                         for e in sorted(os.listdir(d)) if e.lower() == f.lower()), None)
            if path:
                text = open(path, 'rb').read().decode('latin-1')
                names += re.findall(r'^\s*(?:NewStringLenght|NewUpperString|NewString)\(\s*"([^"]*)"', text, re.M)
        retail = {}
        for i, (name, _, _) in enumerate(hud.texts()):
            retail.setdefault(name, i)
        _se_texts = {i: retail[name] for i, name in enumerate(names) if name in retail}
    return _se_texts.get(k)


def se_translate(typ, param):
    """A Special Edition script node -> retail numbering: primitive indices through tools/exe/se_ai_map.tsv (the SE
    exe's tables matched to retail's by code, tools/exe/se_names.py), node types through SE_NODE_TYPES. Every SE
    primitive has a retail counterpart there; an index outside the map is kept (and resolves to nothing useful)."""
    global _se_map
    if _se_map is None:
        _se_map = {}
        for line in open(SE_MAP_PATH, encoding='utf-8'):
            f = line.rstrip('\n').split('\t')
            if len(f) >= 3 and not line.startswith('#') and f[1].isdigit() and f[2].isdigit():
                _se_map[(f[0], int(f[2]))] = int(f[1])
    kind = KINDS.get(typ)
    if kind:
        return typ, _se_map.get((kind, param), param)
    return SE_NODE_TYPES.get(typ, typ), param


def label(ai, n, names):
    kind = KINDS.get(n.type)
    if kind:
        return names.get((kind, n.param), f'{kind}_{n.param}')
    if n.type == 11:
        return f'dsg{n.param}'
    if n.type == 12:
        v = struct.unpack('<i', struct.pack('<I', n.param))[0]
        return str(v)
    if n.type == 13:
        return '%gf' % struct.unpack('<f', struct.pack('<I', n.param))[0]
    if n.ref is not None:
        if n.ref in ai.state_index:
            return f'state#{ai.state_index[n.ref]}'
        if n.type == 32 and n.ref in ai.beh_names:
            return ai.beh_names[n.ref]
        if n.type == 20:
            raw = n.ref[0].data[n.ref[1]:n.ref[1] + 64].split(b'\0')[0]
            return repr(raw.decode('latin-1'))
        if n.type == 14:
            if ai.buttons is None:
                ai.buttons = Buttons(ai.d, n.ref)
            mask, kind, lo, hi = ai.buttons.leaves(n.ref[1])
            keys = '|'.join(k for i, k in enumerate(INPUTS) if mask >> i & 1)
            analog = f'{["", "angle", "magnitude", "x", "y"][kind]}{lo}..{hi}' if kind else ''
            return f'btn({" ".join(x for x in (keys, analog) if x) or hex(n.ref[1])})'
        return f'{NODE_TYPES.get(n.type, "T%d" % n.type)}@{n.ref[1]:#x}'
    return f'{NODE_TYPES.get(n.type, "T%d" % n.type)}({n.param:#x})'


def format_tree(ai, roots, names, indent='    '):
    out = []

    def rec(n, d):
        args = n.children
        if n.type in KINDS and n.type != 0 and args:
            # a primitive with arguments: print simple arguments inline, nested calls on their own lines
            if all(not a.children for a in args):
                out.append(indent * d + f'{label(ai, n, names)}({", ".join(label(ai, a, names) for a in args)})')
                return
        out.append(indent * d + label(ai, n, names))
        for a in args:
            rec(a, d + 1)
    for r in roots:
        rec(r, 0)
    return out


def dump(ai, path, names=None):
    names = names if names is not None else load_names()
    with open(path, 'w', encoding='utf-8') as f:
        for b in ai.behaviours:
            f.write(f'=== {"reflex" if b.reflex else "behaviour"} {b.index}: {len(b.scripts)} scripts\n')
            if b.schedule:
                f.write('  [schedule]\n')
                f.write('\n'.join('  ' + l for l in format_tree(ai, b.schedule, names)) + '\n')
            for k, s in enumerate(b.scripts):
                f.write(f'  [script {k}]\n')
                f.write('\n'.join('  ' + l for l in format_tree(ai, s, names)) + '\n')


# ---- .ttai export (reader: core/src/tc_ai.c) ----
"""
.ttai: one perso's AI (the player's), with every pointer resolved to an index, in the chunk container of chunks.py.
Little-endian. Every chunk is required; the per-state tables hold one row per STAT state, in order.
  SCPT  u32 n_nodes, n_nodes x { u32 param, u8 type, u8 depth, u16 0 }
          Scripts are runs of nodes in the engine's order, each closed by an end node (type 8, depth 0).
          Resolved params: 14 button -> button index; 15 constant vector -> vector index; 20 string -> string index;
          24 perso -> 0 = this perso, k + 1 = level perso k (LevelData.persos()); 25 state -> state index;
          32 behaviour -> normal index, or 0x10000 | reflex index; 27 sector, 28 water surface (their .ttlv SECT
          indices), 29 waypoint (WAYS). Unresolvable pointers -> 0xFFFFFFFF.
        u32 n_scripts, n_scripts x u32 first node
        u16 n_normal, u16 n_reflex, (n_normal + n_reflex) x { i32 schedule script (-1 none), u16 first script, u16 n }
        u16 initial normal behaviour, u16 initial reflex (0xFFFF none)
        dsgvar block (this perso's) = { u16 n_dsgvars, u16 0, u32 buffer size, n x { u32 offset, u8 type (engine
          dsgvar type 0-16), u8 x3 }, buffer bytes (initial values), padded to 4 }
  STAT  u16 n_states, u16 initial state, n x { i16 next (-1 none), u16 n_frames, u8 speed (frames/s, 0 = 30),
          u8 flags (State +0x3C: 1 = only listed transitions allowed), u16 n_transitions, u16 n_prohibited,
          u8 repeats (State +0x3A: extra plays before the next state), u8 0, u16 anim (first state with the same
          animation: the .ttlv's Ed animation "s<anim>"), u16 card (the state's mechanics ID card, State +0x30, as
          an index into CARD; 0xFFFF none), f32 ground (units per animation frame Ed moves forward while the animation
          plays on the ground: level.forward_stride of looping states, 0 = in place), f32 drop (how far the state's
          pose reaches below the perso's origin, >= 0, first animation frame; the skier's riding states 0.63),
          n_transitions x { u16 target, u16 via }, n_prohibited x u16 state }
  BTNS  u16 n, u16 0, n x { u16 inputs (mask of TC_AI_IN_*), u8 analog (0 none, 1 stick angle, 2 stick magnitude,
          3 stick x, 4 stick y), u8 0, i16 lo, i16 hi (stick range, -100..100, that counts as held) }
  STRS  u16 n, n x { u16 len, bytes }
  VECS  u16 n, n x f32[3]
  PRSO  u16 n, u16 0, n x { u16 id (as in perso nodes), u8 role (1 = perso-in-fix 1, the camera; 2 = perso-in-fix 2;
          0 other), u8 0, dsgvar block }: the other persos the scripts reference (Dot(perso, dsgvar) reads and writes
          their dsgvars; their own AI does not run)
  CARD  u16 n, u16 0, n x { u32 type (0-12), u32 n_words, n_words x u32 (the card after its type word, raw: mostly
          f32, some bytes/ints; sizes from MEC_hidcard_004b7d04) }
  BODY  root motion and collision spheres: u32 n_rows, n_rows x f32[3] (each A3D frame's own vector, units per
          animation frame in the perso's axes); per state { u32 first row, u16 n_rows, u16 sphere set (0xFFFF none) };
          u16 n_sets, u16 0, n_sets x { u16 n, u16 0, n x { f32 centre[3], f32 radius } } (ZDM, ai.zdm_sets)
  ZDMF  the BODY parts' collide flags (their GameMaterial's collide material identifier, u16 at +2; FUN_00420610 /
          FUN_0043bf70: 0x10 no collision, 8 floors only, 1 may step up) and kinds: u16 n_sets, then per set u16 n,
          n x { u16 flags, u16 collide element type (7 sphere, 5 point: radius 0 in BODY), f32 rebound, f32 grip
          (its own mechanics material: the responses multiply them with the obstacle's) } (ai.zone_parts)
  ZDES  his ZDE zones (the hits: COND 18-29, CollectNearby) and which are active per state (zde_block)
  AUTO  (optional) u8 mode, u8 0, u16 0: the driver presses Jump until the initial behaviour is left (a level without
          the start trigger that sends the skier off; Totalski / skymap get it by name, tc_ed_ai). Mode 1 always (the
          Special Edition's Totalski), 2 unless the start text shows (tools/ttre/ssx.py: the custom layer shows it)
  STRT  (optional) u16 n, u16 0, n x u16 normal behaviour, padded to 4: the behaviours another perso's takeover puts
          this one in before the initial one, a tick each (start_chain: the skier's B4 before B2)
  STDG  (optional) u8 hit points, u8 their maximum, u8 the maximum's ceiling, u8 0: his std game (+0x14 / +0x15 /
          +0x16) as the level holds it (the fix Ed: 5, 5, 17), what a new game starts him with (GAM_StdGame_004237e0)
  TRIG  u16 n, u16 0, n x { f32 position[3], f32 radius, u16 behaviour, u16 guard dsgvar, u32 sleep ms }
          (ai.proximity_triggers)
  PORT  portals (docs/PORTALS.md): u16 n, u16 0, n x { f32 position[3], f32 radius, f32 rows[9] (its 3x3, row-major
          as stored), u16 perso (as perso nodes), u8 fire (0: when Ed's dsgvar fire_dsg == fire_value, 1: when the
          screen is covered, 2: never, capture only: the player's scripts do the rest), u8 flags (1: two-sided, the
          SE's arches: se.py; 2: its perso runs in the cast, cast.portal_ids: only the simple controller uses the
          record), u16 fire_dsg, u16 0,
          i32 fire_value, u16 sector (the perso's, as in the .ttlv's SECT; 0xFFFF unknown: always awake), u16 0,
          u16 n_capture, u16 n_fire, (n_capture + n_fire) x op { u8 op, u8 kind, u16 a, u32 b, u32 c, f32 v[3] } }
          (ops: ai.POP_*, see portals());
        u16 n_names, n x { u16 len, bytes }: level and place names the ops refer to (lowercase)
  PLAC  u16 n, u16 0, n x { u16 len, name bytes (lowercase), f32 position[3], f32 heading }: every level perso by
          instance name, for PROC_29 arrivals into this level (other levels' scripts name them)
  TRAN  screen transitions: u16 cover threshold, u16 cover range, u16 reveal threshold, u16 reveal range (random r in
          [0, range]: r > threshold -> effect B), 4 x { u16 n_variants, u16 0, f32 fields[9] (effect +0x10..+0x30),
          n_variants x { u16 len, texture path relative to the .ttai } } for cover A, cover B, reveal A, reveal B
  SNDS  sounds (tools/ttre/sfx.py, docs/NOTES.md "Sound events"): u32 n_rows, n_rows x { u16 frame, u16 event (global
          sound event = Bnk_0 event index), u8 first, u8 period, u16 0 }: the type-0 events of the states' animations;
          per state { u32 first row, u16 n_rows, u16 0 }. Sound event nodes (type 34, PlaySound3D's argument) hold the
          event index too. first / period = the event's counter (event +0xB / +0xC, FUN_00436560 / FUN_004366c0): it
          starts at first when the state starts; reaching the frame, 0 fires the event and reloads period, else it
          counts down, 0xFF stays. 0xFF first: fired only when a script changes the state (FUN_00436600).
  MECE  the animations' mechanics requests (event type 1; FUN_004366c0 -> FUN_00436910 pushes {mode = value, the
          state's card} when the frame is reached; Ed's jump, state 43, pushes mode 7 at frame 0: the take-off):
          u32 n_rows, n_rows x { u16 frame, u16 mode, u8 first, u8 period, u16 0 } (counters as SNDS); per state
          { u32 first row, u16 n_rows, u16 0 }
  (The water surfaces and environments are the .ttlv's: SECT, looked up in the perso's own sector.)
  WPTS  water sample points (water_points): u16 n_sets, u16 0, n_sets x { u16 n, u16 0, n x { u32 kind 1-6,
          f32 point[3] (the perso's axes) } }; per state u16 set (0xFFFF none)
  ZONE  the portals' zones (portal_zones, docs/NOTES.md "ZDx zones"): u16 n (= PORT's n), u16 0, per portal
          u16 n_prims, u16 0, then if n_prims: f32 inverse[12] (the perso's world matrix inverted, row-major 3x4) and
          n_prims x { u32 kind (7 sphere: a = centre, b.x = radius; 8 box: a = min, b = max), f32 a[3], f32 b[3] } in
          the perso's axes: the capture is "the player's origin inside" (COND_13) instead of the radius
  FSND  the floors' sound types (docs/NOTES.md "Footsteps"): u32 n (= the .ttlv's collision triangles), n x u8
          (GameMaterial +8 of the triangle's material, 0xFF none)
  FCID  the floors' collide identifiers: u32 n (= FSND's n), n x u16 (the triangle's collide material identifier,
          GameMaterial +0xC -> u16 +2, 0 none; level.collide_id): the obstacle side of a contact,
          which COND 59 (TouchingObject: 0x400 lava, 0x20 special ground ...) tests
  LINK  u32 n_triangles, u32 CRC-32 of the .ttlv's COLL chunk: FSND indexes those triangles, so the core ignores it
          when the level's collision differs (an imported level using a donor's .ttai)
"""
import re

NODE_END = 8
TEX_ROOT = 'files/out/Textures'  # the effect textures of the screen transitions
# Virtual inputs (bit numbers), named after the game's input entries (fix: "<Name>_Key" / "<Name>_Pad").
INPUTS = ['left', 'right', 'up', 'down', 'speedup', 'jump', 'lateral', 'action', 'shoot', 'camera']
KEY_INPUT = {0xcb: 0, 0xcd: 1, 0xc8: 2, 0xd0: 3, 0x2a: 4, 0x2c: 5, 0x38: 6, 0x1d: 7, 0x39: 8, 0x52: 9}  # DIK codes
PAD_INPUT = {16: 4, 10: 5, 13: 6, 11: 7, 12: 8, 14: 9}  # joystick buttons
DIR_INPUT = {0: 2, 1: 3, 2: 0, 3: 1}  # joystick hat directions: up, down, left, right


class Buttons:
    """Input entries (0x1C: u32 n_items, ptr items, ptr, u32, i32 counter, f32 analog, u32) and their item lists,
    a prefix formula of 8-byte items {u32 op, u32 0}: 0xF001 AND, 0xF002 OR, 0xF00B NOT (each followed by its
    operands), 0xF00A {entry address} reference, 0xF006 {DIK code} key held, 0xF004 key hit, 0xF01A {joy, button},
    0xF00E {joy, direction}, 0xF010 {joy, axis, lo, hi} axis in range, 0xF011..13 {joy, axes x3?, lo, hi} analog
    stick (angle, magnitude, ?); operands are {value, 0xFF0000}; a bare operand where an op is expected is an entry reference too.
    References hold the raw (unrelocated) address."""

    def __init__(self, data, loc):
        self.d, self.loc = data, loc
        # raw address -> location: the entry's items pointer is stored both raw and relocated
        raw = data.un('I', loc, 4)[0]
        self.delta = raw - data.lv.ptr(loc, 4)[1]

    def items(self, off):
        d, sn = self.d, self.loc[0]
        n = d.un('I', (sn, off))[0]
        p = d.lv.ptr((sn, off), 4)
        return [d.un('2I', p, 8 * i) for i in range(n)] if p and n < 256 else []

    def leaves(self, off, depth=0):
        """(inputs mask, analog kind, lo, hi) of the entry at offset off."""
        it = self.items(off)
        acc = [0, 0, -100, 100]

        def s16(x):
            return x - 0x10000 if x >= 0x8000 else x

        def walk(i, neg):
            op = it[i][0]
            if it[i][1] == 0xFF0000:  # bare operand {entry address, 0xFF0000}: a reference (seen under NOT)
                if not neg and op and depth < 6:
                    acc[0] |= self.leaves(op - self.delta, depth + 1)[0]
                return i + 1
            if op in (0xF001, 0xF002):
                return walk(walk(i + 1, neg), neg)
            if op == 0xF00B:
                return walk(i + 1, True)
            if op == 0xF00A:
                if not neg and depth < 6:
                    m, kind, lo, hi = self.leaves(it[i + 1][0] - self.delta, depth + 1)
                    acc[0] |= m
                    if kind and not acc[1]:
                        acc[1:] = [kind, lo, hi]
                return i + 2
            if op in (0xF006, 0xF004):
                if not neg and it[i + 1][0] in KEY_INPUT:
                    acc[0] |= 1 << KEY_INPUT[it[i + 1][0]]
                return i + 2
            if op == 0xF01A:
                if not neg and it[i + 2][0] in PAD_INPUT:
                    acc[0] |= 1 << PAD_INPUT[it[i + 2][0]]
                return i + 3
            if op == 0xF00E:
                if not neg and it[i + 2][0] in DIR_INPUT:
                    acc[0] |= 1 << DIR_INPUT[it[i + 2][0]]
                return i + 3
            if op == 0xF010:
                axis, lo, hi = it[i + 2][0], s16(it[i + 3][0]), s16(it[i + 4][0])
                if not neg and not acc[1]:
                    acc[1:] = [3 if axis == 4 else 4, lo, hi]
                return i + 5
            if op in (0xF011, 0xF012, 0xF013):
                if not neg and not acc[1]:
                    acc[1:] = [1 if op == 0xF011 else 2, s16(it[i + 4][0]), s16(it[i + 5][0])]
                return i + 6
            raise ValueError(f'input item {op:#x}')
        if it:
            walk(0, False)
        return tuple(acc)


def pose_drops(d, perso, keys):
    """{animation key: how far its first frame reaches below the perso's origin (>= 0)} for the player's state
    animations (LevelData.ed: the player's objects)."""
    from .level import mat_mul
    ed = d.ed(state_anims=True) if perso == d.player() else None
    if not ed:
        return {}
    p, _, anims = ed
    out = {}
    for name, a, _ in anims:
        if not (name.startswith('s') and name[1:].isdigit()):
            continue
        low = 0.0
        for o, m in a.pose(0):
            if o in p.objects:
                geo, scale = p.objects[o]
                t = mat_mul(m, scale)
                for v in geo.vertices:
                    low = min(low, t[8] * v[0] + t[9] * v[1] + t[10] * v[2] + t[11])
        out[int(name[1:])] = -low
    return out


def root_motion(d, states, keys):
    """{animation key: [(x, y, z), ...] per frame}: the A3D frames' own vector (frame +2 -> vectors), the
    displacement the perso makes per animation frame in its local axes (Ed's front = -Y). Walk (state 1)
    (0, -0.08, 0), run (10) (0, -0.2, 0), backward walk (2) +0.08; take-off, landing, idle: none. Times the
    animation's frame rate it gives the speeds hand-tuned earlier (walk 0.08 x 30 x 139 % = 3.3 u/s, run 0.2 x 45 =
    9 u/s), so this is the ground speed of states whose AI sets no move direction. The frame quaternion next to it
    is the identity for every state of Ed's (not exported). Frames without a vector (index out of range) are 0.
    The Special Edition's (2026-11-22): its frame's +8 vector (SeAnim.root), summed by FUN_00424e70 and pushed as
    mode 12 by FUN_00425720 just as retail's GAM_0042a8d0 does, in the same units (SE Ed's walk is (0, -0.08, 0) too);
    its frame +4 3x3, the turn (mode 3), is not exported, as retail's quaternion."""
    out = {}
    for k in set(keys) - {-1}:
        a = d.state_anim(states[k])
        rows = a.root if a else []
        if any(any(c != 0 for c in r) for r in rows):
            out[k] = rows
    return out


def zdd_zone(d, loc, k):
    """A perso's ZDD zone k (0-based; collide set +0, the exe's list 0) as [(7, centre, (r, 0, 0)) | (8, min, max)] in
    the perso's axes, or None (no such zone, or one with other element types: triangle zones are not exported)."""
    lv, un = d.lv, d.un
    cs = lv.ptr(loc, 0x14)
    head = lv.ptr(cs) if cs else None
    e = lv.ptr(head) if head else None
    for _ in range(k):
        e = lv.ptr(e) if e else None
    g = lv.ptr(e, 0xC) if e else None
    if not g:
        return None
    verts, types, els, prims = lv.ptr(g, 4), lv.ptr(g, 0x18), lv.ptr(g, 0x1C), []
    for i in range(un('I', g, 0x14)[0]):
        t, el = un('H', types, 2 * i)[0], lv.ptr(els, 4 * i)
        n, entries = un('I', el)[0], lv.ptr(el, 4)
        if t == 7:
            for j in range(n):
                prims.append((7, un('3f', verts, 12 * un('H', entries, 12 * j)[0]), (un('f', entries, 12 * j + 4)[0], 0, 0)))
        elif t == 8:
            for j in range(n):
                lo, hi = un('2H', entries, 8 * j)
                prims.append((8, un('3f', verts, 12 * lo), un('3f', verts, 12 * hi)))
        else:
            return None
    return prims or None


def portal_zones(ai, gates):
    """Per portal (as portals() returns them): (inverse world 3x4, ZDD zone primitives) when its perso's scripts test
    the player with COND_13(Me, k, player) (GAM_ZoneHolds_00420280: the player's origin inside ZDD zone k, 1-based),
    else None. Totalski's holes: a 110 x 130 slab 4..12 below the opening, not the radius-8 stand-in."""
    d = ai.d
    persos = d.persos()
    players = {ai.perso} | ({d.perso_in_fix[0][0]} if d.perso_in_fix else set())
    found = {}

    def walk(nodes):
        for n in nodes:
            c = n.children
            if (n.type == 1 and n.param == 13 and len(c) == 3 and c[0].type == 0 and c[0].param == 4 and c[1].type == 12
                    and ((c[2].type == 24 and c[2].ref in players) or (c[2].type == 0 and c[2].param == 5))):
                yield c[1].param
            yield from walk(c)

    out = []
    for g in gates:
        p = persos[g[3] - 1]
        if p.loc not in found:
            ks = set()
            try:
                other = AI(d, p.loc)
                for b in other.behaviours:
                    for sc in b.scripts + ([b.schedule] if b.schedule else []):
                        ks.update(walk(sc))
            except Exception:
                pass
            found[p.loc] = min(ks) if len(ks) == 1 else None
        k = found[p.loc]
        prims = zdd_zone(d, p.loc, k - 1) if k else None
        out.append((mat_inverse(p.world), prims) if prims else None)
    return out


def mat_inverse(m):
    """Row-major 3x4 (x' = M x + t) -> its inverse, row-major 3x4."""
    a, b, c, tx, d_, e, f, ty, g, h, i, tz = m
    det = a * (e * i - f * h) - b * (d_ * i - f * g) + c * (d_ * h - e * g)
    r = [(e * i - f * h) / det, (c * h - b * i) / det, (b * f - c * e) / det,
         (f * g - d_ * i) / det, (a * i - c * g) / det, (c * d_ - a * f) / det,
         (d_ * h - e * g) / det, (b * g - a * h) / det, (a * e - b * d_) / det]
    t = [-(r[3 * k] * tx + r[3 * k + 1] * ty + r[3 * k + 2] * tz) for k in range(3)]
    return (r[0], r[1], r[2], t[0], r[3], r[4], r[5], t[1], r[6], r[7], r[8], t[2])


def water_points(d, states):
    """Per state its water sample points (State +0x34: a list of {next, .., +0xC point (the perso's axes), +0x18 kind
    1-6, +0x1C value}; GAM_00437900 sets each value to the water flag of the environment there, the AI's zone
    conditions read them): (distinct point sets [[(kind, (x, y, z))]], per-state set index or 0xFFFF). Ed: standing
    z 2.0 / 1.7 / 0.8 / 0.55 / 0.35 / 0.1 (head to feet), swimming 1.4 .. -0.2."""
    lv, un = d.lv, d.un
    sets, index = {}, []
    for st in states:
        head = lv.ptr(st, 0x34)
        e, pts = (lv.ptr(head) if head else None), []
        while e and len(pts) < 8:
            pts.append((un('I', e, 0x18)[0], un('3f', e, 0xC)))
            e = lv.ptr(e)
        index.append(sets.setdefault(tuple(pts), len(sets)) if pts else 0xFFFF)
    return [list(p) for p in sets], index


def collide_flags(d, gm):
    """A GameMaterial's collide flags: its collide material (+0xC) u16 at +2 (FUN_0042f770; the same field as
    level.collide_id), 0 without one. On Ed's ZDM spheres (bar): 1 the feet and lower body (may step up), 2 / 4 the
    body and head, 0x11 the spheres below the feet that never collide (FUN_00420610 leaves 0x10 out)."""
    cm = d.lv.ptr(gm, 0xC) if gm else None
    return d.un('H', cm, 2)[0] if cm else 0


def own_material(d, gm):
    """A GameMaterial's mechanics material (+4) -> (rebound [1], grip [2]); no material: (1, 1), the exe's defaults
    (DAT_004dc9c4..d4). Ed's body spheres: rebound 0.85, grip 0; his feet none; some lower-body spheres grip 0.02."""
    mm = d.lv.ptr(gm, 4) if gm else None
    return tuple(d.un('2f', mm, 4)) if mm else (1.0, 1.0)


def zone_parts(d, g):
    """A ZDx zone's GeometricObjectCollide -> its mechanics parts [(cx, cy, cz, r, flags, element type, rebound, grip)]
    (own_material): each sphere of
    its type 7 elements (element {u32 n, ptr entries}, 12-byte entries {u16 centre vertex, u16, f32 radius, ptr game
    material}, as zde_prims; until 2026-11-22 read inline at element +8, where retail's elements happen to hold the
    first entry again and the Special Edition's do not: its ZDM spheres came out empty), then
    its points: element type 5 (Points), whose vertices FUN_00470b40 sweeps as moving points, radius 0, flags from the
    vertex's material (object +0xC, one GameMaterial per vertex; FUN_004702d0). Ed's zone 9 is a point 1.3 ahead and 2.0
    up with flag 8: it lands on ledge tops and GroundMaterialIs(8) hangs him (docs/DECOMP.md "Ledge hang")."""
    lv, un = d.lv, d.un
    if not g:
        return []
    nv, ne = un('I', g)[0], un('I', g, 0x14)[0]
    types = un(f'{ne}H', lv.ptr(g, 0x18)) if 0 < ne < 64 and lv.ptr(g, 0x18) else ()
    verts, vmats = lv.ptr(g, 4), lv.ptr(g, 0xC)
    parts, in_spheres = [], set()
    for k, t in enumerate(types):
        el = lv.ptr(lv.ptr(g, 0x1C), 4 * k)
        entries = lv.ptr(el, 4) if t == 7 and el else None
        for j in range(min(un('I', el)[0], 16) if entries else 0):
            c, = un('H', entries, 12 * j)
            if c < nv:
                in_spheres.add(c)
                gm = lv.ptr(entries, 12 * j + 8)
                parts.append(un('3f', verts, 12 * c) + un('f', entries, 12 * j + 4) + (collide_flags(d, gm), 7) +
                             own_material(d, gm))
    if 5 in types:
        for v in range(min(nv, 16)):
            if v not in in_spheres:
                gm = lv.ptr(vmats, 4 * v) if vmats else None
                parts.append(un('3f', verts, 12 * v) + (0.0, collide_flags(d, gm), 5) + own_material(d, gm))
    return parts


def zdm_zones(d, cs):
    """A collide set's ZDM zones, in its list's order: their parts (zone_parts)."""
    lv, zones = d.lv, []
    e = lv.ptr(lv.ptr(cs, 8)) if cs and lv.ptr(cs, 8) else None
    while e and len(zones) < 256:
        zones.append(zone_parts(d, lv.ptr(e, 0xC)))
        e = lv.ptr(e)
    return zones


def zdm_sets(d, perso, n_states):
    """Ed's mechanics collision body per state: (list of distinct sets of parts [(cx, cy, cz, r, flags, element type
    7 sphere / 5 point), ...] (zone_parts), per-state set index or 0xFFFF). Perso +0x14 = collide set {ptr ZDD list, ptr ZDE list, ptr ZDM list, ptr ZDR list (0 for Ed),
    then the activation lists of the same four}. A zone list = head {ptr first, ptr last, u32 n} of entries
    {ptr next, ptr prev, ptr head, ptr GeometricObjectCollide}; an activation list has one entry per state
    (+0x10 = state index, +0xC = head of {.., +0xC = zone index} entries). Zones are mostly one sphere (element type
    7: vertex = centre, radius at element +0xC). Ed standing: r 0.25 at (0, 0, 0.25) (touches the origin), 0.375 at
    (0, -0.1, 0.75), 0.53 at (0, -0.15, 1.28), 0.3 at (0, -0.3, 1.95); his model is 2.17 tall. Zone 9 (element
    type 5) is his hand point (zone_parts). A collide set with byte +0x36 set (the skier) has no ZDM: see below."""
    lv, un = d.lv, d.un
    cs = lv.ptr(perso, 0x14) if perso else None
    if cs and d.collide_tail(cs)[3]:
        # Collide set byte +0x36 set (GAM_00431720; the skier): the mechanics sweep one sphere centred on the
        # perso's origin (FUN_0043d480 -> FUN_004717d0) of radius +0x30 x 0.5 (DAT_004d2928; skier 1.3 -> 0.65),
        # whatever the state. His riding poses reach 0.61-0.65 below the origin: the board rides on that sphere.
        # Radius 0 (north's guards: +0x30 = 0): the same sweep with a point (FUN_004717d0's sphere of radius 0).
        r = d.collide_tail(cs)[0] * 0.5
        return ([[(0.0, 0.0, 0.0, max(r, 0.0), 0, 7 if r > 0 else 5, 1.0, 1.0)]], [0] * n_states)
    if not cs or not lv.ptr(cs, 8) or not lv.ptr(cs, 0x18):
        return [], [0xFFFF] * n_states
    zones = zdm_zones(d, cs)
    sets, per_state, e = {}, [0xFFFF] * n_states, lv.ptr(lv.ptr(cs, 0x18))
    while e:
        st, act = un('I', e, 0x10)[0], lv.ptr(e, 0xC)
        z, f = [], lv.ptr(act) if act else None
        while f and len(z) < 32:
            i = un('I', f, 0xC)[0]
            if i < len(zones):
                z.extend(zones[i])
            f = lv.ptr(f)
        if st < n_states and z:
            per_state[st] = sets.setdefault(tuple(z), len(sets))
        e = lv.ptr(e)
    return [list(s) for s in sets], per_state


LAUNCH_EVENT = 0xF000  # SNDS rows from 0xF000 up: an animation's launch, the channel's index in the low byte (core
                       # tc_ai.h TC_AI_LAUNCH_EVENT)


def launch_row(d, ar, value):
    """An animation event of type 2 (GAM_00436910 case 2: the perso's generated object, which META 11 made and left
    inactive, is put on the channel whose id is value >> 8 at this frame, activated, and its mechanics started) as the
    SNDS row's event: LAUNCH_EVENT | the channel's index in the state's animation (its A3D channel order, as exported),
    or None when the animation has no such channel."""
    cid = (value >> 8) & 0xFFFF
    if d.se:  # no A3D: the channels of its first frame (level.SeAnim), their ids at +5
        first, n = d.lv.ptr(d.lv.ptr(ar)) if ar and d.lv.ptr(ar) else None, d.un('B', ar, 6)[0] if ar else 0
        recs = [d.lv.ptr(first, 4 * c) for c in range(n)] if first else []
        ids = [d.un('B', r, 5)[0] if r else None for r in recs]
    else:
        a3 = d.lv.ptr(ar, 0x28) if ar else None
        if not a3:
            return None
        try:
            ids = [c[1] for c in d.read_a3d(a3).chans]
        except Exception:
            return None
    return LAUNCH_EVENT | ids.index(cid) if cid in ids and ids.index(cid) < 0x100 else None


def zde_prims(d, g):
    """A ZDE zone's GeometricObjectCollide -> [(kind, a, b, type)] in the perso's axes: spheres (element type 7: entries
    at element +4, 12 bytes {u16 centre vertex, u16, f32 radius, ptr game material}: a = centre, b = (r, 0, 0)) and
    boxes (type 8: 8 bytes {u16 min vertex, u16 max vertex, ptr game material}). type = the element's collide material
    identifier (collide_flags): what COND 18-29 mask (GAM_0041f060 / CPA_004493d0: flags & mask == mask). Other element
    types (points, triangles) are left out."""
    lv, un = d.lv, d.un
    if not g:
        return []
    verts, ne = lv.ptr(g, 4), un('I', g, 0x14)[0]
    out = []
    for i in range(ne if ne < 64 else 0):
        t, el = un('H', lv.ptr(g, 0x18), 2 * i)[0], lv.ptr(lv.ptr(g, 0x1C), 4 * i)
        if not el or t not in (7, 8):
            continue
        n, entries = un('I', el)[0], lv.ptr(el, 4)
        for j in range(min(n, 16) if entries else 0):
            if t == 7:
                c, = un('H', entries, 12 * j)
                out.append((7, un('3f', verts, 12 * c), (un('f', entries, 12 * j + 4)[0], 0.0, 0.0),
                            collide_flags(d, lv.ptr(entries, 12 * j + 8))))
            else:
                lo, hi = un('2H', entries, 8 * j)
                out.append((8, un('3f', verts, 12 * lo), un('3f', verts, 12 * hi), collide_flags(d, lv.ptr(entries, 8 * j + 4))))
    return out


def zde_block(d, perso, n_states):
    """A perso's ZDE zones (collide set +4, the exe's list 2) and which are active per state (activation list +0x14:
    {.., +0xC zone entries {.., +0xC zone index}, +0x10 state}): u16 n_zones, u16 n_states, n_zones x { u16 n_prims,
    u16 part, n_prims x { u32 kind (7 sphere: a centre, b.x radius; 8 box: a min, b max), f32 a[3], f32 b[3], u16 type,
    u16 0 } }, n_states x u32 mask of its active zones (zone k = bit k; the scripts' zone N is k = N - 1). part: 0 its own
    zone (in its axes), else 1 + the object-list index of a part zone (part_zones: in that object's axes). At most 32
    zones (Ed has 18). Core: tc_level.h tc_zde_set."""
    lv, un = d.lv, d.un
    cs = lv.ptr(perso, 0x14) if perso else None
    zones, active = [], [0] * n_states
    e = lv.ptr(lv.ptr(cs, 4)) if cs and lv.ptr(cs, 4) else None
    while e and len(zones) < 32:
        zones.append(zde_prims(d, lv.ptr(e, 0xC)))
        e = lv.ptr(e)
    a = lv.ptr(lv.ptr(cs, 0x14)) if cs and lv.ptr(cs, 0x14) else None
    guard = 0
    while a and guard < 1024:
        st, f = un('I', a, 0x10)[0], lv.ptr(lv.ptr(a, 0xC)) if lv.ptr(a, 0xC) else None
        while f and guard < 1024:
            k = un('I', f, 0xC)[0]
            if k < len(zones) and st < n_states:
                active[st] |= 1 << k
            f, guard = lv.ptr(f), guard + 1
        a = lv.ptr(a)
    parts = part_zones(d, perso)[:32 - len(zones)] if cs else []
    out = struct.pack('<HH', len(zones) + len(parts), n_states)
    for z, flag in [(z, 0) for z in zones] + [(z, 1 + o) for o, z in parts]:
        out += struct.pack('<HH', len(z), flag) + b''.join(struct.pack('<I3f3fHH', k, *x, *y, t, 0) for k, x, y, t in z)
    return out + b''.join(struct.pack('<I', m) for m in active)


def part_zones(d, loc):
    """The ZDE geometry of a perso's parts (2026-11-19): the hit tests' second path (FUN_0041fd00, called for each other
    perso by GAM_CollectNearby_0041fa70 and COND 18-29) when none of that perso's own ZDE zones met: each child
    SuperObject of type 0xB / 0x14 (its channels' objects), the physical object's collide set (+4) -> +8 (FUN_00431e20;
    the ZDR the sweeps read is +0xC), the element whose collide material passes the mask (FUN_0041f060), tested at the
    child's matrix. cavedoc's toast (JET_ToastMortelle) burns Ed this way: its object 0 holds a 2.5 box of material
    0x80. Returns [(object-list index, prims)]: every object of the perso with such geometry, in the object's own axes
    (its object-list scale applied; a turned box by its bounds). The core poses each where the channel showing the
    object is, and not at all while none shows it (2026-11-21: until then they were posed once, at frame 0 of the
    initial animation, so carota's corridor jaw JFR_Machoire_corridor killed Ed passing it wide open). Spheres and
    boxes only (as zde_prims). The Special Edition's too (2026-12-18; until then left out): its hazards are part zones of
    the same materials (cavedoc's robot's arm 0x12, carota's jaw 0x4, the flame throwers, spikes and fans 0x12)."""
    p = next((x for x in d.persos() + d.spawnables() if x.loc == loc), None)
    if not p or not p.anim:
        return []
    out = []
    for o in sorted(p.physical):
        po = p.physical.get(o)
        cs = d.lv.ptr(po, 4) if po else None
        g = d.lv.ptr(cs, 8) if cs else None
        if not g or o not in p.objects:
            continue
        mm = p.objects[o][1]

        def at(v):
            return tuple(mm[4 * i] * v[0] + mm[4 * i + 1] * v[1] + mm[4 * i + 2] * v[2] + mm[4 * i + 3] for i in range(3))
        prims = []
        for k, a, b, t in zde_prims(d, g):
            if k == 7:
                s = (mm[0] ** 2 + mm[4] ** 2 + mm[8] ** 2) ** 0.5
                prims.append((7, at(a), (b[0] * s, 0.0, 0.0), t))
            else:
                cs8 = [at((a[0] if i & 1 else b[0], a[1] if i & 2 else b[1], a[2] if i & 4 else b[2])) for i in range(8)]
                prims.append((8, tuple(min(c[j] for c in cs8) for j in range(3)), tuple(max(c[j] for c in cs8) for j in range(3)), t))
        if prims:
            out.append((o, prims))
    return out


def perso_dsg_value(d, perso, k):
    """Current value of dsgvar k of a perso (float or int), or None."""
    lv, un = d.lv, d.un
    mind = lv.ptr(lv.ptr(perso, 0xC)) if lv.ptr(perso, 0xC) else None
    dm = lv.ptr(mind, 0xC) if mind else None
    dfn = lv.ptr(lv.ptr(dm)) if dm and lv.ptr(dm) else None
    if not dfn:
        return None
    infos, (size, count) = lv.ptr(dfn, 4), un('2I', dfn, 8)
    cur = lv.ptr(dm, 8) or lv.ptr(dm, 4) or lv.ptr(dfn)
    if k >= count or not infos or not cur:
        return None
    off, typ = un('2I', infos, 16 * k)
    return un('f', cur, off)[0] if typ == 7 else un('i', cur, off)[0]


def proximity_triggers(ai):
    """Level persos whose starting schedule is the obstacle pattern (Totalski's trees, cacti and standing icicles):
        Proc9(1); PROC_18/19/20(Me, radius)          -- the perso's AI only runs while the main actor is within
                                                        radius (std game +0x2C = radius^2; GAM_0042b520 compares it
                                                        with GAM_0042a680's squared distance between the origins)
        If Equal(Dot(KW_5, dsg<g>), 0)               -- KW_5 = the main actor; dsg<g> its "just crashed" flag
        Then PROC_237(KW_5, <behaviour>)             -- force the main actor's normal behaviour (the skier's B9)
        META_29(<ms>)                                -- wait (the If is skipped while the flag is set, the wait not)
    The main actor is this AI's perso (the player). Returns [(position, radius, behaviour index, guard dsgvar or
    0xFFFF, sleep ms, (family, instance))]. Running other persos' AI in general is not done yet; this extracts the
    one effect these props have on the player."""
    d, lv = ai.d, ai.lv
    normal = {ref: int(name[1:]) for ref, name in ai.beh_names.items() if name.startswith('B')}
    out = []
    for p in d.persos():
        if p.loc == ai.perso or not lv.ptr(p.loc, 0xC):
            continue
        try:
            other = AI(d, p.loc)
        except Exception:
            continue
        mind = lv.ptr(lv.ptr(p.loc, 0xC))
        intel = lv.ptr(mind, 4) if mind else None
        cur = lv.ptr(intel, 8) if intel else None
        name = other.beh_names.get(cur)
        if not name or not name.startswith('B'):
            continue
        sched = other.behaviours[int(name[1:])].schedule
        radius = beh = guard = sleep = None
        def kw(n, k):
            return n.type == 0 and n.param == k
        def walk(ns):
            nonlocal radius, beh, guard, sleep
            for n in ns:
                c = n.children
                if n.type == 4 and n.param in (18, 19, 20) and len(c) >= 2 and kw(c[0], 4):
                    v = c[1]
                    if v.type in (10, 11):
                        radius = perso_dsg_value(d, p.loc, v.param)
                    elif v.type == 12:
                        radius = struct.unpack('<i', struct.pack('<I', v.param))[0]
                    elif v.type == 13:
                        radius = struct.unpack('<f', struct.pack('<I', v.param))[0]
                if n.type == 1 and n.param == 3 and len(c) == 2 and c[0].type == 2 and c[0].param == 0xC and \
                        len(c[0].children) == 2 and kw(c[0].children[0], 5) and c[0].children[1].type in (10, 11) and \
                        c[1].type == 12 and c[1].param == 0:
                    guard = c[0].children[1].param
                if n.type == 4 and n.param == 237 and len(c) == 2 and kw(c[0], 5) and c[1].type == 32:
                    beh = normal.get(c[1].ref)
                if n.type == 5 and n.param == 29 and beh is not None and sleep is None and c and c[0].type == 12:
                    sleep = c[0].param
                walk(c)
        walk(sched or [])
        if radius and radius > 0 and beh is not None:
            pos = tuple(p.world[3::4][:3])
            out.append((pos, float(radius), beh, 0xFFFF if guard is None else guard, sleep or 0,
                        d.perso_names(p.loc)[:3:2]))
    return out


def perso_dsg(d, perso, k):
    """Typed value of a perso's dsgvar k (its current buffer): ('int', v), ('float', v), ('vec', (x, y, z)) for vectors
    and waypoints (type 8: {u32, f32 position[3], f32 radius, ...}), ('perso', loc), or None. Widths as tc_ai.c
    dsg_width: types 0-2 one byte (0/1 signed), 3-4 two (3 signed), 7 f32, 12 vec3, the rest 4."""
    lv, un = d.lv, d.un
    mind = lv.ptr(lv.ptr(perso, 0xC)) if lv.ptr(perso, 0xC) else None
    dm = lv.ptr(mind, 0xC) if mind else None
    dfn = lv.ptr(lv.ptr(dm)) if dm and lv.ptr(dm) else None
    if not dfn:
        return None
    infos, (size, count) = lv.ptr(dfn, 4), un('2I', dfn, 8)
    cur = lv.ptr(dm, 8) or lv.ptr(dm, 4) or lv.ptr(dfn)
    if k >= count or not infos or not cur:
        return None
    off, typ = un('2I', infos, 16 * k)
    if typ in (0, 1):
        return ('int', un('b', cur, off)[0])
    if typ == 2:
        return ('int', un('B', cur, off)[0])
    if typ in (3, 4):
        return ('int', un('h' if typ == 3 else 'H', cur, off)[0])
    if typ == 7:
        return ('float', un('f', cur, off)[0])
    if typ == 12:
        return ('vec', un('3f', cur, off))
    if typ == 8:
        wp = lv.ptr(cur, off)
        return ('vec', un('3f', wp, 4)) if wp else None
    if typ == 10:
        return ('perso', lv.ptr(cur, off))
    return ('int', un('i', cur, off)[0])


# Portal ops (reader: core/src/tc_ai.c, TC_AI_POP_*). Fixed 24-byte records { u8 op, u8 kind, u16 a, u32 b, u32 c,
# f32 v[3] }.
POP_GUARD, POP_SET, POP_FORCE, POP_FORCE_REFLEX, POP_COVER, POP_WAIT, POP_TELEPORT, POP_CAMERA, POP_LEVEL, POP_AIM = range(1, 11)

# Port (2026-12-12, the user's playtest): where Totalski's spring stars land the skier, (x, y, z), and how far above the
# higher end the flight tops out (POP_AIM, tc_mec_ski_aim). The stars' own vectors (dsg0..2, kept in the scripts) sent
# him elsewhere than the original does; the user: each sends Ed forward a little, onto the ledge on the right (the first),
# onto the speed-up arrow (the second), onto "a nook up above ... more like a corridor" (the last). Found headless in
# the port's collision:
#   SYM_ressort1 (end of the green cave): the ledge 47 units on, level with the star, past a 30-unit drop; the route
#     goes on down the ramp to its left. A lower flight (rise 6) clips the ledge's edge.
#   SYM_GenRessort03 (the floating platform): NBD_HurryBen, 78 units on and 117 down.
#   SYM_ressortSecret (after the last fall): the corridor is a raised strip 36 units over the route, 85 on and 47 down,
#     with a speed-up arrow on it (SYM_hurryup4): it carries him over the hole the route drops into (SYM_Gentrou12)
#     and back onto the route past it. Rises 8 to 12 land on the arrow; lower falls short into the hole, higher
#     meets the rock slab leaning over the star.
SKI_STAR_AIMS = {'sym_ressort1': ((513.2, -333.0, -1052.8), 10.0),
                 'sym_genressort03': ((466.9, -358.0, -2462.9), 6.0),
                 'sym_ressortsecret': ((452.5, -630.0, -2771.5), 10.0)}
PORTAL_CAST = 2  # PORT flags: the record's perso runs in the cast (cast.portal_ids); core TC_AI_PORTAL_CAST


def portals(ai, strings):
    """Level persos that move the player elsewhere: the arches (gen_arche: blue in-level teleports, red level changes)
    and the zone teleports (genplainenord / gencanyon ...). They never move Ed themselves; their scripts do, in order:
      capture (Ed within the perso's activation radius, PROC_18(Me, r), or an explicit Less(FUNC_4(Ed), dsg) test;
               optionally only while Equal(Dot(Ed, dsg<k>), v)): writes Ed's dsgvars (dsg99 = Me, dsg136 = arrival
               heading, ...), forces his normal / reflex behaviour (PROC_237 / PROC_238: the walk into the arch B66,
               or the wait B15), maybe starts the cover transition (GameAction2);
      fire     (If Equal(Dot(Ed, dsg103), 1) - Ed's B106 sets it once the cover is done -, or If GameState63):
               more dsgvar writes and forcing, waits (META_29), then PROC_8 (teleport Ed and the camera to two
               positions), ChangeLevel(name) or PROC_29(name, n, place, camera place).
    Each perso's scripts are evaluated statically against its own dsgvars (the If chains on them pick one branch; an
    undecidable condition takes the branch with the capture, which opens the collectible gates) and flattened into
    op lists. Returns [(position, radius, 3x3 rows, perso id, fire kind, fire dsg, fire value, capture ops, fire ops,
    (family, instance))]; strings: dict name -> index, extended here. Persos whose effect does not fit are skipped
    (GenTransitionSubMap's zone test COND_13, Doc's cutscenes, the game-over screen ...)."""
    d, lv = ai.d, ai.lv
    fix_ed = d.perso_in_fix[0][0] if d.perso_in_fix else None
    if ai.perso != fix_ed:
        return ski_portals(ai, strings)
    persos = {p.loc: k + 1 for k, p in enumerate(d.persos())}
    normal = {ref: int(n[1:]) for ref, n in ai.beh_names.items() if n.startswith('B')}
    reflex = {ref: int(n[1:]) for ref, n in ai.beh_names.items() if n.startswith('R')}

    def cstr(loc):
        b = loc[0].data[loc[1]:loc[1] + 256]
        return b.split(b'\0')[0]

    def sid(s):
        return strings.setdefault(s.lower(), len(strings))

    def is_ed(n):
        return n.type == 24 and n.ref == fix_ed

    def ed_dsg(n):
        """Dot(Ed, dsg<k>) -> k, else None."""
        c = n.children
        if n.type == 2 and n.param == 12 and len(c) == 2 and is_ed(c[0]) and c[1].type in (10, 11):
            return c[1].param
        return None

    out = []
    for p in d.persos():
        if p.loc == ai.perso or not lv.ptr(p.loc, 0xC):
            continue
        try:
            other = AI(d, p.loc)
        except Exception:
            continue
        pos = tuple(p.world[3::4][:3])
        env = {}
        if d.perso_names(p.loc)[1] == 'HEG_GenTransitionFade':
            rec = fade_passage(d, p, persos, normal, reflex)
            if rec:
                out.append(rec)
            continue

        def value(n):
            """Static value of an expression: ('int'|'float', v), ('vec', xyz), ('self',), or None."""
            t, c = n.type, n.children
            if t == 12:
                return ('int', struct.unpack('<i', struct.pack('<I', n.param))[0])
            if t == 13:
                return ('float', struct.unpack('<f', struct.pack('<I', n.param))[0])
            if t in (10, 11):
                return env.get(n.param) or perso_dsg(d, p.loc, n.param)
            if t == 0 and n.param == 4:
                return ('self',)
            if t == 3 and n.param == 0 and not c:
                return ('vec', pos)
            if t == 3 and n.param == 3 and c:
                v = value(c[0])
                return v if v and v[0] == 'vec' else ('vec', pos) if v == ('self',) else None
            return None

        def decide(cond):
            """True / False for a condition on this perso's own dsgvars, None when it depends on anything else."""
            c = cond.children
            if cond.type == 1 and cond.param == 3 and len(c) == 2 and ed_dsg(c[0]) is None:
                a, b = value(c[0]), value(c[1])
                if a and b and a[0] in ('int', 'float') and b[0] in ('int', 'float'):
                    return a[1] == b[1]
            return None

        def contains(stmts, pred):
            return any(pred(n) or contains(n.children, pred) for n in stmts)

        def is_capture(n):
            return n.type == 4 and n.param == 237 and len(n.children) == 2 and is_ed(n.children[0])

        def is_action(n):
            return n.type == 4 and n.param in (7, 8, 29)

        def flatten(stmts):
            """Ops of a statement list; static Ifs resolved."""
            ops, i = [], 0
            while i < len(stmts):
                n, c = stmts[i], stmts[i].children
                if n.type == 0 and n.param == 0:  # If cond / Then ... / Else ...
                    then = stmts[i + 1] if i + 1 < len(stmts) and stmts[i + 1].type == 0 and stmts[i + 1].param == 1 else None
                    other_b = stmts[i + 2] if then and i + 2 < len(stmts) and stmts[i + 2].type == 0 and stmts[i + 2].param == 2 else None
                    ok = decide(c[0]) if c else None
                    if ok is None:  # undecidable: the branch with the capture or the action (collectible gates)
                        ok = not (other_b and contains(other_b.children, lambda x: is_capture(x) or is_action(x)))
                    branch = then if ok else other_b
                    if branch:
                        ops += flatten(branch.children)
                    i += 1 + (then is not None) + (other_b is not None)
                    continue
                if n.type == 2 and n.param == 11 and len(c) == 2:  # Assign
                    k = ed_dsg(c[0])
                    v = value(c[1])
                    if k is not None and v:
                        if v[0] == 'int':
                            ops.append((POP_SET, 0, k, v[1] & 0xFFFFFFFF, 0, (0, 0, 0)))
                        elif v[0] == 'float':
                            ops.append((POP_SET, 1, k, 0, 0, (v[1], 0, 0)))
                        elif v[0] == 'self':
                            ops.append((POP_SET, 2, k, 0, 0, (0, 0, 0)))
                    elif c[0].type in (10, 11) and v:
                        env[c[0].param] = v
                elif n.type == 4 and n.param in (237, 238) and len(c) == 2 and is_ed(c[0]):
                    b = (normal if n.param == 237 else reflex).get(c[1].ref)
                    if b is not None:
                        ops.append((POP_FORCE if n.param == 237 else POP_FORCE_REFLEX, 0, b, 0, 0, (0, 0, 0)))
                elif n.type == 4 and n.param == 2:
                    ops.append((POP_COVER, 0, 0, 0, 0, (0, 0, 0)))
                elif n.type == 5 and n.param == 29 and c and c[0].type == 12:
                    ops.append((POP_WAIT, 0, 0, c[0].param, 0, (0, 0, 0)))
                elif n.type == 4 and n.param == 8 and len(c) >= 4 and is_ed(c[0]):
                    a, b = value(c[1]), value(c[3])
                    if a and a[0] == 'vec':
                        ops.append((POP_TELEPORT, 0, 0, 0, 0, a[1]))
                    if b and b[0] == 'vec':
                        ops.append((POP_CAMERA, 0, 0, 0, 0, b[1]))
                elif n.type == 4 and n.param == 7 and c and c[0].type == 20 and c[0].ref:
                    ops.append((POP_LEVEL, 0, 0xFFFF, sid(cstr(c[0].ref)), 0xFFFFFFFF, (0, 0, 0)))
                elif n.type == 4 and n.param == 29 and len(c) >= 4 and all(x.type == 20 and x.ref for x in (c[0], c[2], c[3])):
                    ops.append((POP_LEVEL, 0, sid(cstr(c[3].ref)), sid(cstr(c[0].ref)), sid(cstr(c[2].ref)), (0, 0, 0)))
                i += 1
            return ops

        def blocks():
            """(guard condition or None, statements) for every top-level statement list and If-Then of the scripts."""
            for b in other.behaviours:
                for s in b.scripts + ([b.schedule] if b.schedule else []):
                    def rec(stmts, cond):
                        yield cond, stmts
                        for k, n in enumerate(stmts):
                            if n.type == 0 and n.param == 0 and k + 1 < len(stmts) and stmts[k + 1].param == 1 and n.children:
                                yield from rec(stmts[k + 1].children, n.children[0])
                                if k + 2 < len(stmts) and stmts[k + 2].type == 0 and stmts[k + 2].param == 2:
                                    yield from rec(stmts[k + 2].children, None)  # Else: unguarded
                    yield from rec(s, None)

        capture = fire = None
        radius = None
        for cond, stmts in blocks():
            if capture is None and any(is_capture(n) for n in stmts):
                capture = (cond, stmts)
            if fire is None and cond is not None and contains(stmts, is_action):
                k = ed_dsg(cond.children[0]) if cond.type == 1 and cond.param == 3 and cond.children else None
                if k is not None and value(cond.children[1]) and value(cond.children[1])[0] == 'int':
                    fire = (0, k, value(cond.children[1])[1], stmts)
                elif cond.type == 1 and cond.param == 63:
                    fire = (1, 0, 0, stmts)
            for n in stmts:
                if n.type == 4 and n.param in (18, 19, 20) and len(n.children) >= 2 and n.children[0].type == 0 \
                        and n.children[0].param == 4:
                    r = value(n.children[1])
                    if r and r[0] in ('int', 'float') and r[1] > 0:
                        radius = r[1] if radius is None else min(radius, r[1])
        if capture is None or fire is None:
            continue
        guard, cap_ops = capture[0], []
        if guard is not None and guard.type == 1 and guard.param == 5 and len(guard.children) == 2:
            a, b = guard.children  # Less(FUNC_4(Ed), dsg): within a distance of Ed
            if a.type == 3 and a.param == 4 and a.children and is_ed(a.children[0]):
                r = value(b)
                radius = r[1] if r and r[0] in ('int', 'float') else radius
        elif guard is not None and guard.type == 1 and guard.param == 3 and guard.children:
            k = ed_dsg(guard.children[0])
            v = value(guard.children[1])
            if k is not None and v and v[0] == 'int':
                cap_ops.append((POP_GUARD, 0, k, v[1] & 0xFFFFFFFF, 0, (0, 0, 0)))
            elif decide(guard) is False:
                continue
        cap_ops += flatten(capture[1])
        fire_ops = flatten(fire[3])
        if not radius or not any(op[0] in (POP_TELEPORT, POP_LEVEL) for op in fire_ops):
            continue
        # A portal sends Ed into the walk-in (B66, which ends in the cover) or starts the cover itself. Not portals:
        # GenTransitionSubMap's zone test (COND_13), the fall-off-the-map ChangeMapDebut/Fin, canyon's retry warp.
        walk_in = normal.get(next((r for r, n in ai.beh_names.items() if n == 'B66'), None))
        if not any(op[0] == POP_COVER or (op[0] == POP_FORCE and op[2] == walk_in) for op in cap_ops):
            continue
        rows = (p.world[0:3], p.world[4:7], p.world[8:11])
        out.append((pos, float(radius), rows, persos[p.loc], fire[0], fire[1], fire[2], cap_ops, fire_ops,
                    d.perso_names(p.loc)[:3:2]))
    return out


def fade_passage(d, p, persos, normal, reflex):
    """One end of a sud0 walk-in passage (HEG_GenTransitionFade: Doc's house 01/02 and 03/04, its stairs Nik_Actor2/3,
    the tower, the ice; each end's dsg1 is the other end's SuperObject). Its script, in Ed's zone (COND_13(Me, 1, Ed),
    exported by portal_zones): Ed.dsg57 := Me, dsg101 / dsg102 := the way to walk, Ed forced into B75 (stop, face along
    the passage, then B108 -> B98: walk on, TurnTowardPoint(dsg57, (0, -/+100, 0)) every tick) with reflex R4; after
    2 s Ed fades out (SetTransparency 0), moves to the other end + its dsg4 and the camera to its dsg0; arriving, the
    other end walks him out the other way for 2 s (dsg101 2) and gives him back (B103). Ed.dsg43 alternates between
    the two branches; the port does both in one record and starts the cover for the fade (the transparency is not
    modelled). Returns a portals() record, or None."""
    b75 = next((v for r, v in normal.items() if v == 75), None)
    b103 = next((v for r, v in normal.items() if v == 103), None)
    r4 = next((v for r, v in reflex.items() if v == 4), None)
    t = perso_dsg(d, p.loc, 1)
    other = d.lv.ptr(t[1], 4) if t and t[0] == 'perso' and t[1] else None  # a SuperObject: its data is the perso
    q = next((x for x in d.persos() if x.loc == other), None)
    if q is None or None in (b75, b103, r4) or q.loc not in persos:
        return None
    m, n = p.world, q.world
    off = perso_dsg(d, p.loc, 4)
    off = off[1] if off and off[0] == 'vec' else (0, 0, 0)
    arrive = tuple(n[3 + 4 * k] + off[k] for k in range(3))
    out_dir = (n[1], n[5])  # walking out: towards the other end's local +Y (TurnTowardPoint(dsg57, (0, 100, 0)))
    heading = math.atan2(out_dir[0], -out_dir[1])
    cam = perso_dsg(d, p.loc, 0)
    zero = (0, 0, 0)
    capture = [(POP_SET, 2, 57, 0, 0, zero), (POP_SET, 0, 101, 1, 0, zero), (POP_SET, 0, 102, 1, 0, zero),
               (POP_FORCE, 0, b75, 0, 0, zero), (POP_FORCE_REFLEX, 0, r4, 0, 0, zero), (POP_COVER, 0, 0, 0, 0, zero)]
    fire = ([(POP_CAMERA, 0, 0, 0, 0, tuple(cam[1]))] if cam and cam[0] == 'vec' else []) + [
        (POP_TELEPORT, 1, 0, 0, struct.unpack('<I', struct.pack('<f', heading))[0], arrive),
        (POP_SET, 0, 57, persos[q.loc], 0, zero), (POP_SET, 0, 101, 2, 0, zero),
        (POP_WAIT, 0, 0, 2000, 0, zero), (POP_FORCE, 0, b103, 0, 0, zero)]
    rows = (m[0:3], m[4:7], m[8:11])
    return (tuple(m[3::4][:3]), 4.0, rows, persos[p.loc], 1, 0, 0, capture, fire, d.perso_names(p.loc)[:3:2])


def ski_portals(ai, strings):
    """Totalski and skymap, played as the skier: a stand-in for the game's finish (there the arches capture the skier by a
    zone test and his own scripts walk him in, B7, and change level, B22, after the finish markers' cutscene-like
    sequence). The holes (SYM_GenTrou) work as in the game, their zone test (COND_13) exported as their ZDD box
    (portal_zones; the radius 8 is only the fallback): they set the skier's respawn point and fall flag, his own scripts do the rest. The arch named *Retry is the scripts' own (no record); the others
    lead to sud0 at the place the skier's B22 names for this level. Same records as portals()."""
    d, lv = ai.d, ai.lv
    persos = {p.loc: k + 1 for k, p in enumerate(d.persos())}
    arrival = {'totalski': ('heg_positionedtotalski', 'heg_positioncamtotalski'),
               'skymap': ('nbd_positionedrevientskymap', 'nbd_positioncamrevientskymap')}.get(lv.name.lower())
    start = d.fix_matrices.get(ai.perso) or next((p.world for p in d.persos() if p.loc == ai.perso), None)
    if not arrival or start is None:
        return []
    import math
    sid = lambda s: strings.setdefault(s.encode(), len(strings))
    out = []
    for p in d.persos():
        fam, model, inst = d.perso_names(p.loc)
        if model == 'SYM_GenTrou':
            # Only a hole that starts in its zone-testing behaviour (B0: PROC_18, If COND_13(Me, 1, skier)) catches the
            # skier. The others start in B1 (the respawn point when the skier's dsg3 reaches 28: killed by a deadly
            # environment, skymap's acid NBD_TrouAcid1 / 2) or in the empty B2 (skymap's lava JET_Trou5LaveBouillonnante,
            # NBD_BordelDeTrou: no script switches them on), and never test their zone.
            first = AI(d, p.loc).start_behaviour()
            if not first or not any(n.type == 1 and n.param == 13 for n in walk_nodes(first.schedule or [])):
                continue
            # A hole (its zone test, COND_13): the skier's respawn point := its own dsg0, dsg22 := 0, dsg29 := 1 (fell in);
            # his reflexes R1 / R3 then cover the screen and B10 respawns him there (SetPositionFrom(KW_5, dsg30)).
            # Also dsg31 := own dsg1 (a second point next to the respawn one); dsg32 := own dsg2 (a perso) is not
            # expressible as a portal op. The capture is the hole's ZDD zone (portal_zones), the radius only a fallback.
            spot, look = perso_dsg(d, p.loc, 0), perso_dsg(d, p.loc, 1)
            if spot and spot[0] == 'vec':
                rows = (p.world[0:3], p.world[4:7], p.world[8:11])
                ops = [(POP_SET, 3, 30, 0, 0, tuple(spot[1])), (POP_SET, 0, 22, 0, 0, (0, 0, 0))]
                if look and look[0] == 'vec':
                    ops.append((POP_SET, 3, 31, 0, 0, tuple(look[1])))
                ops.append((POP_SET, 0, 29, 1, 0, (0, 0, 0)))
                out.append((tuple(p.world[3::4][:3]), 8.0, rows, persos[p.loc], 2, 0, 0, ops, [], (fam, inst)))
            continue
        if model in ('SYM_GenHurryUp', 'SYM_Gen_Ressort'):
            # Within its activation radius (PROC_18(Me, r)) the prop writes the skier's dsgvars, then sleeps (META_29):
            #   speed arrow (HurryUp, r = own dsg0): dsg0 := 0, dsg22 := 1, dsg24 := own dsg1, dsg27 := own dsg2,
            #     dsg46 := its facing direction;
            #   spring star (Ressort, r = own dsg3): dsg41 := 0, dsg0 := own dsg4, dsg26 := 1,
            #     dsg27 := (own dsg0, dsg1, dsg2), dsg46 := 0, dsg41 := 1.
            # His own scripts do the rest (the boost, the jump).
            def num(k):
                v = perso_dsg(d, p.loc, k)
                return v[1] if v and v[0] in ('int', 'float') else 0
            m = p.world
            if model == 'SYM_GenHurryUp':
                f = (-m[1], -m[5], -m[9])  # FacingDirection: where its local -Y points
                l = math.sqrt(sum(x * x for x in f)) or 1
                spot = perso_dsg(d, p.loc, 2)
                ops = [(POP_SET, 0, 0, 0, 0, (0, 0, 0)), (POP_SET, 0, 22, 1, 0, (0, 0, 0)),
                       (POP_SET, 0, 24, int(num(1)) & 0xFFFFFFFF, 0, (0, 0, 0)),
                       (POP_SET, 3, 27, 0, 0, tuple(spot[1]) if spot and spot[0] == 'vec' else (0, 0, 0)),
                       (POP_SET, 3, 46, 0, 0, tuple(x / l for x in f))]
                radius = num(0)
            else:
                ops = [(POP_SET, 0, 41, 0, 0, (0, 0, 0)), (POP_SET, 0, 0, int(num(4)) & 0xFFFFFFFF, 0, (0, 0, 0)),
                       (POP_SET, 0, 26, 1, 0, (0, 0, 0)), (POP_SET, 3, 27, 0, 0, (float(num(0)), float(num(1)), float(num(2)))),
                       (POP_SET, 3, 46, 0, 0, (0, 0, 0)), (POP_SET, 0, 41, 1, 0, (0, 0, 0))]
                aim = SKI_STAR_AIMS.get(inst.lower()) if lv.name.lower() == 'totalski' else None
                if aim:
                    ops.append((POP_AIM, 0, 0, 0, struct.unpack('<I', struct.pack('<f', aim[1]))[0], aim[0]))
                radius = num(3)
            if radius > 0:
                rows = (m[0:3], m[4:7], m[8:11])
                out.append((tuple(m[3::4][:3]), float(radius), rows, persos[p.loc], 2, 0, 0, ops, [], (fam, inst)))
            continue
        if model not in ('SYM_Arche_Ski', 'NBD_ArcheSpePourSkiEtSky'):
            continue
        if inst.lower().endswith('retry'):
            # No stand-in since 2026-11-13: the skier's own scripts run the retry (the finish gate's dsg40 = 0; B18 walks
            # him to the arch, B7 steps in (state 228) and covers, B22 behind the cover calls GameAction0: the map starts
            # again, tc_ed_ai's restart). The stand-in's capture (radius 6) cut into that walk: its cover and teleport came
            # first, the step-in went on at the top of the run, then the scripts' own cover and restart followed.
            continue
        if lv.name.lower() == 'totalski':
            # No stand-in since 2026-11-18 either (the user: at the finish he went through it instead of his script):
            # the skier's own B22 calls ChangeMapAtPosition('sud0', .., heg_positionedtotalski, ..), which the core now
            # hands to the host. skymap's arch keeps its stand-in (not checked there).
            continue
        fire = [(POP_LEVEL, 0, sid(arrival[1]), sid('sud0'), sid(arrival[0]), (0, 0, 0))]
        rows = (p.world[0:3], p.world[4:7], p.world[8:11])
        out.append((tuple(p.world[3::4][:3]), 6.0, rows, persos[p.loc], 1, 0, 0,
                    [(POP_COVER, 0, 0, 0, 0, (0, 0, 0))], fire, (fam, inst)))
    return out


def places(d):
    """Every level perso by instance name, for PROC_29 arrivals ('heg_positionedland' = where Ed appears, '..cam..'
    the camera): [(lowercase name, position, heading)], heading as tc_heading_of (where local -Y points)."""
    import math
    out = []
    for p in d.persos():
        name = d.perso_names(p.loc)[2]
        if name:
            m = p.world
            out.append((name.lower(), tuple(m[3::4][:3]), math.atan2(-m[1], m[5])))
    return out


def transition_config(d):
    """The screen transitions (docs/PORTALS.md): the 0x30-byte block FUN_004cb350 reads from fix.gpt at 0x12a8 into
    DAT_0051b040: {u32 flags, RND channel, kind, threshold, range, ptr effect A, ptr effect B} for the cover, then
    {kind, threshold, range, effect A, effect B} for the reveal. Effect = {ptr variant list, ?, u32 count, ptr sprite,
    f32 +0x10..+0x30 (A: start, end, current, speed; B: radius start, end, current, speed, current speed, acceleration,
    angle start, current angle, spin)}; variant = {ptr next, ?, ?, ptr texture file name}.
    Returns ((cover threshold, range), (reveal threshold, range), [cover A, cover B, reveal A, reveal B] as
    (fields[9], [texture names]))."""
    lv, g = d.lv, d.lv.fix_gpt
    base = 0x12A8
    un = lambda o: struct.unpack_from('<I', g.data, base + o)[0]
    effects = []
    for off in (0x14, 0x18, 0x28, 0x2C):
        e = lv.ptr((g, base + off))
        if e is None:
            raise ValueError('fix.gpt transition block not found at 0x12a8')
        n = d.un('I', e, 8)[0]
        names, node = [], lv.ptr(e, 0)
        for _ in range(n):
            names.append(node[0].data[lv.ptr(node, 0xC)[1]:].split(b'\0')[0].decode('latin-1').replace('\\', '/'))
            node = lv.ptr(node, 0)
        effects.append((d.un('9f', e, 0x10), names))
    return (un(0xC), un(0x10)), (un(0x20), un(0x24)), effects


def light_persos(d):
    """The level persos whose scripts call PROC_283 = SetLightSet(set, duration ms, absolute) (DECOMP.md "sud0's day /
    night cycle"), as AIs: they drive the baked light set, and the core runs their scripts (the .ttlv's LAIS). sud0:
    perso 325, the day / night cycle (a random start set, then one set on over 10-60 s every 90-180 s); Land: perso
    225 YBA_LightMaker, lightning (sets 1 and 2 flashed for 50-150 ms, once or twice every 5-15 s (three times only when
    RandomInt(1, 3) gives its max), then back to set 0 over 1 s). No other level has one."""
    def calls(ns):
        return any((n.type == 4 and n.param == 283) or calls(n.children) for n in ns)
    if d.se:  # another primitive numbering in the Special Edition (docs/SE.md)
        return []
    out = []
    for p in d.persos():
        if not d.lv.ptr(p.loc, 0xC):
            continue
        try:
            a = AI(d, p.loc)
        except Exception:
            continue
        if any(calls(s) for b in a.behaviours for s in b.scripts + ([b.schedule] if b.schedule else [])):
            out.append(a)
    return out


def started_by_others(ai):
    """(normal, reflex) behaviour locations another perso puts this perso in when it takes over from the fix Ed, or
    None each: a schedule that deactivates the fix Ed (PROC_6) and sets this perso's behaviours with PROC_237 /
    PROC_238 (set the normal / reflex behaviour of a perso; the last call wins). Totalski's start trigger (perso
    0x60ae7, its first schedule) and skymap's (0x6bc43, B2) send the skier to its riding start this way; the
    skier's own initial behaviour B0 is empty."""
    return _takeover(ai)[0]


def start_chain(ai):
    """The normal behaviours the takeover (started_by_others) puts this perso in before the last one, in order, as
    locations. Totalski's and skymap's start triggers run ForceBehaviour(skier, B4), Proc9(1), ForceReflex(skier, R1),
    ForceBehaviour(skier, B2): Proc9(1) ends the trigger's frame after the next statement (AI_0048eab0), so the skier
    thinks once in B4, whose schedule sets him up (his turn rates, the fix Ed's hit points, state 119: sitting on the
    board at the gate) before B2 waits for Jump. The .ttai's STRT; before 2026-11-13 only the last call counted, B4
    never ran and he waited in state 0, a walker's."""
    return _takeover(ai)[1]


def _takeover(ai):
    d, found, chain = ai.d, [None, None], []
    fix_ed = d.perso_in_fix[0][0] if d.perso_in_fix else None
    if ai.perso == fix_ed:
        return found, chain
    for p in d.persos():
        if p.loc == ai.perso:
            continue
        for b in AI(d, p.loc).behaviours:
            calls = [n for n in b.schedule or [] if n.type == 4 and len(n.children) >= 1]
            if not any(n.param == 6 and n.children[0].ref == fix_ed for n in calls):
                continue
            for n in calls:
                if n.param in (237, 238) and len(n.children) == 2 and n.children[0].ref == ai.perso:
                    if n.param == 237 and found[0] is not None:
                        chain.append(found[0])
                    found[n.param - 237] = n.children[1].ref
    return found, chain


def _dsg_parts(d, perso):
    """(infos [(offset, type)], buffer location, size) of a perso's dsgvars (perso_dsg_block's layout), or None."""
    lv = d.lv
    brain = lv.ptr(perso, 0xC)
    m = lv.ptr(brain) if brain else None
    dm = lv.ptr(m, 0xC) if m else None
    if not dm:
        return None
    dfn = lv.ptr(lv.ptr(dm))
    infos, (size, count) = lv.ptr(dfn, 4), d.un('2I', dfn, 8)
    src = lv.ptr(dm, 4) or lv.ptr(dfn)
    return [d.un('2I', infos, 16 * i) for i in range(count)], src, size


DSG_SAVE_PLAYER, DSG_SAVE_LEVEL, DSG_KEPT = 1, 2, 4
RESTART = 4  # the init reason GAM_Initeng_0040ea30 gives every perso on a restart (GAM_Objinit_00419f20)


def dsg_save_flags(d, perso):
    """Per dsgvar, how the game saves it (perso_dsg_block's fifth byte): the info's third word is the save module's
    flags (SAI_SAI_Save_00481b90 tests 0xA00: "save the current value"): 0x200 with the player's save (the fix Ed's
    progress variables), 0x800 with the level's own file (GAM_00421500 writes <level>.sav on the way out of a level,
    GAM_004219e0 reads it back on the way in): a pickup's "still here" (the bonuses' dsg0), World's counts. The fourth
    word says when the variable goes back to its initial value: AI_004875a0(mind, why) copies it back where why <= word.
    A restart (a death, a change of sub-map) comes with why 4, so a lower word keeps the value through one: DSG_KEPT
    (1 for the level-saved ones, 0 for the fix Ed's progress; 4 for nearly all the rest; docs/ENGINE.md "Restarts")."""
    parts = _dsg_parts(d, perso)
    if not parts:
        return []
    lv = d.lv
    dm = lv.ptr(lv.ptr(lv.ptr(perso, 0xC)), 0xC)  # as _dsg_parts: brain -> mind -> dsgMem
    infos = lv.ptr(lv.ptr(lv.ptr(dm)), 4)
    out = []
    for i in range(len(parts[0])):
        save, again = d.un('2I', infos, 16 * i + 8)
        out.append((DSG_SAVE_PLAYER if save & 0x200 else 0) | (DSG_SAVE_LEVEL if save & 0x800 else 0) |
                   (DSG_KEPT if again < RESTART else 0))
    return out


def _perso_ways(d, perso):
    """A perso's ways (perso +0x1C, the MS_Way: {ptr list, ...}; list {head, tail, n}; node {next, prev, list, way,
    u8 current waypoint, u8 link step, u8 previous waypoint (0xFF none), u8 saved link step}; way {ptr waypoints (ptr[n]),
    ptr links (ptr[n - 1]), u8 n, u8 current, u8 previous, ...}): [[waypoint location, ...] per way], in list order
    (the scripts' way index, GAM_004257f0: the n-th node). A node without a way keeps its place, empty."""
    lv, un = d.lv, d.un
    ms = lv.ptr(perso, 0x1C)
    lst = lv.ptr(ms) if ms else None
    node = lv.ptr(lst) if lst else None
    out = []
    while node and len(out) < 64:
        way = lv.ptr(node, 0xC)
        pts = []
        if way:
            arr = lv.ptr(way)
            pts = [lv.ptr(arr, 4 * i) for i in range(un('B', way, 8)[0])] if arr else []
        out.append([w for w in pts if w])
        node = lv.ptr(node)
    return out


def waypoints(d):
    """The level's waypoints (the .ttlv WAYS chunk: ways_chunk), numbered from 1 (0: none) in a fixed order so the .ttlv
    and the .ttai, written by separate runs, agree: the level's persos (d.persos(), then the player and the fix persos),
    each with its ways' waypoints, its script nodes' (type 29) and its waypoint dsgvars' (type 8). A waypoint (0x1C
    bytes, AI_0048dcf0): u32, f32 position[3] (in its father's axes when it has one), f32 radius (+0x10,
    GEN_GetFloat10_00432030: the GoTo meta-actions' arrival distance), u32, ptr father SuperObject (+0x14).
    Returns {location: index}. Cached on d."""
    if getattr(d, '_waypoints', None) is not None:
        return d._waypoints
    lv = d.lv
    table, models = {}, set()

    def add(w):
        if w and w not in table:
            table[w] = len(table) + 1
    owners = [p.loc for p in d.persos()]
    for loc in [d.player()] + [p for p, _ in d.perso_in_fix]:
        if loc and loc not in owners:
            owners.append(loc)
    for loc in owners:
        for way in _perso_ways(d, loc):
            for w in way:
                add(w)
        try:
            a = AI(d, loc)
        except Exception:
            a = None
        if a and a.model not in models:
            models.add(a.model)
            for n in a.nodes():
                if n.type == 29:
                    add(n.ref)
        parts = _dsg_parts(d, loc)
        if parts:
            infos, src, size = parts
            for off, typ in infos:
                if typ == 8 and off + 4 <= size:
                    add(lv.ptr(src, off))
    d._waypoints = table
    return table


def particle_sources(d):
    """The level's particle sources (the .ttlv PRTC chunk: particles_chunk), numbered from 0 in a fixed order so the
    .ttlv and the .ttai, written by separate runs, agree: the type 37 script nodes (Proc_SetParticleGenerator, PROC
    214's argument) of the level's persos, then the player and the fix persos, each model once. Returns {location:
    index}. Cached on d. docs/ENGINE.md "Particles"."""
    if getattr(d, '_particles', None) is not None:
        return d._particles
    table, models = {}, set()
    owners = [p.loc for p in d.persos()]
    for loc in [d.player()] + [p for p, _ in d.perso_in_fix]:
        if loc and loc not in owners:
            owners.append(loc)
    for loc in owners:
        try:
            a = AI(d, loc)
        except Exception:
            continue
        if a.model in models:
            continue
        models.add(a.model)
        for n in a.nodes():
            if n.type == 37 and n.ref and n.ref not in table and d.lv.ptr(n.ref) and d.lv.ptr(n.ref, 4):
                table[n.ref] = len(table)
    d._particles = table
    return table


PRTC_SPRITES, PRTC_LINES, PRTC_POINTS = 4, 3, 2  # the particle system's type (S +0xC): FUN_0047f200's three kinds


def particles_chunk(d, texture_id):
    """PRTC (core tc_level.c read_particles; docs/ENGINE.md "Particles"): u16 n, u16 0, n x 252-byte records, one per
    particle source (REF37, particle_sources). A source (MSPrtSrc, read 2026-11-20) is {+0 generator G, +4 particle
    system S, +8 field E, +0xC environment mask, +0x10 / +0x1C the field's offsets from its perso, +0x28 offsets set,
    +0x29 the field follows the perso, +0x2A the ceiling test, +0x2C its distance}. Record:
      u8 type (S +0xC: 2 points, 3 lines, 4 sprites), emit (G +0: 0 never, 1 always, 2 by chance, 3 counted), count mode
         (G +0xE: 0 fixed, 1 random), position mode (G +0x16: 0 a point, 1 a parallelogram, 2 a parallelepiped),
         transform (G +0x17: 0 rotated, 1 translated, 2 both), life mode (G +0x5C: 0 forever, 1 fixed, 2 random),
         spread (G +0x68: sprites start up to 30 lower), shape (E +0: 0 box, else sphere)
      u8 follow (+0x29), ceiling (+0x2A), deflector (E +0x3C), blend (0 alpha, 1 additive: texture flag 0x20, "_AD")
      u16 max (S +0), i16 count (G +0x10), i16 count lo, hi (G +0x12, +0x14), i16 counter every, modulo (G +8, +0xA)
      u32 environment mask (+0xC: 0xFFFFFFFF none; bit 0 water allowed, bit 1 air allowed)
      i32 texture (.ttlv TEXS; -1 none: lines)
      f32 chance (G +4), corner[4][3] (G +0x18, +0x24, +0x30, +0x48), direction[3] (G +0x3C), speed (G +0x54),
          jitter (G +0x58), life, life max (G +0x60, +0x64)
      f32 box min[3], max[3] (E +4, +0x10), centre[3] (E +0x1C), radius (E +0x28), acceleration[3] (E +0x2C),
          jitter (E +0x38), deflector a[3], b[3] (E +0x40, +0x4C)
      f32 offset min[3], max[3] (+0x10, +0x1C: as GAM_0042e1a0 sets them at the first PROC 214 when +0x28 is 0: the
          field's box, or its centre, copied), ceiling distance (+0x2C)
      f32 half size[2] (sprites: the element's sprite x its info's scale), ambient[3], diffuse[3] (the material's)"""
    lv, un = d.lv, d.un
    table = particle_sources(d)
    out = bytearray(struct.pack('<HH', len(table), 0))
    for R in sorted(table, key=table.get):
        G, S, E = lv.ptr(R, 0), lv.ptr(R, 4), lv.ptr(R, 8)
        b = lambda loc, o: un('B', loc, o)[0] if loc else 0
        h = lambda loc, o: un('h', loc, o)[0] if loc else 0
        f = lambda loc, o, n=1: un(f'{n}f', loc, o) if loc else (0.0,) * n
        typ = h(S, 0xC)
        shape = un('I', E)[0] if E else 0
        off_min, off_max = f(R, 0x10, 3), f(R, 0x1C, 3)
        if E and b(R, 0x29) and not b(R, 0x28):  # GAM_0042de80 -> GAM_0042e1a0
            if shape == 0:
                off_min, off_max = f(E, 4, 3), f(E, 0x10, 3)
            else:
                off_min = f(E, 0x1C, 3)
        tex, blend, half, amb, dif = -1, 0, (0.0, 0.0), (1.0, 1.0, 1.0), (0.0, 0.0, 0.0)
        geo = lv.ptr(S, 8) if S else None
        ne = un('I', geo, 20)[0] if geo else 0
        types = un(f'{ne}H', lv.ptr(geo, 24)) if ne else ()
        el = lv.ptr(lv.ptr(geo, 28), 0) if types else None
        mat = None
        if types and types[0] == 3 and el:  # sprites (level.read_sprites)
            sp = lv.ptr(el, 4)
            info = lv.ptr(sp, 4) if sp else None
            sx, sy = un('2f', sp, 8) if sp else (1.0, 1.0)
            scale = lv.ptr(info, 0xC) if info else None
            hx, hy = un('2f', scale) if scale else (0.5, 0.5)
            half = (abs(hx * sx), abs(hy * sy))
            mp = lv.ptr(info, 0x14) if info else None
            mat = d.material(lv.ptr(mp)) if mp else None
        elif types and types[0] == 6 and el:  # lines (FUN_00448bf0): the element's material list, entry 0
            ml = lv.ptr(el, 0xC)
            mat = d.material(lv.ptr(ml)) if ml else None
        if mat is not None:
            amb, dif = tuple(mat.ambient[:3]), tuple(mat.diffuse[:3])
            if mat.texture is not None:
                tex = texture_id(mat.texture)
                blend = 1 if mat.texture.flags & 0x20 else 0
        out += struct.pack('<8B4BH5hIi', typ, b(G, 0), b(G, 0xE), b(G, 0x16), b(G, 0x17), b(G, 0x5C), b(G, 0x68),
                           1 if shape else 0, b(R, 0x29), b(R, 0x2A), b(E, 0x3C), blend, max(0, h(S, 0)),
                           h(G, 0x10), h(G, 0x12), h(G, 0x14), h(G, 8), h(G, 0xA), un('I', R, 0xC)[0], tex)
        out += struct.pack('<20f', f(G, 4)[0], *f(G, 0x18, 3), *f(G, 0x24, 3), *f(G, 0x30, 3), *f(G, 0x48, 3),
                           *f(G, 0x3C, 3), f(G, 0x54)[0], f(G, 0x58)[0], f(G, 0x60)[0], f(G, 0x64)[0])
        out += struct.pack('<20f', *f(E, 4, 3), *f(E, 0x10, 3), *f(E, 0x1C, 3), f(E, 0x28)[0], *f(E, 0x2C, 3),
                           f(E, 0x38)[0], *f(E, 0x40, 3), *f(E, 0x4C, 3))
        out += struct.pack('<7f', *off_min, *off_max, f(R, 0x2C)[0])
        out += struct.pack('<8f', *half, *amb, *dif)
    return bytes(out)


def ways_chunk(d):
    """WAYS (core tc_level.c read_ways; docs/ENGINE.md "Ways and waypoints"): u16 n_waypoints, u16 n_persos,
    n_waypoints x { f32 position[3], f32 radius, u16 father (its perso's id: level perso k + 1; 0 none: world axes),
    u16 0 }, n_persos x { u16 perso id, u16 n_ways, n_ways x { u16 n_points, n_points x u16 waypoint (1-based) },
    padded to 4 }. The ways' links are not exported: every link in the 21 retail levels is type 0 (straight; link +0x38),
    whose GoOverWay goes waypoint to waypoint. The Special Edition's (2026-11-22) are laid out as retail's (the SE exe's
    WP_fnuw_WayPoint_SizeOf 0x1C, WP_fnv_WayPoint_GetVertex +4, GetRadius +0x10, GetSuperObject +0x14; WP_fnv_Way_Alloc:
    ptr waypoints, ptr links, u8 n; its link's type at +0x38 too), and all 417 links of its levels are type 0 as well;
    its persos are numbered from cast.SE_ID_BASE, as its cast's are."""
    from .cast import SE_ID_BASE
    lv, un = d.lv, d.un
    table = waypoints(d)
    base = SE_ID_BASE if d.se else 0
    ids = {p.loc: base + k + 1 for k, p in enumerate(d.persos())}
    out = bytearray(struct.pack('<HH', len(table), 0))
    for w in sorted(table, key=table.get):
        father = lv.ptr(w, 0x14)
        fp = lv.ptr(father, 4) if father and un('I', father)[0] == 4 else None
        out += struct.pack('<4fHH', *un('3f', w, 4), un('f', w, 0x10)[0], ids.get(fp, 0), 0)
    n = 0
    for p in d.persos():
        ways = _perso_ways(d, p.loc)
        if not ways:
            continue
        n += 1
        rec = struct.pack('<HH', ids[p.loc], len(ways))
        for way in ways:
            rec += struct.pack(f'<H{len(way)}H', len(way), *(table[w] for w in way))
        out += rec + b'\0' * (-len(rec) % 4)
    struct.pack_into('<H', out, 2, n)
    return bytes(out)


def perso_dsg_block(d, perso, ids=None):
    """A perso's dsgvars as the .ttai writes them (u16 count, u16 0, u32 size, count x {u32 offset, u8 type, u8 save
    (dsg_save_flags; 0 before 2026-11-13, the Special Edition's before 2026-12-16), 2 pad}, the buffer padded to 4), and the count. mind +0xC dsgMem {ptr -> ptr def, ptr initial buffer, ptr current buffer}; def
    {ptr default buffer, ptr infos (16 B {u32 offset, u32 type, ...}), u32 buffer size, u32 count}. A waypoint (type 8)
    holds its number in the level's table (waypoints(): 1-based, 0 none) instead of the snapshot's pointer.
    A perso (type 10) holds its id as the scripts' perso nodes number them (ids: {perso location: id}, default
    LevelData.perso_ids(); 0 none) instead of the snapshot's pointer, which is the perso's SuperObject (its +4 is the
    perso; a few point at the perso itself). Before 2026-11-11 the pointer went out raw and named no perso: every
    reference a level designer stored in a dsgvar was dead (cavedoc: the crate helpers' crate, the falling platforms'
    chain, the toaster cameras' toasters). The Special Edition's persos have cast.py's ids (without ids: the raw pointers); its waypoints are numbered
    as retail's (2026-11-22)."""
    dsg, buf = [], b''
    parts = _dsg_parts(d, perso)
    if parts:
        dsg, src, size = parts
        buf = bytearray(d.un(f'{size}B', src))
        table = waypoints(d)
        ids = ids if ids is not None else None if d.se else d.perso_ids()
        for off, typ in dsg:
            if typ == 8 and off + 4 <= size:
                struct.pack_into('<I', buf, off, table.get(d.lv.ptr(src, off), 0))
            elif typ == 10 and ids is not None and off + 4 <= size:
                ptr = d.lv.ptr(src, off)
                so = d.lv.ptr(ptr, 4) if ptr else None
                struct.pack_into('<I', buf, off, ids.get(ptr) or ids.get(so) or 0)
            elif typ == 17 and ids is not None and off + 8 <= size:
                # an array (Operator_Array, OP 26): u32 element type, u32 count, count x u32; its persos (element type
                # 10) as ids too (cock01's skating fridges force the platforms of theirs)
                etype, count = struct.unpack_from('<2I', buf, off)
                for k in range(count if etype == 10 and count < 64 else 0):
                    if off + 8 + 4 * k + 4 > size:
                        break
                    ptr = d.lv.ptr(src, off + 8 + 4 * k)
                    so = d.lv.ptr(ptr, 4) if ptr else None
                    struct.pack_into('<I', buf, off + 8 + 4 * k, ids.get(ptr) or ids.get(so) or 0)
        buf = bytes(buf)
    out = struct.pack('<HHI', len(dsg), 0, len(buf))
    saves = dsg_save_flags(d, perso) if dsg else []
    for k, (off, typ) in enumerate(dsg):
        out += struct.pack('<IBB2x', off, typ, saves[k] if k < len(saves) else 0)
    return out + buf + b'\0' * (-len(buf) % 4), len(dsg)


def button_order(ai):
    """{button entry location: index} as export() numbers the perso's buttons (first use, in its script order)."""
    order = {}
    def rec(n):
        if n.type == 14 and n.ref:
            order.setdefault(n.ref, len(order))
        for c in n.children:
            rec(c)
    for b in ai.behaviours:
        for s in ([b.schedule] if b.schedule else []) + b.scripts:
            for r in s:
                rec(r)
    return order


def export(ai, path, behaviours=None, main_buttons=None, tables=False, perso_ids=None):
    """Write the perso's AI as .ttai (format above). Returns a summary dict. path None: returns (the SCPT chunk's
    body, unresolved references by node type) without writing anything (a perso that runs only its scripts).
    behaviours: {behaviour location: index | 0x10000 for reflexes} of other persos' models, for references into them
    (ForceBehaviour(Ed, ...), InBehaviour(Ed, ...): cast.py); the index is within the model that owns it.
    main_buttons: button_order() of the main actor: this perso's button nodes then index his buttons (the core reads
    his counters: a scripts-only perso has no buttons of its own)."""
    d, lv = ai.d, ai.lv
    beh_index = {}
    lists = []
    for off, flag in ((0, 0), (4, 0x10000)):
        lst = lv.ptr(ai.model, off)
        arr = lv.ptr(lst) if lst else None
        n = d.un('I', lst, 4)[0] if lst else 0
        lists.append(n if arr else 0)
        for i in range(n if arr else 0):
            beh_index[(arr[0], arr[1] + 12 * i)] = flag | i
    # perso_ids: {location: id} instead of level perso k + 1 (cast.chunk: the Special Edition's own id range)
    persos = dict(perso_ids) if perso_ids else dict(d.perso_ids())  # level persos k + 1, then the spawnables
    persos[ai.perso] = 0
    buttons, strings, vectors = {}, {}, {}
    btn = None
    unresolved = collections.Counter()

    def cstr(loc):
        b = bytes(d.un('256B', loc)) if loc[1] + 256 <= len(loc[0].data) else loc[0].data[loc[1]:]
        return b.split(b'\0')[0]

    def resolve(n):
        nonlocal btn
        t, ref = n.type, n.ref
        if t == 21:  # a dialogue (Action_SpeakAndWaitEnd): its 1-based index in the level's SPCH, by the node's address
            return d.speech().at(n.loc)
        if t == 34:  # a sound event: snapshot pointer -> global event index
            from .sfx import event_index
            if n.event is not None:
                return n.event
            k = event_index(n.param)
            return k if k is not None else 0xFFFFFFFF
        if t == 14 and ref and main_buttons is not None:
            return main_buttons.get(ref, 0xFFFFFFFF)
        if t == 14 and ref:
            if btn is None:
                btn = Buttons(d, ref)
            return buttons.setdefault(ref, len(buttons))
        if t == 15 and ref:
            return vectors.setdefault(ref, len(vectors))
        if t == 20 and ref:
            return strings.setdefault(ref, len(strings))
        if t == 24 and ref in persos:
            return persos[ref]
        if t == 25 and ref in ai.state_index:
            return ai.state_index[ref]
        if t == 32 and ref in beh_index:
            return beh_index[ref]
        if t == 32 and behaviours and ref in behaviours:
            return behaviours[ref]
        if t == 22 and ref:  # a family: its index (family +0xC = the std game's +0, the names table 0)
            return d.un('I', ref, 0xC)[0]
        if t == 31 and ref and not d.se:  # a font (Proc_DisplayString ...): its rank in the fix's list (hud.tthd FONT)
            from .hud import font_index
            got = font_index(d.lv).get(ref)
            if got is not None:
                return got
        if t == 31 and ref and d.se:  # the Special Edition's: retail's font of the same name (FixFont, FontEd ...)
            from .hud import font_records, retail_font_rank
            name = dict(font_records(d.lv)).get(ref)
            got = retail_font_rank(name) if name else None
            if got is not None:
                return got
        if t == 30 and d.se:  # a text: the Special Edition's own numbering -> retail game.dsb's record of that name
            got = se_text_index(n.param)
            if got is not None:
                return got
        if t == 27 and ref:  # a sector (Proc_TranslateSector ...): its index in the .ttlv SECT
            got = d.sector_index(ref)
            if got is not None:
                return got
        if t == 28 and ref:  # a water surface (Proc_MoveSurfaceHeight ...): its index in the .ttlv SECT heights
            got = {loc: k for k, (loc, _, _) in enumerate(d.surfaces())}.get(ref)
            if got is not None:
                return got
        if t == 29:  # a waypoint: its number in the level's table (waypoints(), the .ttlv WAYS)
            got = waypoints(d).get(ref, 0) if ref else 0
            if got or not ref:
                return got
        if t == 37 and ref:  # a particle source (PROC 214): its index in the .ttlv PRTC
            got = particle_sources(d).get(ref)
            if got is not None:
                return got
        if ref is not None or t in (14, 15, 20, 24, 25, 32):
            unresolved[t] += 1
            return 0xFFFFFFFF
        return n.param

    nodes, scripts, listing = [], [], []
    names = load_names()

    def add_script(roots, title):
        scripts.append(len(nodes))
        listing.append(f'--- script {len(scripts) - 1}: {title}')

        def rec(n):
            listing.append(f'{len(nodes):6d} {"  " * (n.depth - 1)}{label(ai, n, names)}')
            nodes.append((resolve(n), n.type, n.depth))
            for c in n.children:
                rec(c)
        for r in roots:
            rec(r)
        nodes.append((0, NODE_END, 0))
        return len(scripts) - 1

    behs = []
    for b in ai.behaviours:
        name = f'{"R" if b.reflex else "B"}{b.index}'
        sched = add_script(b.schedule, name + ' schedule') if b.schedule else -1
        first = len(scripts)
        for k, s in enumerate(b.scripts):
            add_script(s, f'{name} rule {k}')
        behs.append((sched, first, len(b.scripts)))

    mind = lv.ptr(lv.ptr(ai.perso, 0xC))
    initial = []
    for off in (4, 8):
        intel = lv.ptr(mind, off)
        cur = lv.ptr(intel, 8) if intel else None
        initial.append(beh_index.get(cur, 0xFFFF) & 0xFFFF)
    for k, ref in enumerate(started_by_others(ai)):
        if ref in beh_index:
            initial[k] = beh_index[ref] & 0xFFFF

    ids = dict(perso_ids) if perso_ids else d.perso_ids()  # perso dsgvars: as the perso nodes (not 0 = Me: an id)

    def dsg_block(perso):
        return perso_dsg_block(d, perso, ids)
    own_dsg, n_dsg = dsg_block(ai.perso)

    out, parts = bytearray(), []

    def cut(tag):  # the bytes since the last cut become chunk `tag`
        parts.append((tag, bytes(out)))
        out.clear()
    out += struct.pack('<I', len(nodes))
    for param, typ, depth in nodes:
        out += struct.pack('<IBBH', param & 0xFFFFFFFF, typ, depth, 0)
    out += struct.pack('<I', len(scripts)) + b''.join(struct.pack('<I', s) for s in scripts)
    out += struct.pack('<HH', *lists)
    for sched, first, n in behs:
        out += struct.pack('<iHH', sched, first, n)
    out += struct.pack('<HH', *initial)
    out += own_dsg
    cut('SCPT')
    if path is None:  # only the scripts (a level perso for the .ttlv's LAIS: ttlv.py)
        if tables:  # ... and the bodies of the STRS and VECS they index (cast.py: a cast entry's tables)
            t = struct.pack('<H', len(strings)) + b''.join(struct.pack('<H', len(x)) + x for x in map(cstr, strings))
            t += struct.pack('<H', len(vectors)) + b''.join(struct.pack('<3f', *d.un('3f', ref)) for ref in vectors)
            return parts[0][1], dict(unresolved), t
        return parts[0][1], dict(unresolved)

    # states (family list order = state index)
    from .level import forward_stride
    keys = d.state_anim_keys(ai.states)
    strides = {k: forward_stride(d.read_a3d(lv.ptr(lv.ptr(ai.states[k], 0xC), 0x28))) for k in set(keys) - {-1}}
    st_rows, cards = [], {}
    drops = pose_drops(d, ai.perso, keys)
    roots = root_motion(d, ai.states, keys)
    sphere_sets, state_sets = zdm_sets(d, ai.perso, len(ai.states))
    for s in ai.states:
        c = lv.ptr(s, 0x30)
        card = cards.setdefault(c, len(cards)) if d.mechanics_card(c) else 0xFFFF
        nxt = lv.ptr(s, 0x28)
        ar = lv.ptr(s, 0xC)
        n_frames = d.un('H', ar, 4)[0] if ar else 0
        speed = d.un('B', s, 0x3B)[0] or (d.un('B', ar, 6)[0] if ar else 0)
        flags, repeats = d.un('B', s, 0x3C)[0], d.un('B', s, 0x3A)[0]
        trans, prohib = [], []
        e = lv.ptr(s, 0x10)
        while e and len(trans) < 512:
            tgt, via = lv.ptr(e, 0xC), lv.ptr(e, 0x10)
            if tgt in ai.state_index and via in ai.state_index:
                trans.append((ai.state_index[tgt], ai.state_index[via]))
            e = lv.ptr(e)
        e = lv.ptr(s, 0x1C)
        while e and len(prohib) < 512:
            tgt = lv.ptr(e, 0xC)
            if tgt in ai.state_index:
                prohib.append(ai.state_index[tgt])
            e = lv.ptr(e)
        k, me = keys[len(st_rows)], len(st_rows)
        ground = strides.get(k, 0.0) if ai.state_index.get(nxt, -1) == me else 0.0  # looping cycles only
        st_rows.append((ai.state_index.get(nxt, -1), n_frames, speed, flags, trans, prohib, repeats, k & 0xFFFF, ground, card, drops.get(k, 0.0)))
    p3d = lv.ptr(ai.perso)
    init_state = ai.state_index.get(lv.ptr(p3d, 0), 0) if p3d else 0

    out += struct.pack('<HH', len(st_rows), init_state)
    for nxt, nf, speed, flags, trans, prohib, repeats, anim, ground, card, drop in st_rows:
        out += struct.pack('<hHBBHHBBHHff', nxt, nf, speed, flags, len(trans), len(prohib), repeats, 0, anim, card, ground,
                           drop)
        out += b''.join(struct.pack('<HH', *t) for t in trans) + b''.join(struct.pack('<H', p) for p in prohib)
    cut('STAT')
    out += struct.pack('<HH', len(buttons), 0)
    button_rows = []
    for ref in buttons:
        mask, kind, lo, hi = btn.leaves(ref[1])
        button_rows.append((ref[1], mask, kind, lo, hi))
        out += struct.pack('<HBBhh', mask, kind, 0, lo, hi)
    cut('BTNS')
    out += struct.pack('<H', len(strings))
    for ref in strings:
        s = cstr(ref)
        out += struct.pack('<H', len(s)) + s
    cut('STRS')
    out += struct.pack('<H', len(vectors))
    for ref in vectors:
        out += struct.pack('<3f', *d.un('3f', ref))
    cut('VECS')
    used = sorted({p for p, t, _ in nodes if t == 24 and p not in (0, 0xFFFFFFFF)})
    by_id = {k: loc for loc, k in persos.items()}
    fix = [x[0] for x in d.perso_in_fix]
    out += struct.pack('<HH', len(used), 0)
    for k in used:
        role = fix.index(by_id[k]) if by_id[k] in fix[1:3] else 0
        out += struct.pack('<HBB', k, role, 0) + dsg_block(by_id[k])[0]
    cut('PRSO')
    out += struct.pack('<HH', len(cards), 0)
    for c in cards:
        t, words = d.mechanics_card(c)
        out += struct.pack(f'<II{len(words)}I', t, len(words), *words)
    cut('CARD')
    root_rows, root_index = [], []
    for k in keys:
        rows = roots.get(k, [])
        root_index.append((len(root_rows), len(rows)))
        root_rows += rows
    out += struct.pack('<I', len(root_rows)) + b''.join(struct.pack('<3f', *r) for r in root_rows)
    for (first, n), zs in zip(root_index, state_sets):
        out += struct.pack('<IHH', first, n, zs)
    out += struct.pack('<HH', len(sphere_sets), 0)
    for zs in sphere_sets:
        out += struct.pack('<HH', len(zs), 0) + b''.join(struct.pack('<4f', *z[:4]) for z in zs)
    cut('BODY')
    out += struct.pack('<H', len(sphere_sets)) + b''.join(
        struct.pack('<H', len(zs)) + b''.join(struct.pack('<2H2f', *z[4:8]) for z in zs) for zs in sphere_sets)
    cut('ZDMF')
    out += zde_block(d, ai.perso, len(ai.states))
    cut('ZDES')
    triggers = proximity_triggers(ai)
    out += struct.pack('<HH', len(triggers), 0)
    for pos, radius, beh, guard, sleep_ms, _ in triggers:
        out += struct.pack('<4fHHI', *pos, radius, beh, guard, sleep_ms)
    cut('TRIG')
    names = {}
    gates = portals(ai, names)
    from . import cast as cast_mod
    in_cast = cast_mod.portal_ids(d) if ai.perso == d.player() else set()
    out += struct.pack('<HH', len(gates), 0)
    for pos, radius, rows, perso, fire, fire_dsg, fire_value, cap, fire_ops, _ in gates:
        sector = d.perso_sector(d.persos()[perso - 1].loc)
        out += struct.pack('<4f9fHBBHHiHH', *pos, radius, *[x for r in rows for x in r], perso, fire,
                           PORTAL_CAST if perso in in_cast else 0, fire_dsg, 0,
                           struct.unpack('<i', struct.pack('<I', fire_value & 0xFFFFFFFF))[0],
                           0xFFFF if sector is None else sector, 0)
        out += struct.pack('<HH', len(cap), len(fire_ops))
        for op, kind, a, b, c, v in cap + fire_ops:
            out += struct.pack('<BBHII3f', op, kind, a, b & 0xFFFFFFFF, c & 0xFFFFFFFF, *v)
    place_rows = places(d)
    out += struct.pack('<H', len(names))
    for n in names:
        out += struct.pack('<H', len(n)) + n
    cut('PORT')
    out += struct.pack('<HH', len(place_rows), 0)
    for n, pos, h in place_rows:
        b = n.encode('latin-1')
        out += struct.pack('<H', len(b)) + b + struct.pack('<4f', *pos, h)
    cut('PLAC')
    from . import export as tex_export
    tex_idx = tex_export.texture_index(TEX_ROOT)
    (cov_t, cov_r), (rev_t, rev_r), effects = transition_config(d)
    out += struct.pack('<4H', cov_t, cov_r, rev_t, rev_r)
    missing_fx = []
    for fields, variants in effects:
        out += struct.pack('<HH9f', len(variants), 0, *fields)
        for v in variants:
            png = tex_idx.get(os.path.splitext(v)[0].lower())
            if png is None:
                missing_fx.append(v)
            rel = os.path.relpath(png, os.path.dirname(os.path.abspath(path))).replace(os.sep, '/') if png else ''
            out += struct.pack('<H', len(rel)) + rel.encode()
    cut('TRAN')
    from .sfx import event_index
    sound_rows, sound_index, mech_rows, mech_index = [], [], [], []
    for st in ai.states:
        ar = lv.ptr(st, 0xC)
        ev = lv.ptr(ar, 8) if ar else None
        n_ev = d.un('I', ar, 0xC)[0] if ev else 0
        rows, mech = [], []
        for k in range(n_ev if n_ev < 256 else 0):
            typ, value, frame = d.un('3I', ev, 20 * k)  # anim event (20 bytes): {type, value, u16 frame, ..}
            first, period = d.un('2B', ev, 20 * k + 0xB)  # its counter: start value, reload (0xFF: never again)
            e = event_index(value) if typ == 0 and value else None
            if e is not None and (frame & 0xFFFF) <= d.un('H', ar, 4)[0]:  # within the animation (some lists hold garbage)
                rows.append((frame & 0xFFFF, e, first, period))
            if typ == 2 and (frame & 0xFFFF) <= d.un('H', ar, 4)[0]:
                e = launch_row(d, ar, value)
                if e is not None:
                    rows.append((frame & 0xFFFF, e, first, period))
            if typ == 1 and value < 0x100 and (frame & 0xFFFF) <= d.un('H', ar, 4)[0]:  # FUN_00436910 case 1
                mech.append((frame & 0xFFFF, value, first, period))
        sound_index.append((len(sound_rows), len(rows)))
        sound_rows += sorted(rows)
        mech_index.append((len(mech_rows), len(mech)))
        mech_rows += sorted(mech)
    out += struct.pack('<I', len(sound_rows)) + b''.join(struct.pack('<2H2BH', *r, 0) for r in sound_rows)
    out += b''.join(struct.pack('<IHH', first, n, 0) for first, n in sound_index)
    cut('SNDS')
    out += struct.pack('<I', len(mech_rows)) + b''.join(struct.pack('<2H2BH', *r, 0) for r in mech_rows)
    out += b''.join(struct.pack('<IHH', first, n, 0) for first, n in mech_index)
    cut('MECE')
    point_sets, point_index = water_points(d, ai.states)
    out += struct.pack('<HH', len(point_sets), 0)
    for pts in point_sets:
        out += struct.pack('<HH', len(pts), 0) + b''.join(struct.pack('<I3f', k, *v) for k, v in pts)
    out += b''.join(struct.pack('<H', i) for i in point_index)
    cut('WPTS')
    zones = portal_zones(ai, gates)
    out += struct.pack('<HH', len(zones), 0)
    for z in zones:
        if not z:
            out += struct.pack('<HH', 0, 0)
            continue
        inv, prims = z
        out += struct.pack('<HH12f', len(prims), 0, *inv)
        out += b''.join(struct.pack('<I3f3f', k, *a, *b) for k, a, b in prims)
    cut('ZONE')
    fix_ed = d.perso_in_fix[0][0] if d.perso_in_fix else None
    tris, _, sounds = d.collision(skip_decals=d.player() != fix_ed, sounds=True, persos=False)  # as ttlv.py writes COLL
    out += struct.pack('<I', len(sounds)) + bytes(x & 0xFF for x in sounds)
    cut('FSND')
    out += struct.pack('<I', len(sounds)) + b''.join(struct.pack('<H', x >> 8) for x in sounds)
    cut('FCID')
    coll = struct.pack('<I', len(tris)) + b''.join(struct.pack('<9f', *a, *b, *c) for a, b, c in tris)
    out += struct.pack('<II', len(tris), zlib.crc32(coll))  # the .ttlv's COLL chunk, byte for byte
    cut('LINK')
    chain = [beh_index[ref] & 0xFFFF for ref in start_chain(ai) if ref in beh_index]
    if chain:  # optional: the behaviours the takeover passes through first
        out += struct.pack('<HH', len(chain), 0) + b''.join(struct.pack('<H', b) for b in chain)
        out += b'\0' * (-len(out) % 4)
        cut('STRT')
    sg = lv.ptr(ai.perso, 4) if not d.se else None
    if sg:  # optional: his std game's hit points (+0x14), their maximum (+0x15) and its ceiling (+0x16)
        out += struct.pack('<4B', *d.un('3B', sg, 0x14), 0)
        cut('STDG')
    chunks.write(path, 'TTAI', parts)
    with open(os.path.splitext(path)[0] + '_ai.txt', 'w', encoding='utf-8') as f:
        f.write('\n'.join(listing) + '\n')
    return {'nodes': len(nodes), 'scripts': len(scripts), 'behaviours': lists, 'initial': initial,
            'dsgvars': n_dsg, 'persos': used, 'states': len(st_rows), 'initial_state': init_state,
            'transitions': sum(len(r[4]) for r in st_rows),
            'moving': [i for i, r in enumerate(st_rows) if r[8] > 0], 'buttons': button_rows,
            'strings': [cstr(r) for r in strings], 'cards': len(cards), 'root_states': sum(1 for _, n in root_index if n),
            'sphere_sets': len(sphere_sets), 'triggers': len(triggers), 'portals': gates, 'portal_names': list(names),
            'places': len(place_rows), 'zones': sum(1 for z in zones if z), 'missing_effects': missing_fx, 'unresolved': dict(unresolved), 'bytes': os.path.getsize(path)}
