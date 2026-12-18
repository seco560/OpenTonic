"""The Special Edition's perso lights (docs/SE.md "Perso lights"): a perso's own light, which its scripts switch.

**Read** (MAID3DVR.EXE; its source file X:\\Cpa\\TempGrp\\GAM\\Actions\\MSlight.c):
- A perso's +0x20 is its MSLight (created at 0x433dd0, 0x38 bytes): +0 the beacon on (GiroPhare), +1 the pulse on,
  +4 an offset from the perso, +0x10 three direction angles, +0x1C the beacon's speed, +0x20 the pulse's step,
  +0x24 the pulse's largest far, +0x28 the beacon's angle, +0x2C its GLI light (the level's light record: +0 on, +8 type,
  +0xC far, +0x10 near, +0x94 colour), +0x34 its node on a sector's dynamic light list.
- Each frame (0x434890, from the perso's update 0x4278a0) a light that is on is put at the perso's place plus the offset
  turned by its heading; a pulsing one's far grows by the step and turns back at 0 and at the largest (its near is set
  to 0 then). The perso's sector takes it on its dynamic lights (0x426e00 -> 0x426e70), which a frame drawn from that
  sector, or from one that lists it, pushes for the whole frame (docs/SE.md "Lighting", rule 1).
- The scripts: PROC 126 / 127 (SE 100 / 101) turn it on and off, 128 (SE 102) sets its colour (0x4d3b90).

Written as the .ttlv PLGT chunk (reader core/src/tc_level.c): u16 n, u16 0, n x { u16 perso id (as CAST's), u8 type,
u8 on, f32 near, f32 far, f32 colour[4], f32 offset[3], u8 pulse, u8 0, u16 0, f32 pulse step, f32 pulse's largest far }.
Not written: the main actor's (SE Ed's is an unlit hotspot; the retail Ed plays here), lights without a GLI record. Not
ported, as no level uses them: the beacon (all 11 levels: speed 0) and the direction angles (all 0); a parallel light
shines along its perso's own axis (the record's matrix is the perso's, 0x434890).

Retail persos are left alone: retail's scripts never call these procedures and its levels stay as they were.
"""
import struct

from . import chunks

RECORD = '<H2B2f4f3f2BH2f'


def perso_lights(d, ids):
    """[(perso id, type, on, near, far, colour, offset, pulse, step, largest)] of an SE level (LevelData d), ids:
    {perso location: id} (cast.se_numbers)."""
    lv, un = d.lv, d.un
    main = d.perso_in_fix[0][0] if d.perso_in_fix else None
    out = []
    for p in list(d.persos()) + list(d.spawnables()):
        if p.loc == main or p.loc not in ids:
            continue
        ms = lv.ptr(p.loc, 0x20)
        gl = lv.ptr(ms, 0x2C) if ms else None
        if not gl:
            continue
        pulse = un('B', ms, 1)[0]
        step, largest = un('2f', ms, 0x20)
        out.append((ids[p.loc], un('I', gl, 8)[0], gl[0].data[gl[1]], un('f', gl, 0x10)[0], un('f', gl, 0xC)[0],
                    un('4f', gl, 0x94), un('3f', ms, 4), pulse, step, largest))
    return out


def chunk_body(lights):
    """The PLGT chunk's payload, or None without lights."""
    if not lights:
        return None
    return struct.pack('<2H', len(lights), 0) + b''.join(
        struct.pack(RECORD, pid, typ, 1 if on else 0, near, far, *colour, *offset, 1 if pulse else 0, 0, 0, step, largest)
        for pid, typ, on, near, far, colour, offset, pulse, step, largest in lights)


def append(path, d, ids):
    """Adds the PLGT chunk to the level just written at path (chunks are found by tag). Returns the lights' count."""
    lights = perso_lights(d, ids)
    body = chunk_body(lights)
    if body:
        with open(path, 'ab') as f:
            f.write(chunks.chunk('PLGT', body))
    return len(lights)
