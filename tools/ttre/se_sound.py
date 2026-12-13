"""The Special Edition's sounds: its own banks, events and bank lists (docs/SE.md "Sounds").

The banks (WORLD/SOUND/BNK_<n>.BNM) are retail's format (sfx.py), other banks under other numbers. What names an event
is an id, bank << 16 | event index, as in retail. The levels' .SND (plain here, encrypted in retail) lists { u32 id, u32
address } for every place of the level's memory that holds a sound reference (a script's T34 node, an animation's sound
event); FIX.SND the fix's.

Cavedoc, Land and Sud0 shipped without their .SND: there a reference is only the address its event had when the snapshot
was made. Those addresses are read back (level_ids):
  - ED_MAIN.LCB, the sound designers' source, says which banks each level loads (bank_lists).
  - A bank is loaded whole, the banks of a level one after the other by number: the next one starts align16(size + 4) + 4
    bytes further (checked on the eight levels with a .SND: every pair of neighbours). Event k is at base + 0x24 + 0x20 k.
    A level's banks fill two heaps that way, so a bank's neighbour in memory is the next of its own heap.
  - Families are shared between the levels, so the same reference (a family's state and event, a model's n-th script
    reference) has its id in another level's .SND. Over the eight levels no such pair disagrees; in the three, each bank
    the pairs name has one base. The others fill the gaps between those exactly, or follow them (bank_bases).
The music (read 2026-12-12): a bank's type-7 resource is a theme (the sound designers' .CSB text: TYPE_THEME, its
SndThemePartList): +0 its id in the .CSB, +0x0C the size of its parts' entries (12 bytes each: u32 resource key = bank
<< 16 | resource index, u32, u32 0), +0x10 their offset in the table after the resource records, +0x18 the part the
theme loops back to (the .CSB's SetParameters(parts, loop)), +0x1C the number of parts. A part is a streamed sample: a
byte range of the theme's .MPX (Ubisoft's MPEG, which vgmstream decodes from the bank). A play event (kind 1) on a theme
starts the level's music; a volume event (kind 7, EVT_SON_VOLUME) on one starts an ambience theme (Play_CanAmb1 ...) at
that volume; a stop event stops the event it names. themes() reads them; the music rows of events.tsv ('music' /
'ambience') name the theme's track in audio/music: se_<name>.wav, the parts from the loop-back one on, and when the
theme has parts before those, se_<name>.intro.wav, played once first.
The core reports them as SE_SOUND + rank (events), next to retail's (sfx.LEVEL_SOUND, speech.VOICE_SOUND, sfx.RANDOM_SOUND), so a Special Edition
level's persos play these and its Ed, who is retail's, plays his own.

Usage: python3 -m tools.ttre.se_sound [out_dir]   (after sfx.py: its rows go into the same events.tsv)
"""
import collections
import functools
import glob
import itertools
import os
import re
import struct
import subprocess
import sys

from . import sfx

SOUND = 'files/sources/se/GAMEDATA/WORLD/SOUND'
LEVELS = 'files/sources/se/GAMEDATA/WORLD/LEVELS'
SE_SOUND = 24576    # the core's events: SE_SOUND + rank of the event (events); up to ai.LAUNCH_EVENT
EVENTS_AT = 0x24    # a bank's first event, from where the bank was loaded
EVENT_SIZE = 0x20
ANIM_EVENT = 16     # an animation event's size (retail 20): u32 kind, u32 value, u8 frame, u8 0, u8 first, u8 period, u32
FIX_BANK = 0x330e38c    # bank 0's first event, the same on every level (it comes with the fix)
HEAPS = (0x2f284b8,)    # where the first bank of a second heap was loaded (carota's and Land's 32; Cavedoc has no pair there)


@functools.lru_cache(None)
def banks():
    """{number: (path, [(id, kind, target)], {resource index: (index, type, volume, name)})}. The English voices' with
    them; BNK_200S (the intro's) is not a level's."""
    out = {}
    for path in sorted(glob.glob(f'{SOUND}/*.BNM') + glob.glob(f'{SOUND}/ENGLISH/*.BNM')):
        n = re.fullmatch(r'BNK_(\d+)\.BNM', os.path.basename(path))
        if n:
            events, resources = sfx.read_bank(path)
            out.setdefault(int(n[1]), (path, events, {r[0]: r for r in resources.values()}))
    return out


@functools.lru_cache(None)
def events():
    """{event id: the core's event number}."""
    ids = [(b << 16) | k for b, (_, ev, _) in sorted(banks().items()) for k in range(len(ev))]
    return {i: SE_SOUND + n for n, i in enumerate(ids)}


@functools.lru_cache(None)
def bank_lists():
    """{map name, lower case: [its banks' numbers, ascending]} (ED_MAIN.LCB: {SndBankE:n ... LoadMap("..^SndMapE:name")})."""
    out, bank = collections.defaultdict(set), None
    for line in open(f'{SOUND}/ED_MAIN.LCB', encoding='latin-1'):
        if m := re.match(r'\s*\{SndBankE:(\d+)', line):
            bank = int(m[1])
        elif line.startswith('}'):
            bank = None
        elif bank is not None and (m := re.match(r'\s*LoadMap\(".*\^SndMapE:(\w+)"\)', line)):
            out[m[1].lower()].add(bank)
    return {k: sorted(v) for k, v in out.items()}


def snd_table(path):
    """A .SND: {address: event id}."""
    b = open(path, 'rb').read() if os.path.exists(path) else b''
    w = struct.unpack_from(f'<{len(b) // 8 * 2}I', b)
    return {w[i + 1]: w[i] for i in range(0, len(w), 2)}


def references(d):
    """Every sound reference of a level's cast: {key: (its address, the address it holds)}. A key names the same reference
    in any level: ('anim', family, state, event, events, its frame and counters, the animation's frames) or ('script',
    model, nodes, references, which one)."""
    from . import cast
    out = {}
    for loc, _, a in cast.select(d)[0]:
        family, model, _ = d.perso_names(loc)
        for s, st in enumerate(a.states):
            ar = d.lv.ptr(st, 0xC)
            ev = d.lv.ptr(ar, 8) if ar else None
            n = d.un('I', ar, 0xC)[0] if ev else 0
            for k in range(n if n < 256 else 0):
                kind, value = d.un('2I', ev, ANIM_EVENT * k)
                if kind == 0 and value:
                    at = (ev[0], ev[1] + ANIM_EVENT * k + 4)
                    out['anim', family, s, k, n, d.un('4B', ev, ANIM_EVENT * k + 8), d.un('B', ar, 4)[0]] = \
                        (sfx.mem_address(at), value)
        nodes = list(a.nodes())
        refs = [n for n in nodes if n.type == 34]
        for k, n in enumerate(refs):
            out['script', model, len(nodes), len(refs), k] = (sfx.mem_address(n.loc), n.param)
    return out


@functools.lru_cache(None)
def shared():
    """{key (references): event id} over the levels that have a .SND."""
    from . import se
    out = {}
    for level in se.levels():
        table = snd_table(f'{LEVELS}/{level}/{level}.SND')
        for key, (at, _) in references(se.level_data(level)).items() if table else ():
            if at in table and out.setdefault(key, table[at]) != table[at]:
                raise ValueError(f'{level}: {key} is another sound than in another level')
    return out


def _room(bank):
    """How far behind a bank the next one is loaded."""
    return (os.path.getsize(banks()[bank][0]) + 4 + 15 & ~15) + 4


def _behind(addresses, base, bank):
    """Which of the addresses lie in a bank loaded at base; None when one of them is not where it has an event."""
    inside = {v for v in addresses if 0 <= v - base < _room(bank)}
    slots = {base + EVENT_SIZE * k for k in range(len(banks()[bank][1]))}
    return inside if inside <= slots else None


def bank_bases(d):
    """{bank: where its first event was} of a level without a .SND (module docstring)."""
    refs = references(d)
    held = {v for _, v in refs.values()}
    known = {0: FIX_BANK}
    for key, (_, value) in refs.items():
        i = shared().get(key)
        if i is not None and known.setdefault(i >> 16, value - EVENT_SIZE * (i & 0xFFFF)) != \
                value - EVENT_SIZE * (i & 0xFFFF):
            raise ValueError(f'{d.lv.name}: bank {i >> 16} in two places')
    free = [b for b in bank_lists().get(d.lv.name.lower(), []) if b in banks() and b not in known]

    def place(base, chain):
        for b in chain:
            known[b] = base
            free.remove(b)
            base += _room(b)

    # between two that are known: the banks whose rooms fill the gap exactly, when only one choice of them does
    at = sorted((base, b) for b, base in known.items() if b)
    for (x, a), (y, b) in zip(at, at[1:]):
        gap, between = y - x - _room(a), [f for f in free if a < f < b]
        fits = [c for n in range(1, len(between) + 1) for c in itertools.combinations(between, n)
                if sum(map(_room, c)) == gap]
        if gap > 0 and len(fits) == 1:
            place(x + _room(a), fits[0])
    # behind the last of a run, in front of its first, and at a heap's start: the bank that explains every address there
    def clear(base, bank):
        return not any(base < x + _room(b) and x < base + _room(bank) for b, x in known.items())

    grown = True
    while grown:
        grown = False
        left = held - set().union(*(_behind(held, x, b) or () for b, x in known.items()))
        tries = [[(x + _room(a), b) for b in free if b > a] for a, x in sorted(known.items()) if a]
        tries += [[(x - _room(b), b) for b in free if b < a] for a, x in sorted(known.items()) if a]
        tries += [[(h, b) for b in free] for h in HEAPS]
        for places in tries:
            fits = [(base, b) for base, b in places if clear(base, b) and _behind(left, base, b)]
            if len(fits) == 1:
                place(fits[0][0], [fits[0][1]])
                grown = True
                break
    return known


def level_ids(d):
    """What resolves a level's references: a function (address of the reference, the address it holds) -> the core's
    event number, or None."""
    table = snd_table(f'{LEVELS}/FIX.SND')
    level = d.lv.name.upper()
    own = snd_table(f'{LEVELS}/{level}/{level}.SND')
    table.update(own)
    bases = {} if own else bank_bases(d)

    def at(address, held):
        i = table.get(address)
        if i is None:
            for bank, base in bases.items():
                k, rest = divmod(held - base, EVENT_SIZE)
                if rest == 0 and 0 <= k < len(banks()[bank][1]):
                    i = (bank << 16) | k
        return events().get(i)
    return at


def used():
    """The event ids some level refers to: every .SND's, and what the levels without one hold."""
    from . import se
    ids = set(snd_table(f'{LEVELS}/FIX.SND').values())
    number = {v: k for k, v in events().items()}
    for level in se.levels():
        table = snd_table(f'{LEVELS}/{level}/{level}.SND')
        ids |= set(table.values())
        if not table:
            d = se.level_data(level)
            at = level_ids(d)
            ids |= {number[e] for e in (at(*r) for r in references(d).values()) if e is not None}
    return sorted(i for i in ids if i in events())


THEME = 7       # a bank resource's type: a theme (the music)
VOLUME = 7      # an event's kind: EVT_SON_VOLUME (on a theme: an ambience starts)


@functools.lru_cache(None)
def themes():
    """{(bank, resource index): (loop-back part, [(part bank, part resource index)], name)}: every bank's themes."""
    out = {}
    for bank, (path, _, res) in banks().items():
        d = open(path, 'rb').read()
        _, _, _, res_off, n_res = struct.unpack_from('<5I', d, 0)
        table = res_off + 0x5C * n_res
        for rid, (r, typ, _, _) in res.items():
            if typ != THEME:
                continue
            _, _, _, size, off, _, loop, count = struct.unpack_from('<8I', d, res_off + 0x5C * r)
            parts = [struct.unpack_from('<I', d, table + off + 12 * k)[0] for k in range(min(count, size // 12))]
            parts = [(key >> 16, key & 0xFFFF) for key in parts]
            names = [banks().get(b, (0, 0, {}))[2].get(k, (0, 0, 0, ''))[3] for b, k in parts]
            name = next((os.path.splitext(n)[0].lower() for n in names if re.fullmatch(r'\w+\.mpx', n, re.I)),
                        f'{bank}_{rid}')
            out[(bank, rid)] = (min(loop, len(parts)), parts, name)
    return out


def _render(parts, path, streams):
    """The parts one after the other (each decoded by vgmstream from its bank) into one .wav; False if none decodes."""
    import wave
    import tempfile
    frames, params = [], None
    with tempfile.TemporaryDirectory() as tmp:
        for b, k in parts:
            home = banks().get(b)
            if not home:
                continue
            if b not in streams:
                streams[b] = sfx.stream_index(home[0])
            stream = streams[b].get(k)
            if not stream:
                continue
            part = os.path.join(tmp, f'{b}_{k}.wav')
            subprocess.run(['vgmstream-cli', '-s', str(stream), '-o', part, home[0]], check=True, capture_output=True)
            with wave.open(part) as w:
                got = w.getparams()[:3]
                if params is None:
                    params = got
                if got != params:  # (no theme mixes formats; skip such a part rather than garble the track)
                    continue
                frames.append(w.readframes(w.getnframes()))
    if not frames:
        return False
    with wave.open(path, 'wb') as w:
        w.setnchannels(params[0])
        w.setsampwidth(params[1])
        w.setframerate(params[2])
        w.writeframes(b''.join(frames))
    return True


def theme_track(key, music_dir, streams, made):
    """The theme's track file in music_dir (se_<name>.wav, + se_<name>.intro.wav): made once; '' if it has no sound."""
    loop, parts, name = themes()[key]
    file = f'se_{name}.wav'
    if file not in made:
        made[file] = ''
        body = os.path.join(music_dir, file)
        intro = os.path.join(music_dir, f'se_{name}.intro.wav')
        if not os.path.exists(body):
            if loop and not _render(parts[:loop], intro, streams):
                loop = 0
            if not _render(parts[loop:], body, streams):
                return ''
        made[file] = file
    return made[file]


def main(out_dir='files/out/audio/sfx'):
    """The used events' sounds (se<bank>_<name>.wav) and their rows, put at the end of sfx.py's events.tsv."""
    path = os.path.join(out_dir, 'events.tsv')
    os.makedirs(out_dir, exist_ok=True)
    kept = [line for line in (open(path) if os.path.exists(path) else ()) if line.startswith('#')
            or not SE_SOUND <= int(line.split('\t', 1)[0]) < 0xF000]
    stops = {target for _, ev, _ in banks().values() for _, kind, target in ev if kind == 2}
    streams, extras, made, rows, music = {}, {}, set(), [], 0
    music_dir = os.path.join(os.path.dirname(os.path.abspath(out_dir)), 'music')
    os.makedirs(music_dir, exist_ok=True)
    tracks, n_themes = {}, 0
    for i in used():
        bank, k = i >> 16, i & 0xFFFF
        src, ev, _ = banks()[bank]
        _, kind, target = ev[k]
        if bank not in extras:
            extras[bank] = sfx.event_extras(src)
        if kind == 2:  # a stop: the event it stops
            rows.append((i, 'stop', '', 1.0, events().get(target, ''), 0, 0.0))
            continue
        home = banks().get(target >> 16)
        theme = (target >> 16, target & 0xFFFF)
        if kind in (1, VOLUME) and theme in themes():
            # (a theme's volume: the resource's word, low byte; the volume event's own level is not read: full)
            file = theme_track(theme, music_dir, streams, tracks)
            n_themes += bool(file)
            res = home[2].get(target & 0xFFFF)
            rows.append((i, 'music' if kind == 1 else 'ambience', file, min(res[2] & 0xFF, 127) / 127, '', 0, 0.0))
            continue
        res = home[2].get(target & 0xFFFF) if kind == 1 and home else None
        file = ''
        if res and res[1] == 1:
            if target >> 16 not in streams:
                streams[target >> 16] = sfx.stream_index(home[0])
            stream = streams[target >> 16].get(res[0])
            if stream:
                file = f'se{target >> 16}_' + os.path.splitext(res[3].lower())[0] + '.wav'
                if file not in made:
                    subprocess.run(['vgmstream-cli', '-s', str(stream), '-o', os.path.join(out_dir, file), home[0]],
                                   check=True, capture_output=True)
                    made.add(file)
        else:
            music += 1
        # (the volume is the word's low byte: some banks leave their tools' text above it)
        rows.append((i, 'loop' if i in stops else 'play', file, min(res[2] & 0xFF, 127) / 127 if res else 1.0, '',
                     *extras[bank][k]))
    with open(path, 'w') as f:
        f.writelines(kept)
        for i, what, file, vol, target, follow, spread in rows:
            f.write(f'{events()[i]}\t{what}\t{file}\t{vol:.3f}\t{target}\t{follow}\t{spread:.4f}\n')
    print(f'{out_dir}: the Special Edition\'s {len(rows)} events, {len(made)} sounds, {n_themes} music and ambience '
          f'events ({len([t for t in tracks.values() if t])} tracks in {music_dir}); {music} of other kinds (left out)')


if __name__ == '__main__':
    main(*sys.argv[1:])
