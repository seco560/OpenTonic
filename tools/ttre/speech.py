"""What the characters say (docs/ENGINE.md "Speech"): the .ttlv's SPCH chunk and the voices it names.

A level's speech is three files next to its snapshot, all encrypted as the snapshots are:
  <level>.lsy  { char name[255], u32 address } per script reference: the name of a dialogue ("suzy\\TXTDIA47.SYN^A3dLSData")
               and where in memory the reference to it lives: the param of a node of type 21, Action_SpeakAndWaitEnd's
               argument (SNA_snasyn_0045c910 writes the object's pointer there)
  <level>.bls  u32 n, n x the dialogue object (SNA_snasyn_0045ca20)
game.dsb holds the text, by name ("NewString" records); the engine's font FontLips sits in fix.sna.

SPCH: u32 n_dialogues, u32 n_glyphs, f32 glyph spacing, u16 atlas width, u16 atlas height, u8 panel rgba[4],
      u32 has arrival, f32 arrival[3] (a hint scene's: where its own Ed stands; the real one arrives there),
      atlas rgba (width x height x 4),
      n_glyphs x { u16 code, u16 0, f32 line step, f32 advance, f32 baseline shift, f32 half width, f32 half height,
                   f32 u0, v0, u1, v1 },
      n_dialogues x { u16 frames, u16 rate, u16 voice (core sound event, 0xFFFF none), u8 flags (1 text, 2 voice), u8 n_channels,
                      u8 channels[10], u16 text bytes, u16 n_events, u32 window[4] (top, bottom, left, right: percent),
                      frames x 3 phoneme bytes, the text (the game's 8-bit codes), n_events x { u32 frame, u32 state } }
Scripts name a dialogue by its 1-based index here.

A dialogue flagged 8 (ROLL) is the credits.

The Special Edition's (SpecialTable; docs/SE.md "Speech"): the same two files, plain, in the level's ENGLISH folder, a
shorter record and no text at all. Its lines are flagged 4 (PERSO_LINE): they belong to the perso that says them.
"""
import glob
import math
import os
import re
import struct

from . import cnt, gf, sna

LEVELS = 'files/sources/GAMEDATA/WORLD/LEVELS'
GAMEDATA = 'files/sources/GAMEDATA'
SOUND = 'files/sources/GAMEDATA/WORLD/SOUND'
VOICE_SOUND = 8192  # the core's events for the voices: VOICE_SOUND + rank (voices())
FONT = b'FontLips\0'
ATLAS = 'MotorTxt/typo2DCnz.tga'
PANEL = 'MotorTxt/LipSync.tga'
ROLL = 8  # the credits (credits_text; core tc_level.c DIALOGUE_ROLL): they roll by, nobody's line
PERSO_LINE = 4  # a dialogue's flag: the Special Edition's, its speaker's own (core tc_level.c DIALOGUE_PERSO_LINE)
SE_TEXTS = 'files/sources/se/GAMEDATA/TEXTS'
SE_LEVELS = 'files/sources/se/GAMEDATA/WORLD/LEVELS'


def _cstr(b):
    return b.split(b'\0')[0].decode('latin1')


def read_bls(path):
    """The dialogue objects of a .bls, as SNA_snasyn_0045ca20 reads them. A frame's phonemes are 3 u32 written over each
    other 1 byte apart: their low bytes are what stays."""
    d = bytes(sna.decrypt(open(path, 'rb').read()))
    o = 0

    def take(fmt):
        nonlocal o
        v, = struct.unpack_from(fmt, d, o)
        o += struct.calcsize(fmt)
        return v

    def name():
        nonlocal o
        o += 255
        return _cstr(d[o - 255:o])

    out = []
    for _ in range(take('<i')):
        e = {'name': name(), 'frames': take('<i'), 'rate': take('<i'), 'sound': take('<i'), 'lines': [], 'window': None}
        channels = [take('<B') for _ in range(10)]
        e['channels'] = channels[:take('<B')]
        n_lines, has_lines, n_events, has_events = take('<i'), take('<i'), take('<i'), take('<i')
        e['phonemes'] = bytes(take('<I') & 0xFF for _ in range(3 * e['frames']))
        e['text'], e['voice'] = take('<B'), take('<B')
        if has_lines:
            for _ in range(n_lines):
                take('<i'), take('<i')
                e['lines'].append(name())
                name()  # the font: FontLips in every dialogue
                o += 16
            e['window'] = [take('<i') for _ in range(4)]  # +0x30.. top, bottom, left, right (GAM_Basic_00410180)
            name()  # the backdrop: MOTORTXT\LIPSYNC.TGA in every dialogue
            o += 2 + 4 + 4 + 4
        e['events'] = [(take('<i'), take('<i')) for _ in range(n_events)] if has_events else []
        out.append(e)
    if o != len(d):
        raise ValueError(f'{path}: read {o} of {len(d)} bytes')
    return out


def read_special_bls(path):
    """The dialogue objects of a Special Edition .BLS (plain; read by MAID3DVR.EXE FUN_004a68a0): the records, then their
    number in the last u32. A record: char name[255], i32 frames, rate, sound (the event's id: bank << 16 | index),
    u8 channels[10], u8 n_channels, i32 ? (0), n_lines, has_lines, n_events, has_events, frames x 3 u32 (a phoneme byte
    each), then the lines' 4 i32 and the events' { frame, state } when there are any (no shipped file has either)."""
    d = open(path, 'rb').read()
    o, out = 0, []
    for _ in range(struct.unpack_from('<I', d, len(d) - 4)[0]):
        e = {'name': _cstr(d[o:o + 255]), 'lines': [], 'window': None, 'text': 0, 'voice': 1}
        e['frames'], e['rate'], e['sound'] = struct.unpack_from('<3i', d, o + 255)
        e['channels'] = list(d[o + 267:o + 267 + d[o + 277]])
        _, n_lines, has_lines, n_events, has_events = struct.unpack_from('<5i', d, o + 278)
        o += 298
        e['phonemes'] = d[o:o + 12 * e['frames']:4]
        o += 12 * e['frames'] + (16 * n_lines if has_lines else 0)
        e['events'] = [struct.unpack_from('<2i', d, o + 8 * k) for k in range(n_events if has_events else 0)]
        o += 8 * len(e['events'])
        out.append(e)
    if o != len(d) - 4:
        raise ValueError(f'{path}: read {o} of {len(d) - 4} bytes')
    return out


def special_files(level, levels_dir=SE_LEVELS):
    """(.BLS, .LSY) of a Special Edition level that has lines, else None."""
    found = [sna.find_file(f'{levels_dir}/{level}/ENGLISH/{level}.{kind}') for kind in ('BLS', 'LSY')]
    return found if all(p and os.path.exists(p) for p in found) else None


def read_lsy(path, plain=False):
    """{address of the reference: dialogue name} of a .lsy."""
    d = open(path, 'rb').read()
    if not plain:
        d = bytes(sna.decrypt(d))
    return {struct.unpack_from('<I', d, i + 255)[0]: _cstr(d[i:i + 255]) for i in range(0, len(d) - 258, 259)}


def strings(gamedata=GAMEDATA):
    """{name: text bytes} of game.dsb's NewString records: u16 length-prefixed, NUL-terminated strings."""
    if not hasattr(strings, 'cache'):
        d = bytes(sna.decrypt(open(sna.find_file(f'{gamedata}/game.dsb'), 'rb').read()))
        out, i = {}, 0
        while (i := d.find(b'NewString\0', i)) >= 0:
            i += 10
            n, = struct.unpack_from('<H', d, i)
            key = d[i + 2:i + 2 + n].split(b'\0')[0].decode('latin1')
            i += 2 + n
            n, = struct.unpack_from('<H', d, i)
            out[key] = d[i + 2:i + 2 + n].split(b'\0')[0]
            i += 2 + n
        strings.cache = out
    return strings.cache


def _banks():
    """{bank number: path}: the voices are in English/ and among the levels' own banks."""
    from .sfx import read_bank
    if not hasattr(_banks, 'cache'):
        out = {}
        for p in glob.glob(f'{SOUND}/Bnk_*.bnm') + glob.glob(f'{SOUND}/English/Bnk_*.bnm'):
            try:
                out[int(os.path.basename(p)[4:-4])] = (p, *read_bank(p))
            except (ValueError, struct.error, OSError):
                pass
        _banks.cache = out
    return _banks.cache


def voice_of(e):
    """The dialogue's voice as (bank, resource index, file name), or None. The sound value's high half is the bank and
    the resource's file name carries the dialogue's number (TXTDIA139 = A_G0139.apm): in 96 of the 246 dialogues the low
    half no longer matches the bank's order, so the number decides; else the event whose target is the value."""
    bank = e['sound'] >> 16
    entry = _banks().get(bank)
    if not entry or not e['voice']:
        return None
    _, events, resources = entry
    digits = re.sub(r'\D', '', e['lines'][0]) if e['lines'] else ''
    for index, _, _, file in resources.values():
        m = re.match(r'A_\w\w(\d+)', file, re.I)
        if m and digits and int(m[1]) == int(digits):
            return bank, index, file
    for eid, _, target in events:
        if target == e['sound'] and eid in resources:
            return bank, resources[eid][0], resources[eid][3]
    return None


def voices(levels_dir=LEVELS):
    """{(bank, resource index): (the core's sound event, file name)}: every voice a level's dialogue names, by rank."""
    if not hasattr(voices, 'cache'):
        found = {}
        for path in glob.glob(f'{levels_dir}/*/*.bls'):
            for e in read_bls(path):
                v = voice_of(e)
                if v:
                    found[v[:2]] = v[2]
        voices.cache = {k: (VOICE_SOUND + i, found[k]) for i, k in enumerate(sorted(found))}
    return voices.cache


def _texture(name):
    """(width, height, rgba) of a texture in Textures.cnt."""
    c = cnt.Cnt(f'{GAMEDATA}/Textures.cnt')
    want = os.path.splitext(name.lower())[0]
    for e in c.entries:
        if os.path.splitext(e.path.replace('\\', '/').lower())[0] == want:
            return gf.decode(c.read(e))
    raise KeyError(name)


def font(lv):
    """FontLips in fix.sna: (spacing, glyphs). The record starts 0x2C before its name: +0x14 flags, +0x18 n, +0x1C the list of
    {u16 code, f32 baseline shift, ptr glyph}, +0x20 the spacing; a glyph is {ptr quad, f32 line step, f32 advance}."""
    from . import level
    i = lv.fix.data.find(FONT)
    rec = (lv.fix, i - 0x2C)
    n, = struct.unpack_from('<I', rec[0].data, rec[1] + 0x18)
    spacing, = struct.unpack_from('<f', rec[0].data, rec[1] + 0x20)
    table = lv.ptr(rec, 0x1C)
    data = level.LevelData(lv)
    glyphs = []
    for k in range(n):
        e = lv.ptr(table, 4 * k)
        code, = struct.unpack_from('<H', e[0].data, e[1])
        shift, = struct.unpack_from('<f', e[0].data, e[1] + 4)
        g = lv.ptr(e, 8)
        step, advance = struct.unpack_from('<2f', g[0].data, g[1] + 4)
        quad, hw, hh, uv = lv.ptr(g, 0), 0.0, 0.0, (0.0, 0.0, 0.0, 0.0)
        if quad:
            geo = data.geometric(quad)
            hw = max(abs(v[0]) for v in geo.vertices)
            hh = max(abs(v[2]) for v in geo.vertices)
            us, vs = [t[0] for t in geo.elements[0].uvs], [t[1] for t in geo.elements[0].uvs]
            uv = (min(us), min(vs), max(us), max(vs))
        glyphs.append((code, step, advance, shift, hw, hh, *uv))
    return spacing, glyphs


class Table:
    """A level's dialogues in .bls order and the script references to them."""

    def __init__(self, lv, levels_dir=LEVELS):
        self.lv = lv
        base = f'{levels_dir}/{lv.name}/{lv.name}'
        bls, lsy = sna.find_file(base + '.bls'), sna.find_file(base + '.lsy')  # any case: SpyCarota/Spycarota.bls
        self.dialogues = read_bls(bls) if os.path.exists(bls) else []
        index = {e['name']: k + 1 for k, e in enumerate(self.dialogues)}
        self.refs = {a: index.get(n, 0) for a, n in read_lsy(lsy).items()} if self.dialogues else {}

    @property
    def arrival(self):
        """Where a hint scene's own Ed stands (docs/ENGINE.md "Walkable scenes"), None elsewhere."""
        from . import cast, level
        data = level.LevelData(self.lv)
        for p in data.persos():
            if data.perso_names(p.loc)[1] == cast.SCENE_ED:
                return p.world[3], p.world[7], p.world[11]
        return None

    def exits(self):
        """A hint scene's way out (2026-11-18; docs/ENGINE.md "Walkable scenes"): [(speaker behaviour, (x, y, z))]. After its
        line the speaker forces its scene's Ed (ForceReflex R3, the head let go, and ForceBehaviour Bx) into a walk to one
        of his waypoints (Bx's GoToWaypoint(dsgK)), waits, covers and changes level: the barman's B6 sends him to the
        door, the mammoth's B6 25 back down the path, SpyCarota's B4 then B5 to two spots in turn. The real Ed plays the
        scene, so the core walks him there when the speaker enters that behaviour: up to the speaker before the line (its
        walk in, with R2: the head turned to the speaker), off after it."""
        from . import ai, cast, level
        data = level.LevelData(self.lv)
        scene_ed = speaker = None
        for p in data.persos():
            n = data.perso_names(p.loc)
            if n[1] == cast.SCENE_ED:
                scene_ed = p
            elif n[1] in cast.SCENE_SPEAKERS:
                speaker = p
        if not scene_ed or not speaker:
            return []
        se, sp = ai.AI(data, scene_ed.loc), ai.AI(data, speaker.loc)
        names = dict(se.beh_names)
        parts = ai._dsg_parts(data, scene_ed.loc)
        targets = {}  # the scene Ed's behaviour name -> where its walk goes
        for b in se.behaviours:
            bi = b.index
            if b.reflex:
                continue
            for sc in b.scripts + ([b.schedule] if b.schedule else []):
                for n in ai.walk_nodes(sc):
                    if n.type != 5 or n.param != 21 or not n.children or f'B{bi}' in targets:
                        continue
                    c, w = n.children[0], None
                    if c.type in (8, 9, 11) and parts and c.param < len(parts[0]) and parts[0][c.param][1] == 8:
                        w = self.lv.ptr(parts[1], parts[0][c.param][0])
                    elif c.type == 29:
                        w = c.ref
                    if w and not self.lv.ptr(w, 0x14):  # no father: in world axes
                        targets[f'B{bi}'] = tuple(data.un('3f', w, 4))
        out = []
        for b in sp.behaviours:
            if b.reflex:
                continue
            bi, forced, walk_in = b.index, [], False
            for sc in b.scripts + ([b.schedule] if b.schedule else []):
                for n in ai.walk_nodes(sc):
                    if n.type == 4 and n.param in (237, 238) and len(n.children) == 2 and n.children[0].type == 24 \
                            and n.children[0].ref == scene_ed.loc:
                        name = names.get(n.children[1].ref, '?')
                        if n.param == 238 and name == 'R2':
                            walk_in = True
                        elif n.param == 237 and name in targets:
                            forced.append(targets[name])
            if forced:
                out.append((bi, forced[0]))
        return out

    def exits_chunk(self):
        """The SCNX chunk (ttlv.py): u16 n, u16 0, n x { u16 speaker behaviour, u16 0, f32 point[3] }; None without."""
        rows = self.exits() if self.dialogues else []
        if not rows:
            return None
        return struct.pack('<2H', len(rows), 0) + b''.join(struct.pack('<2H3f', b, 0, *pt) for b, pt in rows)

    def at(self, loc):
        """The 1-based dialogue of the type 21 node at loc, 0 none."""
        from .sfx import mem_address
        return self.refs.get(mem_address(loc), 0) if loc else 0

    def chunk(self):
        """The SPCH chunk, or None when the level has no dialogue."""
        if not self.dialogues:
            return None
        spacing, glyphs = font(self.lv)
        w, h, rgba = _texture(ATLAS)
        _, _, panel = _texture(PANEL)
        out = [struct.pack('<IIfHH4BI3f', len(self.dialogues), len(glyphs), spacing, w, h, *panel[:4],
                           1 if self.arrival else 0, *(self.arrival or (0, 0, 0))), bytes(rgba)]
        for g in glyphs:
            out.append(struct.pack('<HH9f', g[0], 0, *g[1:]))
        table, texts = voices(), strings()
        for e in self.dialogues:
            v = voice_of(e)
            voice = table[v[:2]][0] if v and v[:2] in table else 0xFFFF
            text = texts.get(e['lines'][0].upper(), b'') if e['lines'] and e['text'] else b''
            out.append(_record(e, voice, text))
        return b''.join(out)


def _record(e, voice, text, flags=0):
    """A dialogue as the SPCH chunk has it."""
    ch = (e['channels'] + [0] * 10)[:10]
    flags |= (1 if text else 0) | (2 if voice != 0xFFFF else 0)
    return (struct.pack('<HHHBB10BHH4I', e['frames'], e['rate'], voice, flags, len(e['channels']), *ch, len(text),
                        len(e['events']), *(e['window'] or (75, 95, 5, 95)))
            + e['phonemes'] + text + b''.join(struct.pack('<II', f, s) for f, s in e['events']))


NO_PHONEME = 0xC  # a frame's first phoneme byte: the mouth stays the animation's
HIDDEN = (0xFF, 0xFF, 0xFF)  # an object's phoneme bytes: not a mouth


def mouth_objects(d, perso):
    """{object: its three phoneme bytes} of a perso's object list: the entries a line's mouth picks from (the entry's
    u16 +0xC not 0xFFFF; its bytes +0xE, +0xF, +0x10), without those no phoneme is near (HIDDEN)."""
    from . import cast
    ol = cast.object_list(d, perso)
    ents, (n,) = d.lv.ptr(ol, 0xC), d.un('H', ol, 0x14)
    rows = ((k, d.un('H3B', ents, 0x14 * k + 0xC), d.lv.ptr(ents, 0x14 * k + 4)) for k in range(n if ents else 0))
    return {k: tuple(r[1:]) for k, r, drawn in rows if drawn and r[0] != 0xFFFF and tuple(r[1:]) != HIDDEN}


def speaking_channel(d, a):
    """The channel (its number in the animations' records) a perso's lines move, None when it says nothing."""
    lines = [d.speech().dialogues[k - 1] for n in a.nodes() if n.type == 21 for k in [d.speech().at(n.loc)] if k]
    return next((e['channels'][0] for e in lines if e['channels']), None)


def swapped_objects(a):
    """The objects a perso's scripts swap (PROC 100 Proc_SwapLinkTableObjects: what its barge Doc holds)."""
    return {c.param for n in a.nodes() if n.type == 4 and n.param == 100 for c in n.children}


def special_objects(d, a):
    """The objects only a Special Edition perso's lines and swaps show (cast.load_cast_objects loads the animations')."""
    if speaking_channel(d, a) is None:
        return swapped_objects(a)
    return swapped_objects(a) | set(mouth_objects(d, a.perso))


def mouths_chunk(d, cast_list, ids):
    """The MTHS chunk: the cast persos whose lines move their mouth (the Special Edition's; docs/SE.md "Speech"). None
    without any. u16 n, u16 0, n x { u16 perso id, u16 n_objects, u16 n_anims, u16 0, n_objects x { u16 object,
    u8 phoneme[3], u8 0 }, n_anims x u8 the mouth's channel in that animation of its family's (cast.family_anims' order;
    0xFF none) }."""
    from . import cast
    out = []
    for loc, _, a in cast_list:
        channel = speaking_channel(d, a)
        objects = mouth_objects(d, loc) if channel is not None else {}
        if not objects:
            continue
        keys, anims = cast.family_anims(d, a.states)
        at = [d.se_channel(d.lv.ptr(a.states[k], 0xC), channel) for k in sorted(anims)]
        out.append(struct.pack('<4H', ids[loc], len(objects), len(at), 0)
                   + b''.join(struct.pack('<H4B', o, *p, 0) for o, p in sorted(objects.items()))
                   + bytes(0xFF if c is None else c for c in at))
    return struct.pack('<2H', len(out), 0) + b''.join(out) if out else None


# The Special Edition's end credits (docs/SE.md "Credits"): (title, [(heading, [NAM2 groups])]) by the string names of
# CDTSTD.TXT (CDT2_...) and CDTNME.TXT (NAM2_<group>_...). Port choice: the menu that laid them out (CREDITS.MNU) is not on
# the disc. The order is CDTNME.TXT's, the headings are those its comments name; headings no comment ties to a name (who
# wrote the music, who the voices' director was) are left out rather than guessed.
CREDITS = [('PROJECT', [(None, ['PM'])]),
           ('CONCEPT', [(None, ['OC']), ('DESIGNER', ['LD'])]),
           ('PROGRAM', [('PROGMNG', ['GP']), ('LEADPROG', ['LP']), ('AIPROG', ['AI']), ('CAMPROG', ['CA']), ('3DPROG', ['3D']),
                        ('EDIT', ['ET']), ('ANIMPG', ['AT']), ('DATAMNG', ['DM']), ('ADDTOOL', ['AP']), ('SPTNKPG', ['ST'])]),
           ('3DART', [('3DPARIS', ['3DP']), ('3DMONT', ['3DM'])]),
           ('ANIM', [('ANIMP', ['ANP']), ('ANIMM', ['AM'])]),
           ('MUSSND', [(None, ['MS']), ('PSTPRD', ['PP']), ('SNDPRG', ['SP'])]),
           ('INTGRP', [(None, ['IG'])])]


PARADE = 163  # seconds from the credits' start to the last character's exit (its script's states, run): the roll's length


def credits_text(texts_dir=SE_TEXTS):
    """The credits, '^' between lines, in the game's 8-bit codes; None without the disc's texts."""
    new_string = re.compile(rb'^\s*NewString\("([^"]*)","([^"]*)"', re.M)
    found = {}
    for name in ('CDTSTD.TXT', 'CDTNME.TXT'):
        path = sna.find_file(f'{texts_dir}/{name}')
        if not os.path.exists(path):
            return None
        found.update(new_string.findall(open(path, 'rb').read()))

    def heading(key):
        return found[b'CDT2_' + key.encode()]

    def names(groups):
        """A group's names once each: the menu gave some a second line of their own (SEHA2, STBE2)."""
        prefixes = tuple(f'NAM2_{g}_'.encode() for g in groups)
        return list(dict.fromkeys(v for k, v in found.items() if k.startswith(prefixes)))
    lines = []
    for title, parts in CREDITS:
        lines += [b'- ' + heading(title).upper().replace(b'^', b' ') + b' -', b'']
        for head, groups in parts:
            if head:
                lines += [heading(head), b'']
            lines += names(groups) + [b'', b'']
        lines += [b'']
    return b'^'.join(lines).rstrip(b'^')


class SpecialTable(Table):
    """A Special Edition level's dialogues (module docstring): voices only, so the chunk has no font. The outro's has the
    credits its script asks for, and Retail's font for them: the SE's own is not read."""

    arrival = None  # no hint scenes

    def __init__(self, lv, levels_dir=SE_LEVELS):
        self.lv = lv
        files = special_files(lv.name, levels_dir)
        self.dialogues = read_special_bls(files[0]) if files else []
        index = {}
        for k, e in enumerate(self.dialogues):  # a line two references name is in the file twice, the same
            index.setdefault(e['name'], k + 1)
        self.refs = {a: index[n] for a, n in read_lsy(files[1], plain=True).items()} if files else {}

    def exits(self):
        return []

    @staticmethod
    def credits_chunk():
        """The outro's SPCH: the credits alone, over the scene without a backdrop."""
        text = credits_text()
        donor = f'{LEVELS}/bar/bar.sna'
        if not text or not os.path.exists(sna.find_file(donor)):
            return None
        spacing, glyphs = font(sna.Level(LEVELS, 'bar'))
        w, h, rgba = _texture(ATLAS)
        out = [struct.pack('<IIfHH4BI3f', 1, len(glyphs), spacing, w, h, *(0,) * 4, 0, 0, 0, 0), bytes(rgba)]
        out += [struct.pack('<HH9f', g[0], 0, *g[1:]) for g in glyphs]
        e = dict(channels=[], frames=PARADE, rate=1, events=[], phonemes=bytes(3 * PARADE),
                 window=(5, 95, 17, 107))  # right of the parade
        return b''.join(out + [_record(e, 0xFFFF, text, PERSO_LINE | ROLL)])

    def chunk(self):
        if not self.dialogues:
            return self.credits_chunk() if self.lv.name.lower() == 'outro' else None
        from . import se_sound
        voices = se_sound.events()
        head = struct.pack('<IIfHH4BI3f', len(self.dialogues), 0, 0, 0, 0, *(0,) * 4, 0, 0, 0, 0)
        return head + b''.join(_record(self._whole(e), voices.get(e['sound'], 0xFFFF), b'', PERSO_LINE)
                               for e in self.dialogues)

    @staticmethod
    def _whole(e):
        """The dialogue, as long as its voice. Port: the original ends a line with its frames or its voice, whichever
        comes first, and most of the frames end sooner than the English voice (do35: 0.7 s of 11.5). The mouth rests
        where there are no frames."""
        from . import se_sound
        seconds = se_sound.voice_seconds(e['sound'])
        if not seconds or not e['rate']:
            return e
        n = math.ceil(seconds * e['rate'])
        return e | dict(frames=n, phonemes=(e['phonemes'] + bytes((NO_PHONEME, 0, 0)) * n)[:3 * n])
