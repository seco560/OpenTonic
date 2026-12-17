"""Tonic Trouble level structures, walked from the level's global pointer table (.gpt).

All offsets are bytes from the start of the struct, little-endian; "ptr" = 32-bit engine
pointer (followed through sna.Level.ptr). Layouts follow raymap's TT (EngineVersion.TT) paths
and were checked against bar/sud0/Land data (pointer-map hits, sane floats and counts).

Level GPT:
  u32 n_perso_in_fix; n x { ptr perso (fix), 0x58 matrix, ptr new_super_object (lvl) }
  ptr actual_world, ptr dynamic_world, ptr father_sector,
  ptr ? (raymap: "soundEventIndex"), u32 num_always, {ptr head, ptr tail, u32 n} spawnable persos,
  ptr always_reusable_so, ptr ?, 3 x {ptr first, ptr last, u32 n} object type name tables,
  u8 ?, char[0x104] x4 level names ("bar", ...), ...
SuperObject (0x38): u32 type, ptr data, {ptr head, ptr tail, u32 n} children, ptr next, ptr prev,
  ptr parent, ptr matrix (0x20), ptr static_matrix (0x24), i32 ?, u32 draw_flags, u32 flags,
  ptr bounding_volume. TT types: 0 world, 4 perso, 8 sector, 0xD IPO, 0x15 IPO (variant).
Matrix (0x58): u32 type, f32 pos[3], f32 rot[3][3] (columns), f32 transform[3][3] (columns).
  type 0x80 = identity, 0x90 = translation, 0xD0 = translation + scale, (other bits: rotation).
  transform = rot * scale, complete: it equals rot in every rotated perso matrix (type 0x1B0) and
  holds the scale where rot = I (0x1F0). Transform = T * transform, local to the parent SuperObject.
IPO: ptr physical_object, ptr radiosity (runtime buffer: all zero in every level file), ptr ISI.
ISI: ptr radiosity (the baked set, non-zero, every level), ptr radiosity_2 (null except Land/sud0),
  ptr ? (Land/sud0: a third radiosity; elsewhere some other struct). Not traced in the exe.
Radiosity: u32 n_lod, ptr lods; lod = {u32 n_colors (= the LOD's n_vertices), ptr colors};
  color = i16 r, g, b, 0 (signed; median ~20..100, tails -5100..2400, see NOTES "Lighting").
PhysicalObject (TT, 0xC): ptr visual_set, ptr collide_set, ptr visual_bounding_volume.
CollSet: u32 x3 (zdm, zdd, zde; 0 for every static IPO), ptr zdr (GeometricObjectCollide).
GeometricObjectCollide (TT): u32 n_vertices, ptr vertices (f32[3]), ptr normals, ptr ?, i32,
  u32 n_elements (0x14), ptr element_types (u16[n], 0x18), ptr elements (ptr[n], 0x1C), ptr ?,
  i32 x2, u16, u16 n_parallel_boxes, f32 sphere_radius, f32 sphere_center[3].
  Collide element type 1 (indexed triangles): ptr game_material, u16 n_triangles, u16 n_mapping,
  ptr triangles (i16[3]), ptr mapping, ptr face_normals, ptr uvs, ptr ?, u16, i16 parallel_box.
  Types 7 (spheres) and 8 (axis-aligned boxes): props only, read as triangles (LevelData.collide_primitives).
  In every static IPO checked
  (bar, sud0) the collide object shares the visual LOD 0's vertex and triangle arrays (same
  pointers), and GameMaterial +0xC (collide material) is null, so world collision = visual mesh.
VisualSet: u32 0, u16 n_lod, u16 type (0 = GeometricObject, 1 = patch), ptr lod_distances (f32[n]),
  ptr lod_objects (ptr[n]), u32.
GeometricObject (TT, 0x40): u32 n_vertices, ptr vertices (f32[3]), ptr normals (f32[3]),
  ptr materials, i32, u32 n_elements, ptr element_types (u16[n]), ptr elements (ptr[n]),
  i32 x4, f32 sphere_radius, f32 sphere_center[3].
Element type 1, indexed triangles (0x2C): ptr game_material, u16 n_triangles, u16 n_uvs,
  ptr triangles (i16[3] each), ptr uv_mapping (i16[3] per triangle, into uvs),
  ptr face_normals (f32[3] per triangle), ptr uvs (f32[2]), ptr vertex_indices,
  u16 n_vertex_indices, u16 parallel_box, u32.  (Type 3 = sprites, not handled yet.)

Persos (dynamic world children, SuperObject type 4; data = Perso). Checked on bar/sud0:
Perso (0x44): ptr perso3d_data, ptr std_game, ptr dynam, ptr brain, ptr camera, ptr collset,
  ptr ms_way, ptr ms_light, u32, ptr sector_info, ...
Perso3dData: ptr state_initial, ptr state_current, ptr state_2, ptr object_list (current),
  ptr object_list_initial, ptr family, Matrix (0x18, inline 0x58: the perso's transform; the
  SuperObject's matrix pointer points here), ... runtime state.
Family: ptr next, ptr prev, ptr hdr, u32 index, {ptr head, ptr tail, u32 n} states (0x10),
  ptr default_object_list (0x1C), {head, tail, n} object lists (0x20), ptr bounding_volume, ...
State: ptr next, ptr prev, ptr hdr, ptr anim_ref (0x0C), {h, t, n} transitions,
  {h, t, n} prohibited, ptr next_state, ptr mechanics, ...
ObjectList: ptr next, ptr prev, ptr hdr, ptr entries (0x0C), ptr entries_copy, u16 n (0x14), u16.
  Entry (0x14): ptr scale (f32[3], null = 1), ptr physical_object, u32, u16, u16, u32.
AnimationReference (TT, 0x2C): u32, u16 n_frames, u8 speed, u8 n_channels, ptr events,
  u32 n_events (0x0C; raymap's f32[3] here is wrong: tools/exe/types.h AnimRef), u32 x2, then per raymap ptr morph,
  u32 x2, u16 anim_index, u8, u8 transition (unchecked), ptr a3d (0x28).
A3D (TT): header 0x34 = u16 speed, n_vectors, n_quaternions, n_hierarchies, n_ntto,
  n_num_ntto, n_channels, n_frames, n_keyframes, n_events, ... (rest unused), then packed arrays:
  vectors f32[3]; quaternions i16[4] (x, y, z, w; |q| = 0x4000); hierarchies {i16 child,
  i16 parent} (TT: channel *indices*); ntto {u16 object_index (into the object list),
  u16 flags (2 = invisible), u8, u8}; frames (12) {u16 quat, u16 vec, u16 n_hier, u16 first_hier,
  u16 num_ntto, u16}; channels (12) {u16, i16 id, u16 vec, u16 num_ntto, u16 frames_kf, u16 kf};
  num_ntto u16[n_num_ntto * n_channels]; frames_kf u16[n_frames * n_channels] (absolute keyframe
  index at channel.frames_kf + frame); align 4; keyframes (36) {f32 pos[3], f32 pos_len,
  u16 frame, u16 flags, u16 quat, u16 quat2, u16 scale_vec, u16 pos_vec, u16 x3, u16 interp}.
  Channel local transform = T(pos) * R(quat) * S(vectors[scale_vec]) (R: see quat_matrix); pos = vectors[pos_vec] *
  pos_len (= the keyframe's pos[3]). Channel object = ntto[num_ntto[ch.num_ntto + frame.num_ntto]].
GPT perso-in-fix: the 0x58 matrix replaces the fix perso's Perso3dData matrix (the fix copy is
  stale) and the level SuperObject pointer goes to std_game + 0xC (one of the "unresolved"
  fix->level relocations; see NOTES).
GameMaterial (TT): ptr visual_material, ptr mechanics_material, u32 sound, ptr collide_material.
VisualMaterial (TT, from the exe's per-frame update GLI FUN_004457d0; raymap's TT offsets are 8
  too low and it skips the animated textures): u32 flags, f32 ambient[4], diffuse[4], specular[4],
  color[4], u32 (0x44), ptr texture (0x48), ptr ? (0x4C), ? (0x50, 0x54), f32 scroll_cur[2] (0x58),
  f32 scroll_speed[2] (0x60, UV per 1/60 s), u32 scroll_on (0x68), u32 last_update_frame (0x6C),
  ptr anim_first (0x70), ptr anim_current (0x74), u32 n_anim (0x78), f32 anim_time (0x7C), u8 (0x80).
  Animated texture node: ptr texture, f32 duration (1/60 s), ptr next (null = loop to first).
TextureInfo (TT): u32, u32, u32 flags (0x08), u32 height_, u32 width_ (0x0C/0x10), u32 x3,
  u32 height, u32 width (0x20/0x24), u32 x11, char[0x100] name (0x54, a .tga path relative to
  Textures.cnt), u8 (0x154), u8 flags_byte (0x155: 1 = repeat V, 2 = repeat U, 4/8 = mirror U/V).
PTX: u32 capacity (5120 texture slots), u32 n (fix: count; level: capacity - n_fix), ptr[n]
  TextureInfo (level slots are null after the last used one), u32 n_to_create,
  then fix: u32[n] memory channel (1); level: u32[capacity] channel (1 fix, 2 lvl,
  0xC0DE0005 unused); u32 current channel.
"""
import math
import struct
from dataclasses import dataclass, field

# The SE sector's +0x90: 3 skies / Univers / backdrops (sud0's waterfalls too), 4 most, 5-6 doors, "virt" sectors and
# other small ones (a priority?). Used by LevelData.sectors' SE workaround.
SE_BACKDROP = 3
SO_TYPES = {0x0: 'world', 0x4: 'perso', 0x8: 'sector', 0xD: 'ipo', 0x15: 'ipo'}
IDENTITY = (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0)  # row-major 3x4
SCROLL_RATE = 60.0  # engine time unit = 1/60 s (frame delta = timer ms * 0.06; see NOTES)
# The SE VisualMaterial has 12 bytes fewer between the texture (+0x48) and the scroll fields: scroll_cur +0x4C, speed
# +0x54, scroll_on +0x5C, flipbook +0x64 / +0x68 / +0x6C (GLI_xRefreshAnimatedTexture, retail's FUN_004457d0 with every
# field that much lower; docs/SE.md "Moving textures").
SE_VM_SHIFT = 0xC
# The mechanics ID cards (State +0x30; LevelData.mechanics_card): bytes per type, its type word included (constructor
# MEC_hidcard_004b7d04).
CARD_SIZES = {0: 0x40, 1: 0x48, 2: 0x50, 3: 0x10, 4: 0x40, 5: 0x50, 6: 0x40, 7: 0x28, 8: 8, 9: 0x1C, 10: 0x14,
              11: 0x34, 12: 0x18}
# The Special Edition's: {its type: (retail's, for each retail word after the type the SE word it is, 0: none, so 0)}.
# The walkers (0, 4, 6) hold their integer flag before the six slope limits, not last, and eight words more; 0x34 (how far
# the feet snap down) and 0x38 (the share of gravity) are its words 20 and 22: 0.4 / 1 and 1, as retail's for the same
# persos. The platforms (7) end in damping 630 and stiffness 981 as retail's, three words later, with a 0 where the gravity
# factor is. Ed's flight (5) is two words shorter. 9..12 and 14 are retail's 8..11 and 12; its 13 (sud0's sud_pf alone)
# has no counterpart.
_SE_WALKER = (1, 2, 3, 4, 5, 6, 8, 9, 10, 11, 12, 13, 20, 22, 7)
SE_CARDS = {0: (0, _SE_WALKER), 1: (1, tuple(range(1, 18))), 2: (2, tuple(range(1, 20))), 3: (3, (1, 2, 3)),
            4: (4, _SE_WALKER), 5: (5, tuple(range(1, 18)) + (0, 0)), 6: (6, _SE_WALKER),
            7: (7, (1, 2, 3, 4, 5, 6, 7, 11, 12)), 9: (8, (1,)), 10: (9, tuple(range(1, 7))), 11: (10, (1, 2, 3, 4)),
            12: (11, tuple(range(1, 13))), 14: (12, (1, 2, 3, 4, 5))}


@dataclass(eq=False)
class Texture:
    name: str
    flags: int
    width: int
    height: int
    flags_byte: int


@dataclass(eq=False)
class Material:
    flags: int
    ambient: tuple
    diffuse: tuple
    specular: tuple
    color: tuple
    texture: Texture = None
    scroll: tuple = (0.0, 0.0)  # UV per engine frame (1/60 s), (0, 0) unless scrolling is on
    frames: list = field(default_factory=list)  # animated texture: [(Texture, duration in 1/60 s)]


@dataclass(eq=False)
class Element:
    material: Material
    triangles: list  # (a, b, c) vertex indices
    uv_tris: list    # (a, b, c) indices into uvs
    uvs: list
    lightmaps: list = field(default_factory=list)  # per triangle: lightmap Texture or None (+0x18; see read below)


@dataclass(eq=False)
class Geometric:
    vertices: list
    normals: list
    centre: tuple = (0.0, 0.0, 0.0)  # bounding sphere centre (+0x34; radius +0x30): the point lights are culled by
    elements: list = field(default_factory=list)
    skipped: dict = field(default_factory=dict)  # element type -> count not handled
    sprites: list = field(default_factory=list)  # (vertex index of the centre, half width, half height, Material)
    lit: 'Material' = None  # Special Edition: the material all its vertices are lit through (docs/SE.md "Lighting")


@dataclass(eq=False)
class SuperObject:
    type: int
    loc: tuple
    matrix: tuple  # 3x4 local transform
    children: list = field(default_factory=list)
    lods: list = field(default_factory=list)  # Geometric per LOD (IPOs only)
    colors: list = field(default_factory=list)  # baked radiosity per LOD: [(r, g, b) i16 per vertex] (IPOs only)
    perso: 'Perso' = None
    collide: tuple = None  # (vertices, triangles, floors) of the collide set (IPOs only), see LevelData.collide

    @property
    def kind(self):
        return SO_TYPES.get(self.type, hex(self.type))


@dataclass(eq=False)
class Sector:
    """One of the level's sectors (LevelData.sectors). visible: [(sector index, draw)]; active, collide: [sector
    index]; envs: [(gravity, density, drag coefficient, water flag MecEnv +0x28) or None]; surfaces: indices into
    LevelData.surfaces(); portals: [(target sector index or 0xFFFF, v0, v1, v2, face normal)] world space; floors:
    [(v0, v1, v2, face normal)] world space."""
    so: 'SuperObject'
    name: str
    virtual: int = 0
    no_child_lookup: int = 0
    visible: list = field(default_factory=list)
    active: list = field(default_factory=list)  # +0x64: sectors whose characters run their AI while Ed is in it
    collide: list = field(default_factory=list)  # +0x58: sectors a perso in it collides with (geometry, persos)
    envs: list = field(default_factory=list)
    fogs: list = field(default_factory=list)  # per env: (near, far, (r, g, b)) of its visual environment, or None: off
    lights: list = field(default_factory=list)  # indices into LevelData.lights, in the order the exe pushes them
    char_lights: list = field(default_factory=list)  # the same, reaching only its characters and water (the SE: se_lights)
    surfaces: list = field(default_factory=list)
    portals: list = field(default_factory=list)
    floors: list = field(default_factory=list)
    sound_muted: list = field(default_factory=list)  # +0x70: sectors whose objects are not heard from this one (sounds())
    sound_events: list = field(default_factory=list)  # the SE's +0x80: [(sector left or None: any, event location)]


@dataclass(eq=False)
class Light:
    """A GLI light (0x100 bytes, GLIGLOU_Light_00443460; docs/DECOMP.md "Rendering and lighting"): +0 on, +8 type
    (1 parallel, 2 spherical, 3 hotspot, 4 ambient), +0xc far, +0x10 near, +0x24 matrix (+0x28 position, then the 3x3
    rows), +0x94 colour rgba, +0xa6 paint (spherical without N.L), +0xa7 alpha mode (0 colour and alpha, 1 alpha only,
    2 colour only). direction: a parallel light's way (the 3x3's third column, GLIGLOU_00444fc0: faces turned against
    it are lit)."""
    type: int
    on: int
    paint: int
    alpha_mode: int
    near: float
    far: float
    position: tuple
    direction: tuple
    color: tuple


@dataclass(eq=False)
class Perso:
    loc: tuple
    family: int
    world: tuple = IDENTITY
    parts: list = field(default_factory=list)  # frame-0 pose: (Geometric LOD 0, 3x4 world matrix)
    note: str = ''  # why there are no parts (no object list / no animation)
    anim: 'Anim' = None
    objects: dict = field(default_factory=dict)  # object-list index -> (Geometric, 3x4 scale)
    collides: dict = field(default_factory=dict)  # object-list index -> collide (vertices, triangles)
    physical: dict = field(default_factory=dict)  # object-list index -> its PhysicalObject (location)

    def posed(self, pose):
        """Anim.pose() result -> [(Geometric, world 3x4)] for the visible channels."""
        return [(self.objects[o][0], mat_mul(self.world, mat_mul(m, self.objects[o][1])))
                for o, m in pose if o in self.objects]

    def at(self, t):
        """Parts posed at t seconds into the looping initial-state animation."""
        if not self.anim:
            return self.parts
        return self.posed(self.anim.pose(t * self.anim.fps % self.anim.n_frames))


@dataclass(eq=False)
class Anim:
    """Decoded A3D. Playback follows raymap's TT path: integer frames at fps, each channel lerps
    from its keyframe (frames_kf[ch + frame]) to the next one (the channel's first keyframe after
    an end keyframe, flag 0x80), quaternions by normalised lerp; the hierarchy and the
    channel -> object (NTTO) mapping are per frame."""
    fps: int
    n_frames: int
    vec: list
    quat: list
    hier: list
    ntto: list
    frames: list
    chans: list
    num_ntto: tuple
    fkf: tuple
    kfs: list

    @property
    def objects(self):
        """[frame][channel] -> object-list index, or None when the NTTO is flagged invisible."""
        out = []
        for fr in self.frames:
            row = []
            for ch in self.chans:
                obj, flags = self.ntto[self.num_ntto[ch[3] + fr[4]]]
                row.append(None if flags & 2 else obj)
            out.append(row)
        return out

    @property
    def root(self):
        """Per frame, the frame's own vector (frame +2 -> vectors): the root motion (ai.root_motion); a frame
        without one (index out of range) 0."""
        return [tuple(self.vec[f[1]]) if f[1] < len(self.vec) else (0.0, 0.0, 0.0) for f in self.frames]

    def parents(self, fi):
        fr, parent = self.frames[fi], [-1] * len(self.chans)
        for c, par in self.hier[fr[3]:fr[3] + fr[2]]:
            if 0 <= c < len(parent):
                parent[c] = par
        return parent

    def local(self, ch, f):
        """Channel transform relative to its parent at (fractional) frame f."""
        nf, fi = self.n_frames, min(int(f), self.n_frames - 1)
        k = self.fkf[ch[4] + fi]
        kf = self.kfs[k]
        if kf[5] & 0x80:
            nx = self.kfs[self.fkf[ch[4]]]
            diff = nf - 1 + nx[4] - kf[4]
        else:
            nx = self.kfs[k + 1]
            diff = nx[4] - kf[4]
        a = max(0.0, min(1.0, (f - kf[4]) / diff)) if diff else 0.0

        def lerp(p, q):
            return [x + (y - x) * a for x, y in zip(p, q)]
        mul = kf[3] + (nx[3] - kf[3]) * a
        px, py, pz = (c * mul for c in lerp(self.vec[kf[9]], self.vec[nx[9]]))
        q0, q1 = self.quat[kf[6]], self.quat[nx[6]]
        if sum(x * y for x, y in zip(q0, q1)) < 0:
            q1 = [-x for x in q1]
        sx, sy, sz = lerp(self.vec[kf[8]], self.vec[nx[8]])
        return mat_mul((1, 0, 0, px, 0, 1, 0, py, 0, 0, 1, pz),
                       mat_mul(quat_matrix(*lerp(q0, q1)), (sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, sz, 0)))

    def pose(self, f):
        """[(object index or None, channel transform relative to the perso)] per channel."""
        fi = min(int(f), self.n_frames - 1)
        parent, objs = self.parents(fi), self.objects[fi]
        local = [self.local(ch, f) for ch in self.chans]
        glob = {}

        def g(i, depth=0):
            if i not in glob:
                par = parent[i]
                glob[i] = local[i] if par < 0 or depth > len(local) else mat_mul(g(par, depth + 1), local[i])
            return glob[i]
        return [(objs[i], g(i)) for i in range(len(local))]


SE_NO_SCALE = (1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0)


def se_matrix(un, m):
    """A Special Edition compressed matrix -> (pos, quat (x, y, z, w), scale 3x3 row-major), as POS_fn_vDecompressPosition
    (0x4808b0), or None for a type it leaves alone. u16 type (& 0xF; the high nibble repeats which parts are set, 0x80 and
    above: a matrix already decompressed), then by type: 1 position; 2 rotation; 3 both; 7 both and a zoom; 0xB both and
    axial scales; 0xF both and a symmetric scale matrix. Position: i16[3] / 512. Rotation: i16 w, x, y, z / 32767. Zoom
    and axial scales: u16 / 256. The scale matrix: i16 s0..s5 / 256 as [s0 s1 s2; s1 s3 s4; s2 s4 s5]
    (POS_fn_vDecompressScale): signed, its off-diagonals are small and negative as often as not. The perso's matrix is
    T R S (POS_fn_vSetScaleMatrix), as with the other scales."""
    t, = un('H', m)
    if t >= 0x80 or t & 0xF not in (1, 2, 3, 7, 0xB, 0xF):
        return None
    t &= 0xF
    o, pos, q, sc = 2, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0), SE_NO_SCALE
    if t & 1:
        pos = tuple(v / 512 for v in un('3h', m, o))
        o += 6
    if t & 2:
        w, x, y, z = (v / 32767 for v in un('4h', m, o))
        q = (x, y, z, w)
        o += 8
    if t == 7:
        k = un('H', m, o)[0] / 256
        sc = (k, 0.0, 0.0, 0.0, k, 0.0, 0.0, 0.0, k)
    elif t == 0xB:
        x, y, z = (v / 256 for v in un('3H', m, o))
        sc = (x, 0.0, 0.0, 0.0, y, 0.0, 0.0, 0.0, z)
    elif t == 0xF:
        a, b, c, d, e, f = (v / 256 for v in un('6h', m, o))
        sc = (a, b, c, b, d, e, c, e, f)
    return pos, q, sc


@dataclass(eq=False)
class SeAnim:
    """A Special Edition animation (docs/SE.md "Animations"), with Anim's interface (fps, n_frames, chans, objects,
    parents, pose). No A3D: the AnimationReference holds ptr frames (+0), u8 n_frames (+4), u8 speed, u8 n_channels;
    frame = 16 bytes {ptr channels, ptr f32 3x3 (the root's turn: not read, as retail's frame quaternion), ptr f32
    vector (the root motion: root, ai.root_motion; null 0), ptr hierarchy (null, or
    {u32 n, ptr n x {u16 child, u16 parent}}: channel indices, as retail TT)}; channels = ptr[n_channels] -> {ptr
    compressed matrix (the value 1: identity), u32 info: object-list index = low byte (0xFF none), channel id = byte 1,
    kind = byte 3 (0 an object, 2 none: always with object 0xFF; the 4 the player knows: none seen)}. Read from GAM\\PlayAnim (FUN_00423080). A
    channel keeps its slot through an animation (the 1501 of the initial states). Compressed matrix: se_matrix. A
    channel's matrix is relative to its parent in the frame's hierarchy, else to the perso. Samples between frames lerp
    position and the scale matrix and nlerp the quaternion, looping to frame 0. frames[f][c] = (object or None, pos,
    quat (x, y, z, w), scale: a 3x3 row-major tuple); hier[f] = pairs."""
    fps: int
    n_frames: int
    frames: list
    hier: list
    root: list

    @property
    def chans(self):
        return list(range(len(self.frames[0]))) if self.frames else []

    @property
    def objects(self):
        return [[c[0] for c in fr] for fr in self.frames]

    def parents(self, fi):
        parent = [-1] * len(self.chans)
        for c, par in self.hier[fi]:
            if c < len(parent) and par < len(parent) and c != par:
                parent[c] = par
        return parent

    def pose(self, f):
        nf = self.n_frames
        fi = int(f) % nf
        a, nx = f - int(f), (fi + 1) % nf
        out = []
        for c0, c1 in zip(self.frames[fi], self.frames[nx]):
            if not a:
                c1 = c0

            def lerp(p, q):
                return [x + (y - x) * a for x, y in zip(p, q)]
            q0, q1 = c0[2], c1[2]
            if sum(x * y for x, y in zip(q0, q1)) < 0:
                q1 = [-x for x in q1]
            px, py, pz = lerp(c0[1], c1[1])
            s = lerp(c0[3], c1[3])
            out.append((c0[0], mat_mul((1, 0, 0, px, 0, 1, 0, py, 0, 0, 1, pz),
                                       mat_mul(quat_matrix(*lerp(q0, q1)), (s[0], s[1], s[2], 0, s[3], s[4], s[5], 0,
                                                                            s[6], s[7], s[8], 0)))))
        parent, glob = self.parents(fi), {}

        def g(i, depth=0):
            if i not in glob:
                par = parent[i]
                glob[i] = out[i][1] if par < 0 or depth > len(out) else mat_mul(g(par, depth + 1), out[i][1])
            return glob[i]
        return [(o, g(i)) for i, (o, _) in enumerate(out)]


# Ed's family ("NewEd", fix) state indices (state-list order) used by the viewer's play mode.
# TT has no state names; picked from filmstrips of every candidate (out/scratch/ed_fs*.png, see
# NOTES "Play as Ed"): idle = the initial state; walk/run = looping strides with a short start
# state leading in (9 -> 1, 158 -> 10); jump = crouch-and-extend take-off (39 -> 43); jump_air =
# tucked airborne loop; fall = arms-up dangling loop (40 -> 44); land = squash back to idle (41 -> 0).
ED_ANIMS = (('idle', 0, True), ('walk', 1, True), ('run', 10, True), ('jump', 39, False),
            ('jump_air', 43, True), ('fall', 44, True), ('land', 41, False))

def forward_stride(anim):
    """Units per animation frame Ed's feet cover when the animation walks forward (local -Y), else 0: the two
    channels lowest at frame 0 are the feet; 2 x their mean Y range / frames, if both feet sweep mostly along Y
    (range >= 0.6 and >= 2 x the X range). Sideways and backward cycles are not told apart yet (0 / forward).
    Checked: run (state 10) 0.100 x 45 fps x the script's 222 % rate = 9.9 u/s, the speed matched by eye earlier."""
    if anim.n_frames < 4:
        return 0.0
    poses = [anim.pose(f) for f in range(anim.n_frames)]
    lows = sorted(range(len(poses[0])), key=lambda c: poses[0][c][1][11])[:2]
    ys = []
    for c in lows:
        x = [q[c][1][3] for q in poses]
        y = [q[c][1][7] for q in poses]
        rx, ry = max(x) - min(x), max(y) - min(y)
        if ry < 0.6 or ry < 2 * rx:
            return 0.0
        ys.append(ry)
    return 2 * sum(ys) / len(ys) / len(poses)


def box_triangles(lo, hi):
    """12 outward-facing (counter-clockwise) triangles of the axis-aligned box lo..hi."""
    x = (lo[0], hi[0]); y = (lo[1], hi[1]); z = (lo[2], hi[2])
    c = lambda i, j, k: (x[i], y[j], z[k])
    quads = [(c(0, 0, 0), c(0, 1, 0), c(1, 1, 0), c(1, 0, 0)),   # bottom (-z)
             (c(0, 0, 1), c(1, 0, 1), c(1, 1, 1), c(0, 1, 1)),   # top (+z)
             (c(0, 0, 0), c(1, 0, 0), c(1, 0, 1), c(0, 0, 1)),   # -y
             (c(0, 1, 0), c(0, 1, 1), c(1, 1, 1), c(1, 1, 0)),   # +y
             (c(0, 0, 0), c(0, 0, 1), c(0, 1, 1), c(0, 1, 0)),   # -x
             (c(1, 0, 0), c(1, 1, 0), c(1, 1, 1), c(1, 0, 1))]   # +x
    out = []
    for a, b, cc, d in quads:
        out += [(a, b, cc), (a, cc, d)]
    return out


def sphere_triangles(center, r):
    """80 outward triangles of an icosphere (icosahedron subdivided once, vertices on the sphere)."""
    import math
    t = (1 + 5 ** 0.5) / 2
    v = [(-1, t, 0), (1, t, 0), (-1, -t, 0), (1, -t, 0), (0, -1, t), (0, 1, t), (0, -1, -t), (0, 1, -t),
         (t, 0, -1), (t, 0, 1), (-t, 0, -1), (-t, 0, 1)]
    f = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6),
         (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10),
         (8, 6, 7), (9, 8, 1)]
    unit = lambda p: tuple(c / math.sqrt(sum(q * q for q in p)) for c in p)
    mid = lambda a, b: unit(tuple((a[i] + b[i]) / 2 for i in range(3)))
    v = [unit(p) for p in v]
    tris = []
    for a, b, c in f:
        A, B, C = v[a], v[b], v[c]
        ab, bc, ca = mid(A, B), mid(B, C), mid(C, A)
        tris += [(A, ab, ca), (B, bc, ab), (C, ca, bc), (ab, bc, ca)]
    place = lambda p: tuple(center[i] + r * p[i] for i in range(3))
    return [tuple(place(p) for p in tri) for tri in tris]


# Story gates: sectors the game takes away once a story step is done (docs/BUGS.md). The port has no game progress
# yet, so while GATES_OPEN (temporary) they are left out of the export, geometry and collision. Set it False (and
# re-export) to have them back. sud0's sctporte: the wall across the river beside Ed's start, open once Doc's cave is
# done; sctporte1 / sctporte2 / sctportedroite / sctportegauche: the level's other gates (user's request, 2026-10-29).
# Level name (lowercase) -> sector names (exact, any case).
GATES_OPEN = True
# 2026-11-11: sctporte (the wall across the river) is exported again: the scripts move sectors now (PROC 109 / 116 / 117,
# tc_cast's moving sectors), and Suzy's first schedule drops it when Ed has power 7 (docs/ENGINE.md "Game progress").
# The others stay out until their scripts (the tomato cannon, the mummies) are seen to open them.
STORY_GATES = {'sud0': ('sctporte1', 'sctporte2', 'sctportedroite', 'sctportegauche')}
# The same for persos whose own ZDR zones (LevelData.zdr_zones) close a way until a story step opens them: their zones
# are left out while GATES_OPEN. sud0's bone door (ZOR_LaPorteEnOsDuDonjon) before the north plain's arch: Super Ed from
# the bone popcorn machine beside it opens it (its B1: his dsg0 >= 100 and its ZDE zone 1); not seen working in the port
# yet (2026-11-17). Level name (lowercase) -> perso instance names.
STORY_GATE_PERSOS = {'sud0': ('ZOR_LaPorteEnOsDuDonjon',)}

RADIOSITY_ONE = 128.0  # radiosity value that leaves the texture unchanged (guessed visually, see NOTES)


def baked_colors(key, index=0):
    """Raw radiosity (r, g, b) per vertex of baked set `index` for a meshes() key (static IPO
    SuperObject, LOD 0), else None."""
    if not isinstance(key, SuperObject):
        return None
    sets = getattr(key, 'color_sets', None) or [key.colors]
    c = sets[index] if index < len(sets) else None
    return (c[0] or None) if c else None


def baked_light(c):
    """Radiosity (r, g, b) -> light factors multiplying the texture: clamped to 0..255 (what .ttlv
    v3 stores as unorm8), / RADIOSITY_ONE (1.0 = texture unchanged, up to ~2x overbright)."""
    return tuple(min(max(x, 0), 255) / RADIOSITY_ONE for x in c)


def vertex_light(key):
    cols = baked_colors(key)
    return [baked_light(c) for c in cols] if cols else None


def quat_matrix(x, y, z, w):
    """A3D quaternion -> row-major 3x4 rotation. The engine's matrix is the transpose of the
    textbook one (i.e. it rotates by the conjugate); the textbook form visibly breaks Ed."""
    n = math.sqrt(x * x + y * y + z * z + w * w) or 1.0
    x, y, z, w = -x / n, -y / n, -z / n, w / n
    return (1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 0,
            2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 0,
            2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y), 0)


def mat_det(m):
    return (m[0] * (m[5] * m[10] - m[6] * m[9]) - m[1] * (m[4] * m[10] - m[6] * m[8])
            + m[2] * (m[4] * m[9] - m[5] * m[8]))


def mat_mul(a, b):
    """Compose two row-major 3x4 affine transforms (a applied after b)."""
    r = []
    for i in range(3):
        row = a[4 * i:4 * i + 4]
        for j in range(4):
            v = sum(row[k] * b[4 * k + j] for k in range(3))
            r.append(v + (row[3] if j == 3 else 0))
    return tuple(r)


def mat_apply(m, v):
    x, y, z = v
    return (m[0] * x + m[1] * y + m[2] * z + m[3],
            m[4] * x + m[5] * y + m[6] * z + m[7],
            m[8] * x + m[9] * y + m[10] * z + m[11])


class LevelData:
    def __init__(self, lv):
        self.lv = lv
        self.se = getattr(lv, 'se', False)  # the Special Edition (sna.is_se): its own animation format (SeAnim)
        self.textures = {}   # loc -> Texture (cache, also filled by materials)
        self.materials = {}  # visual material loc -> Material
        self.geometrics = {}
        self.so_seen = set()
        self.warnings = []
        self.lights, self._light_index = [], {}  # Light records the sectors list (light())
        g = lv.gpt
        n, = self.un('I', (g, 0))
        self.perso_in_fix = [(lv.ptr((g, 4 + 0x60 * i)), lv.ptr((g, 0x60 + 0x60 * i))) for i in range(n)]
        self.fix_matrices = {p: self.matrix((g, 8 + 0x60 * i)) for i, (p, _) in enumerate(self.perso_in_fix) if p}
        o = 4 + 0x60 * n
        self.actual_world, self.dynamic_world, self.father_sector = (lv.ptr((g, o + 4 * i)) for i in range(3))
        self.fix_textures = self.read_ptx(lv.fix_ptx)
        self.level_textures = self.read_ptx(lv.ptx)
        self.root = self.read_so(self.father_sector, IDENTITY)
        self.mark_sky()
        self.mark_gates()
        self.dynamic = self.read_so(self.dynamic_world, IDENTITY)

    def speech(self):
        """The level's dialogues (speech.py), read once."""
        if not hasattr(self, '_speech'):
            from . import speech
            self._speech = (speech.SpecialTable if self.se else speech.Table)(self.lv)
        return self._speech

    def un(self, fmt, loc, off=0):
        return struct.unpack_from('<' + fmt, loc[0].data, loc[1] + off)

    def read_ptx(self, pf):
        cap, n = self.un('II', (pf, 0))
        return [self.texture(p) for p in (self.lv.ptr((pf, 8 + 4 * i)) for i in range(n)) if p]

    def texture(self, loc):
        if loc is None:
            return None
        t = self.textures.get(loc)
        if t is None:
            flags, h, w = self.un('III', loc, 8)
            raw = loc[0].data[loc[1] + 0x54:loc[1] + 0x154]
            name = raw.split(b'\0')[0].decode('latin-1')
            t = self.textures[loc] = Texture(name, flags, w, h, loc[0].data[loc[1] + 0x155])
        return t

    def material(self, game_mat):
        vm = self.lv.ptr(game_mat) if game_mat else None
        if vm is None:
            return None
        m = self.materials.get(vm)
        if m is None:
            f = self.un('I16f', vm)
            sh = SE_VM_SHIFT if self.se else 0
            speed, on = self.un('2f', vm, 0x60 - sh), self.un('I', vm, 0x68 - sh)[0]
            m = self.materials[vm] = Material(f[0], f[1:5], f[5:9], f[9:13], f[13:17],
                                              self.texture(self.lv.ptr(vm, 0x48)), speed if on else (0.0, 0.0))
            node, n = self.lv.ptr(vm, 0x70 - sh), self.un('I', vm, 0x78 - sh)[0]
            for _ in range(n if node else 0):
                m.frames.append((self.texture(self.lv.ptr(node)), self.un('f', node, 4)[0]))
                node = self.lv.ptr(node, 8)
                if node is None:
                    break
        return m

    def geometric(self, loc):
        if loc in self.geometrics:
            return self.geometrics[loc]
        lv = self.lv
        nv, = self.un('I', loc)
        ne, = self.un('I', loc, 20)
        pv, pn = lv.ptr(loc, 4), lv.ptr(loc, 8)
        verts = [self.un('3f', pv, 12 * i) for i in range(nv)] if pv else []
        norms = [self.un('3f', pn, 12 * i) for i in range(nv)] if pn else []
        geo = self.geometrics[loc] = Geometric(verts, norms, self.un('3f', loc, 0x34))
        types = self.un(f'{ne}H', lv.ptr(loc, 24)) if ne else ()
        elems = lv.ptr(loc, 28)
        for i, t in enumerate(types):
            el = lv.ptr(elems, 4 * i)
            if t == 3 and el is not None and nv:
                self.read_sprites(geo, el)
                continue
            if t != 1 or el is None:
                geo.skipped[t] = geo.skipped.get(t, 0) + 1
                continue
            nt, nuv = self.un('HH', el, 4)
            pt, pm, puv = lv.ptr(el, 8), lv.ptr(el, 12), lv.ptr(el, 20)
            tris = [self.un('3h', pt, 6 * k) for k in range(nt)] if pt else []
            uvt = [self.un('3h', pm, 6 * k) for k in range(nt)] if pm else []
            uvs = [self.un('2f', puv, 8 * k) for k in range(nuv)] if puv else []
            bad = [k for k, tri in enumerate(tris) if max(tri) >= nv or min(tri) < 0]
            if bad or any(max(u) >= nuv or min(u) < 0 for u in uvt):
                self.warnings.append(f'element {el[1]:#x}: out-of-range indices')
                continue
            # +0x18: per-triangle array of ptr {ptr TextureInfo, u32 1} = that triangle's own lightmap (32x32 BMP,
            # the triangle drawn in the upper-left half: vertex a -> (0, 0), b -> (1, 0), c -> (0, 1), image
            # top-left origin; found by edge continuity, see NOTES). bar, death, PharmMap, pyr_fou, SpyCarota,
            # spynorth have one per triangle; radiosity levels have none.
            lm_arr, lms = lv.ptr(el, 0x18), []
            for k in range(nt if lm_arr else 0):
                e = lv.ptr(lm_arr, 4 * k)
                t = self.texture(lv.ptr(e)) if e else None
                lms.append(t if t and 'LIGHTMAP' in t.name.upper() else None)
            geo.elements.append(Element(self.material(lv.ptr(el, 0)), tris, uvt, uvs, lms if any(lms) else []))
        if self.se:
            # FUN_0045c2a0 computes the object's vertex colours once, on the first element, through that element's
            # material (FUN_00466530, then FUN_004656d0); the triangle drawers never touch them
            geo.lit = next((el.material for el in geo.elements if el.material), None)
        return geo

    def read_sprites(self, geo, el):
        """Element type 3 (TT): u32 n, ptr sprites, u32. Sprite (0x10): u32, ptr info, f32 size[2].
        Info: u32, ptr, ptr, ptr scale f32[2] (+0xC: half extents), ptr f32[2] (+0x10), ptr (+0x14) ->
        {ptr GameMaterial, ...}. TT has no centre-point field (raymap reads none before Montreal); sprite k
        sits on vertex k (these objects have one vertex per sprite). Camera-facing billboards in the game."""
        lv, un = self.lv, self.un
        n, = un('I', el)
        sp = lv.ptr(el, 4)
        for k in range(min(n, 256) if sp else 0):
            info = lv.ptr(sp, 0x10 * k + 4)
            sx, sy = un('2f', sp, 0x10 * k + 8)
            scale = lv.ptr(info, 0xC) if info else None
            hx, hy = un('2f', scale) if scale else (0.5, 0.5)
            mp = lv.ptr(info, 0x14) if info else None
            mat = self.material(lv.ptr(mp)) if mp else None
            if mat is not None:
                geo.sprites.append((min(k, len(geo.vertices) - 1), abs(hx * sx), abs(hy * sy), mat))

    def matrix(self, loc):
        """Matrix -> row-major 3x4 = T * M, M = the second 3x3 (the complete rotation x scale
        transform; the first 3x3 is the rotation alone). Using R * M squared every perso's yaw."""
        if loc is None:
            return IDENTITY
        f = self.un('I21f', loc)
        pos, s = f[1:4], f[13:22]
        return tuple(v for i in range(3) for v in (s[i], s[3 + i], s[6 + i], pos[i]))  # stored as columns

    def read_so(self, loc, parent_world):
        if loc is None or loc in self.so_seen:
            return None
        self.so_seen.add(loc)
        lv = self.lv
        t, = self.un('I', loc)
        data = lv.ptr(loc, 4)
        fix_m = self.fix_matrices.get(data) if t == 4 else None
        so = SuperObject(t, loc, fix_m or self.matrix(lv.ptr(loc, 0x20)))
        so.world = mat_mul(parent_world, so.matrix)
        if so.kind == 'ipo':
            so.lods = self.lods(lv.ptr(data)) if data else []
            so.collide = self.collide(lv.ptr(data)) if data else None
            isi = lv.ptr(data, 8) if data else None
            so.colors = self.radiosity(isi, so.lods) if data else []
            # Extra baked sets (day/night variants) exist only where ISI+4 is set (Land, sud0).
            so.color_sets = [so.colors] + ([self.radiosity(isi, so.lods, i) for i in (1, 2)]
                                           if isi and lv.ptr(isi, 4) else [])
            if self.se and data:  # its one baked set sits elsewhere, in another record (se_radiosity)
                so.colors = self.se_radiosity(lv.ptr(data, 4), so.lods)
                so.color_sets = [so.colors]
        elif so.kind == 'perso' and data:
            so.perso = self.read_perso(data, so.world)
        c = lv.ptr(loc, 8)
        while c is not None:
            child = self.read_so(c, so.world)
            if child is None:
                break
            so.children.append(child)
            c = lv.ptr(c, 0x14)
        return so

    def lods(self, po):
        """PhysicalObject -> list of Geometric (one per LOD)."""
        lv = self.lv
        vs = lv.ptr(po) if po else None
        if not vs:
            return []
        n_lod, vtype = self.un('HH', vs, 4)
        if vtype != 0:
            self.warnings.append(f'visual set {vs[1]:#x}: type {vtype} not handled')
            return []
        objs = lv.ptr(vs, 12)
        return [self.geometric(p) for p in (lv.ptr(objs, 4 * i) for i in range(n_lod)) if p]

    def radiosity(self, isi, lods, index=0):
        """ISI -> baked per-vertex colours per LOD, colour k on vertex k. The exe copies as many as the object has
        vertices (FUN_00446050 -> GLIGLOU_00445270 -> FUN_0044d690, count = the geometric's i16 +0), whatever the
        radiosity's own count says. 8 IPOs differ (bar, cock01, marmite, pyramide): cock01's ice floors and bar's have
        4 colours fewer than vertices, the 4 being unused bounding-box corners (the exe reads past the array for them;
        here black), marmite 13 for 8 and pyramide 80 for 79 (the first ones used). Until 2026-10-31 these got None,
        which the formula turned black (cock01's see-through ice floors). A LOD with no colours at all gets None."""
        rad = self.lv.ptr(isi, 4 * index) if isi else None
        if rad is None:
            return []
        n_lod, = self.un('I', rad)
        lp, out = self.lv.ptr(rad, 4), []
        for i, geo in enumerate(lods[:n_lod] if lp else ()):
            nc, = self.un('I', lp, 8 * i)
            cp = self.lv.ptr(lp, 8 * i + 4)
            nv = len(geo.vertices)
            ok = cp is not None and nc > 0
            out.append([self.un('3h', cp, 8 * k) for k in range(min(nc, nv))] + [(0, 0, 0)] * max(0, nv - nc)
                       if ok else None)
        return out

    def se_radiosity(self, isi, lods):
        """Special Edition: IPO +4 -> baked per-vertex colours per LOD, as radiosity(). The SE's IPO holds the ISI at +4
        and has nothing at +8, and the ISI is the radiosity itself: {i16 n_lod, ptr lods}, lod = {i16 n, ptr colors}
        (ISI_fn_dGetVertexRLILOD, ISI_fn_xGetNbVertexRLILOD), one set, colours i16 r, g, b, a / 256 (ISI_ColISIToGEO; a
        is 0 in all 11 levels). Retail grew the three sets behind IPO +8 from this. As many as the object has vertices
        (FUN_0045afe0 copies the geometric's count, as retail): 8 IPOs have other counts."""
        if isi is None:
            return []
        n_lod, = self.un('h', isi)
        lp, out = self.lv.ptr(isi, 4), []
        for i, geo in enumerate(lods[:n_lod] if lp else ()):
            nc, = self.un('h', lp, 8 * i)
            cp = self.lv.ptr(lp, 8 * i + 4)
            nv = len(geo.vertices)
            out.append([self.un('3h', cp, 8 * k) for k in range(min(nc, nv))] + [(0, 0, 0)] * max(0, nv - nc)
                       if cp is not None and nc > 0 else None)
        return out

    def read_perso(self, loc, world):
        """Perso with its initial state's animation (see the module docstring): objects = the
        object list's (Geometric LOD 0, scale) per entry index, anim = the decoded A3D."""
        lv, un = self.lv, self.un
        p3d = lv.ptr(loc)
        fam = lv.ptr(p3d, 0x14) if p3d else None
        p = Perso(loc, un('I', fam, 12)[0] if fam else -1, world)
        if not p3d:
            p.note = 'no 3d data'
            return p
        ol = lv.ptr(p3d, 0xC) or lv.ptr(p3d, 0x10) or (lv.ptr(fam, 0x1C) if fam else None)
        state = lv.ptr(p3d, 0) or lv.ptr(p3d, 4)
        ar = lv.ptr(state, 0xC) if state else None
        if self.se:
            return self.read_se_perso(p, ol, state, ar)
        a3 = lv.ptr(ar, 0x28) if ar else None
        if not ol:
            p.note = 'no object list'
            return p
        if not a3:
            p.note = 'no animation'
            return p
        try:
            p.anim = self.read_a3d(a3, un('B', state, 0x3B)[0])
            pose = p.anim.pose(0)
        except (IndexError, struct.error) as e:
            self.warnings.append(f'a3d {a3[1]:#x}: {e}')
            p.note = 'bad animation'
            return p
        self.load_objects(p, ol, {o for t in p.anim.objects for o in t if o is not None})
        p.parts = p.posed(pose)
        return p

    def read_se_perso(self, p, ol, state, ar):
        """read_perso for the Special Edition: its animation is a SeAnim."""
        if not ol:
            p.note = 'no object list'
            return p
        try:
            p.anim = self.read_se_anim(ar, self.un('B', state, 0x3B)[0]) if ar else None
        except (IndexError, struct.error) as e:
            self.warnings.append(f'se anim {ar[1]:#x}: {e}')
            p.anim = None
        if not p.anim:
            p.note = 'no animation'
            return p
        self.load_objects(p, ol, {o for t in p.anim.objects for o in t if o is not None})
        p.parts = p.posed(p.anim.pose(0))
        return p

    def read_se_anim(self, ar, state_speed=0):
        """AnimationReference (Special Edition) -> SeAnim, or None without frames (format: SeAnim)."""
        lv, un = self.lv, self.un
        fr = lv.ptr(ar)
        nf, speed, nc = un('3B', ar, 4)
        if not fr or not nf or not nc:
            return None
        frames, hier, root = [], [], []
        for f in range(nf):
            v = lv.ptr(fr, 16 * f + 8)  # the root motion (FUN_00424e70 sums it, as retail's GAM_0042a8d0)
            root.append(un('3f', v) if v else (0.0, 0.0, 0.0))
            h = lv.ptr(fr, 16 * f + 12)
            pr = lv.ptr(h, 4) if h else None
            hier.append([un('2H', pr, 4 * i) for i in range(min(un('I', h)[0], 256))] if pr else [])
            chs = lv.ptr(fr, 16 * f)
            row = []
            for c in range(nc):
                rec = lv.ptr(chs, 4 * c) if chs else None
                m = lv.ptr(rec) if rec else None
                obj = un('B', rec, 4)[0] if rec else 0xFF
                obj = None if obj == 0xFF else obj
                if m is None:  # the value 1 instead of a pointer: identity (POS_fn_vDecompressPosition), object kept
                    row.append((obj if rec and un('I', rec)[0] == 1 else None, (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0),
                                SE_NO_SCALE))
                    continue
                parts = se_matrix(un, m)
                if parts is None:
                    self.warnings.append(f'se anim {ar[1]:#x}: compressed matrix type {un("H", m)[0]:#x}')
                    parts = (0.0, 0.0, 0.0), (0.0, 0.0, 0.0, 1.0), SE_NO_SCALE
                row.append((obj,) + parts)
            frames.append(row)
        return SeAnim(state_speed or speed or 30, nf, frames, hier, root)

    def se_channel(self, ar, number):
        """Which channel of a Special Edition animation (AnimationReference) has this number (its records' byte +5: what a
        launch or a line's mouth names), None."""
        chs = self.lv.ptr(self.lv.ptr(ar)) if ar else None
        for c in range(self.un('B', ar, 6)[0] if chs else 0):
            rec = self.lv.ptr(chs, 4 * c)
            if rec and self.un('B', rec, 5)[0] == number:
                return c
        return None

    def load_objects(self, p, ol, used):
        """Fill p.objects / p.collides for the object-list entries in `used`."""
        lv, un = self.lv, self.un
        n_ent, = un('H', ol, 0x14)
        ents = lv.ptr(ol, 0xC)
        for obj in sorted(used - set(p.objects)):
            if obj >= n_ent or not ents:
                self.warnings.append(f'perso {p.loc[1]:#x}: object {obj} >= {n_ent}')
                continue
            sp, po = lv.ptr(ents, 0x14 * obj), lv.ptr(ents, 0x14 * obj + 4)
            lods = self.lods(po) if po else []
            if lods:
                sx, sy, sz = un('3f', sp) if sp else (1, 1, 1)
                p.objects[obj] = (lods[0], (sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, sz, 0))
                p.physical[obj] = po
                col = self.collide(po)
                if col:
                    p.collides[obj] = col

    def collide(self, po):
        """PhysicalObject -> (vertices, triangles, floors) from its collide set's indexed-triangle
        elements (layout in the module docstring), or None. floors[k] = (grip, rebound) of triangle
        k's mechanical material, or None when it has none. Other element types are counted in
        self.collide_skipped."""
        if not hasattr(self, 'collide_cache'):
            self.collide_cache, self.collide_skipped = {}, {}
        if po in self.collide_cache:
            return self.collide_cache[po]
        lv, un = self.lv, self.un
        cs = lv.ptr(po, 4) if po else None
        zdr = lv.ptr(cs, 12) if cs else None
        out = None
        if zdr:
            nv, = un('I', zdr)
            ne, = un('I', zdr, 0x14)
            pv, pt = lv.ptr(zdr, 4), lv.ptr(zdr, 0x18)
            verts = [un('3f', pv, 12 * i) for i in range(nv)] if pv else []
            tris, floors, sounds = [], [], []
            for i, t in enumerate(un(f'{ne}H', pt) if ne and pt else ()):
                el = lv.ptr(lv.ptr(zdr, 0x1C), 4 * i)
                if t in (7, 8) and el is not None:
                    self.collide_primitives(el, t, verts, tris, floors, sounds)
                    continue
                if t != 1 or el is None:
                    self.collide_skipped[t] = self.collide_skipped.get(t, 0) + 1
                    continue
                nt, = un('H', el, 4)
                ti = lv.ptr(el, 8)
                floor, sound = self.floor_material(lv.ptr(el)), self.floor_sound(lv.ptr(el)) | self.collide_id(lv.ptr(el)) << 8
                for k in range(nt if ti else 0):
                    tri = un('3h', ti, 6 * k)
                    if 0 <= min(tri) and max(tri) < nv:
                        tris.append(tri)
                        floors.append(floor)
                        sounds.append(sound)
            out = (verts, tris, floors, sounds) if tris else None
        self.collide_cache[po] = out
        return out

    def collide_primitives(self, el, t, verts, tris, floors, sounds):
        """Collide element type 7 (spheres) or 8 (axis-aligned boxes, in the object's axes) -> triangles appended to
        verts / tris / floors. Element = {u32 n, ptr entries, entries...} (the entries follow inline): sphere entry
        (12 bytes) {u16 centre vertex, u16, f32 radius, ptr game material}; box entry (8 bytes) {u16 min vertex, u16
        max vertex, ptr game material}. Only props use them: Land's kitkatland paths and landpont bridges (boxes),
        gen_pierres stones (spheres, r 1.9), gates (grille), drawbridges, carota's jaws ... Spheres become an
        80-face icosphere (vertices on the sphere)."""
        lv, un = self.lv, self.un
        n, = un('I', el)
        ents = lv.ptr(el, 4)
        size = 12 if t == 7 else 8
        for k in range(min(n, 64) if ents else 0):
            if t == 8:
                a, b = un('2H', ents, size * k)
                gm = lv.ptr(ents, size * k + 4)
                if max(a, b) >= len(verts):
                    continue
                lo, hi = verts[a], verts[b]
                faces = box_triangles(lo, hi)
            else:
                c, = un('H', ents, size * k)
                r, = un('f', ents, size * k + 4)
                gm = lv.ptr(ents, size * k + 8)
                if c >= len(verts) or not r > 0:
                    continue
                faces = sphere_triangles(verts[c], r)
            floor, sound = self.floor_material(gm), self.floor_sound(gm) | self.collide_id(gm) << 8
            for f in faces:
                base = len(verts)
                verts.extend(f)
                tris.append((base, base + 1, base + 2))
                floors.append(floor)
                sounds.append(sound)

    def floor_sound(self, gm):
        """GameMaterial +8: its sound type, the footstep switch's value (step sound id 0x390002 + it: 1 EsEarthS ..
        20 EsSnow, 21 EsIce, 23 EsCarpet; docs/NOTES.md "Footsteps"), 0xFF without one."""
        v = self.un('I', gm, 8)[0] if gm else 0xFFFFFFFF
        return v if v < 0xFF else 0xFF

    def collide_id(self, gm):
        """GameMaterial +0xC -> its collide material's identifier (u16 at +2; FUN_00497890 tests it against the
        AI's GroundMaterialIs / WallMaterialIs masks), 0 without one. 0x8 = Ed's hang (the 80-face sphere primitives
        he hangs from: B19 -> B82)."""
        cm = self.lv.ptr(gm, 0xC) if gm else None
        return self.un('H', cm, 2)[0] if cm else 0

    def floor_material(self, gm):
        """GameMaterial -> (grip, rebound) from its mechanics material (+4; 0x1C bytes, 5 floats read
        by the engine: [1] rebound, [2] grip, see NOTES "Floor mechanical material"), or None."""
        mm = self.lv.ptr(gm, 4) if gm else None
        if mm is None:
            return None
        _, rebound, grip = self.un('3f', mm)
        return (grip, rebound)

    def perso_prims(self, po, scale):
        """A physical object's ZDR collide object (PhysicalObject +4 -> collide set +12, the exe's FUN_0047a750(3, po))
        as primitives in the object's axes, the object-list scale applied: [(kind, sound, collide id, grip, rebound,
        9 floats)]: kind 1 a triangle (a, b, c; wound so its normal is the scaled one's), 7 a sphere (centre, radius,
        0 ...), 8 an axis-aligned box (min, max, 0 ...). sound / collide id / (grip, rebound) as floor_sound,
        collide_id, floor_material (none: 0xFF, 0, (1, 1)). docs/ENGINE.md "Moving collision, read"."""
        lv = self.lv
        cs = lv.ptr(po, 4) if po else None
        zdr = lv.ptr(cs, 12) if cs else None
        return self.geo_prims(zdr, scale) if zdr else []

    def geo_prims(self, zdr, scale=(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0)):
        """A collide geometry (GeoCollide: a physical object's ZDR collide object, or a perso's zone) as perso_prims'
        primitives, in its own axes with scale (3x4, the diagonal used) applied."""
        lv, un = self.lv, self.un
        sx, sy, sz = scale[0], scale[5], scale[10]
        flip = sx * sy * sz < 0
        nv, = un('I', zdr)
        ne, = un('I', zdr, 0x14)
        pv, pt = lv.ptr(zdr, 4), lv.ptr(zdr, 0x18)
        verts = [un('3f', pv, 12 * i) for i in range(nv)] if pv else []
        verts = [(x * sx, y * sy, z * sz) for x, y, z in verts]
        out = []

        def mat(gm):
            f = self.floor_material(gm) or (1.0, 1.0)
            return self.floor_sound(gm), self.collide_id(gm), f[0], f[1]
        for i, t in enumerate(un(f'{ne}H', pt) if ne and pt else ()):
            el = lv.ptr(lv.ptr(zdr, 0x1C), 4 * i)
            if el is None:
                continue
            if t == 1:
                nt, = un('H', el, 4)
                ti = lv.ptr(el, 8)
                m = mat(lv.ptr(el))
                for k in range(nt if ti else 0):
                    tri = un('3h', ti, 6 * k)
                    if 0 <= min(tri) and max(tri) < nv:
                        a, b, c = (verts[j] for j in (tri[::-1] if flip else tri))
                        out.append((1,) + m + (*a, *b, *c))
            elif t in (7, 8):
                n, = un('I', el)
                ents = lv.ptr(el, 4)
                size = 12 if t == 7 else 8
                for k in range(min(n, 64) if ents else 0):
                    if t == 8:
                        a, b = un('2H', ents, size * k)
                        if max(a, b) >= nv:
                            continue
                        lo = tuple(min(verts[a][j], verts[b][j]) for j in range(3))
                        hi = tuple(max(verts[a][j], verts[b][j]) for j in range(3))
                        out.append((8,) + mat(lv.ptr(ents, size * k + 4)) + (*lo, *hi, 0.0, 0.0, 0.0))
                    else:
                        c, = un('H', ents, size * k)
                        r, = un('f', ents, size * k + 4)
                        if c >= nv or not r > 0:
                            continue
                        r *= max(abs(sx), abs(sy), abs(sz))
                        out.append((7,) + mat(lv.ptr(ents, size * k + 8)) + (*verts[c], r, 0.0, 0.0, 0.0, 0.0, 0.0))
            else:
                self.collide_skipped = getattr(self, 'collide_skipped', {})
                self.collide_skipped[t] = self.collide_skipped.get(t, 0) + 1
        return out

    def zdr_zones(self, loc):
        """A perso's own ZDR zones (collide set +0xC, the exe's zone list 3; GAM_ZoneList_00431520) and their activation
        by state (collide set +0x1C: {.., ptr zone index list (+0xC), u32 state index (+0x10)}; GAM_ActiveZones_004316d0
        hands the playing state's): ([(k, prims)], [mask per state], initial mask) with bit k = zone k active, prims as
        geo_prims (the perso's axes). The exe's sweeps meet them with the mover's ZDM spheres at the perso's own matrix
        (FUN_0043c640 -> FUN_0043c7d0: GAM_ZdxStuff_004207f0 returns the mover's ZDM set, so this "ZDR against ZDR" pass
        runs for Ed too), with no priority test. Zones whose collide material has flag 0x10 never take part
        (GAM_ZdxStuff_0041fa50) and are left out. None: no zones.
        Only the first 32 zones (the data has at most 1 or 2 per perso)."""
        lv, un = self.lv, self.un
        if GATES_OPEN and self.perso_names(loc)[2] in STORY_GATE_PERSOS.get(lv.name.lower(), ()):
            return None
        cs = lv.ptr(loc, 0x14)
        if not cs:
            return None

        def chain(head, limit=64):
            e, out = (lv.ptr(head) if head else None), []
            while e and len(out) < limit:
                out.append(e)
                e = lv.ptr(e)
            return out
        zones = []
        for k, e in enumerate(chain(lv.ptr(cs, 0xC), 32)):
            g = lv.ptr(e, 0xC)
            prims = self.geo_prims(g) if g else []
            if prims and not any(q[2] & 0x10 for q in prims):
                zones.append((k, prims))
        if not zones:
            return None
        p3d = lv.ptr(loc)
        fam = lv.ptr(p3d, 0x14) if p3d else None
        states = self.family_states(fam) if fam else []
        masks = [0] * len(states)
        for a in chain(lv.ptr(cs, 0x1C), 256):
            st, = un('I', a, 0x10)
            if st < len(masks):
                for z in chain(lv.ptr(a, 0xC), 32):
                    masks[st] |= 1 << (un('I', z, 0xC)[0] & 31)
        cur = lv.ptr(p3d, 4) if p3d else None
        index = {s: i for i, s in enumerate(states)}
        initial = masks[index[cur]] if cur in index else (1 << 32) - 1
        return zones, masks, initial

    def mechanics_card(self, loc):
        """A state's mechanics ID card (State +0x30) as retail lays it out: (type, its words after the type), or None.
        The Special Edition's (read 2026-12-11 from the cards: their heap headers give the sizes, and the same families'
        cards hold the same numbers in both games): SE_CARDS."""
        if not loc:
            return None
        typ, = self.un('I', loc)
        if self.se:
            if typ not in SE_CARDS:
                return None
            typ, fields = SE_CARDS[typ]
            return typ, tuple(self.un('I', loc, 4 * k)[0] if k else 0 for k in fields)
        if typ not in CARD_SIZES:
            return None
        return typ, self.un(f'{CARD_SIZES[typ] // 4 - 1}I', loc, 4)

    def collide_tail(self, cs):
        """A collide set's fields past its eight lists (+0x00..+0x1C: ZDD, ZDE, ZDM, ZDR and their activations, the
        same in both games; +0x20..+0x2C runtime): (diameter, priority, meets persos, single sphere, floor_ok).
        Retail: f32 +0x30 diameter, u8 +0x34 priority, +0x35 meets, +0x36 single, +0x37 floor_ok (0x38 bytes).
        The Special Edition's set is 0x34 bytes (its heap header before each one reads 0xE dwords, the header
        included; the next block's header follows at +0x34): u8 +0x30 priority, +0x31 meets, +0x32 / +0x33 zero in
        every level. Its priorities and meets match retail's for the same persos (Ed 0x7F / 1, the camera 0x4A / 1).
        The diameter and single sphere (the retail skier's one-sphere body) and floor_ok are retail's additions: an
        SE set has no single sphere, and floor_ok 1 (port choice: the SE has no such gate to read)."""
        if self.se:
            prio, meets = self.un('2B', cs, 0x30)
            return 0.0, prio, meets, 0, 1
        diameter, = self.un('f', cs, 0x30)
        return (diameter,) + self.un('4B', cs, 0x34)

    def collide_set_flags(self, loc):
        """(priority, flags) of a perso for PCOL: its collide set's (perso +0x14) priority (collide_tail; 0 without a
        set) and PCOL flags: 1 meets other persos, 2 floor_ok (the hand point may land on it), 8 it has a collide set;
        4 std game +0x31 (carries persos standing on it), 16 std game +0x18 (active), 32 +0x17 (dead)."""
        cs = self.lv.ptr(loc, 0x14)
        sg = self.lv.ptr(loc, 4)
        prio, flags = 0, 0
        if cs:
            _, prio, meets, _, floor_ok = self.collide_tail(cs)
            flags |= 8 | (1 if meets else 0) | (2 if floor_ok else 0)
        if sg:
            dead, active = self.un('2B', sg, 0x17)
            flags |= (4 if self.un('B', sg, 0x31)[0] else 0) | (16 if active else 0) | (32 if dead else 0)
        return prio, flags

    def collision(self, floors=False, skip_decals=False, sounds=False, sectors=False, persos=True):
        """World-space collision triangles [((x, y, z) * 3)]: every static IPO's collide set, plus
        perso collide meshes posed at frame 0 of their initial state (sud0's lava-pit platforms,
        doors, ...; moving persos are treated as static). Ed's family has none.
        floors=True returns (triangles, per-triangle (grip, rebound) or None); sounds=True (triangles, floors, per-triangle
        floor_sound | collide_id << 8); sectors=True (triangles, floors, per-triangle sector index or None): a static's
        sector (static_sector), a perso's snapshot sector (perso_sector). The exe collides a perso with its own sector's
        and the sectors of its +0x58 list (Sector.collide) only.
        skip_decals: leave out collide sets that are a single flat quad facing up (2 triangles, normal z > 0.5): the
        ski slopes' speed arrows, spring stars and red direction arrows lying on the snow, which the skier rides over
        (their effects come from trigger persos next to them, ai.ski_portals); as collision their edges stopped him."""
        out, out_floors, out_sounds, out_sectors = [], [], [], []

        def decal(col, m):
            if len(col[1]) != 2:
                return False
            vs = [mat_apply(m, v) for v in col[0]]
            for t in col[1]:
                a, b, c = (vs[i] for i in t)
                u = [b[k] - a[k] for k in range(3)]
                v = [c[k] - a[k] for k in range(3)]
                n = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
                if abs(n[2]) <= 0.5 * math.sqrt(sum(x * x for x in n)):
                    return False
            return True

        def add(col, m, sector):
            if skip_decals and decal(col, m):
                return
            verts = [mat_apply(m, v) for v in col[0]]
            flip = mat_det(m) < 0
            out.extend(tuple(verts[i] for i in (t[::-1] if flip else t)) for t in col[1])
            out_floors.extend(col[2])
            out_sounds.extend(col[3])
            out_sectors.extend([sector] * len(col[1]))
        for so in self.walk():
            if so.collide and not getattr(so, 'gated', False):
                add(so.collide, so.world, self.static_sector(so) if sectors else None)
        for p in self.persos() if persos else ():
            if p.collides and p.anim:
                for o, m in p.anim.pose(0):
                    if o in p.collides:
                        add(p.collides[o], mat_mul(p.world, mat_mul(m, p.objects[o][1])),
                            self.perso_sector(p.loc) if sectors else None)
        if sectors:
            return out, out_floors, out_sectors
        if sounds:
            return out, out_floors, out_sounds
        return (out, out_floors) if floors else out

    def family_states(self, fam):
        st, out = self.lv.ptr(fam, 0x10), []
        while st is not None and len(out) < 4096:
            out.append(st)
            st = self.lv.ptr(st)
        return out

    def state_anim_keys(self, states):
        """Per state: the index of the first state sharing its A3D (states sharing one animation get the same key),
        or -1 without an animation."""
        first, keys = {}, []
        for i, st in enumerate(states):
            ar = self.lv.ptr(st, 0xC)
            a3 = ar if self.se else self.lv.ptr(ar, 0x28) if ar else None  # the SE has no A3D: the AnimRef is the key
            keys.append(first.setdefault(a3, i) if a3 else -1)
        return keys

    def state_anim(self, state):
        """A state's animation, Anim (retail A3D) or SeAnim (the Special Edition), at the state's own speed; None
        without one."""
        ar = self.lv.ptr(state, 0xC)
        if not ar:
            return None
        speed = self.un('B', state, 0x3B)[0]
        if self.se:
            return self.read_se_anim(ar, speed)
        a3 = self.lv.ptr(ar, 0x28)
        return self.read_a3d(a3, speed) if a3 else None

    def anim_ref_frames(self, ar):
        """(frame count, speed) of an AnimationReference: retail u16 frames at +4, u8 speed at +6; the SE's u8 frames
        at +4, u8 speed at +5 (SeAnim)."""
        if self.se:
            return self.un('2B', ar, 4)
        return self.un('H', ar, 4)[0], self.un('B', ar, 6)[0]

    def player(self):
        """Location of the perso the player controls. Normally Ed = the first GPT perso-in-fix (family "NewEd").
        Totalski and skymap instead hold a level perso of the same family with its own AI model that reads the
        controls (the skier, ID card type 2 states); that one is the player there. Inferred from the data (the
        exe's switch is not found yet; the fix Ed's placement there is the stale fix matrix): see docs/NOTES.md
        "Skiing"."""
        if self.se or not self.perso_in_fix or not self.perso_in_fix[0][0]:
            return None  # the Special Edition's Ed comes from a retail donor level (ttlv.write ed_donor, docs/SE.md)
        if not hasattr(self, '_player'):
            from . import ai
            lv, fix_ed = self.lv, self.perso_in_fix[0][0]
            fam = lv.ptr(lv.ptr(fix_ed), 0x14)
            self._player = fix_ed
            for p in self.persos():
                if p.loc != fix_ed and lv.ptr(lv.ptr(p.loc), 0x14) == fam and \
                        any(n.type == 14 for n in ai.AI(self, p.loc).nodes()):
                    self._player = p.loc
                    break
        return self._player

    def ed(self, state_anims=False):
        """The player (see player(): Ed, the first GPT perso-in-fix, family "NewEd" in all 21 levels, 369 states;
        the skier on Totalski / skymap).
        Returns (Perso, start 3x4 world matrix, [(name, Anim, loop)]) for ED_ANIMS, with every
        object those animations show loaded into perso.objects; None if absent. With state_anims, also every
        distinct state animation, named "s<k>" (k = state_anim_keys), at the A3D's own speed, loop False."""
        loc = self.player()
        if loc is None:
            return None
        p = next((x for x in self.persos() if x.loc == loc), None)
        p3d = self.lv.ptr(loc)
        fam = self.lv.ptr(p3d, 0x14) if p3d else None
        ol = (self.lv.ptr(p3d, 0xC) or self.lv.ptr(p3d, 0x10)) if p3d else None
        if p is None or not fam or not ol:
            return None
        states, anims = self.family_states(fam), []
        for name, i, loop in ED_ANIMS:
            a3 = self.lv.ptr(self.lv.ptr(states[i], 0xC), 0x28) if i < len(states) else None
            if a3:
                a = self.read_a3d(a3, self.un('B', states[i], 0x3B)[0])
                self.load_objects(p, ol, {o for t in a.objects for o in t if o is not None})
                anims.append((name, a, loop))
        if state_anims:
            for k in sorted(set(self.state_anim_keys(states)) - {-1}):
                a = self.read_a3d(self.lv.ptr(self.lv.ptr(states[k], 0xC), 0x28))
                self.load_objects(p, ol, {o for t in a.objects for o in t if o is not None})
                anims.append((f's{k}', a, False))
        return p, self.fix_matrices.get(loc, p.world), anims

    def read_a3d(self, a3, state_speed=0):
        """Parse a TT A3D (layout in the module docstring) into an Anim."""
        un = self.un
        speed, nv, nq, nh, nn, nnn, nch, nf, nkf = un('9H', a3)
        o = 0x34
        vec = [un('3f', a3, o + 12 * i) for i in range(nv)]
        o += 12 * nv
        quat = [un('4h', a3, o + 8 * i) for i in range(nq)]
        o += 8 * nq
        hier = [un('2h', a3, o + 4 * i) for i in range(nh)]
        o += 4 * nh
        ntto = [un('HH', a3, o + 6 * i) for i in range(nn)]
        o += 6 * nn
        frames = [un('6H', a3, o + 12 * i) for i in range(nf)]
        o += 12 * nf
        chans = [un('Hh4H', a3, o + 12 * i) for i in range(nch)]
        o += 12 * nch
        num_ntto = un(f'{nnn * nch}H', a3, o)
        o += 2 * nnn * nch
        fkf = un(f'{nf * nch}H', a3, o)
        o = (o + 2 * nf * nch + 3) & ~3
        kfs = [un('4f10H', a3, o + 36 * i) for i in range(nkf)]
        return Anim(state_speed or speed, nf, vec, quat, hier, ntto, frames, chans, num_ntto, fkf, kfs)
    def object_names(self):
        """The GPT's 3 object type name tables (family, model, instance names), as lists indexed like the perso's
        std game block (+0 family, +4 model, +8 instance). Each table is {first, last, n} of entries {next, prev,
        head, ptr name}; the fix's entries come first and the link from the last fix entry to the level's first is
        one of the unresolved fix -> level pointers, so the level part is found as the entry whose prev points back
        at it (and shares its head pointer). Land: 52 families (gen_abeille, NewEd, Camera, ..., then the level's), 99 models, 243 instances."""
        if hasattr(self, '_object_names'):
            return self._object_names
        lv, un = self.lv, self.un
        g = (lv.gpt, 0)
        off = 4 + 0x60 * un('I', g)[0] + 40
        prev_of = {}
        for where, dest in lv.pointers.items():
            prev_of.setdefault(dest, []).append(where)
        tables = []
        for t in range(3):
            count, = un('I', g, off + 12 * t + 8)
            e, names = lv.ptr(g, off + 12 * t), []
            while e is not None and len(names) < count:
                q = lv.ptr(e, 12)
                names.append(bytes(un('64B', q)).split(b'\0')[0].decode('latin-1') if q else '?')
                nxt = lv.ptr(e)
                if nxt is None:  # unresolved fix -> level link: the entry whose prev (+4) points here
                    cands = [(s, o - 4) for s, o in prev_of.get(e, [])
                             if o >= 4 and (s, o - 4) != e and lv.ptr((s, o - 4), 8) == lv.ptr(e, 8)]
                    nxt = cands[0] if cands else None
                e = nxt
            if any(x == '?' or not x.isprintable() for x in names) or len(names) < count:
                names = self._names_backward(g, off + 12 * t, count) or names
            tables.append(names)
        self._object_names = tables
        return tables

    def _names_backward(self, g, head, count):
        """A name table walked from its last entry (+4 of the header) by the prev links (+4) to its first: SE LeCanyon,
        whose fix -> level link resolves into unrelated level data (the forward walk reads garbage past the fix
        entries). None when the walk does not give `count` named entries."""
        lv, un = self.lv, self.un
        e, out, seen = lv.ptr(g, head + 4), [], set()
        while e is not None and e not in seen and len(out) < count:
            seen.add(e)
            q = lv.ptr(e, 12)
            out.append(bytes(un('64B', q)).split(b'\0')[0].decode('latin-1') if q else '?')
            e = lv.ptr(e, 4)
        return out[::-1] if len(out) == count and '?' not in out else None

    def perso_names(self, loc):
        """(family, model, instance) names of the perso at loc ('' where unknown)."""
        sg = self.lv.ptr(loc, 4)
        if sg is None:
            return ('', '', '')
        tables = self.object_names()
        return tuple(tables[t][k] if k < len(tables[t]) else '' for t, k in enumerate(self.un('3I', sg)))

    def persos(self):
        return [so.perso for so in self.walk(self.dynamic) if so.perso] if self.dynamic else []

    def sector_name(self, so):
        """Sector SuperObject -> its name (sector data +0x94, NUL-terminated, e.g. "sctciel"), or ''."""
        data = self.lv.ptr(so.loc, 4) if so.kind == 'sector' else None
        if data is None:
            return ''
        raw = data[0].data[data[1] + 0x94:data[1] + 0x94 + 0x40]
        return raw.split(b'\0')[0].decode('latin-1')

    def fog(self):
        """The level's fog: (near, far, (r, g, b)) of the visual environment most sectors use, or None when
        it is the engine default (near 20000: no visible fog). Sector data +4 = list of environment entries
        {ptr mechanics env, ptr ?, ptr visual env}; visual env = {u32, ptr, f32 near, far, f32 (third
        distance, unused here), f32 rgb}. north: black 80..120 (night), Totalski: light blue 200..400."""
        lv, un, count = self.lv, self.un, {}
        for so in self.walk():
            data = lv.ptr(so.loc, 4) if so.kind == 'sector' else None
            node = lv.ptr(data, 4) if data else None
            for _ in range(8):
                if node is None:
                    break
                env = lv.ptr(node)
                ve = lv.ptr(env, 8) if env else None
                if ve:
                    near, far = un('2f', ve, 8)
                    key = (near, far, un('3f', ve, 0x14))
                    count[key] = count.get(key, 0) + 1
                node = lv.ptr(node, 4)
        if not count:
            return None
        near, far, rgb = max(count, key=count.get)
        return (near, far, rgb) if near < 10000 and far > near else None

    def mark_sky(self):
        """Sky sectors are named "...ciel..." (sctciel, sct3ciel02, BigBoss "ciel"): so.sky marks their IPOs. Under the
        port's old lighting (clamp(R) / 128) their radiosity (sud0 -13 in set 0, Totalski 0) made them black, so that
        lighting gives them neutral light (the .ttlv flags their vertices); the original's formula (DECOMP.md "Vertex
        colour") uses their radiosity as it is: sud0's sky follows the day / night cycle (the user, in Wine)."""
        for sec in self.walk():
            if sec.kind != 'sector' or 'CIEL' not in self.sector_name(sec).upper():
                continue
            for so in self.walk(sec):
                if so.kind == 'ipo' and so.lods:
                    so.sky = True

    def mark_gates(self):
        """so.gated on the IPOs of this level's STORY_GATES sectors while GATES_OPEN: meshes() and collision() leave them
        out."""
        names = {n.upper() for n in STORY_GATES.get(self.lv.name.lower(), ())} if GATES_OPEN else set()
        for sec in self.walk() if names else ():
            if sec.kind == 'sector' and self.sector_name(sec).upper() in names:
                for so in self.walk(sec):
                    so.gated = True

    def surfaces(self):
        """Water surfaces: [(loc, Geometric, world 3x4)], each once (several sectors list the same
        one). Sector data +0x10 = {ptr head, ptr tail, u32 n} of nodes {ptr surface, ptr next, ...};
        surface = {ptr GeometricObject, Matrix (0x58, world), Matrix (copy), ...}. sud0: the rainbow
        river, the pools at the top and foot of the falls, two OO_MER01 sea quads."""
        if hasattr(self, '_surfaces'):
            return self._surfaces
        lv, out, seen = self.lv, [], set()
        sh = 4 if self.se else 0  # the SE sector's extra leading dword (sectors())
        for so in self.walk():
            data = lv.ptr(so.loc, 4) if so.kind == 'sector' else None
            node = lv.ptr(data, 0x10 + sh) if data else None
            n = self.un('I', data, 0x18 + sh)[0] if data else 0
            for _ in range(min(n, 64)):
                if node is None:
                    break
                srf = lv.ptr(node)
                geo = lv.ptr(srf) if srf else None
                if srf and geo and srf not in seen:
                    seen.add(srf)
                    out.append((srf, self.geometric(geo), self.matrix((srf[0], srf[1] + 4))))
                node = lv.ptr(node, 4)
        self._surfaces = out
        return out

    def engine_lists(self):
        """The engine's own perso lists, read from the level's .gpt (docs/ENGINE.md "The frame"): one stream read in
        GAM_Initeng_0040de70 (0x40e259) fills the globals 0x8c1714..0x8c175c, ending with three {head, tail, n} lists
        and the world perso:
          0x8c1720  the main character (n = 1; read again right after the block)
          0x8c172c  always awake: the main loop marks each of them every frame (0x428a8f, FUN_0043bce0), whatever
                    sector the main character is in: the camera, World, the cheat-code reader, HEG_Inventaire, ...
          0x8c1738  run first (n at 0x8c1740): GAM_004287b0 runs them before the dynamic world's walk (GAM_00428550),
                    when marked: the moving platforms, lifts, bridges, pushable crates
          0x8c1744  the world perso's SuperObject (World; the main loop hands it to 0x42ea30 every frame)
        Nodes of the last two are {SuperObject, next, prev, list} (the first list's are laid out otherwise). The block sits at a fixed place after the perso-in-fix records
        (gpt + 0x4db4 - 0x24 with 3 of them: all 21 levels). Returns (always [perso loc], first [perso loc], world
        perso loc or None); empty when a list's walk does not give its count (a layout this reader does not know).
        The Special Edition's .gpt (10732 bytes, the same places on its 11 levels; found 2026-12-11 by walking them: each
        node's perso is a level perso, each count is met) has two such lists: +0x2930 the cameras (StdCamer, then the
        level's own) and +0x2954 World, the cheat reader and some persos of the level, the last node the world perso (so
        World is on it twice on some levels). Both are read as always awake; it has no run-first list."""
        lv, g = self.lv, self.lv.gpt
        base = 4 + 0x60 * len(self.perso_in_fix) + 0x4c90 - 0x24
        out = []
        for k, o in ((1, 0x2930), (2, 0x2954)) if self.se else ((1, base + 12), (2, base + 24)):
            n, = self.un('I', (g, o + 8))
            node, locs = lv.ptr((g, o)), []
            while node and len(locs) <= n:
                so = lv.ptr(node)
                locs.append(lv.ptr(so, 4) if so else None)
                node = lv.ptr(node, 4)
            if len(locs) != n:
                self.warnings.append(f'engine list {k}: walked {len(locs)}, count {n}')
                return [], [], None
            out.append(locs)
        if self.se:
            return list(dict.fromkeys(out[0] + out[1])), [], out[1][-1]
        so = lv.ptr((g, base + 36))
        return out[0], out[1], lv.ptr(so, 4) if so else None

    def sectors(self):
        """The level's sectors as the exe uses them (docs/NOTES.md "Sectors"; .ttlv SECT): the father sector's children,
        in order, as [Sector]. Sector data (+0x94 name):
          +0x00 ptr GeometricObjectCollide: the sector's portals. Each type 1 element's +0 is the sector its faces lead
                into (not a game material); a perso moving from its last position to its new one through a face, from
                the face's front to its back, enters that sector (FUN_00451670, every frame from GAM_0042c810)
          +0x04 environments (env k: below k of the surfaces), +0x10 water surfaces (FUN_00451b90)
          +0x1C the characters in it (runtime), +0x28 / +0x34 lights
          +0x4C {head, tail, n} of {u16 draw, u16, ptr sector, ptr next}: the sectors drawn with it when the frame is
                drawn from it (FUN_00451d80, list mode 0 = 0x8c1765, reset at level init; +0x58 / +0x64: debug modes);
                draw > 0: its static geometry too (always so in the 21 levels), else only its characters and surfaces
          +0x58 {head, tail, n} of {ptr sector, ptr next}: the collision list (Sector.collide). A perso's sweeps
                (MEC_SweepPass_0043c830, from MEC_SweepZones_0043bff0 with its own sector) test the static geometry
                of its sector (FUN_0043c410), then of each sector on this list, and the characters of them all
                (FUN_0043c640); skies, foliage and waterfalls (sud0's chute01 / chute02) are on no list: never solid
          +0x64 {head, tail, n} of {ptr sector, ptr next}: the activity list (Sector.active). Each frame the main loop
                (0x428b1f) marks the characters of the main character's sector, then those of each sector on its +0x64
                list (GAM_00428490 -> GAM_00428400: std_game +0x19 := 1); only marked persos run their AI and
                mechanics (GAM_00428550 / GAM_004287b0), and GAM_00428070 clears the mark again
          +0x88 u8 virtual (sky, foliage, gates: FUN_00451240 never picks it), +0x89 u8 its IPOs not looked up
        Special Edition: a dword more at +0 (0 in every SE sector), so +0x00..+0x64 above sit 4 bytes later there
        (portals +0x04 ... activity +0x68); +0x88 and the name +0x94 stay (sh below).
        Sector.floors: the faces FUN_00451240 casts straight down at to find a point's sector (on level load, teleports):
        the portal object's and its direct IPO children's LOD 0 visual faces, those whose stored face normal faces the
        ray (front faces only: FUN_00460350); the nearest hit below the point wins. Story-gated IPOs are left out, as
        from the geometry. Sector.surfaces index self.surfaces(), whose z is the height FUN_0045d880 reads."""
        if hasattr(self, '_sectors'):
            return self._sectors
        lv, un = self.lv, self.un
        secs = [s for s in self.root.children if s.kind == 'sector'] if self.root else []
        index = {s.loc: i for i, s in enumerate(secs)}
        surface_index = {loc: k for k, (loc, _, _) in enumerate(self.surfaces())}
        out = []
        sh = 4 if self.se else 0  # the SE's extra leading dword (docstring)
        for so in secs:
            data = lv.ptr(so.loc, 4)
            sec = Sector(so, self.sector_name(so))
            out.append(sec)
            if data is None:
                continue
            raw = data[0].data
            sec.virtual, sec.no_child_lookup = raw[data[1] + 0x88], raw[data[1] + 0x89]
            if self.se:  # no such flags in the SE (+0x88 is a list count there): none virtual (workaround below)
                sec.virtual, sec.no_child_lookup = 0, 0
                sec.se_priority = un('I', data, 0x90)[0]
            node = lv.ptr(data, 0x4C + sh)
            while node is not None and len(sec.visible) < 4096:
                target = index.get(lv.ptr(node, 4))
                if target is not None:
                    sec.visible.append((target, un('H', node)[0]))
                node = lv.ptr(node, 8)
            for off, into in ((0x58, sec.collide), (0x64, sec.active)):
                node, seen = lv.ptr(data, off + sh), set()
                while node is not None and node not in seen and len(seen) < 4096:
                    seen.add(node)
                    target = index.get(lv.ptr(node))
                    if target is not None:
                        into.append(target)
                    node = lv.ptr(node, 4)
            # +0x70 {head, tail, n} of {ptr sector, u32 value, ptr next}: the sound list. The listener's micro hears an
            # object in another sector unless that sector is on the micro sector's list with value 0 (the type A / B
            # objects' callback 0x422860; docs/ENGINE.md "3D sound"). Retail only: where the SE's shifted layout puts it
            # is not read (its lists are left empty)
            node, seen = (lv.ptr(data, 0x70) if not self.se else None), set()
            while node is not None and node not in seen and len(seen) < 4096:
                seen.add(node)
                target = index.get(lv.ptr(node))
                if target is not None and un('i', node, 4)[0] == 0:
                    sec.sound_muted.append(target)
                node = lv.ptr(node, 8)
            # the Special Edition's +0x80 {head, tail, n} of {ptr sector, sound event, next, prev, list} (the pointers
            # point at an entry's sector): its sound events. When the main character goes from sector A into this one
            # (SCT_fn_vTestChangeSectorWithHistory's crossings, 0x426ff0 -> 0x427050), the events of the entries whose
            # sector is A or none are sent: the music and ambience themes (docs/SE.md "Music")
            node, seen = (lv.ptr(data, 0x80) if self.se else None), set()
            while node is not None and node not in seen and len(seen) < 256:
                seen.add(node)
                left = lv.ptr(node)
                sec.sound_events.append((index.get(left) if left else None, (node[0], node[1] + 4)))
                node = lv.ptr(node, 8)
            node = lv.ptr(data, 4 + sh)
            while node is not None and len(sec.envs) < 64:
                entry = lv.ptr(node)
                env = lv.ptr(entry) if entry else None
                sec.envs.append((un('f', env)[0], un('f', env, 0x14)[0], un('f', env, 0x10)[0], un('I', env, 0x28)[0])
                                if env else None)
                # the fog the frame gets when the camera is in this env (FUN_00451e80 -> FUN_00451c40): the visual
                # environment (entry +8) -> +4 {near, far, third, rgba}; none: fog off (FUN_004cf040)
                ve = lv.ptr(entry, 8) if entry else None
                fog = lv.ptr(ve, 4) if ve else None
                sec.fogs.append((*un('2f', fog), un('3f', fog, 0xc)) if fog else None)
                node = lv.ptr(node, 4)
            # the lights pushed when the frame is drawn from this sector (FUN_00452410): +0x34, then +0x28 (with the
            # draw flags' and the sector's 0x8000, set in normal play); {ptr light, ptr next} nodes
            # Special Edition: the same two lists under other rules (docs/SE.md "Lighting"): se_lights() below
            for off, into in ((0x34, sec.lights), (0x28, sec.char_lights if self.se else sec.lights)):
                node, seen = lv.ptr(data, off + sh), set()
                while node is not None and node not in seen and len(seen) < 100:
                    seen.add(node)
                    light = lv.ptr(node)
                    if light and (not self.se or un('I', light)[0]):  # the SE's off ones only served the radiosity tool
                        into.append(self.light(light))
                    node = lv.ptr(node, 4)
            node = lv.ptr(data, 0x10 + sh)
            while node is not None and len(sec.surfaces) < 64:
                srf = lv.ptr(node)
                if srf in surface_index:
                    sec.surfaces.append(surface_index[srf])
                node = lv.ptr(node, 4)
            portal = lv.ptr(data, sh)
            if portal:
                for v0, v1, v2, n, target in self.faces(portal, IDENTITY, collide=True):
                    sec.portals.append((index.get(target, 0xFFFF), v0, v1, v2, n))
                    if not sec.virtual and n[2] > 0:
                        sec.floors.append((v0, v1, v2, n))
            if sec.virtual or sec.no_child_lookup:
                continue
            for ch in so.children:
                if ch.kind != 'ipo' or getattr(ch, 'gated', False):
                    continue
                ipo = lv.ptr(ch.loc, 4)
                po = lv.ptr(ipo) if ipo else None
                vs = lv.ptr(po) if po else None
                objs = lv.ptr(vs, 12) if vs else None
                geo = lv.ptr(objs) if objs else None  # LOD 0 (GLIGLOU_004427d0(visual set, 0))
                if geo:
                    sec.floors += [(v0, v1, v2, n) for v0, v1, v2, n, _ in self.faces(geo, ch.world) if n[2] > 0]
        if self.se:
            # Workaround (port choice, docs/SE.md "Sectors"): the SE's sector lookup and collision rules are not read
            # yet. Its +0x88 is a list count, not the virtual flag, and its collide lists leave out sectors whose
            # floors Ed stands on (Totalski's sctdepartvirt*, Land's sctvsector*). So every sector may be a point's
            # sector, and each collides with every solid one: those on some collide list, or not a backdrop
            # (SE_BACKDROP: skies, Univers, sud0's waterfalls stay passable). Measured: 147-150 of 150 random floor
            # points per level find a sector that collides with them (was 47 on sud0: he fell through).
            solid = {i for sec in out for i in sec.collide} | \
                {i for i, sec in enumerate(out) if getattr(sec, 'se_priority', SE_BACKDROP) != SE_BACKDROP}
            for i, sec in enumerate(out):
                sec.collide = sorted(solid - {i})
            self.se_lights(out)
        self._sectors = out
        return out

    @staticmethod
    def se_lights(sectors):
        """Special Edition: its lighting rule (SCT_fn_vSendSectorWhereIAmToViewport) in the terms of retail's, which is
        "these lights, for the whole frame" per sector. A frame drawn from sector s first pushes the dynamic lights (data
        +0x38) of s and of every sector on its list, for all of the frame (FUN_0049a500): that is sec.lights, the union
        written out. Each drawn sector then pushes its own static lights (+0x2C) only *after* its static geometry
        (FUN_00499a70, FUN_00499db0: draw flag 0x8000, set in every level's .gpt), for its water surfaces and characters:
        sec.char_lights. Static geometry has them in its radiosity already. The exe caps the frame at 50 lights and
        would count a light two sectors list twice; here each once."""
        own = [list(sec.lights) for sec in sectors]
        for i, sec in enumerate(sectors):
            union = own[i] + [l for t, _ in sec.visible for l in own[t]]
            sec.lights = list(dict.fromkeys(union))[:50]

    def light(self, loc):
        """The index in self.lights of the light record at loc (read once)."""
        if loc not in self._light_index:
            un = self.un
            raw = loc[0].data[loc[1]:loc[1] + 0x100]
            m = un('12f', loc, 0x28)  # position, then the 3x3 rows
            self._light_index[loc] = len(self.lights)
            # the SE's record ends at +0xa4 (GLI_xCreateLight): no paint or alpha modes
            self.lights.append(Light(un('I', loc, 8)[0], un('I', loc)[0], 0 if self.se else raw[0xa6],
                                     0 if self.se else raw[0xa7], un('f', loc, 0x10)[0],
                                     un('f', loc, 0xc)[0], m[0:3], (m[5], m[8], m[11]), un('4f', loc, 0x94)))
        return self._light_index[loc]

    def faces(self, geo, world, collide=False):
        """A GeometricObject's (or, collide=True, a GeometricObjectCollide's) indexed-triangle elements as world-space
        faces [(v0, v1, v2, stored face normal, element +0)]: the normal through the cofactor matrix of world (the
        inverse transpose up to a positive factor), so its sign against any direction is the one the exe tests in the
        object's own axes. Other element types are counted in self.warnings."""
        lv, un = self.lv, self.un
        nv, = un('I', geo)
        ne, = un('I', geo, 0x14)
        pv = lv.ptr(geo, 4)
        verts = [mat_apply(world, un('3f', pv, 12 * i)) for i in range(nv)] if pv else []
        a = [world[0:3], world[4:7], world[8:11]]
        cof = [[a[(i + 1) % 3][(j + 1) % 3] * a[(i + 2) % 3][(j + 2) % 3] -
                a[(i + 1) % 3][(j + 2) % 3] * a[(i + 2) % 3][(j + 1) % 3] for j in range(3)] for i in range(3)]
        out = []
        for k, t in enumerate(un(f'{ne}H', lv.ptr(geo, 0x18)) if ne and lv.ptr(geo, 0x18) else ()):
            el = lv.ptr(lv.ptr(geo, 0x1C), 4 * k)
            if t == 3 and not collide:
                continue  # sprites: FUN_004611b0 tests element types 1, 2, 7, 8, 9 only
            if t != 1 or el is None:
                self.warnings.append(f'faces of {geo[1]:#x}: element type {t} skipped')
                continue
            nt, = un('H', el, 4)
            pt, pn, extra = lv.ptr(el, 8), lv.ptr(el, 0x10), lv.ptr(el, 0)
            for i in range(nt if pt and pn else 0):
                tri = un('3h', pt, 6 * i)
                if min(tri) < 0 or max(tri) >= nv:
                    continue
                n = un('3f', pn, 12 * i)
                n = tuple(cof[r][0] * n[0] + cof[r][1] * n[1] + cof[r][2] * n[2] for r in range(3))
                out.append((verts[tri[0]], verts[tri[1]], verts[tri[2]], n, extra))
        return out

    def static_sector(self, so):
        """The index (in sectors()) of the sector a static SuperObject belongs to, or None."""
        if not hasattr(self, '_static_sector'):
            self._static_sector = {}
            for i, s in enumerate(self.sectors()):
                for o in self.walk(s.so):
                    self._static_sector[o.loc] = i
        return self._static_sector.get(so.loc)

    def spawnables(self):
        """The engine's spawnable persos: templates the scripts instance at run time (META 11
        Action_ExecuteActionAndGenerateObject: Ed's bees; the guards' shots, explosions, impacts, generated pickups;
        GAM_Always_004259a0). The gpt list after num_always: {head, tail, n} of {next, prev, list, u32 count, ptr perso}.
        Perso objects (world: identity), in list order. The Special Edition's list is at the same place (2026-12-11: every
        perso its META 11 nodes instance is on it, on every level). Cached."""
        if getattr(self, '_spawnables', None) is not None:
            return self._spawnables
        out = []
        lv, un, g = self.lv, self.un, self.lv.gpt
        n, = un('I', (g, 0))
        node = lv.ptr((g, 4 + 0x60 * n + 20))
        seen = {p.loc for p in self.persos()}
        while node and len(out) < 64:
            loc = lv.ptr(node, 0x10)
            if loc and loc not in seen:
                seen.add(loc)
                out.append(self.read_perso(loc, IDENTITY))
            node = lv.ptr(node)
        self._spawnables = out
        return out

    def perso_ids(self):
        """{perso location: id} as the scripts' perso nodes hold them: level perso k + 1, then the spawnables after them."""
        if getattr(self, '_perso_ids', None) is None:
            ps = self.persos()
            ids = {p.loc: k + 1 for k, p in enumerate(ps)}
            for j, t in enumerate(self.spawnables()):
                ids[t.loc] = len(ps) + 1 + j
            self._perso_ids = ids
        return self._perso_ids

    def sound_rolloffs(self):
        """{perso id (perso_ids): (min, max)}: the persos with their own sound rolloff, perso +0x40 -> {i32 min, i32 max}
        in 16.16 (the type A objects' callback 0x42dad0 hands it to _SND_fn_ucDistanceToVolumeEx: full volume nearer
        than min, silent from 8 min, and no quieter than at max beyond max; max < min: no such floor). The others take
        the default rolloff (min 8, silent from 64). Retail only (the SE's perso layout is not read there)."""
        if self.se:
            return {}
        out = {}
        for loc, pid in self.perso_ids().items():
            r = self.lv.ptr(loc, 0x40)
            if r is not None:
                lo, hi = self.un('2i', r)
                out[pid] = (lo / 65536, hi / 65536)
        return out

    def sector_index(self, so_loc):
        """A sector SuperObject's index in sectors() (the .ttlv SECT's order; a script's type 27 node names one), or None."""
        if not hasattr(self, '_sector_index'):
            self._sector_index = {s.so.loc: i for i, s in enumerate(self.sectors())}
        return self._sector_index.get(so_loc)

    def perso_sector(self, perso_loc):
        """A perso's current sector in the snapshot (SectorInfo, perso +0x24: +4 the sector), as an index in sectors(),
        or None (fix persos: stale; some level persos have none)."""
        if not hasattr(self, '_sector_index'):
            self._sector_index = {s.so.loc: i for i, s in enumerate(self.sectors())}
        si = self.lv.ptr(perso_loc, 0x24) if perso_loc else None
        return self._sector_index.get(self.lv.ptr(si, 4)) if si else None

    def meshes(self, persos=True, t=None):
        """Yield (key, Geometric LOD 0, world 3x4) for static IPOs, water surfaces and (optionally)
        perso parts, posed at frame 0 or, given t, at t seconds into their animation."""
        for so in self.walk():
            if so.lods and not getattr(so, 'gated', False):
                yield so, so.lods[0], so.world
        for loc, geo, m in self.surfaces():
            yield ('surface', loc), geo, m
        if persos and self.dynamic:
            for so in self.walk(self.dynamic):
                for i, (geo, m) in enumerate((so.perso.parts if t is None else so.perso.at(t)) if so.perso else ()):
                    yield (so, i), geo, m

    def walk(self, so=None):
        so = so or self.root
        yield so
        for c in so.children:
            yield from self.walk(c)
