""".ttlv, a level for the core (reader: core/src/tc_level.c), in the chunk container of chunks.py. Little-endian.

Chunks, in file order (* = only when the level has one; every other chunk is required):
  LEVL  u32 light_set_count (baked radiosity sets per vertex, 1-3: set 0 everywhere, 1-2 only in Land / sud0; LAIS
        persos change the set shown, number keys pick one), f32 fog_near, f32 fog_far, f32 fog_rgb[3] (linear by view
        depth; fog_far <= fog_near = no fog; LevelData.fog: the visual environment most sectors use)
  LMAP* u16 len + utf8 path (relative to the .ttlv) of the per-triangle lightmap atlas PNG: 32x32 tiles in a square
        power of two. The lightmap value replaces the baked light (same x255/128 scale).
  LAIS* the level persos that set the baked light set (ai.light_persos: sud0's day / night cycle, Land's lightning),
        run by the core: u16 n, u16 0, n x { u32 size, size bytes = a .ttai SCPT chunk's body (their scripts,
        behaviours and dsgvars; ai.py), padded to 4 }. Their SetLightSet (PROC_283) changes the set and blends to it;
        without them a level stays on set 0.
  TEXS  u32 n, n x { u16 len, utf8 path relative to the .ttlv }
  MESH  u32 n, n x { surface, geometry }: the static world, engine world space
  PRSO  u32 n, n x {
          f32 world[12] (row-major 3x4, perso -> world)
          u16 n_channels, u16 n_samples, f32 sample_rate (samples per second; loop = n_samples / rate)
          n_channels x i16 parent channel at frame 0 (-1 = root; informational, matrices are composed)
          u32 part_count, part_count x { u16 channel, u16 object, surface, geometry (channel space, object-list scale
                                         applied) }
          n_samples x n_channels x f32[12] channel -> perso transform (row-major 3x4)
          n_samples x n_channels x u16 object shown by the channel (0xFFFF = none) }
  COLL  u32 n_triangles, n_triangles x f32[9]: collision, world space (LevelData.collision: the static collide sets;
        the persos' are in PCOL). The .ttai's per-triangle tables follow this order; its LINK chunk holds this
        chunk's CRC-32.
  FLOR  u16 n_floors, u16 0, n_floors x { f32 grip, f32 rebound } (the mechanics material of the triangle's
        GameMaterial: grip = mat[2], rebound = mat[1]; NOTES "Floor mechanical material"),
        n_triangles x u16 floor index (0xFFFF = no material: grip 1, rebound 1)
  EDPL* the player (Ed, or the skier):
          f32 start[12] (row-major 3x4: the placement, GPT perso-in-fix matrix; he faces local -Y)
          i32 static_perso (his own entry in PRSO, -1 = none: hidden in play mode)
          u32 part_count, part_count x { u16 object, u16 0, surface, geometry (object space, scale applied) }
          u16 n_anims, u16 0, n_anims x {
            u16 name_len, utf8 name ("idle", "walk", "run", "jump", "jump_air", "fall", "land"),
            u16 n_channels, u16 n_samples, f32 sample_rate (as for persos, ANIM_TIME_SCALE applied),
            u8 loop, u8 0, u16 0, f32 ground_speed (units/s the feet cover at sample_rate: 2 x the feet's horizontal
            stride / loop length; 0 = not locomotion),
            n_samples x n_channels x f32[12] channel -> Ed, n_samples x n_channels x u16 object (0xFFFF none) }
        Parts are keyed by object only: channel numbering differs between his animations. After the 7 named clips come
        the state animations for the AI: one per distinct A3D, named "s<k>" (k = the first state using it; .ttai states
        point at it), one sample per animation frame, sample_rate = the A3D's own frames per second (no
        ANIM_TIME_SCALE; the AI's state clock picks the frame), loop 0.
  CMCS* the cast's mechanics: its families' states' ID cards and root motion, its persos' collide sets (cast.mech_chunk
        has the layout; before 2026-11-19 CMEC, per family)
  SPCH* what the characters say: dialogues, their text, the font (speech.py has the layout)
  PCOL* the persos' own collision, in their objects' axes (perso_collision has the layout); COLL no longer holds it
        (2026-11-05): the core poses it where each perso is, every tick (docs/ENGINE.md "Moving collision, read").
  PZDR* in which states the persos' own ZDR zones (PCOL objects from ZONE_OBJECT) are active (perso_zones has the
        layout; retail only)
  WAYS* the level's waypoints and the persos' ways (ai.ways_chunk has the layout; retail only): script nodes of type 29
        and waypoint dsgvars (in the .ttlv's CAST and in the .ttai) hold their 1-based numbers.
  PRTC* the particle sources the scripts set (PROC 214; ai.particles_chunk has the layout; retail only): script nodes
        of type 37 (in the .ttlv's CAST and in the .ttai) hold their 0-based numbers. Totalski's snow, Land's rain,
        marmite's spray, Ed's bubbles.
  SPOT* where a restart may put Ed and the camera back (spots(); retail only): u16 n, u16 0, n x { u16 kind (1 Ed, 2 the
        camera), u16 sector (0xFFFF none), f32 position[3], f32 heading }, in the dynamic world's order.
  CPRB* the ZDM zones the cast's COND 30 sweeps, where its scripts ask it (cast.probes_chunk)
  CAST* the level persos whose own AI the core runs, their families' states and state animations (cast.py has the
        layout). Their PRSO entries hold a part for every object those animations show (channel 0xFFFF: not in the
        initial animation).
  SECT* the sectors (level.LevelData.sectors, docs/NOTES.md "Sectors"; reader core/src/tc_sector.c). Data only: which
        sectors are drawn, and where water is, is the core's choice per mode (the Tonic Viewer draws them all):
          u16 n_sectors, u16 n_surfaces, n_surfaces x f32 z (water surface heights)
          n_sectors x { u16 name_len, name, u8 virtual, u8 no_child_lookup, u16 n_visible,
                        n_visible x { u16 sector, u16 draw } (drawn with it: its +0x4C list),
                        u16 n_active, n_active x u16 sector (its +0x64 list: while it is the main character's sector,
                                                     the characters of these sectors run their AI too),
                        u16 n_collide, n_collide x u16 sector (its +0x58 list: a perso in it collides with these
                                                     sectors' triangles too, and with no others but its own),
                        u16 n_envs, n_envs x { f32 gravity, f32 density, f32 drag, u32 water (0xFFFFFFFF: none) },
                        u16 n_surfaces, n_surfaces x u16 surface (in list order: env k lies below k of them),
                        u32 n_portals, n_portals x { u16 target sector (0xFFFF: a dead end), u16 0, f32 v[9],
                                                     f32 normal[3] } (crossed from the normal's side into target),
                        u32 n_floors, n_floors x { f32 v[9], f32 normal[3] } (the faces a point's sector is looked up
                                                     on, straight down: the nearest below wins) }
          u16 n_groups, n_groups x { u16 n, u16 flags (1 = a water surface), n x u16 sector } (membership: group
              i < n_sectors is sector i's geometry; drawn when one of its sectors is)
          per MESH mesh: u32 n_ranges, n_ranges x { u16 group (0xFFFF: none, always drawn), u16 0, u32 first_index,
              u32 index_count } (its triangles sorted by group, consecutive, covering all its indices)
          u32 n_persos (= PRSO's), n x u16 sector (the snapshot's SectorInfo +4; 0xFFFF unknown: always drawn)
          u32 n_collision (= COLL's triangles), n x u16 sector (a static's sector, a perso's; 0xFFFF: always solid)
  SND3* the 3D sound data (retail; docs/ENGINE.md "3D sound"; reader core/src/tc_level.c). Absent: every perso takes the
        default rolloff and no sector is muted:
          u32 n, n x { u16 perso id (as CAST's), u16 0, f32 min, f32 max } (its own rolloff, perso +0x40:
              LevelData.sound_rolloffs)
          u16 n_sectors (= SECT's), u16 0, n_sectors x { u16 n, n x u16 sector } (its +0x70 sound list's entries of value
              0: the objects in those sectors are not heard while the listener is in it)
  SSEV* the sectors' sound events (the Special Edition: its music and ambiences; docs/SE.md "Music"; reader
        core/src/tc_level.c): u16 n_sectors (= SECT's), u16 0, n_sectors x { u16 n, n x { u16 sector left (0xFFFF: any),
        u16 the core's sound event } }: sent when the main character goes from that sector into this one
  MTHS* the Special Edition's speakers' mouths (2026-12-16; speech.py mouths_chunk)
  SCNX* a hint scene's way out (2026-11-18; speech.py Table.exits; reader core/src/tc_level.c): u16 n, u16 0,
        n x { u16 speaker behaviour, u16 0, f32 point[3] }: entered after its line, the core walks Ed to the point
  SPIK* the sound events that play one of several clips at random (2026-11-18; tools/ttre/sfx.py random_events; reader
        core/src/tc_level.c, the pick core/src/tc_viewer.c). Absent: those events play nothing, as before:
          u16 n, u16 0, n x { u16 event, u16 n_clips, u32 silence weight (out of 65536: nothing plays),
              n_clips x { u16 clip event (sfx.RANDOM_SOUND + rank: its events.tsv row), u16 0, u32 weight } }
  VEHI* the custom layer's cars (tools/ttre/vehicle.py; layout in core custom/tcx_vehicle.h): per car its PRSO entry (body on
        channel 0, a channel per wheel), its PCOL box's perso id, the body's bounds, the wheels, the driver's seat and Ed's
        scale in it. Imported levels only.
  EDIT* u32 edition: 0 retail (also when absent), 1 the Special Edition (se.py): the core's TC_EDITION_SPECIAL.
  CHLT* after LITE: u16 n_sectors, u16 0, n_sectors x { u16 n, n x u16 light }: per sector, lights that reach only its
        characters and water surfaces, not the static geometry (the Special Edition's static lights: docs/SE.md
        "Lighting"). Absent: none, as on every retail level.
  LITE  the original's lighting (docs/DECOMP.md "Rendering and lighting"; reader core/src/tc_level.c):
          u16 n_lights, u16 0, n_lights x { u8 type (1 parallel, 2 spherical, 3 hotspot, 4 ambient), u8 on,
              u8 paint (+0xa6: spherical without N.L), u8 alpha_mode (+0xa7: 0 colour and alpha, 1 alpha only,
              2 colour only), f32 near, f32 far, f32 position[3], f32 direction[3] (parallel: the way it shines),
              f32 colour[4] } (level.Light)
          u16 n_sectors (= SECT's), u16 0, n_sectors x { u16 n_lights, u16 n_envs (= SECT's for it),
              n_lights x u16 light (the lights pushed when the frame is drawn from it: +0x34, then +0x28),
              n_envs x { u32 fog (0: off), f32 near, f32 far, f32 rgb[3] } (the fog while the camera is in env k) }
          u32 n_meshes (= MESH's, then every PRSO part, then every EDPL part, in file order), n x {
              f32 ambient[3], f32 diffuse[3] (the material's: light = min(1, (radiosity / 256 + lights) x diffuse
              + ambient + ambient lights x diffuse) x 512 / 255),
              u32 n_runs, n_runs x { u32 first_vertex, u32 vertex_count, f32 centre[3] } (the bounding-sphere centre
              of the object the vertices come from, mesh space: a spherical light reaches an object only when it is
              within the light's far range, GLIGLOU_00443940) }

  surface  = { i32 texture (-1 = none), u32 flags (TC_FLAG_*: alpha test / blend, and WRAP_U / WRAP_V: clamped
               unless set), f32 scroll[2] (UV per second: uv' = uv + scroll * t),
               u16 n_anim, u16 0, n_anim x { i32 texture, f32 seconds } (animated texture loop; 0 = static) }
  geometry = { u32 n_vertices, u32 n_indices, n_vertices x vertex, n_indices x u32 }
  vertex (52 bytes; tc_vertex adds the LITE centre) = f32 pos[3], f32 normal[3], f32 uv[2], u32 rgba8 x 3 (the
             baked sets: radiosity R stored per channel as (R + 256) / 2, clamped to 0..255 (R -256..254 in steps of
             2: the exe keeps negative radiosity until its final clamp, so dark corners stay black; RADIOSITY_BIAS);
             alpha 255 = baked, SKY_ALPHA (128) = baked, a sky's, 0 = none,
             as for all perso parts), f32 uv2[2] (lightmap atlas coordinates, top-left origin; -1 = none; lightmapped
             triangles get their own vertices)
  Sprites (TC_FLAG_BILLBOARD meshes): every vertex holds the centre, normal.xy = the corner offset; unlit.

One mesh/part per material, LOD 0 only, Z up. Samples: the A3D is evaluated (keyframe lerp, see level.Anim) at
k = round(60 / fps) samples per animation frame. UVs are converted to top-left origin (v' = 1 - v; engine v=0 is the
image's bottom row). Both engines add their scroll offset to the UVs (GliDX6vr.dll's triangle path, the SE's rasterizer;
docs/SE.md "Moving textures"), so v' takes it negated. Engine time unit = 1/60 s (scroll speed and texture frame durations are per 1/60 s).
"""
import math
import os
import struct

from . import ai, cast, chunks, export, gf, level, se_ed, sfx, speech

ALPHA_TEST = 1 << 0  # TC_FLAG_ALPHA_TEST: a cut-out (texture flags 0x12, see surface())
TRANSPARENT = 1 << 1  # TC_FLAG_TRANSPARENT: alpha blended (texture flag 0x8, see surface())
BILLBOARD = 1 << 2  # TC_FLAG_BILLBOARD: sprite quads, expanded towards the camera by the vertex shader
WRAP_U = 1 << 4  # TC_FLAG_WRAP_U / _V: the texture repeats along u / v, else it is clamped (see tiling())
WRAP_V = 1 << 5
ONE_SIDED = 1 << 6  # TC_FLAG_ONE_SIDED: the material culls back faces (Material flag 0x400, raymap's backfaceCulling)
ADDITIVE = 1 << 9  # TC_FLAG_ADDITIVE (with TRANSPARENT): added to what is behind it, unlit (texture flag 0x20, "_AD")
# Empirical: the user compared against the original running in Wine and 0.25x matched.
# The exe's formula (frame += dt_ms/1000 * state FrameRate @0x3B, FUN_00415fb0) gives 1x, so some
# unit is still unexplained (open question in NOTES). Applied to persos only, not textures.
ANIM_TIME_SCALE = 0.25
# Empirical too: the user saw the portal flipbooks (GEN_ARCH01-04 and mirrored GEN_ARCH..R; Land,
# carota, Totalski; 4 frames x 5.4 ticks) play far too fast, while lava flipbooks and scrolls looked
# right. Texture-name prefix (case-insensitive, file name only) -> factor on the playback rate, so
# 0.25 makes each frame last 4x longer. Hypothesis: the same unexplained 4x as ANIM_TIME_SCALE.
TEXTURE_TIME_SCALE = {'GEN_ARCH': 0.5}  # user-matched: 0.25 was too slow, 2x that looked natural
LIGHT_SETS = 3  # baked radiosity sets per vertex (set 0 everywhere; 1-2 only in Land/sud0)


def radiosity_byte(r):
    """A raw radiosity channel (the exe's i16; / 256 = its share of the light) -> its stored byte, (r + 256) / 2: the
    exe adds it signed and clamps only the final light (docs/DECOMP.md "Vertex colour"), so the negative values at cave
    mouths (sud0 down to -300) make them black. Above ~220 the light is full anyway (diffuse 0.7, ambient 0.1); below
    -256 black under all but the strongest lights. Decoded by TC_RADIOSITY (tc_level.h) and the shaders."""
    return min(max(int(math.floor((r + 256) / 2 + 0.5)), 0), 255)
SKY_ALPHA = 128  # the baked colours' alpha on a sky's vertices (level.mark_sky): neutral light in the old lighting


def texture_time_scale(tex):
    name = tex.name.replace('\\', '/').rsplit('/', 1)[-1].upper() if tex else ''
    return next((v for k, v in TEXTURE_TIME_SCALE.items() if name.startswith(k.upper())), 1.0)


def tiling(name):
    """WRAP_U / WRAP_V for a texture (fitted_surface then widens them per mesh), from its file name as the exe's
    GLIGLOU_Tex_0043f220 reads it (the result goes to the driver's texture +0x155, which GliDX6vr.dll turns into D3D
    ADDRESSU / ADDRESSV; DECOMP.md "Read from GliDX6vr.dll"). The name's stem (an "NZ" cut-out suffix skipped) ending in TXY repeats both ways, TY repeats u,
    TX repeats v (raymap's "repeat U" bit agrees); else "_TXY" / "_TX" / "_TY" anywhere in it; anything else is
    clamped on both axes. The level data's TextureInfo flags_byte agrees for 916 of 922 textures (6 levels); the
    name is what the exe uses."""
    s = os.path.splitext(os.path.basename(name.replace('\\', '/')))[0].upper()
    stem = s[:-2] if s.endswith('NZ') else s
    if stem.endswith('TXY'):
        rule = 3
    elif stem.endswith('TX'):
        rule = 1
    elif stem.endswith('TY'):
        rule = 2
    else:
        rule = 3 if '_TXY' in s else 1 if '_TX' in s else 2 if '_TY' in s else 0
    return (WRAP_U if rule & 2 else 0) | (WRAP_V if rule & 1 else 0)


# How far a mesh's UVs must leave 0..1 on an axis tiling() clamps before fitted_surface repeats it. Over the 21 levels
# the overshoots fall in two groups: slop of 0.01-0.19 (12 meshes: sud0's hedge vg_haie03tynz to v 1.03, carota's
# teeth, a Land trunk ...), which the exe clamps (the edge texels stretched a little), and real tiling of 0.4-22.
# Repeating the slop made a seam: at the wrap, filtering blends the texture's opposite edges, and on a cut-out whose
# border row is transparent the alpha test then drops a hairline through the wall (user, 2026-10-30: thin blue lines
# along sud0's backdrop walls, the sky showing through).
REPEAT_OVERSHOOT = 0.25


def fitted_surface(m):
    """m's surface with the wrap flags widened to its geometry: an axis tiling() clamps is repeated anyway where the
    mesh's UVs leave 0..1 on it by more than REPEAT_OVERSHOOT, or the surface scrolls. The exe clamps those too as far
    as read, but ~130 elements in the 21 levels would then smear their edge texels (73 are the LAVAGAIN lava flipbook,
    also MORT, PORTE, NG_04, OMBRE), which the original doesn't show: some handling of them is still unread (DECOMP.md
    "Read from GliDX6vr.dll"). Clamping keeps its use where it is safe: no filtering seams along in-range texture
    edges."""
    surf = m['surface']
    tex, flags, su, sv = struct.unpack_from('<iI2f', surf)
    if tex < 0 or flags & (WRAP_U | WRAP_V) == WRAP_U | WRAP_V:
        return surf
    out = lambda k: any(v[k] < -REPEAT_OVERSHOOT or v[k] > 1 + REPEAT_OVERSHOOT for v in m['verts'])
    if su or sv or out(6):
        flags |= WRAP_U
    if su or sv or out(7):
        flags |= WRAP_V
    return surf[:4] + struct.pack('<I', flags) + surf[8:]


def has_alpha(png_path, cache={}):
    if png_path not in cache:
        _, _, rgba = export.read_png(png_path)
        cache[png_path] = any(a < 255 for a in rgba[3::4])
    return cache[png_path]


def rotate(m, n):
    """Apply the 3x3 part of a row-major 3x4 transform to a normal and renormalise."""
    x, y, z = (m[0] * n[0] + m[1] * n[1] + m[2] * n[2], m[4] * n[0] + m[5] * n[1] + m[6] * n[2],
               m[8] * n[0] + m[9] * n[1] + m[10] * n[2])
    l = math.sqrt(x * x + y * y + z * z)
    return (x / l, y / l, z / l) if l > 1e-9 else (0.0, 0.0, 0.0)


class LightmapAtlas:
    """Packs per-triangle lightmaps (TILE x TILE) into one square power-of-two image, tiles in first-use order."""
    TILE = 32
    CORNERS = ((0, 0), (1, 0), (0, 1))  # triangle vertex a, b, c -> lightmap corner (image top-left origin)

    def __init__(self, idx):
        self.idx, self.slots = idx, {}

    def uv(self, tex, corner):
        """Atlas coordinates (0..1, top-left origin) of a corner's texel centre, or None if the image is missing."""
        if tex not in self.slots:
            png = export.tex_png(self.idx, tex)
            if png is None:
                self.slots[tex] = None
            else:
                w, h, px = export.read_png(png)
                self.slots[tex] = (len([s for s in self.slots.values() if s]), w, h, px)
        s = self.slots[tex]
        if s is None:
            return None
        i, w, h, _ = s
        cu, cv = self.CORNERS[corner]
        n = self.side() // self.TILE
        # Legs end 4 texels short of the edge: the lightmapper fades the last ~3 texels before the hypotenuse
        # to black (anti-aliased triangle edge), which would show as a dark seam on every long edge.
        x = (i % n) * self.TILE + 0.5 + cu * (w - 5)
        y = (i // n) * self.TILE + 0.5 + cv * (h - 5)
        return x / self.side(), y / self.side()

    def side(self):
        """Fixed once the first tile is placed: room for every lightmap the level references (counted up front)."""
        return self._side

    def plan(self, count):
        n, self._side = max(1, math.ceil(math.sqrt(count))), self.TILE
        while self._side < n * self.TILE:
            self._side *= 2

    def png(self):
        a, n = self.side(), self.side() // self.TILE
        img = bytearray(a * a * 4)
        for s in self.slots.values():
            if s is None:
                continue
            i, w, h, px = s
            x0, y0 = (i % n) * self.TILE, (i // n) * self.TILE
            for y in range(min(h, self.TILE)):
                for x in range(min(w, self.TILE)):
                    # The triangle fills the upper-left half up to x + y = w - 2 (the diagonal itself is black);
                    # mirror it into the rest so filtering at the hypotenuse doesn't pull in black.
                    sx, sy = (x, y) if x + y <= w - 2 else (max(0, w - 2 - y), max(0, h - 2 - x))
                    o, so = ((y0 + y) * a + x0 + x) * 4, (sy * w + sx) * 4
                    img[o:o + 4] = px[so:so + 4]
        return gf.to_png(a, a, bytes(img))


def lit_coefs(mat):
    """A material's lighting coefficients, as LITE stores them."""
    return (*mat.ambient[:3], *mat.diffuse[:3])


def add_geometry(meshes, key, geo, m, new_mesh, atlas=None, group=None):
    """Append geo transformed by m to meshes[material] (created by new_mesh(material)), with the
    key's baked radiosity as rgba8 (alpha 0 = none, SKY_ALPHA = a sky's) and, given an atlas, per-triangle lightmap
    coordinates (uv2; -1 = none). mesh['groups'] gets `group` once per triangle added (the SECT membership group),
    mesh['centres'] geo's bounding-sphere centre (transformed by m) once per vertex added (LITE)."""
    verts = [level.mat_apply(m, v) for v in geo.vertices]
    centre = level.mat_apply(m, geo.centre)
    sky = getattr(key, 'sky', False)
    def packed(baked):
        a = SKY_ALPHA if sky else 255
        return [struct.unpack('<I', bytes((*(radiosity_byte(x) for x in c), a)))[0] for c in baked] if baked else None
    sets = [packed(level.baked_colors(key, i)) for i in range(LIGHT_SETS)]
    if sky and sets[0] is None:  # a sky without radiosity: none (0) under the formula, still flagged
        sets[0] = packed([(0, 0, 0)] * len(geo.vertices))
    norms = [rotate(m, n) for n in geo.normals] if geo.normals else None  # fine for uniform scale
    flip = level.mat_det(m) < 0
    for el in geo.elements:
        # the Special Edition lights an object through one material (level.Geometric.lit), so one surface can need two
        # meshes; a mesh keeps its own texture and blending either way
        lit = geo.lit if geo.lit and el.material and lit_coefs(geo.lit) != lit_coefs(el.material) else None
        key_m = (el.material, lit_coefs(lit)) if lit else el.material
        mesh = meshes.get(key_m)
        if mesh is None:
            mesh = meshes[key_m] = dict(new_mesh(el.material), verts=[], index={}, indices=[], groups=[],
                                        centres=[], lit=lit)
        mesh['groups'] += [group] * len(el.triangles)
        for k, tri in enumerate(el.triangles):
            uvt = el.uv_tris[k] if el.uv_tris else (None,) * 3
            lm = el.lightmaps[k] if atlas and k < len(el.lightmaps) else None
            uv2 = [atlas.uv(lm, c) for c in range(3)] if lm else [None] * 3  # corners follow the stored order
            if flip:
                tri, uvt, uv2 = tri[::-1], uvt[::-1], uv2[::-1]
            for vi, ti, l2 in zip(tri, uvt, uv2):
                u, v = el.uvs[ti] if ti is not None and el.uvs else (0.0, 0.0)
                vk = (key, vi, ti) if l2 is None else (key, vi, ti, id(el), k)  # lightmapped: own vertices
                if vk not in mesh['index']:
                    mesh['index'][vk] = len(mesh['verts'])
                    mesh['verts'].append((*verts[vi], *(norms[vi] if norms else (0.0, 0.0, 0.0)), u, 1.0 - v,
                                          *(c[vi] if c else 0 for c in sets), *(l2 or (-1.0, -1.0))))
                    mesh['centres'].append(centre)
                mesh['indices'].append(mesh['index'][vk])
    # Sprites: a quad per sprite in a BILLBOARD mesh; every vertex holds the centre (transformed by m) and
    # carries its corner offset (half extents x the object's scale) in the normal slot, unlit (no colour).
    sx = math.sqrt(m[0] * m[0] + m[4] * m[4] + m[8] * m[8])
    for ci, hx, hy, mat in geo.sprites:
        mesh = meshes.get(('sprite', mat))
        if mesh is None:
            base = new_mesh(mat)
            surf = bytearray(base['surface'])
            struct.pack_into('<I', surf, 4, struct.unpack_from('<I', surf, 4)[0] | BILLBOARD)
            mesh = meshes[('sprite', mat)] = dict(base, surface=bytes(surf), verts=[], index={}, indices=[], groups=[],
                                                  centres=[])
        mesh['groups'] += [group] * 2
        first = len(mesh['verts'])
        for dx, dy, u, v in ((-1, -1, 0, 1), (1, -1, 1, 1), (-1, 1, 0, 0), (1, 1, 1, 0)):
            mesh['verts'].append((*verts[ci], dx * hx * sx, dy * hy * sx, 0.0, u, v, *(0,) * LIGHT_SETS, -1.0, -1.0))
            mesh['centres'].append(centre)
        mesh['indices'] += [first, first + 1, first + 2, first + 2, first + 1, first + 3]


def write(data, path, tex_root='files/out/Textures', persos=True, ed_donor=None, skip_decals=None, cast_body=None,
          retail_ed=None):
    """ed_donor: a retail .ttlv whose player (EDPL, with its textures and LITE records) replaces this level's, placed at
    this level's start: the Special Edition's levels (se.py). skip_decals: LevelData.collision's (default: when the
    player is not the fix Ed, i.e. the skier). cast_body: the CAST chunk when the level has no cast of its own (se.py). retail_ed:
    the Ed a Special Edition level borrows (se_ed.RetailEd), whom its scripts then speak to."""
    idx = export.texture_index(tex_root)
    out_dir = os.path.dirname(os.path.abspath(path))
    tex_paths, tex_ids, missing = [], {}, set()

    def texture_id(tex):
        png = export.tex_png(idx, tex)
        if png is None:
            if tex:
                missing.add(tex.name)
            return -1, 0
        if png not in tex_ids:
            tex_ids[png] = len(tex_paths)
            tex_paths.append(os.path.relpath(png, out_dir).replace(os.sep, '/'))
        return tex_ids[png], ALPHA_TEST if has_alpha(png) else 0

    def surface(mat):
        tid, alpha = texture_id(mat.texture) if mat else (-1, 0)
        # GliDX6vr.dll's choice (GLI_DRV_vDoOpaqueTextureSelection, DECOMP.md "Read from GliDX6vr.dll"), on the
        # texture flags: 0x12 (0x2 | 0x10: *_nz teeth, cloth, foliage) = a cut-out, alpha-tested at 225/255, before
        # anything else; else 0x8 = alpha blended (effects, OMBRE shadows, the sud0 rainbow water, *_ANU); else
        # opaque, the texture's alpha unused. A texture without alpha can't do either (every texture with alpha has
        # one of the two flags in all 21 levels). Flag 0x20 (additive, from "_AD" in the name) is in no retail level.
        # The Special Edition's driver (FUN_00464c10) asks in another order: 0x20 first (SRCALPHA, ONE and the texture
        # copied, not lit), then 0x8, and the cut-out (a colour key: gf.color_keyed) beside either.
        t = mat.texture if mat else None
        flags = 0
        if t and data.se and t.flags & 0x20:
            flags = TRANSPARENT | ADDITIVE
        elif t and alpha:
            if data.se:  # (momie\mom_chaiROUnz, pyramide's mummies: a cut-out by its name and in retail, its flags 0)
                flags = TRANSPARENT if t.flags & 0x8 else ALPHA_TEST
            else:
                flags = ALPHA_TEST if t.flags & 0x12 else TRANSPARENT if t.flags & 0x8 else 0
        if t:
            flags |= tiling(t.name)
        if mat and mat.flags & 0x400:  # back faces culled (2026-11-20; the sky, water, shadows, paintings are two-sided)
            flags |= ONE_SIDED
        su, sv = (s * level.SCROLL_RATE for s in mat.scroll) if mat else (0, 0)
        frames = [(texture_id(t)[0], d / level.SCROLL_RATE / texture_time_scale(t)) for t, d in mat.frames] if mat else []
        return dict(surface=struct.pack('<iI2f2H', tid, flags, su, -sv, len(frames), 0)
                    + b''.join(struct.pack('<if', t, d) for t, d in frames), material=mat)

    def geometry(m):
        return (struct.pack('<II', len(m['verts']), len(m['indices'])) + b''.join(struct.pack(f'<8f{LIGHT_SETS}I2f', *v) for v in m['verts'])
                + struct.pack(f'<{len(m["indices"])}I', *m['indices']))

    meshes = {}
    statics = list(data.meshes(False))
    lightmaps = {t for _, geo, _ in statics for el in geo.elements for t in el.lightmaps if t}
    atlas = LightmapAtlas(idx) if lightmaps else None
    if atlas:
        atlas.plan(len(lightmaps))
    sect = Sections(data)
    for key, geo, m in statics:
        add_geometry(meshes, key, geo, m, surface, atlas, sect.group_of(key))
    sect.order(meshes)
    atlas_rel = ''
    if atlas:
        atlas_path = os.path.splitext(os.path.abspath(path))[0] + '_lightmap.png'
        with open(atlas_path, 'wb') as f:
            f.write(atlas.png())
        atlas_rel = os.path.relpath(atlas_path, out_dir).replace(os.sep, '/')
    blobs, n_parts, ed_blob, lite_parts = [], 0, None, []
    ed_loc = data.player()
    fix_ed = data.perso_in_fix[0][0] if data.perso_in_fix else None
    # The cast (cast.py): every object their families' animations show, as extra parts on channel 0xFFFF
    cast_list, cast_skipped = cast.select(data) if persos else ([], {})
    cast_ais = {loc: a for loc, _, a in cast_list}
    cast_locs, family_cache, prso_index = set(cast_ais), {}, {}
    for p in data.persos() + data.spawnables() if cast_locs else ():
        if p.loc in cast_locs:
            p3d = data.lv.ptr(p.loc)
            fam = data.lv.ptr(p3d, 0x14) if p3d else None
            if fam not in family_cache:
                family_cache[fam] = cast.family_anims(data, data.family_states(fam))
            others = speech.special_objects(data, cast_ais[p.loc]) if data.se else ()
            cast.load_cast_objects(data, p, family_cache[fam][1], others)
    spawned = [t for t in data.spawnables() if t.loc in cast_locs] if persos else []  # drawn when instanced (cast SPAWN)
    for p in data.persos() + spawned if persos else ():
        if data.perso_names(p.loc)[1] == cast.SCENE_ED:  # the real Ed plays the scene: this one is neither drawn nor met
            continue
        a = p.anim
        if not a or not p.objects or (p.loc == fix_ed and ed_loc != fix_ed):
            continue  # (the fix Ed is left out where another perso is the player: unplaced there)
        if p.loc == ed_loc:
            ed_blob = len(blobs)
        prso_index[p.loc] = len(blobs)
        sect.perso_sectors.append(data.perso_sector(p.loc))
        k = max(1, round(60 / a.fps)) if a.n_frames > 1 else 1
        poses = [a.pose(s / k) for s in range(a.n_frames * k)]
        parts = []
        for ch in range(len(a.chans)):
            for obj in sorted({row[ch] for row in a.objects} - {None}):
                if obj in p.objects:
                    geo, scale = p.objects[obj]
                    pm = {}
                    add_geometry(pm, None, geo, scale, surface)
                    parts += [struct.pack('<2H', ch, obj) + fitted_surface(mm) + geometry(mm) for mm in pm.values()]
                    lite_parts += pm.values()
        if p.loc in cast_locs:  # the objects only its other states show
            for obj in sorted(set(p.objects) - {o for row in a.objects for o in row}):
                geo, scale = p.objects[obj]
                pm = {}
                add_geometry(pm, None, geo, scale, surface)
                parts += [struct.pack('<2H', 0xFFFF, obj) + fitted_surface(mm) + geometry(mm) for mm in pm.values()]
                lite_parts += pm.values()
        n_parts += len(parts)
        blobs.append(struct.pack('<12f2Hf', *p.world, len(a.chans), len(poses), a.fps * k * ANIM_TIME_SCALE)
                     + struct.pack(f'<{len(a.chans)}h', *a.parents(0)) + struct.pack('<I', len(parts)) + b''.join(parts)
                     + b''.join(struct.pack('<12f', *mat) for pose in poses for _, mat in pose)
                     + b''.join(struct.pack('<H', 0xFFFF if o is None or o not in p.objects else o)
                                for pose in poses for o, _ in pose))

    # Played as the skier (Totalski, skymap): the decals on the slope are not obstacles (LevelData.collision).
    fix_ed = data.perso_in_fix[0][0] if data.perso_in_fix else None
    if skip_decals is None:
        skip_decals = data.player() != fix_ed
    tris, floors, sect.collision_sectors = data.collision(floors=True, skip_decals=skip_decals, sectors=True, persos=False)
    pcol = perso_collision(data, cast_locs, prso_index, skip_decals) if persos else None
    pzdr = perso_zones(data) if pcol else None
    coll = struct.pack('<I', len(tris)) + b''.join(struct.pack('<9f', *a, *b, *c) for a, b, c in tris)
    table = sorted({f for f in floors if f is not None})
    index = {f: i for i, f in enumerate(table)}
    flor = struct.pack('<HH', len(table), 0) + b''.join(struct.pack('<2f', *f) for f in table)
    flor += struct.pack(f'<{len(floors)}H', *(0xFFFF if f is None else index[f] for f in floors))
    ed = data.ed(state_anims=True)
    edpl, lite_ed = None, []
    if ed:
        p, start, anims = ed
        parts = []
        for obj in sorted(p.objects):
            geo, scale = p.objects[obj]
            pm = {}
            add_geometry(pm, None, geo, scale, surface)
            parts += [struct.pack('<2H', obj, 0) + fitted_surface(mm) + geometry(mm) for mm in pm.values()]
            lite_ed += pm.values()
        recs = []
        for name, a, loop in anims:
            state_anim = name.startswith('s') and name[1:].isdigit()
            k = max(1, round(60 / a.fps)) if a.n_frames > 1 and not state_anim else 1
            poses = [a.pose(s / k) for s in range(a.n_frames * k)]
            rate = a.fps * k * (1 if state_anim else ANIM_TIME_SCALE)
            b = name.encode()
            recs.append(struct.pack('<H', len(b)) + b + struct.pack('<2Hf2BHf', len(a.chans), len(poses), rate, int(loop), 0, 0,
                                                                    ground_speed(poses, rate) if name in ('walk', 'run') else 0.0)
                        + b''.join(struct.pack('<12f', *mat) for pose in poses for _, mat in pose)
                        + b''.join(struct.pack('<H', 0xFFFF if o is None or o not in p.objects else o) for pose in poses for o, _ in pose))
        edpl = (struct.pack('<12fiI', *start, ed_blob if ed_blob is not None else -1, len(parts)) + b''.join(parts)
                + struct.pack('<2H', len(recs), 0) + b''.join(recs))
    donor_lite, donor_anims = [], []
    if ed_donor and edpl is None:
        from . import se
        got = se.read_donor(ed_donor)
        if got is None:
            data.warnings.append(f'{ed_donor}: no player to borrow')
        else:
            textures, _, parts, anims, donor_lite = got
            ids = {}

            def remap(t):
                if not 0 <= t < len(textures):
                    return -1
                if t not in ids:
                    ids[t] = len(tex_paths)
                    tex_paths.append(os.path.relpath(textures[t], out_dir).replace(os.sep, '/'))
                return ids[t]
            start = data.fix_matrices.get(fix_ed, level.IDENTITY)  # this level's own start: its GPT perso-in-fix Ed
            body = b''
            for obj, (tex, flags, su, sv, frames), geo in parts:
                body += struct.pack('<2H', obj, 0) + struct.pack('<iI2f2H', remap(tex), flags, su, sv, len(frames), 0) \
                    + b''.join(struct.pack('<if', remap(t), d) for t, d in frames) + geo
            edpl = struct.pack('<12fiI', *start, -1, len(parts)) + body + anims
            donor_anims = [n.decode() for n in _anim_names(anims)]

    n_sets = max((len(getattr(so, 'color_sets', ())) for so in data.walk()), default=1)
    lais, cmec, cprb = [], None, None
    for a in ai.light_persos(data) if n_sets > 1 else ():
        body, unresolved = ai.export(a, None)
        if unresolved:
            data.warnings.append(f'light perso {a.perso[1]:#x}: unresolved script references {unresolved}')
        lais.append(struct.pack('<I', len(body)) + body + b'\0' * (-len(body) % 4))
    if cast_list:
        cast_body, listing, cmec, cprb = cast.chunk(data, cast_list, prso_index, family_cache,
                                                    donor_head=cast_body[:8] if cast_body else None,
                                                    retail_ed=retail_ed)  # se.donor_cast's ids
        with open(os.path.splitext(path)[0] + '_cast.txt', 'w', encoding='utf-8') as f:
            f.write(f'{len(cast_list)} persos run their AI; left out: {cast_skipped}\n' + '\n'.join(listing) + '\n')
    spch = data.speech().chunk() if persos else None
    mths = speech.mouths_chunk(data, cast_list, cast.se_numbers(data, retail_ed)) if spch and data.se else None
    prtc = ai.particles_chunk(data, lambda t: texture_id(t)[0]) if persos and ai.particle_sources(data) else None
    scnx = data.speech().exits_chunk() if spch else None
    fog = data.fog() or (0.0, 0.0, (0.0, 0.0, 0.0))
    texs = struct.pack('<I', len(tex_paths)) + b''.join(struct.pack('<H', len(tp.encode())) + tp.encode() for tp in tex_paths)
    mesh = struct.pack('<I', len(meshes)) + b''.join(fitted_surface(m) + geometry(m) for m in meshes.values())
    ssev_chunk = ssev(data, sect.sectors) if data.se else None
    out = [('LEVL', struct.pack('<I5f', max(1, n_sets), fog[0], fog[1], *fog[2])),
           ('LMAP', struct.pack('<H', len(atlas_rel.encode())) + atlas_rel.encode()) if atlas_rel else None,
           ('LAIS', struct.pack('<HH', len(lais), 0) + b''.join(lais)) if lais else None,
           ('TEXS', texs), ('MESH', mesh), ('PRSO', struct.pack('<I', len(blobs)) + b''.join(blobs)),
           ('COLL', coll), ('FLOR', flor), ('EDPL', edpl) if edpl is not None else None,
           ('SECT', sect.chunk(list(meshes.values()))) if sect.sectors else None,
           ('CAST', cast_body) if cast_body else None,  # this level's cast, else the one passed in
           ('INVT', invt(data, retail_ed)) if cast_body else None,
           ('CMCS', cmec) if cmec else None,
           ('CPRB', cprb) if cprb else None,
           ('PCOL', pcol) if pcol else None,
           ('PZDR', pzdr) if pzdr else None,
           ('WAYS', ai.ways_chunk(data)) if persos else None,
           ('PRTC', prtc) if prtc else None,
           ('SPOT', spots(data)) if persos and not data.se else None,
           ('SPCH', spch) if spch else None,
           ('SCNX', scnx) if scnx else None,
           ('MTHS', mths) if mths else None,
           ('EDIT', struct.pack('<I', 1)) if data.se else None,
           ('SND3', snd3(data, sect.sectors)) if not data.se else None,
           ('SSEV', ssev_chunk) if ssev_chunk else None,
           ('SPIK', picks(data)),
           ('LITE', lite(data, sect.sectors, list(meshes.values()) + lite_parts + (lite_ed if edpl is not None else []),
                         donor_lite)),
           ('CHLT', chlt(sect.sectors)) if data.se else None]
    chunks.write(path, 'TTLV', [c for c in out if c])
    return (len(meshes), sum(len(m['indices']) // 3 for m in meshes.values()), len(tex_paths), sorted(missing),
            len(blobs), n_parts, len(tris), [a[0] for a in ed[2]] if ed else donor_anims)


def _decal(prims, m):
    """LevelData.collision's skip_decals rule for one object's primitives at its frame-0 pose m: two triangles, both
    facing up (normal z > 0.5): a speed arrow or spring star lying on the ski slope."""
    if len(prims) != 2 or any(q[0] != 1 for q in prims):
        return False
    for q in prims:
        a, b, c = (level.mat_apply(m, q[5 + 3 * k:8 + 3 * k]) for k in range(3))
        u = [b[k] - a[k] for k in range(3)]
        v = [c[k] - a[k] for k in range(3)]
        n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
        if abs(n[2]) <= 0.5 * math.sqrt(sum(x * x for x in n)):
            return False
    return True


def spots(data):
    """The SPOT chunk (module docstring): the persos whose std game +0x24 is 1 (a place for Ed: ESH_EdPos_1, NBD_SaveEd)
    or 2 (the camera's, ESH_CamPos_1). GAM_00423e80 takes the nearest of each on every save of the player
    (docs/ENGINE.md "Restarts"). They have no brain, so CAST doesn't hold them."""
    worlds = {p.loc: p.world for p in data.persos()}
    rows = []
    for loc in data.perso_ids():
        sg = data.lv.ptr(loc, 4)
        kind = data.un('B', sg, 0x24)[0] if sg else 0
        if kind not in (1, 2) or loc not in worlds:
            continue
        w, sector = worlds[loc], data.perso_sector(loc)
        rows.append(struct.pack('<2H4f', kind, 0xFFFF if sector is None else sector, w[3], w[7], w[11],
                                math.atan2(-w[1], w[5])))
    return struct.pack('<2H', len(rows), 0) + b''.join(rows)


def picks(data):
    """The SPIK chunk (module docstring; sfx.picks_chunk): the sound events that pick one of their clips at random. The
    Special Edition's levels keep Bnk_0's (the retail Ed's) only: their own banks are numbered apart."""
    if not data.se:
        return sfx.picks_chunk()
    rows = [r for r in sfx.random_events() if r[0] < sfx.LEVEL_SOUND]
    out = [struct.pack('<2H', len(rows), 0)]
    for event, _, silence, clips in rows:
        out.append(struct.pack('<2HI', event, len(clips), silence))
        out += [struct.pack('<2HI', c, 0, w) for c, w, _ in clips]
    return b''.join(out)


def snd3(data, sectors):
    """The SND3 chunk (module docstring)."""
    rolloffs = sorted(data.sound_rolloffs().items())
    out = [struct.pack('<I', len(rolloffs))] + [struct.pack('<2H2f', pid, 0, lo, hi) for pid, (lo, hi) in rolloffs]
    out.append(struct.pack('<2H', len(sectors), 0))
    out += [struct.pack(f'<H{len(s.sound_muted)}H', len(s.sound_muted), *s.sound_muted) for s in sectors]
    return b''.join(out)


def ssev(data, sectors):
    """The SSEV chunk (module docstring), or None when no sector has any event the core knows."""
    from . import se_sound, sfx
    at = se_sound.level_ids(data)
    rows, n = [], 0
    for s in sectors:
        got = []
        for left, loc in s.sound_events:
            e = at(sfx.mem_address(loc))
            if e is not None and e <= 0xFFFF:
                got.append((0xFFFF if left is None else left, e))
        rows.append(struct.pack(f'<H{2 * len(got)}H', len(got), *(v for pair in got for v in pair)))
        n += len(got)
    return struct.pack('<2H', len(sectors), 0) + b''.join(rows) if n else None


ZONE_OBJECT = 0x8000  # PCOL object numbers from here are the perso's own ZDR zones (zone k = object & 0x7FFF)


def perso_zones(data):
    """The PZDR chunk: when each perso's own ZDR zones (PCOL objects ZONE_OBJECT | k; LevelData.zdr_zones) are active.
      u16 n, u16 0, n x { u16 perso id (as PCOL's), u16 n_states, u32 initial (the snapshot state's mask),
                          n_states x u32 mask (bit k: zone k active in that state; GAM_ActiveZones_004316d0) }
    None when no perso has any."""
    rows, base = [], cast.SE_ID_BASE if data.se else 0
    for k, p in enumerate(data.persos()):
        z = data.zdr_zones(p.loc)
        if z:
            _, masks, initial = z
            rows.append(struct.pack(f'<2HI{len(masks)}I', base + k + 1, len(masks), initial, *masks))
    return struct.pack('<2H', len(rows), 0) + b''.join(rows) if rows else None


def perso_collision(data, cast_locs, prso_index, skip_decals=False):
    """The PCOL chunk: every perso's own collision (docs/ENGINE.md "Moving collision, read"), in its objects' axes, for
    the core to pose where the perso is (core tc_obstacle.c). None when no perso has any. Layout:
      u16 n_persos, u8 main priority, u8 main flags (the player's collide set, as below)
      n_persos x { u16 perso id (as CAST's: level perso k + 1; the Special Edition's from cast.SE_ID_BASE),
                   u16 PRSO index (0xFFFF none), u16 sector (0xFFFF none), u8 priority (collide set +0x34; 0 without one),
                   u8 flags (LevelData.collide_set_flags: 1 meets persos (+0x35), 2 floor_ok (+0x37), 4 carries (std game
                     +0x31), 8 has a collide set, 16 active, 32 dead; 64 in the cast: posed by its actor),
                   f32 world[12] (row-major 3x4),
                   u16 n_objects, u16 n_pose,
                   n_objects x { u16 object (object-list index), u16 n_prims, n_prims x { u8 kind (1 triangle, 7 sphere,
                     8 box), u8 sound (GameMaterial +8, 0xFF none), u16 collide id, f32 grip, f32 rebound, f32 v[9]
                     (triangle a, b, c; sphere centre, radius; box min, max) } } (object axes, object-list scale applied)
                   n_pose x { u16 object, u16 0, f32 m[12] (object -> perso at frame 0 of the initial animation: how a
                     perso that does not run stands) } }"""
    rows, base = [], cast.SE_ID_BASE if data.se else 0
    player = data.player()
    fix_ed = data.perso_in_fix[0][0] if data.perso_in_fix else None
    for k, p in enumerate(data.persos()):
        if data.perso_names(p.loc)[1] == cast.SCENE_ED:
            continue
        if p.loc == player or (p.loc == fix_ed and player != fix_ed):
            continue
        zones = data.zdr_zones(p.loc)
        if not ((p.collides and p.anim) or zones):
            continue
        pose0 = {o: m for o, m in p.anim.pose(0) if o is not None} if p.anim else {}
        objs = []
        for o in sorted(p.collides if p.anim else ()):
            po = p.physical.get(o)
            prims = data.perso_prims(po, p.objects[o][1]) if po else []
            if not prims:
                continue
            if skip_decals and o in pose0 and _decal(prims, level.mat_mul(p.world, pose0[o])):
                continue
            objs.append((o, prims))
        # its own ZDR zones (LevelData.zdr_zones), in the perso's axes: object ZONE_OBJECT | k, no pose entry; PZDR says
        # in which states each is active (2026-11-17: sud0's tower platforms, the dungeon's bone door ...)
        objs += [(ZONE_OBJECT | k, prims) for k, prims in (zones[0] if zones else [])]
        if not objs:
            continue
        prio, flags = data.collide_set_flags(p.loc)
        if data.se:  # its std game ends before +0x31 (docs/SE.md): they all carry who stands on them
            flags |= 4
        if p.loc in cast_locs:
            flags |= 64
        sector = data.perso_sector(p.loc)
        kept = {o for o, _ in objs}
        pose = [(o, m) for o, m in pose0.items() if o in kept]
        body = struct.pack('<3H2B12f2H', base + k + 1, prso_index.get(p.loc, 0xFFFF), 0xFFFF if sector is None else sector,
                           prio, flags, *p.world, len(objs), len(pose))
        for o, prims in objs:
            body += struct.pack('<2H', o, len(prims)) + b''.join(struct.pack('<2BH2f9f', *q) for q in prims)
        body += b''.join(struct.pack('<2H12f', o, 0, *m) for o, m in pose)
        rows.append(body)
    if not rows:
        return None
    mp, mf = data.collide_set_flags(player) if player else (0, 0)
    if data.se:  # the SE plays the borrowed retail Ed: his collide set (priority 127, meets persos, floor_ok)
        mp, mf = 127, 1 | 2 | 8
    # the fix camera's (family 'Camera', StdCamer: priority 74, meets persos), after the rows: its sweep meets the persos
    # of a priority up to its own (FUN_0043c640), not up to Ed's 127 (2026-11-20). u8 priority, u8 flags, u16 0.
    cam = next((p for p, _ in data.perso_in_fix if data.perso_names(p)[0] == 'Camera'), None) if data.perso_in_fix else None
    cp, cf = data.collide_set_flags(cam) if cam and not data.se else (74, 1 | 8)
    return struct.pack('<H2B', len(rows), mp, mf) + b''.join(rows) + struct.pack('<2BH', cp, cf, 0)


def invt(data, retail_ed=None):
    """INVT: u32 n, n x { u16 perso id, i16 slot, u16 amount }: each perso's inventory object (perso +0x34 ->
    { u16 amount, i16 slot }: GAM_0042f780 / GAM_0042f770). Picked up (PROC 142, 0x419310), the amount goes onto that
    save value: a level's bonuses and its World share one slot (docs/ENGINE.md "The HUD"). The Special Edition's
    objects are all {0, 0}: retail's slots for the same families (se_ed.INVENTORY)."""
    out = []
    if data.se:
        for loc, pid in sorted(cast.se_numbers(data, retail_ed).items(), key=lambda kv: kv[1]):
            slot = se_ed.INVENTORY.get(data.perso_names(loc)[0])
            if slot:
                out.append(struct.pack('<HhH', pid, *slot))
        return struct.pack('<I', len(out)) + b''.join(out)
    for loc, pid in sorted(data.perso_ids().items(), key=lambda kv: kv[1]):
        o = data.lv.ptr(loc, 0x34)
        if o and 0 < pid < 0x10000:
            amount, slot = data.un('Hh', o)
            out.append(struct.pack('<HhH', pid, slot, amount))
    return struct.pack('<I', len(out)) + b''.join(out)


def lite(data, sectors, meshes, raw=()):
    """The LITE chunk (module docstring): the lights, each sector's lights and fogs, and per mesh (MESH, then every
    PRSO part, then every EDPL part) its material's ambient and diffuse and its vertices' object centres as runs.
    raw: records appended as they are (a donor's EDPL parts, se.read_donor)."""
    out = [struct.pack('<HH', len(data.lights), 0)]
    for l in data.lights:
        out.append(struct.pack('<4B2f3f3f4f', l.type, 1 if l.on else 0, l.paint, l.alpha_mode, l.near, l.far,
                               *l.position, *l.direction, *l.color))
    out.append(struct.pack('<HH', len(sectors), 0))
    for sec in sectors:
        out.append(struct.pack(f'<2H{len(sec.lights)}H', len(sec.lights), len(sec.fogs), *sec.lights))
        out += [struct.pack('<I5f', 1, f[0], f[1], *f[2]) if f else struct.pack('<I5f', 0, 0, 0, 0, 0, 0)
                for f in sec.fogs]
    out.append(struct.pack('<I', len(meshes) + len(raw)))
    for m in meshes:
        mat = m.get('lit') or m.get('material')
        ambient, diffuse = (mat.ambient[:3], mat.diffuse[:3]) if mat else ((0.5,) * 3, (0.0,) * 3)
        runs = []
        # no runs: each vertex is its own centre. The Special Edition has no per-object test of its spherical lights
        # (GLI_vSendObjectToLights), only the per-vertex one, and this makes the two the same test.
        for i, c in enumerate(() if data.se else m['centres']):
            if runs and runs[-1][2] == c:
                runs[-1][1] += 1
            else:
                runs.append([i, 1, c])
        out.append(struct.pack('<6fI', *ambient, *diffuse, len(runs)))
        out += [struct.pack('<2I3f', first, count, *c) for first, count, c in runs]
    return b''.join(out) + b''.join(raw)


def chlt(sectors):
    """The CHLT chunk (module docstring)."""
    return struct.pack('<HH', len(sectors), 0) + b''.join(
        struct.pack(f'<H{len(s.char_lights)}H', len(s.char_lights), *s.char_lights) for s in sectors)


def _anim_names(anims):
    """The clip names of an EDPL animation block (u16 n, u16 0, then records as written in write())."""
    n, = struct.unpack_from('<H', anims)
    o, names = 4, []
    for _ in range(n):
        k, = struct.unpack_from('<H', anims, o)
        names.append(anims[o + 2:o + 2 + k])
        o += 2 + k
        nc, ns = struct.unpack_from('<2H', anims, o)
        o += 16 + ns * nc * 50  # '<2Hf2BHf', then matrices (48 bytes) and objects (2) per sample and channel
    return names


class Sections:
    """The SECT chunk (module docstring): the level's sectors (LevelData.sectors) and which of them each static
    triangle and each perso belongs to. Membership groups: group i < n_sectors is sector i's own geometry; then one
    group per distinct set of sectors listing a water surface (the exe draws a surface once per frame when any sector
    listing it is drawn: FUN_0045d990's frame stamp), flagged as water."""
    def __init__(self, data):
        self.sectors = data.sectors()
        self.data = data
        self.groups = [((i,), False) for i in range(len(self.sectors))]
        index = {}
        self.surface_group = []
        for k in range(len(data.surfaces())):
            members = tuple(sorted(i for i, sec in enumerate(self.sectors) if k in sec.surfaces))
            if (members, True) not in index:
                index[(members, True)] = len(self.groups)
                self.groups.append((members, True))
            self.surface_group.append(index[(members, True)])
        self.perso_sectors = []
        self.collision_sectors = []
        self.reordered = 0

    def group_of(self, key):
        """A meshes() key's group, or None (not in a sector: drawn always)."""
        if isinstance(key, level.SuperObject):
            return self.data.static_sector(key)
        if isinstance(key, tuple) and key[0] == 'surface':
            k = next((i for i, (loc, _, _) in enumerate(self.data.surfaces()) if loc == key[1]), None)
            return self.surface_group[k] if k is not None else None
        return None

    def order(self, meshes):
        """Each mesh's triangles sorted by group (stable; None last), so each group's are one index range. The
        statics come sector by sector with the surfaces last (LevelData.meshes), so this leaves the order as it was
        (self.reordered counts the meshes it changed)."""
        last = len(self.groups)
        for mesh in meshes.values():
            g = mesh['groups']
            order = sorted(range(len(g)), key=lambda t: last if g[t] is None else g[t])
            if order != list(range(len(g))):
                self.reordered += 1
                self.data.warnings.append('SECT: a static mesh\'s triangles were reordered by sector')
                idx = mesh['indices']
                mesh['indices'] = [idx[3 * t + c] for t in order for c in range(3)]
                mesh['groups'] = [g[t] for t in order]

    def chunk(self, meshes):
        out = [struct.pack('<HH', len(self.sectors), len(self.data.surfaces()))]
        # the height FUN_0045d880 reads: the translation z of the surface's +0x5C matrix
        out += [struct.pack('<f', self.data.un('I21f', (loc[0], loc[1] + 0x5C))[3]) for loc, _, _ in self.data.surfaces()]
        for sec in self.sectors:
            name = sec.name.encode('latin-1')
            out.append(struct.pack('<H', len(name)) + name + struct.pack('<2BH', sec.virtual, sec.no_child_lookup,
                                                                          len(sec.visible)))
            out += [struct.pack('<2H', t, draw) for t, draw in sec.visible]
            out.append(struct.pack(f'<H{len(sec.active)}H', len(sec.active), *sec.active))
            out.append(struct.pack(f'<H{len(sec.collide)}H', len(sec.collide), *sec.collide))
            out.append(struct.pack('<H', len(sec.envs)))
            out += [struct.pack('<3fI', *e) if e else struct.pack('<3fI', 0, 0, 0, 0xFFFFFFFF) for e in sec.envs]
            out.append(struct.pack(f'<H{len(sec.surfaces)}H', len(sec.surfaces), *sec.surfaces))
            out.append(struct.pack('<I', len(sec.portals)))
            out += [struct.pack('<2H12f', t, 0, *v0, *v1, *v2, *n) for t, v0, v1, v2, n in sec.portals]
            out.append(struct.pack('<I', len(sec.floors)))
            out += [struct.pack('<12f', *v0, *v1, *v2, *n) for v0, v1, v2, n in sec.floors]
        out.append(struct.pack('<H', len(self.groups)))
        for members, water in self.groups:
            out.append(struct.pack(f'<2H{len(members)}H', len(members), 1 if water else 0, *members))
        for mesh in meshes:
            ranges, g = [], mesh['groups']
            for t, grp in enumerate(g):
                if ranges and ranges[-1][0] == grp:
                    ranges[-1][2] += 3
                else:
                    ranges.append([grp, 3 * t, 3])
            out.append(struct.pack('<I', len(ranges)))
            out += [struct.pack('<HHII', 0xFFFF if grp is None else grp, 0, first, count) for grp, first, count in ranges]
        out.append(struct.pack('<I', len(self.perso_sectors)))
        out += [struct.pack('<H', 0xFFFF if i is None else i) for i in self.perso_sectors]
        out.append(struct.pack('<I', len(self.collision_sectors)))
        out += [struct.pack('<H', 0xFFFF if i is None else i) for i in self.collision_sectors]
        return b''.join(out)


def ground_speed(poses, rate):
    """Units/s covered by the feet: the two channels lowest at the first sample are taken as the
    feet; 2 x their mean horizontal stride (max of the x and y ranges) / loop seconds."""
    lows = sorted(range(len(poses[0])), key=lambda c: poses[0][c][1][11])[:2]
    strides = []
    for c in lows:
        xs, ys = [p[c][1][3] for p in poses], [p[c][1][7] for p in poses]
        strides.append(max(max(xs) - min(xs), max(ys) - min(ys)))
    return 2 * sum(strides) / len(strides) / (len(poses) / rate) if strides else 0.0
