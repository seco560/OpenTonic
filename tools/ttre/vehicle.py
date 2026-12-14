"""The custom layer's cars (tools/ttre/custom.py VEHICLES; docs/ENGINE.md "Vehicles"): a car model, as tools/ttre/dff2gltf.py
writes it (.glb: a node per part, the wheels named wheel_lf / rf / lm / rm / lb / rb, GTA's axes through glTF's Y-up),
spliced into a finished level for the core's toy car (core/include/tonic/custom/tcx_vehicle.h: custom gameplay, not the game's):
  - PRSO: one perso, channel 0 the body (every other part, one mesh per material), a channel per wheel (its parts about
    its centre, the axle along X); one sample. The core poses the channels itself while playing.
  - PCOL: its collision, one box (the body's bounds from 0.2 above the ground up), so Ed bumps into it and can stand on
    it; a level without a PCOL gets one, with the player's collide set as retail Ed's (priority 127, meets persos).
  - VEHI: the record that makes it a car (tcx_vehicle.h has the layout), with the driver's seat (GTA's ped_frontseat
    dummy mirrored across X) where Ed sits, shrunk, while he drives, and its paints: the parts GTA paints in the car's
    primary colour, and their textures in each colour of the palette (PALETTE; dff2gltf.convert palette=), of which the
    core picks one: a given one, or a random one each time the level is played (2026-12-14, the user: "randomize the
    colors in all the different spawning places"; until then each car's paint was baked into the one .glb all the cars
    of a model share, so every car drew in the paint of the last one converted).
  - TEXS: its textures (PNG, in <out>/Vehicles/<name>/), by path relative to the level's folder.
  - SECT, LITE when the level has them: the perso's sector (none: always drawn) and its parts' materials (the port's
    guess, ambient 0.35, diffuse 0.75: no car in the original to read).
Each part comes twice: as modelled, and a far model (object | FAR_OBJECT: simplify(), a few thousand triangles for the
whole car instead of some 94 thousand) that the core draws in its place from FAR distance on (tc_viewer_draw.c,
TCX_PART_FAR / TC_VIEW_CAR_FAR). No sample shows a far object, so nothing else ever draws one.
Car axes, as every perso's: the front local -Y, the left +X, z = 0 where the wheels touch the ground (GTA's front is +Y:
turned half round).
"""
import hashlib
import os
import struct

from tools.ttre import chunks, dff2gltf, import_gltf

ALPHA_TEST, TRANSPARENT = import_gltf.ALPHA_TEST, import_gltf.TRANSPARENT
WHEELS = {'wheel_lf': True, 'wheel_rf': True, 'wheel_lm': False, 'wheel_rm': False, 'wheel_lb': False, 'wheel_rb': False}
COLLISION_BASE = 0xFD00  # PCOL perso ids for the cars: no level uses them (cast ids: perso k + 1; the SE's from 0x2000)
FLOOR_CLEARANCE = 0.2    # the box starts this far above the ground: Ed walks into the body, not under it
PCOL_MEETS, PCOL_FLOOR_OK, PCOL_HAS_SET, PCOL_ACTIVE = 1, 2, 8, 16
MAIN_PRIORITY, MAIN_FLAGS = 127, PCOL_MEETS | PCOL_FLOOR_OK | PCOL_HAS_SET  # retail Ed's collide set (ttlv.perso_collision)
LITE_AMBIENT, LITE_DIFFUSE = 0.35, 0.75
FAR_OBJECT = 0x4000      # a part's far model: its object with this bit (core: TCX_PART_FAR)
FAR_CELL = 0.08          # the far model's grain: the vertices of each cube this wide become one
RIDER_SCALE = 0.42  # Ed in the seat, shrunk (2.17 tall -> about 0.9: his head over the windscreen of a small car)
RANDOM_PAINT = 0xFFFF  # VEHI: the core picks the paint
# The cars' paints (GTA III's carcols.dat kind of colours, the port's pick): the primary colour's replacement, the
# texture multiplied by it. The first is dff2gltf's default red (Ed's first car).
PALETTE = [
    (168, 18, 24), (236, 236, 232), (22, 22, 24), (150, 152, 156), (32, 58, 128), (26, 92, 44), (226, 184, 28),
    (214, 104, 22), (92, 20, 38), (78, 136, 186), (106, 76, 48), (58, 60, 64), (118, 26, 112), (28, 108, 112),
    (198, 170, 122), (146, 196, 58),
]


def car_axes(p):
    """glTF (x, y, z) -> GTA (x, -z, y) -> the car's axes (GTA turned half round about Z): (-x, z, y)."""
    return (-p[0], p[2], p[1])


def source_digest(dff, txd, palette):
    h = hashlib.sha256(chunks.stamp(('dff2gltf',)).encode() + repr(palette).encode())
    for f in (dff, txd):
        if f and os.path.exists(f):
            h.update(open(f, 'rb').read())
    return h.hexdigest()[:16]


def model(sources, relative, out, palette=PALETTE):
    """The car's .glb in <out>/Vehicles/<name>/ from the .dff (and .txd beside it) at sources/relative, its primary-painted
    parts in each paint of `palette` (the first drawn by default), converted again only when the model, the palette or
    the converter's code changed (its old PNGs cleared: read_parts writes them anew). Returns (name, .glb path)."""
    dff = os.path.join(sources, relative)
    name = os.path.splitext(os.path.basename(dff))[0]
    folder = os.path.join(out, 'Vehicles', name)
    glb = os.path.join(folder, name + '.glb')
    txd = os.path.splitext(dff)[0] + '.txd'
    digest = source_digest(dff, txd if os.path.exists(txd) else None, list(palette))
    mark = glb + '.stamp'
    if not (os.path.exists(glb) and os.path.exists(mark) and open(mark).read().strip() == digest):
        os.makedirs(folder, exist_ok=True)
        for f in os.listdir(folder):
            if f.lower().endswith('.png'):
                os.remove(os.path.join(folder, f))
        dff2gltf.convert(dff, glb, None, tuple(palette[0]), palette=[tuple(c) for c in palette])
        open(mark, 'w').write(digest + '\n')
    return name, glb


def read_parts(glb, tex_dir):
    """(body [((png, flags), [vertex], [index])], wheels [(name, steers, centre, radius, [((png, flags), verts, indices)])],
    seat, paints {png: [its PNG in each paint of the palette]}) in the car's axes, the ground at z = 0. A vertex:
    (position, normal, uv)."""
    doc, buffers, base = import_gltf.load_gltf(glb)
    cache = {}
    paints = {}
    body, wheels = {}, []
    raw_wheels = []
    seat = None
    for node in doc['nodes']:
        if node.get('name', '').lower() == 'ped_frontseat':
            seat = node.get('translation', [0, 0, 0])
        if 'mesh' not in node:
            continue
        t = node.get('translation', [0, 0, 0])
        groups = {}
        lo, hi = [float('inf')] * 3, [float('-inf')] * 3
        for prim in doc['meshes'][node['mesh']]['primitives']:
            at = prim['attributes']
            pos = import_gltf.accessor(doc, buffers, at['POSITION'])
            nrm = import_gltf.accessor(doc, buffers, at['NORMAL']) if 'NORMAL' in at else [(0.0, 1.0, 0.0)] * len(pos)
            uv = import_gltf.accessor(doc, buffers, at['TEXCOORD_0']) if 'TEXCOORD_0' in at else [(0.0, 0.0)] * len(pos)
            idx = [i[0] for i in import_gltf.accessor(doc, buffers, prim['indices'])] if 'indices' in prim else list(range(len(pos)))
            png, flags = import_gltf.material_texture(doc, base, prim.get('material'), tex_dir, cache, buffers)
            variants = doc['materials'][prim['material']].get('extras', {}).get('paints') if 'material' in prim else None
            if variants and png:
                paints[png] = [import_gltf.texture_png(doc, base, t, tex_dir, cache, buffers) for t in variants]
            verts, indices = groups.setdefault((png, flags), ([], []))
            first = len(verts)
            verts += [(p, n, tuple(u)) for p, n, u in zip(pos, nrm, uv)]
            indices += [first + i for i in idx[:len(idx) - len(idx) % 3]]
            for p in pos:
                for k in range(3):
                    lo[k], hi[k] = min(lo[k], p[k]), max(hi[k], p[k])
        name = node.get('name', '').lower()
        if name in WHEELS:
            centre = [t[k] + (lo[k] + hi[k]) / 2 for k in range(3)]  # glTF; its mesh about it
            radius = max(hi[1] - lo[1], hi[2] - lo[2]) / 2           # glTF y up, z along the car: the tyre's height
            raw_wheels.append((name, centre, radius, groups, [(lo[k] + hi[k]) / 2 for k in range(3)]))
        else:
            for key, (verts, indices) in groups.items():
                bv, bi = body.setdefault(key, ([], []))
                first = len(bv)
                bv += [(tuple(p[k] + t[k] for k in range(3)), n, u) for p, n, u in verts]
                bi += [first + i for i in indices]
    if not raw_wheels:
        raise SystemExit(f'{glb}: no wheel_* parts (is it a dff2gltf vehicle?)')
    lift = -min(car_axes(c)[2] - r for _, c, r, _, _ in raw_wheels)  # the lowest tyre's bottom -> z = 0

    def car(p, about=None):  # about: a wheel's centre (glTF, its mesh's own), else the body (lifted onto the ground)
        if about is not None:
            return car_axes(tuple(p[k] - about[k] for k in range(3)))
        x, y, z = car_axes(p)
        return (x, y, z + lift)
    out_body = [(key, [(car(p), car_axes(n), u) for p, n, u in verts], indices) for key, (verts, indices) in body.items()]
    for name, centre, radius, groups, mid in raw_wheels:
        c = car_axes(centre)
        parts = [(key, [(car(p, mid), car_axes(n), u) for p, n, u in verts], indices) for key, (verts, indices) in groups.items()]
        wheels.append((name, WHEELS[name], (c[0], c[1], c[2] + lift), radius, parts))
    if seat is not None:  # the passenger's seat dummy, mirrored to the driver's side
        x, y, z = car_axes(seat)
        seat = (-x, y, z + lift)
    return out_body, wheels, seat, paints


def simplify(verts, indices, cell=FAR_CELL):
    """A part's far model, by vertex clustering: every vertex in a cube of `cell` moves to the cube's mean position, so
    triangles within a cube vanish and the surface stays closed (no cracks: a cube has one position). A cube keeps
    separate vertices where the texture or the shading breaks (uv more than 1/8 of the texture apart, normals in
    different octants), each with its group's mean normal and uv, so seams and hard edges stay. Twice-told triangles go."""
    import math
    cubes, groups, vert_group = {}, {}, []
    for p, n, u in verts:
        cube = tuple(math.floor(p[k] / cell) for k in range(3))
        key = (cube, math.floor(u[0] * 8), math.floor(u[1] * 8), n[0] >= 0, n[1] >= 0, n[2] >= 0)
        c = cubes.setdefault(cube, [0.0, 0.0, 0.0, 0])
        g = groups.setdefault(key, [len(groups), cube, 0.0, 0.0, 0.0, 0.0, 0.0, 0])
        for k in range(3):
            c[k] += p[k]
            g[2 + k] += n[k]
        c[3] += 1
        g[5] += u[0]
        g[6] += u[1]
        g[7] += 1
        vert_group.append(g)
    out_verts = [None] * len(groups)
    for g in groups.values():
        c = cubes[g[1]]
        length = math.sqrt(g[2] ** 2 + g[3] ** 2 + g[4] ** 2) or 1.0
        out_verts[g[0]] = (tuple(c[k] / c[3] for k in range(3)), (g[2] / length, g[3] / length, g[4] / length),
                           (g[5] / g[7], g[6] / g[7]))
    out_indices, seen = [], set()
    for t in range(0, len(indices) - 2, 3):
        a, b, c = (vert_group[indices[t + k]] for k in range(3))
        if a[1] == b[1] or b[1] == c[1] or a[1] == c[1]:
            continue  # two corners in one cube: no area left
        key = frozenset((a[0], b[0], c[0]))
        if key in seen:
            continue
        seen.add(key)
        out_indices += [a[0], b[0], c[0]]
    used = sorted(set(out_indices))
    remap = {old: new for new, old in enumerate(used)}
    return [out_verts[i] for i in used], [remap[i] for i in out_indices]


_far_cache = {}


def geometry(verts, indices):
    return (struct.pack('<II', len(verts), len(indices))
            + b''.join(struct.pack('<8f3I2f', *p, *n, *u, 0, 0, 0, -1.0, -1.0) for p, n, u in verts)
            + struct.pack(f'<{len(indices)}I', *indices))


def surface(texture, flags):
    return struct.pack('<iI2f2H', texture, flags | import_gltf.WRAP_U | import_gltf.WRAP_V, 0, 0, 0, 0)


def identity(t=(0, 0, 0)):
    return [1, 0, 0, t[0], 0, 1, 0, t[1], 0, 0, 1, t[2]]


def splice(c, glb, name, tex_dir, ttlv_dir, world, read_textures, paint=RANDOM_PAINT):
    """The car of `glb` added to the level's chunks `c` at `world` (row-major 3x4), in paint `paint` (an index into the
    palette its model was made with; RANDOM_PAINT: the core picks one each play). Returns (parts, triangles, (box lo,
    hi), wheels)."""
    body, wheels, seat, paints = read_parts(glb, tex_dir)
    table = read_textures(c['TEXS'])
    before = len(table)

    def tex(png):
        if png is None:
            return -1
        rel = os.path.relpath(os.path.abspath(png), os.path.abspath(ttlv_dir)).replace(os.sep, '/')
        if rel not in table:
            table.append(rel)
        return table.index(rel)
    lo, hi = [float('inf')] * 3, [float('-inf')] * 3
    for _, verts, _ in body:
        for p, _, _ in verts:
            for k in range(3):
                lo[k], hi[k] = min(lo[k], p[k]), max(hi[k], p[k])
    lo[2] = max(lo[2], FLOOR_CLEARANCE)
    if seat is None:  # no seat dummy: the middle, a little over the floor
        seat = ((lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2, lo[2] + 0.3)
    parts = []  # (channel, object, surface, verts, indices)
    part_png = []  # each part's texture
    for (png, flags), verts, indices in body:
        parts.append((0, 0, surface(tex(png), flags), verts, indices))
        part_png.append(png)
    for k, (_, _, _, _, wparts) in enumerate(wheels):
        for (png, flags), verts, indices in wparts:
            parts.append((k + 1, k + 1, surface(tex(png), flags), verts, indices))
            part_png.append(png)
    # each part's far model after them (the same for every car of this model: made once)
    far = _far_cache.get(glb)
    if far is None:
        far = _far_cache[glb] = [simplify(verts, indices) for _, _, _, verts, indices in parts]
    near_triangles = sum(len(i) // 3 for _, _, _, _, i in parts)
    part_png += [png for png, (_, fi) in zip(part_png, far) if fi]
    parts += [(ch, ob | FAR_OBJECT, s, fv, fi) for (ch, ob, s, _, _), (fv, fi) in zip(parts, far) if fi]
    # its paints: the parts drawn in the primary paint (near and far), their texture in each paint (added to TEXS)
    painted = [k for k, png in enumerate(part_png) if png in paints]
    n_paints = min(len(paints[part_png[k]]) for k in painted) if painted else 0
    paint_ids = [[tex(paints[part_png[k]][p]) for k in painted] for p in range(n_paints)]
    if paint != RANDOM_PAINT and not 0 <= paint < n_paints:
        raise SystemExit(f'{glb}: paint {paint} is not in its palette ({n_paints} paints)')
    channels = 1 + len(wheels)
    n_persos, = struct.unpack_from('<I', c['PRSO'])
    entry = struct.pack('<12f', *world) + struct.pack('<HHf', channels, 1, 1.0) + struct.pack(f'<{channels}h', -1, *[0] * len(wheels))
    entry += struct.pack('<I', len(parts)) + b''.join(struct.pack('<HH', ch, ob) + s + geometry(v, i) for ch, ob, s, v, i in parts)
    entry += struct.pack('<12f', *identity()) + b''.join(struct.pack('<12f', *identity(w[2])) for w in wheels)
    entry += struct.pack(f'<{channels}H', *range(channels))
    c['PRSO'] = struct.pack('<I', n_persos + 1) + c['PRSO'][4:] + entry
    c['TEXS'] = struct.pack('<I', len(table)) + c['TEXS'][4:] + b''.join(
        struct.pack('<H', len(t.encode())) + t.encode() for t in table[before:])

    # PCOL: one box
    vehicles = c.get('VEHI')
    index = struct.unpack_from('<H', vehicles)[0] if vehicles else 0
    cid = COLLISION_BASE + index
    pcol_entry = (struct.pack('<3H2B12f2H', cid, n_persos, 0xFFFF, 0, PCOL_MEETS | PCOL_FLOOR_OK | PCOL_HAS_SET | PCOL_ACTIVE,
                              *world, 1, 1)
                  + struct.pack('<2H', 0, 1) + struct.pack('<2BH2f9f', 8, 0xFF, 0, 1.0, 1.0, *lo, *hi, 0, 0, 0)
                  + struct.pack('<2H12f', 0, 0, *identity()))
    if 'PCOL' in c:
        count, mp, mf = struct.unpack_from('<H2B', c['PCOL'])
        c['PCOL'] = struct.pack('<H2B', count + 1, mp, mf) + c['PCOL'][4:] + pcol_entry
    else:
        c['PCOL'] = struct.pack('<H2B', 1, MAIN_PRIORITY, MAIN_FLAGS) + pcol_entry

    # VEHI
    record = struct.pack('<2H6f2H', n_persos, cid, *lo, *hi, len(wheels), 0)
    for k, (_, steers, centre, radius, _) in enumerate(wheels):
        record += struct.pack('<H2B4f', k + 1, 1 if steers else 0, 0, *centre, radius)
    record += struct.pack('<4f', *seat, RIDER_SCALE)
    record += struct.pack('<H', len(name.encode())) + name.encode()
    record += b'\0' * (-len(record) % 4)
    # its paints: the parts drawn in the primary paint (near and far), and their texture in each paint
    record += struct.pack('<4H', len(painted), n_paints, paint if n_paints else RANDOM_PAINT, 0)
    record += struct.pack(f'<{len(painted)}H', *painted) + b'\0' * (2 * len(painted) % 4)
    for ids in paint_ids:
        record += struct.pack(f'<{len(painted)}i', *ids)
    c['VEHI'] = struct.pack('<2H', index + 1, 0) + (vehicles[4:] if vehicles else b'') + record

    # SECT: its sector (none); LITE: its parts' materials, after the persos' parts already there
    if 'SECT' in c:
        n_coll, = struct.unpack_from('<I', c['COLL'])
        sect = c['SECT']
        at = len(sect) - (4 + 2 * n_persos + 4 + 2 * n_coll)
        assert struct.unpack_from('<I', sect, at)[0] == n_persos, 'SECT: the per-perso table is not where expected'
        c['SECT'] = (sect[:at] + struct.pack('<I', n_persos + 1) + sect[at + 4:at + 4 + 2 * n_persos] + struct.pack('<H', 0xFFFF)
                     + sect[at + 4 + 2 * n_persos:])
    if 'LITE' in c:
        from tools.ttre import custom
        lite = c['LITE']
        table_at, spans = custom.lite_mesh_table(lite)
        mesh_count, = struct.unpack_from('<I', c['MESH'])
        prso_parts = sum(len(p[3]) for p in custom.persos(c['PRSO'])[:n_persos])
        insert = spans[mesh_count + prso_parts][0] if mesh_count + prso_parts < len(spans) else len(lite)
        entries = b''
        for _, _, _, verts, _ in parts:
            centre = [sum(p[0][k] for p in verts) / max(1, len(verts)) for k in range(3)]
            entries += struct.pack('<6fI', *[LITE_AMBIENT] * 3, *[LITE_DIFFUSE] * 3, 1) + struct.pack('<II3f', 0, len(verts), *centre)
        c['LITE'] = (lite[:table_at] + struct.pack('<I', len(spans) + len(parts)) + lite[table_at + 4:insert] + entries
                     + lite[insert:])
    return len(parts), near_triangles, (lo, hi), wheels
