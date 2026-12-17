"""The Special Edition's sounds: its own banks, events and bank lists (docs/SE.md "Sounds").

The banks (WORLD/SOUND/BNK_<n>.BNM) are retail's format (sfx.py), other banks under other numbers. What names an event
is an id, bank << 16 | event index, as in retail. The levels' .SND (plain here, encrypted in retail) lists { u32 id, u32
address } for every place of the level's memory that holds a sound reference (a script's T34 node, an animation's sound
event); FIX.SND the fix's.

Cavedoc, Land and Sud0 keep theirs in their ENGLISH folder, next to their lines' voices (speech.SpecialTable). (Found
2026-12-16. Until then their references were resolved by working out where each bank had been loaded from ED_MAIN.LCB and
the references other levels share; the files agree with all 831 of those.)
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
import functools
import glob
import os
import re
import struct
import subprocess
import sys
import tempfile

from . import sfx

SOUND = 'files/sources/se/GAMEDATA/WORLD/SOUND'
LEVELS = 'files/sources/se/GAMEDATA/WORLD/LEVELS'
SE_SOUND = 24576    # the core's events: SE_SOUND + rank of the event (events); up to ai.LAUNCH_EVENT


@functools.lru_cache(None)
def banks():
    """{number: (path, [(id, kind, target)], {resource index: (index, type, volume, name)})}. The English voices' with
    them; BNK_200S (the intro's) is not a level's."""
    out = {}
    for path in sorted(glob.glob(f'{SOUND}/*.BNM') + glob.glob(f'{SOUND}/ENGLISH/*.BNM')):
        n = re.fullmatch(r'BNK_(\d+)\.BNM', os.path.basename(path))
        if n:
            events, resources = sfx.read_bank(path)
            named = {r: (r, typ, vol, _resource_name(path, r)) for r, typ, vol, _ in resources.values()}
            out.setdefault(int(n[1]), (path, events, named))
    return out


def _resource_name(path, r):
    """A resource's file name: the C string at +0x48 of its record (behind it, text its tools left there)."""
    with open(path, 'rb') as f:
        d = f.read()
    at = struct.unpack_from('<I', d, 12)[0] + 0x5C * r + 0x48
    return d[at:at + 0x14].split(b'\0')[0].decode('latin-1')


@functools.lru_cache(None)
def events():
    """{event id: the core's event number}."""
    ids = [(b << 16) | k for b, (_, ev, _) in sorted(banks().items()) for k in range(len(ev))]
    return {i: SE_SOUND + n for n, i in enumerate(ids)}


RATE = 44100    # the banks' voices (Ubisoft's MPEG)


def voice_seconds(event):
    """How long the voice an event id plays is: its MPEG data starts with its number of samples (u32). None without one."""
    path, ev, _ = banks().get(event >> 16, (None, [], None))
    if event & 0xFFFF >= len(ev):
        return None
    _, kind, target = ev[event & 0xFFFF]
    home = banks().get(target >> 16)
    res = home[2].get(target & 0xFFFF) if home and kind == 1 else None
    if not res or not res[3].lower().endswith('.mpu'):
        return None
    with open(home[0], 'rb') as f:
        d = f.read()
    records, start = struct.unpack_from('<I', d, 12)[0], struct.unpack_from('<I', d, 20)[0]
    at = start + struct.unpack_from('<I', d, records + 0x5C * res[0] + 0x10)[0]
    return struct.unpack_from('<I', d, at)[0] / RATE


def snd_table(path):
    """A .SND: {address: event id}."""
    b = open(path, 'rb').read() if os.path.exists(path) else b''
    w = struct.unpack_from(f'<{len(b) // 8 * 2}I', b)
    return {w[i + 1]: w[i] for i in range(0, len(w), 2)}


def level_table(level):
    """A level's .SND, in its folder or in its ENGLISH one."""
    up = level.upper()
    return snd_table(f'{LEVELS}/{up}/{up}.SND') or snd_table(f'{LEVELS}/{up}/ENGLISH/{up}.SND')


def level_ids(d):
    """What resolves a level's references: a function of a reference's address -> the core's event number, or None."""
    table = snd_table(f'{LEVELS}/FIX.SND') | level_table(d.lv.name)
    return lambda address: events().get(table.get(address))


@functools.lru_cache(None)
def spoken():
    """The event ids of the levels' lines (speech.SpecialTable): their voices."""
    from . import se, speech
    files = [speech.special_files(level, LEVELS) for level in se.levels()]
    return frozenset(e['sound'] for f in files if f for e in speech.read_special_bls(f[0]))


def used():
    """The event ids some level refers to: every .SND's and the lines'."""
    from . import se
    ids = set(snd_table(f'{LEVELS}/FIX.SND').values()) | spoken()
    for level in se.levels():
        ids |= set(level_table(level).values())
    return sorted(i for i in ids if i in events())


class Streams:
    """The banks' sounds as vgmstream reads them. A bank's first word is whatever their tools left in memory; where it
    makes vgmstream refuse the bank (most of the English voices'), a copy with a 0 there is read instead."""

    def __init__(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.read = {}

    def _bank(self, b):
        if b not in self.read:
            path = banks()[b][0]
            index = sfx.stream_index(path)
            if not index:
                folder = os.path.join(self.tmp.name, str(b))
                os.makedirs(folder)
                for data in glob.glob(f'{os.path.dirname(path)}/*.MP[XD]'):  # the streamed sounds a bank names
                    os.symlink(os.path.abspath(data), os.path.join(folder, os.path.basename(data)))
                with open(path, 'rb') as f:
                    body = f.read()
                path = os.path.join(folder, os.path.basename(path))
                with open(path, 'wb') as f:
                    f.write(bytes(4) + body[4:])
                index = sfx.stream_index(path)
            self.read[b] = path, index
        return self.read[b]

    def write(self, b, resource, out):
        """Bank b's resource into a .wav; False when it has no sound."""
        path, index = self._bank(b) if b in banks() else ('', {})
        if resource not in index:
            return False
        subprocess.run(['vgmstream-cli', '-s', str(index[resource]), '-o', out, path], check=True, capture_output=True)
        return True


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
    """The parts one after the other (each from its bank) into one .wav; False if none decodes."""
    import wave
    frames, params = [], None
    with tempfile.TemporaryDirectory() as tmp:
        for b, k in parts:
            part = os.path.join(tmp, f'{b}_{k}.wav')
            if not streams.write(b, k, part):
                continue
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
    streams, extras, made, rows, music = Streams(), {}, set(), [], 0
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
            file = f'se{target >> 16}_' + os.path.splitext(res[3].lower())[0] + '.wav'
            if file in made or streams.write(target >> 16, res[0], os.path.join(out_dir, file)):
                made.add(file)
            else:
                file = ''
        else:
            music += 1
        # (the volume is the word's low byte: some banks leave their tools' text above it)
        what = 'voice' if i in spoken() else 'loop' if i in stops else 'play'
        rows.append((i, what, file, min(res[2] & 0xFF, 127) / 127 if res else 1.0, '',
                     *extras[bank][k]))
    with open(path, 'w') as f:
        f.writelines(kept)
        for i, what, file, vol, target, follow, spread in rows:
            f.write(f'{events()[i]}\t{what}\t{file}\t{vol:.3f}\t{target}\t{follow}\t{spread:.4f}\n')
    print(f'{out_dir}: the Special Edition\'s {len(rows)} events, {len(made)} sounds, {n_themes} music and ambience '
          f'events ({len([t for t in tracks.values() if t])} tracks in {music_dir}); {music} of other kinds (left out)')


if __name__ == '__main__':
    main(*sys.argv[1:])
