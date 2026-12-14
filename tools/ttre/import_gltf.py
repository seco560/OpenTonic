"""Any glTF 2.0 model as a .ttlv level for the viewer (format: tools/ttre/ttlv.py).

Usage: python3 -m tools.ttre.import_gltf MODEL.gltf|.glb NAME [--scale S] [--spawn X,Y,Z] [--heading H] [--ed DONOR]
                                         [--texture-alpha 1] [--fog NEAR,FAR,R,G,B] [--sea Z]
Writes files/out/ttlv/NAME.ttlv (+ NAME.ttai, Ed's AI) and the textures as PNG in files/out/Imported/NAME/.

- Geometry: every triangle primitive of the default scene, node transforms applied, one mesh per material. glTF is
  Y-up, TT Z-up: (x, y, z) -> (x, -z, y), times --scale (TT units are about metres, as glTF's).
- Materials: the base colour texture (converted to PNG: the SDL build loads PNG only; ffmpeg or macOS sips), alphaMode
  MASK -> alpha test, BLEND -> transparent. --texture-alpha 1: an OPAQUE material whose texture has an alpha channel
  is drawn as that alpha says (texture_alpha: holes -> alpha test, soft -> transparent, nearly opaque -> opaque), for
  rips that lost their materials' modes (the GTA III map: its trees' and railings' cut-outs drew as solid squares).
  Light: COLOR_0 becomes baked light (1.0 = the texture unchanged, as the
  glTF colour multiplies it), KHR_materials_unlit without COLOR_0 = 1.0; otherwise none (vertex alpha 0): the viewer
  lights it with its sun.
- Collision: the triangles of every non-blended material; with --texture-alpha, of every material but those whose
  texture is mostly holes (SEE_THROUGH: foliage, railings, shadow blobs, neon), blended ones too (GTA's water, glass).
- Ed: his record (the EDPL chunk: meshes, animations) from the donor level's .ttlv (default bar, a cutscene level: no
  portals or triggers in its .ttai to fire at random places here), his textures added to this level's; his AI = the
  donor's .ttai (its per-triangle tables do not match this collision: the core drops them, tc_ai_model_link). Start: --spawn (glTF coordinates), else on the highest upward-facing surface at the model's centre;
  --heading the way he faces (radians, his front along (sin, -cos) in TT axes; default the donor's).
- Fog: --fog (TT units, colour 0..1): the level's fog (.ttlv LEVL), which is also its sky's colour (the viewer clears to
  it); none by default (the viewer's dark blue backdrop).
- Sea: --sea Z (TT units, after --scale): a see-through water plane at that height over the model's bounds and SEA_MARGIN
  beyond (add_sea: a generated texture, drifting; no collision, so tunnels and seabeds under it stay as they are; only
  where the open sea reaches: sea_holes) and
  its height in a WATR chunk (f32), which the custom layer reads (core tcx_keep_dry: Ed or his car sunk under it are
  put back on dry land). For rips without their water (the GTA III map: the game draws its sea itself).
"""
import base64
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import zlib

from tools.ttre import chunks
from tools.ttre.edpl import read_ed  # noqa: F401 (also used by callers as import_gltf.read_ed)

ALPHA_TEST, TRANSPARENT, WRAP_U, WRAP_V = 1, 2, 1 << 4, 1 << 5  # TC_FLAG_* (ttlv.py)
OUT = 'files/out'
SEA_MARGIN = 1500    # how far the sea reaches past the model (beyond the far fog of the GTA map's 1400)
SEA_CELL = 512       # its grid: big, as the viewer cuts each blended mesh into a piece per 16-unit cell its triangles'
                     # centroids fall in (TC_VIEW_PIECE_SIZE): 64 made some 12000 pieces, 240 ms a frame in the draw list;
                     # both renderers fog per pixel
SEA_HOLE = 2         # the grid its holes are cut in (sea_holes), SEA_CELL / a power of 2
SEA_PATCH = 60       # holes in fewer cells together than this are left to the sea (sea_holes)
SEA_OPEN = 400       # cells with nothing over them together, at least, where it floods from (sea_holes)
SEA_LAND = 12        # ground this far over the sea's height is land it does not reach under (sea_holes)
SEA_REPEAT = 40      # TT units per repeat of its texture
SEA_DRIFT = (0.011, 0.006)  # its texture's drift, repeats per second


# ---- glTF ----

def load_gltf(path):
    """(json, [buffer bytes]) for .gltf (external or data: URIs) or .glb."""
    raw = open(path, 'rb').read()
    bins = []
    if raw[:4] == b'glTF':
        off, doc = 12, None
        while off < len(raw):
            n, kind = struct.unpack_from('<I4s', raw, off)
            chunk = raw[off + 8:off + 8 + n]
            if kind == b'JSON':
                doc = json.loads(chunk)
            elif kind == b'BIN\0':
                bins.append(chunk)
            off += 8 + n
    else:
        doc = json.loads(raw)
    base = os.path.dirname(os.path.abspath(path))
    buffers = []
    for i, b in enumerate(doc.get('buffers', [])):
        uri = b.get('uri')
        if uri is None:
            buffers.append(bins[0] if bins else b'')
        elif uri.startswith('data:'):
            buffers.append(base64.b64decode(uri.split(',', 1)[1]))
        else:
            buffers.append(open(os.path.join(base, uri.replace('%20', ' ')), 'rb').read())
    return doc, buffers, base


COMPONENTS = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
FORMATS = {5120: 'b', 5121: 'B', 5122: 'h', 5123: 'H', 5125: 'I', 5126: 'f'}


def accessor(doc, buffers, k):
    """Accessor k as a list of tuples (normalised integers are scaled to 0..1)."""
    a = doc['accessors'][k]
    n, fmt = COMPONENTS[a['type']], FORMATS[a['componentType']]
    size = struct.calcsize(fmt)
    if 'bufferView' not in a:
        return [(0.0,) * n] * a['count']
    v = doc['bufferViews'][a['bufferView']]
    data, start = buffers[v['buffer']], v.get('byteOffset', 0) + a.get('byteOffset', 0)
    stride = v.get('byteStride') or n * size
    out = [struct.unpack_from('<' + fmt * n, data, start + stride * i) for i in range(a['count'])]
    if a.get('normalized') and fmt != 'f':
        top = float((1 << (8 * size - (1 if fmt.islower() else 0))) - 1)
        out = [tuple(x / top for x in t) for t in out]
    return out


def mat_mul(a, b):
    return [sum(a[r + 4 * k] * b[k + 4 * c] for k in range(4)) for c in range(4) for r in range(4)]


def node_matrix(node):
    """Column-major 4x4 of a node (matrix, or T * R * S)."""
    if 'matrix' in node:
        return list(node['matrix'])
    t = node.get('translation', [0, 0, 0])
    x, y, z, w = node.get('rotation', [0, 0, 0, 1])
    s = node.get('scale', [1, 1, 1])
    r = [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0,
         2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
         2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0,
         t[0], t[1], t[2], 1]
    for c in range(3):
        for k in range(3):
            r[4 * c + k] *= s[c]
    return r


def apply(m, p, w=1.0):
    return tuple(m[k] * p[0] + m[4 + k] * p[1] + m[8 + k] * p[2] + m[12 + k] * w for k in range(3))


# ---- textures ----

def to_png(src, dst):
    if src.lower().endswith('.png'):
        shutil.copyfile(src, dst)
        return True
    for cmd in (['ffmpeg', '-v', 'error', '-y', '-i', src, dst], ['sips', '-s', 'format', 'png', src, '--out', dst]):
        try:
            if subprocess.run(cmd, capture_output=True).returncode == 0 and os.path.exists(dst):
                return True
        except FileNotFoundError:
            pass
    return False


def png_alpha(data):
    """The alpha bytes of an 8-bit RGBA or grey + alpha PNG (not interlaced), row by row; None when it has no alpha
    channel. Only the alpha channel is unfiltered (PNG filters each byte against the same channel's neighbours), so it
    takes some 3 s for the GTA III map's 2160 textures in plain Python."""
    o, idat, head = 8, [], None
    while o + 8 <= len(data):
        n, t = struct.unpack_from('>I4s', data, o)
        if t == b'IHDR':
            head = struct.unpack_from('>IIBBBBB', data, o + 8)
        elif t == b'IDAT':
            idat.append(data[o + 8:o + 8 + n])
        o += 12 + n
    if head is None:
        return None
    w, h, depth, ctype, _, _, lace = head
    if depth != 8 or lace or ctype not in (4, 6):
        return None
    bpp = 4 if ctype == 6 else 2
    raw = zlib.decompress(b''.join(idat))
    stride = w * bpp + 1
    prev, out = [0] * w, bytearray()
    for y in range(h):
        row = y * stride
        kind, f = raw[row], raw[row + bpp:row + stride:bpp]
        if kind == 0:
            line = list(f)
        elif kind == 2:
            line = [(x + b) & 255 for x, b in zip(f, prev)]
        else:  # sub, average, Paeth: along the row
            line, a, c = [], 0, 0
            for x, b in zip(f, prev):
                if kind == 1:
                    a = (x + a) & 255
                elif kind == 3:
                    a = (x + ((a + b) >> 1)) & 255
                else:
                    p = a + b - c
                    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                    a = (x + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
                    c = b
                line.append(a)
        out += bytes(line)
        prev = line
    return bytes(out)


SEE_THROUGH = 0.25  # --texture-alpha: a texture with at least this share of holes is not collision


def texture_alpha(png_path, cache={}):
    """(flags, solid) for an OPAQUE material drawn as its texture's alpha says (--texture-alpha). Holes (alpha < 128)
    on 2 % or more of the texture: alpha test when what is left is mostly solid (alpha >= 248: leaves, railings, signs
    cut out), else transparent (shadow blobs, neon, see-through signs); no holes: transparent when on average under
    85 % opaque (water, glass), else opaque (GTA's floors and walls whose alpha is a leftover). Solid: collision unless
    SEE_THROUGH of it is holes."""
    if png_path not in cache:
        a = png_alpha(open(png_path, 'rb').read()) if png_path else None
        if not a or min(a) == 255:
            cache[png_path] = (0, True)
        else:
            n = len(a)
            holes = sum(1 for x in a if x < 128) / n
            full = sum(1 for x in a if x >= 248) / n
            if holes >= 0.02:
                flags = ALPHA_TEST if full >= 0.5 * (1 - holes) else TRANSPARENT
            else:
                flags = TRANSPARENT if sum(a) / (255.0 * n) < 0.85 else 0
            cache[png_path] = (flags, holes < SEE_THROUGH)
    return cache[png_path]


def material_texture(doc, base, mi, tex_dir, cache, buffers, from_texture=False):
    """(PNG path or None, flags) of material mi. from_texture: an OPAQUE one drawn as its texture's alpha says
    (texture_alpha)."""
    if mi is None:
        return None, 0
    m = doc['materials'][mi]
    mode = m.get('alphaMode', 'OPAQUE')
    flags = ALPHA_TEST if mode == 'MASK' else TRANSPARENT if mode == 'BLEND' else 0
    t = m.get('pbrMetallicRoughness', {}).get('baseColorTexture')
    if t is None:
        return None, flags
    # glTF samplers repeat unless they say clamp (33071) or mirror (33648, drawn repeating)
    sampler = doc.get('samplers', [])[doc['textures'][t['index']]['sampler']] \
        if 'sampler' in doc['textures'][t['index']] else {}
    flags |= (WRAP_U if sampler.get('wrapS', 10497) != 33071 else 0) | (WRAP_V if sampler.get('wrapT', 10497) != 33071 else 0)
    png = texture_png(doc, base, t['index'], tex_dir, cache, buffers)
    if from_texture and mode == 'OPAQUE' and png:
        flags |= texture_alpha(png)[0]
    return png, flags


def texture_png(doc, base, index, tex_dir, cache, buffers):
    """Texture `index`'s image as a PNG in tex_dir (one per image, however many materials share it; cache: image ->
    path), or None when it could not be converted."""
    key = doc['textures'][index]['source']
    img = doc['images'][key]
    if key not in cache:
        uri = img.get('uri', '')
        stem = img.get('name') or (os.path.splitext(os.path.basename(uri))[0] if uri and not uri.startswith('data:')
                                   else 'embedded')
        name = f"{len(cache):03d}_{re.sub(r'[^A-Za-z0-9_.-]', '_', stem)[:40]}.png"
        dst = os.path.join(tex_dir, name)
        if 'uri' in img and not img['uri'].startswith('data:'):
            ok = to_png(os.path.join(base, img['uri'].replace('%20', ' ')), dst)
        else:  # embedded (bufferView or data URI)
            if 'bufferView' in img:
                v = doc['bufferViews'][img['bufferView']]
                blob = buffers[v['buffer']][v.get('byteOffset', 0):v.get('byteOffset', 0) + v['byteLength']]
            else:
                blob = base64.b64decode(img['uri'].split(',', 1)[1])
            tmp = dst + ('.png' if blob[:4] == b'\x89PNG' else '.jpg')
            open(tmp, 'wb').write(blob)
            ok = to_png(tmp, dst)
            os.remove(tmp)
        cache[key] = dst if ok else None
    return cache[key]


# ---- Ed from a donor .ttlv: edpl.read_ed ----


# ---- writer ----

def write_png(path, w, h, rgba):
    """An 8-bit RGBA PNG, written only when it differs (the app's install copies what changed)."""
    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xFFFFFFFF)
    raw = b''.join(b'\0' + bytes(rgba[y * w * 4:(y + 1) * w * 4]) for y in range(h))
    data = (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) +
            chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))
    if not os.path.exists(path) or open(path, 'rb').read() != data:
        with open(path, 'wb') as f:
            f.write(data)


def sea_texture(path, size=128):
    """A tiling water texture: sums of waves whose whole periods fit the tile, blue-green, alpha about 0.7."""
    waves = [(1, 2, 0.0, 0.30), (3, -1, 1.3, 0.22), (-2, 5, 2.1, 0.16), (6, 3, 0.7, 0.12), (-7, 9, 4.0, 0.08),
             (11, -6, 2.9, 0.06), (13, 14, 5.2, 0.05)]
    rgba = bytearray()
    for y in range(size):
        for x in range(size):
            v = sum(a * math.sin(2 * math.pi * (fx * x + fy * y) / size + ph) for fx, fy, ph, a in waves)
            t = max(0.0, min(1.0, 0.5 + 0.5 * v))
            crest = max(0.0, t - 0.84) * 2.0
            rgba += bytes((int(34 + 40 * t + 120 * crest), int(70 + 52 * t + 110 * crest), int(92 + 46 * t + 90 * crest),
                           int(176 + 30 * t + 40 * crest)))
    write_png(path, size, size, rgba)


def sea_holes(tris, z, x0, y0, lo, hi):
    """The SEA_HOLE cells (i, j from x0, y0) where the sea is not drawn: those over the model's bounds the open sea does
    not reach. It floods from every cell with no triangle over it at all (the GTA map's sea has no bed) through every
    cell no face crosses the water's height in, nor ground up to SEA_LAND over it: quay walls, embankments, land, the
    walls of a trench before a tunnel's mouth and the mouth stop it; ground under the water and bridges do not (a
    tunnel under the sea has its roof below the water: the sea over it stays). Until 2026-12-14 it was drawn
    everywhere, and the tunnels' trenches and the pits below its height were flooded (the user). Pockets of fewer than SEA_PATCH cells beside it that it does not reach are
    drawn (a rocky shore's facets cross the water's height again and again and close off a few cells: notches of sky
    along it; not those of ground dipping under the water inland: blue strips on the grass round a pit), and
    so are the walls' cells beside the sea it reaches. The walls are thickened by a cell while it floods: the model's
    ground has cracks, and it went under the land through them (the whole city was wet below)."""
    import numpy as np
    from collections import deque
    i0, j0 = math.floor((lo[0] - 8 - x0) / SEA_HOLE), math.floor((lo[1] - 8 - y0) / SEA_HOLE)
    w, h = math.ceil((hi[0] + 8 - x0) / SEA_HOLE) - i0, math.ceil((hi[1] + 8 - y0) / SEA_HOLE) - j0
    t = np.asarray(tris, dtype=np.float64).reshape(-1, 3, 3)
    # covered: under some triangle's box (a box is more than the triangle: a cell left open is surely open)
    ci = np.clip(np.floor((t[:, :, 0] - x0) / SEA_HOLE).astype(np.int64) - i0, 0, w - 1)
    cj = np.clip(np.floor((t[:, :, 1] - y0) / SEA_HOLE).astype(np.int64) - j0, 0, h - 1)
    diff = np.zeros((w + 1, h + 1), dtype=np.int64)
    a, b, c, d = ci.min(1), ci.max(1) + 1, cj.min(1), cj.max(1) + 1
    np.add.at(diff, (a, c), 1)
    np.add.at(diff, (b, c), -1)
    np.add.at(diff, (a, d), -1)
    np.add.at(diff, (b, d), 1)
    covered = diff.cumsum(0).cumsum(1)[:w, :h] > 0
    # blocked: where a face crosses the water's height (along the segment it cuts it in, stepped finely)
    blocked = np.zeros((w, h), dtype=bool)
    zs = t[:, :, 2]
    for tri in t[(zs.min(1) < z) & (zs.max(1) > z)]:
        points = []
        for k in range(3):
            p, q = tri[k], tri[(k + 1) % 3]
            if (p[2] - z) * (q[2] - z) < 0:
                f = (z - p[2]) / (q[2] - p[2])
                points.append((p[0] + f * (q[0] - p[0]), p[1] + f * (q[1] - p[1])))
        if len(points) < 2:
            continue
        (ax, ay), (bx, by) = points[0], points[1]
        steps = max(1, math.ceil(math.hypot(bx - ax, by - ay) / (SEA_HOLE / 2)))
        for k in range(steps + 1):
            x, y = ax + (bx - ax) * k / steps, ay + (by - ay) * k / steps
            ii, jj = math.floor((x - x0) / SEA_HOLE) - i0, math.floor((y - y0) / SEA_HOLE) - j0
            if 0 <= ii < w and 0 <= jj < h:
                blocked[ii, jj] = True

    # and where ground lies a little above the water: the model is a shell, land has nothing under its surface, and the
    # sea leaked under it to every dip below its height (the grass round a pit); bridge decks stand higher
    band = t[(zs.max(1) >= z) & (zs.min(1) <= z + SEA_LAND)]
    bi = np.floor((band[:, :, 0] - x0) / SEA_HOLE).astype(np.int64) - i0
    bj = np.floor((band[:, :, 1] - y0) / SEA_HOLE).astype(np.int64) - j0
    small = (bi.max(1) - bi.min(1) <= 1) & (bj.max(1) - bj.min(1) <= 1)
    for k in range(3):  # a small one: the cells of its corners
        ii, jj = bi[small, k], bj[small, k]
        inside = (ii >= 0) & (ii < w) & (jj >= 0) & (jj < h)
        blocked[ii[inside], jj[inside]] = True
    for tri, ti, tj in zip(band[~small], bi[~small], bj[~small]):  # a big one: the cells whose middle it covers
        i_lo, i_hi = max(0, ti.min()), min(w - 1, ti.max())
        j_lo, j_hi = max(0, tj.min()), min(h - 1, tj.max())
        if i_lo > i_hi or j_lo > j_hi:
            continue
        gx, gy = np.meshgrid(x0 + (np.arange(i_lo, i_hi + 1) + i0 + 0.5) * SEA_HOLE,
                             y0 + (np.arange(j_lo, j_hi + 1) + j0 + 0.5) * SEA_HOLE, indexing='ij')
        (ax, ay, az), (bx, by, bz), (cx, cy, cz) = tri
        det = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
        if abs(det) < 1e-12:
            continue
        w1 = ((by - cy) * (gx - cx) + (cx - bx) * (gy - cy)) / det
        w2 = ((cy - ay) * (gx - cx) + (ax - cx) * (gy - cy)) / det
        w3 = 1 - w1 - w2
        height = w1 * az + w2 * bz + w3 * cz
        hit = (w1 >= 0) & (w2 >= 0) & (w3 >= 0) & (height >= z) & (height <= z + SEA_LAND)
        blocked[i_lo:i_hi + 1, j_lo:j_hi + 1] |= hit

    def grow(mask, times):  # each cell's eight neighbours joined, `times` over
        for _ in range(times):
            out = mask.copy()
            out[1:, :] |= mask[:-1, :]
            out[:-1, :] |= mask[1:, :]
            out[:, 1:] |= out[:, :-1].copy()
            out[:, :-1] |= out[:, 1:].copy()
            mask = out
        return mask

    blocked = grow(blocked, 1)  # thickened: cracks in the model's ground let it under the land

    def neighbours(ii, jj):
        for ni, nj in ((ii + 1, jj), (ii - 1, jj), (ii, jj + 1), (ii, jj - 1)):
            if 0 <= ni < w and 0 <= nj < h:
                yield ni, nj

    wet = np.zeros((w, h), dtype=bool)
    wet[0, :] = wet[-1, :] = wet[:, 0] = wet[:, -1] = True
    seen = covered.copy()
    for start in zip(*np.nonzero(~covered)):  # open water: SEA_OPEN cells together at least (not a crack in the ground)
        if seen[start]:
            continue
        seen[start] = True
        patch, todo = [start], [start]
        while todo:
            for n in neighbours(*todo.pop()):
                if not seen[n]:
                    seen[n] = True
                    patch.append(n)
                    todo.append(n)
        if len(patch) >= SEA_OPEN:
            for cell in patch:
                wet[cell] = True
    wet &= ~blocked
    queue = deque(zip(*np.nonzero(wet)))
    while queue:
        cell = queue.popleft()
        for n in neighbours(*cell):
            if not blocked[n] and not wet[n]:
                wet[n] = True
                queue.append(n)
    near = grow(wet, 3)  # within 3 cells of the sea it reached
    seen = wet | blocked
    for start in zip(*np.nonzero(~seen)):  # the pockets it did not reach: small ones by it drawn
        if seen[start]:
            continue
        seen[start] = True
        patch, todo = [start], [start]
        while todo:
            for n in neighbours(*todo.pop()):
                if not seen[n]:
                    seen[n] = True
                    patch.append(n)
                    todo.append(n)
        if len(patch) < SEA_PATCH and any(near[cell] for cell in patch):
            for cell in patch:
                wet[cell] = True
    wet |= grow(wet, 2) & blocked  # back up to the walls it was kept from by the thickening
    return {(int(ii) + i0, int(jj) + j0) for ii, jj in zip(*np.nonzero(~wet))}


def add_sea(groups, scrolls, z, lo, hi, tex_dir, tris):
    """The --sea plane into groups (scrolls: its drift), facing up, its own light (baked 1.0: lit as the rips' baked
    vertex colours, the viewer's sun leaves it alone): SEA_CELL squares, those with holes (sea_holes) split in four
    down to SEA_HOLE. Returns how many holes."""
    png = os.path.join(tex_dir, 'sea.png')
    sea_texture(png)
    key = (png, TRANSPARENT | WRAP_U | WRAP_V)
    verts, indices = groups.setdefault(key, ([], []))
    scrolls[key] = SEA_DRIFT
    x0, y0 = lo[0] - SEA_MARGIN, lo[1] - SEA_MARGIN
    nx = math.ceil((hi[0] + SEA_MARGIN - x0) / SEA_CELL)
    ny = math.ceil((hi[1] + SEA_MARGIN - y0) / SEA_CELL)
    light = baked_light((1.0, 1.0, 1.0), 255)
    holes = sea_holes(tris, z, x0, y0, lo, hi)
    levels = [holes]  # levels[k]: the cells of SEA_HOLE * 2^k with a hole in them
    while SEA_HOLE << len(levels) <= SEA_CELL:
        levels.append({(i >> 1, j >> 1) for i, j in levels[-1]})

    def square(i, j, k):  # the square of side SEA_HOLE * 2^k at cell (i, j) of its level
        size = SEA_HOLE << k
        if (i, j) not in levels[k]:
            x, y = x0 + i * size, y0 + j * size
            a = len(verts)
            for dx, dy in ((0, 0), (1, 0), (0, 1), (1, 1)):
                px, py = x + dx * size, y + dy * size
                verts.append(((px, py, z), (0.0, 0.0, 1.0), (px / SEA_REPEAT, -py / SEA_REPEAT), light))
            indices.extend([a, a + 1, a + 3, a, a + 3, a + 2])  # counter-clockwise seen from above
        elif k > 0:
            for di, dj in ((0, 0), (1, 0), (0, 1), (1, 1)):
                square(2 * i + di, 2 * j + dj, k - 1)

    top = len(levels) - 1
    for j in range(ny):
        for i in range(nx):
            square(i, j, top)
    return len(holes)


def surface(tex, flags, scroll=(0, 0), frames=()):
    return struct.pack('<iI2f2H', tex, flags, scroll[0], scroll[1], len(frames), 0) + b''.join(
        struct.pack('<if', t, s) for t, s in frames)


def baked_light(c, alpha=255):
    """A light multiplier per channel (1.0 = texture unchanged, up to ~2) -> .ttlv rgba8 baked light. The byte is the
    exe's radiosity R as (R + 256) / 2 (tc_level.h), which the game formula turns into 2 x R / 256 when nothing else
    lights the level (an import: no ambient, no lights; Shaders.metal game_light): light L = byte 128 + 64 L. (Until
    2026-11-12 this wrote 128 L: 1.0 drew black, the SSX courses' "all black" playtest.)"""
    return struct.unpack('<I', bytes([min(255, max(0, round(128 + 64 * x))) for x in c[:3]] + [alpha]))[0]


def geometry(verts, indices):
    return (struct.pack('<II', len(verts), len(indices))
            + b''.join(struct.pack('<8f3I2f', *p, *nrm, *uv, light, 0, 0, -1.0, -1.0) for p, nrm, uv, light in verts)
            + struct.pack(f'<{len(indices)}I', *indices))


def main(argv):
    if len(argv) < 2:
        raise SystemExit(__doc__)
    src, name = argv[0], argv[1]
    opts = dict(zip(argv[2::2], argv[3::2]))
    scale = float(opts.get('--scale', 1))
    donor = opts.get('--ed', 'bar')
    from_texture = opts.get('--texture-alpha', '0') not in ('0', '')
    ttlv_dir = os.path.join(OUT, 'ttlv')
    tex_dir = os.path.join(OUT, 'Imported', name)
    os.makedirs(tex_dir, exist_ok=True)
    doc, buffers, base = load_gltf(src)

    def to_tt(p):
        return (p[0] * scale, -p[2] * scale, p[1] * scale)

    groups, cache = {}, {}  # (png, flags) -> (verts, indices)
    scene = doc['scenes'][doc.get('scene', 0)] if doc.get('scenes') else {'nodes': list(range(len(doc.get('nodes', []))))}

    def walk(k, parent):
        node = doc['nodes'][k]
        m = mat_mul(parent, node_matrix(node))
        if 'mesh' in node:
            normal_m = m  # fine for rotations and uniform scale
            for prim in doc['meshes'][node['mesh']]['primitives']:
                if prim.get('mode', 4) != 4 or 'POSITION' not in prim['attributes']:
                    continue
                at = prim['attributes']
                pos = [to_tt(apply(m, p)) for p in accessor(doc, buffers, at['POSITION'])]
                idx = [i[0] for i in accessor(doc, buffers, prim['indices'])] if 'indices' in prim else list(range(len(pos)))
                uv = accessor(doc, buffers, at['TEXCOORD_0']) if 'TEXCOORD_0' in at else [(0.0, 0.0)] * len(pos)
                if 'NORMAL' in at:
                    nrm = []
                    for nv in accessor(doc, buffers, at['NORMAL']):
                        x, y, z = to_tt(apply(normal_m, nv, 0.0))
                        l = math.sqrt(x * x + y * y + z * z) or 1
                        nrm.append((x / l, y / l, z / l))
                else:  # flat normals from the faces
                    nrm = [(0.0, 0.0, 1.0)] * len(pos)
                    for t in range(0, len(idx) - 2, 3):
                        a, b, c = (pos[idx[t + j]] for j in range(3))
                        u = [b[i] - a[i] for i in range(3)]
                        v = [c[i] - a[i] for i in range(3)]
                        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
                        l = math.sqrt(sum(x * x for x in n)) or 1
                        for j in range(3):
                            nrm[idx[t + j]] = tuple(x / l for x in n)
                png, flags = material_texture(doc, base, prim.get('material'), tex_dir, cache, buffers, from_texture)
                mat = doc['materials'][prim['material']] if 'material' in prim else {}
                if 'COLOR_0' in at:
                    light = [baked_light(c) for c in accessor(doc, buffers, at['COLOR_0'])]
                elif 'KHR_materials_unlit' in mat.get('extensions', {}):
                    light = [baked_light((1.0, 1.0, 1.0))] * len(pos)
                else:
                    light = [0] * len(pos)
                verts, indices = groups.setdefault((png, flags), ([], []))
                first = len(verts)
                verts += [(pos[i], nrm[i], tuple(uv[i]), light[i]) for i in range(len(pos))]
                indices += [first + i for i in idx[:len(idx) - len(idx) % 3]]
        for c in node.get('children', []):
            walk(c, m)

    identity = [1.0 if r == c else 0.0 for c in range(4) for r in range(4)]
    for k in scene['nodes']:
        walk(k, identity)
    if not groups:
        raise SystemExit(f'{src}: no triangles')

    tris = []
    lo = [math.inf] * 3
    hi = [-math.inf] * 3
    for (png, flags), (verts, indices) in groups.items():
        for p, *_ in verts:
            for k in range(3):
                lo[k], hi[k] = min(lo[k], p[k]), max(hi[k], p[k])
        solid = texture_alpha(png)[1] if from_texture else not flags & TRANSPARENT
        if solid:
            for t in range(0, len(indices), 3):
                tris.append(tuple(c for j in range(3) for c in verts[indices[t + j]][0]))

    # spawn: --spawn (glTF coordinates), else the highest upward-facing surface at the centre (skips sky domes and
    # ceilings, whose faces point down)
    if '--spawn' in opts:
        spawn = to_tt([float(x) for x in opts['--spawn'].split(',')])
    else:
        cx, cy = (lo[0] + hi[0]) / 2, (lo[1] + hi[1]) / 2
        best = None
        for t in tris:
            a, b, c = t[0:3], t[3:6], t[6:9]
            det = (b[1] - c[1]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[1] - c[1])
            if det < 1e-12:  # det = 2 x the face normal's z (glTF fronts are counter-clockwise): vertical or facing down
                continue
            w1 = ((b[1] - c[1]) * (cx - c[0]) + (c[0] - b[0]) * (cy - c[1])) / det
            w2 = ((c[1] - a[1]) * (cx - c[0]) + (a[0] - c[0]) * (cy - c[1])) / det
            w3 = 1 - w1 - w2
            if min(w1, w2, w3) >= 0:
                z = w1 * a[2] + w2 * b[2] + w3 * c[2]
                best = z if best is None else max(best, z)
        spawn = (cx, cy, (best if best is not None else hi[2]) + 0.3)

    heading = float(opts['--heading']) if '--heading' in opts else None
    fog = None
    if '--fog' in opts:
        near, far, r, g, b = (float(x) for x in opts['--fog'].split(','))
        fog = (near, far, (r, g, b))
    scrolls, extra = {}, []
    if '--sea' in opts:
        sea = float(opts['--sea'])
        holes = add_sea(groups, scrolls, sea, lo, hi, tex_dir, tris)
        print(f'{name}: sea at {sea}, {holes} cells of {SEA_HOLE} the open sea does not reach left dry')
        extra.append(('WATR', struct.pack('<f', sea)))
    write_level(name, groups, tris, spawn, donor=donor, heading=heading, fog=fog, textures=len(cache),
                failed=sum(1 for v in cache.values() if v is None), bounds=(lo, hi), extra=extra, scrolls=scrolls)


def write_level(name, groups, tris, spawn, donor='bar', heading=None, floors=None, tri_floors=None, ttai=None,
                textures=0, failed=0, bounds=((0, 0, 0), (0, 0, 0)), ttlv_dir=None, quiet=False, extra=(), fog=None,
                scrolls=None):
    """files/out/ttlv/NAME.ttlv (+ NAME.ttai from the donor): groups {(texture path, flags): (verts [(pos, normal, uv,
    light)], indices)}, tris the collision [9 floats], spawn Ed's start (TT axes), heading the direction he faces
    (radians from +X; None = the donor's), floors [(grip, rebound)] with tri_floors one index per collision triangle
    (0xFFFF = none; None = no floors), ttai(src, dst) writes the .ttai from the donor's (None = a plain copy), extra
    more chunks [(tag, bytes)] (the custom layer's), fog (near, far, (r, g, b)) the level's fog and sky colour (None:
    none), scrolls {group key: (u, v) texture drift per second} (None: none drift)."""
    ttlv_dir = ttlv_dir or os.path.join(OUT, 'ttlv')
    tex_paths, tex_ids = [], {}

    def tex_id(path):
        if path is None:
            return -1
        rel = os.path.relpath(os.path.abspath(path), os.path.abspath(ttlv_dir)).replace(os.sep, '/')
        if rel not in tex_ids:
            tex_ids[rel] = len(tex_paths)
            tex_paths.append(rel)
        return tex_ids[rel]

    meshes = b''
    for (png, flags), (verts, indices) in groups.items():
        meshes += surface(tex_id(png), flags, (scrolls or {}).get((png, flags), (0, 0))) + geometry(verts, indices)
    coll = struct.pack('<I', len(tris)) + b''.join(struct.pack('<9f', *t) for t in tris)
    if floors is None:
        floors, tri_floors = [], [0xFFFF] * len(tris)
    flor = (struct.pack('<HH', len(floors), 0) + b''.join(struct.pack('<2f', *f) for f in floors) +
            struct.pack(f'<{len(tris)}H', *tri_floors))
    ed = read_ed(os.path.join(ttlv_dir, f'{donor}.ttlv'))
    edpl = None
    if ed:
        donor_tex, start, parts, anims = ed
        start = list(start)
        start[3], start[7], start[11] = spawn
        if heading is not None:  # he faces local -Y: columns X = (-fy, fx, 0), Y = -f, Z = up; the donor's scale kept
            fx, fy = math.cos(heading), math.sin(heading)
            for col, axis in enumerate(((-fy, fx, 0.0), (-fx, -fy, 0.0), (0.0, 0.0, 1.0))):
                k = math.sqrt(sum(start[r * 4 + col] ** 2 for r in range(3))) or 1.0
                for r in range(3):
                    start[r * 4 + col] = axis[r] * k
        ed_parts = b''
        for obj, (tex, flags, su, sv, frames), geo in parts:
            def remap(t):
                return tex_id(os.path.join(ttlv_dir, donor_tex[t])) if 0 <= t < len(donor_tex) else -1
            ed_parts += struct.pack('<2H', obj, 0) + surface(remap(tex), flags, (su, sv),
                                                              [(remap(t), s) for t, s in frames]) + geo
        edpl = struct.pack('<12fiI', *start, -1, len(parts)) + ed_parts + anims
        if os.path.exists(os.path.join(ttlv_dir, f'{donor}.ttai')):
            if ttai is not None:
                ttai(os.path.join(ttlv_dir, f'{donor}.ttai'), os.path.join(ttlv_dir, f'{name}.ttai'))
            else:
                shutil.copyfile(os.path.join(ttlv_dir, f'{donor}.ttai'), os.path.join(ttlv_dir, f'{name}.ttai'))

    texs = struct.pack('<I', len(tex_paths)) + b''.join(struct.pack('<H', len(p.encode())) + p.encode() for p in tex_paths)
    out = os.path.join(ttlv_dir, f'{name}.ttlv')
    near, far, rgb = fog or (0, 0, (0, 0, 0))
    chunks.write(out, 'TTLV', [('LEVL', struct.pack('<I5f', 1, near, far, *rgb)), ('TEXS', texs),
                               ('MESH', struct.pack('<I', len(groups)) + meshes), ('PRSO', struct.pack('<I', 0)),
                               ('COLL', coll), ('FLOR', flor)] + ([('EDPL', edpl)] if edpl else []) + list(extra))
    if quiet:
        return
    n_tri = sum(len(i) // 3 for _, i in groups.values())
    lo, hi = bounds
    print(f'wrote {out}: {len(groups)} meshes, {n_tri} triangles, {textures} textures '
          f'({failed} failed), {len(tris)} collision triangles, Ed '
          f'{"from " + donor if ed else "none"} at ({spawn[0]:.1f}, {spawn[1]:.1f}, {spawn[2]:.1f}); '
          f'bounds ({lo[0]:.0f}, {lo[1]:.0f}, {lo[2]:.0f})..({hi[0]:.0f}, {hi[1]:.0f}, {hi[2]:.0f})')


if __name__ == '__main__':
    chunks.KIND = 'gltf'
    main(sys.argv[1:])
