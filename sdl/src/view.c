#include "view.h"
#include <stddef.h>
#include "menu.h"
#include "util.h"

static char skin_id[16]; /* view_set_skin: Ed's skin for the levels loaded from now on */

/* Must match the Uniforms block in shaders/level_common.glsl (std140). */
typedef struct gpu_uniforms {
    float view_projection[16];
    float light_direction[3];
    float ambient;
    float time;
    float baked_scale;   /* vertex colour (0..1) -> light factor: 255/128, see level.RADIOSITY_ONE */
    uint32_t light_set;  /* baked set shown (light persos, number keys); falls back to set 0 per vertex */
    float gamma;         /* display gamma (- / = keys), 1 = unchanged */
    float fog[4];        /* near, far, enabled, strength (0..1: fading with a sector change) */
    float fog_color[4];
    float eye[4];
    float cam_right[4];  /* camera axes, for billboards */
    float cam_up[4];
    uint32_t light_next; /* the set a change blends towards */
    float light_blend;   /* 0..1 */
    uint32_t lighting;   /* tc_view_lighting: 0 the original's formula, 1 the port's earlier look */
    float pad;
    float ambient_light[4]; /* the ambient lights' sum (G) */
    float sky_light[4];  /* the sky's light (day / night), for the water's sheen; w: tc_view_frame.special_water */
} gpu_uniforms;
_Static_assert(offsetof(gpu_uniforms, light_direction) == 64, "std140: vec3 at 64");
_Static_assert(offsetof(gpu_uniforms, ambient) == 76, "std140: float packs after the vec3");
_Static_assert(offsetof(gpu_uniforms, fog) == 96, "std140: vec4 at 96");
_Static_assert(offsetof(gpu_uniforms, light_next) == 176, "std140: uint after the last vec4");
_Static_assert(offsetof(gpu_uniforms, ambient_light) == 192, "std140: vec4 at 192");
_Static_assert(sizeof(gpu_uniforms) == 224, "gpu_uniforms must match shaders/level_common.glsl");

/* Must match the DrawParams block in shaders/level.vert (std140, padded to 16). */
typedef struct gpu_draw_params {
    float model[16];
    float scroll[2];
    uint32_t billboard;  /* TC_FLAG_BILLBOARD sprite quads */
    uint32_t pad;
    float ambient[4];    /* the material's (tc_view_draw) */
    float diffuse[4];
    float water[4];      /* x: the water plane, y: 1 under the water effect (tc_view_draw.underwater); z, w: light_first, light_extra */
} gpu_draw_params;
_Static_assert(offsetof(gpu_draw_params, ambient) == 80, "std140: vec4 at 80");
_Static_assert(sizeof(gpu_draw_params) == 128, "gpu_draw_params must match shaders/level.vert");

/* Must match the Lights block in shaders/level.vert (std140): the frame's lights as tc_view_light (3 x vec4 each). */
typedef struct gpu_lights {
    uint32_t count, pad[3];
    tc_view_light light[TC_VIEW_MAX_LIGHTS];
} gpu_lights;
_Static_assert(offsetof(gpu_lights, light) == 16 && sizeof(tc_view_light) == 48, "gpu_lights must match shaders/level.vert");

/* The Flags block in shaders/level.frag. */
typedef struct gpu_flags { uint32_t flags, coverage, pad[2]; } gpu_flags;

/* ---- loading ---- */

/* Every mesh of the viewer's table concatenated into one vertex and one index array. */
typedef struct mesh_builder {
    tc_vertex *vertices;
    Uint32 vertex_count, vertex_cap;
    Uint32 *indices;
    Uint32 index_count, index_cap;
} mesh_builder;

static bool grow(void **p, Uint32 *cap, Uint32 need, size_t elem) {
    if (need <= *cap) return true;
    Uint32 c = *cap ? *cap : 4096;
    while (c < need) c *= 2;
    void *n = SDL_realloc(*p, (size_t)c * elem);
    if (!n) return false;
    *p = n;
    *cap = c;
    return true;
}

/* Empty meshes (and ones that don't fit in memory) stay at index_count 0. */
static void add_mesh(mesh_builder *b, const tc_mesh *m, view_mesh *out) {
    SDL_zerop(out);
    if (m->index_count == 0 || m->vertex_count == 0 || !m->vertices || !m->indices) return;
    if (!grow((void **)&b->vertices, &b->vertex_cap, b->vertex_count + m->vertex_count, sizeof(tc_vertex)) ||
        !grow((void **)&b->indices, &b->index_cap, b->index_count + m->index_count, sizeof(Uint32)))
        return;
    SDL_memcpy(b->vertices + b->vertex_count, m->vertices, m->vertex_count * sizeof(tc_vertex));
    SDL_memcpy(b->indices + b->index_count, m->indices, m->index_count * sizeof(Uint32));
    out->first_index = b->index_count;
    out->index_count = m->index_count;
    out->vertex_offset = (Sint32)b->vertex_count;
    b->vertex_count += m->vertex_count;
    b->index_count += m->index_count;
}

bool view_load(view *v, gpu *g, const char *ttlv_path, const tc_viewer_carry *carry, tc_recorder *recorder, uint32_t seed,
               char *err, size_t err_size) {
    SDL_zerop(v);
    v->g = g;
    if (!tv_level_load(&v->level, ttlv_path, err, err_size)) return false;
    const tc_level *r = &v->level.raw;

    /* Ed's AI from the .ttai next to the .ttlv (none is fine: the simple controller then). */
    char *ai_path = path_with_ext(ttlv_path, ".ttai");
    size_t ai_size = 0;
    void *ai = ai_path ? SDL_LoadFile(ai_path, &ai_size) : NULL;
    tc_viewer_desc desc = {r, ai, ai_size, v->level.name, carry, seed ? seed : (Uint32)SDL_GetTicksNS() | 1, recorder};
    tc_result vr = tc_viewer_init(&v->viewer, &desc);
    if (ai && v->viewer.ai_result != TC_OK) SDL_Log("%s: %s", ai_path, tc_result_string(v->viewer.ai_result));
    SDL_free(ai);
    SDL_free(ai_path);
    if (vr != TC_OK) {
        SDL_snprintf(err, err_size, "%s", tc_result_string(vr));
        view_free(v);
        return false;
    }
    v->has_viewer = true;
    tc_viewer_set_course_record(&v->viewer, course_record_read(v->level.name));

    /* The debug menu's survey, from the levels' folder (tools/ttre/progress.py; none is fine: the menu says so). */
    char *survey_path = path_join(v->level.folder, "progress.ttpg");
    size_t survey_size = 0;
    void *survey = survey_path ? SDL_LoadFile(survey_path, &survey_size) : NULL;
    if (survey) {
        tc_result sr = tc_viewer_set_survey(&v->viewer, survey, survey_size);
        if (sr != TC_OK) SDL_Log("%s: %s", survey_path, tc_result_string(sr));
    }
    SDL_free(survey);
    SDL_free(survey_path);

    /* The game's HUD: its texts, fonts and atlas, from the levels' folder (tools/ttre/hud.py; none: no HUD). */
    char *hud_path = path_join(v->level.folder, "hud.tthd");
    size_t hud_size = 0;
    void *hud = hud_path ? SDL_LoadFile(hud_path, &hud_size) : NULL;
    if (!hud) {  /* the Special Edition's levels (out/se/ttlv) have none of their own: the retail one (out/ttlv) */
        SDL_free(hud_path);
        hud_path = path_join(v->level.folder, "../../ttlv/hud.tthd");
        hud = hud_path ? SDL_LoadFile(hud_path, &hud_size) : NULL;
    }
    if (hud) {
        tc_result hr = tc_viewer_set_hud(&v->viewer, hud, hud_size);
        if (hr != TC_OK) SDL_Log("%s: %s", hud_path, tc_result_string(hr));
    }
    SDL_free(hud);
    SDL_free(hud_path);

    gpu_upload up;
    if (!gpu_upload_begin(g, &up)) {
        SDL_snprintf(err, err_size, "GPU upload: %s", SDL_GetError());
        view_free(v);
        return false;
    }
    if (r->lightmap_atlas) {
        char *path = path_join(v->level.folder, r->lightmap_atlas);
        v->lightmap = gpu_upload_png(g, &up, path, false, NULL, NULL);
        if (!v->lightmap) SDL_Log("lightmap %s: %s", path, SDL_GetError());
        SDL_free(path);
    }
    /* Shaders always bind the lightmap slot; only lightmapped vertices sample it. */
    if (!v->lightmap) v->lightmap = g->white;

    v->texture_count = r->texture_count;
    v->textures = SDL_calloc(SDL_max(1u, r->texture_count), sizeof *v->textures);
    for (uint32_t i = 0; v->textures && i < r->texture_count; i++) {
        char skinned[512];
        if (tc_skin_texture_path(r->textures[i], skin_id, skinned, sizeof skinned)) { /* the skin's, when it has it */
            char *path = path_join(v->level.folder, skinned);
            SDL_PathInfo info;
            if (path && SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE)
                v->textures[i] = gpu_upload_png(g, &up, path, true, NULL, NULL);
            SDL_free(path);
            if (v->textures[i]) continue;
        }
        char *path = path_join(v->level.folder, r->textures[i]);
        v->textures[i] = gpu_upload_png(g, &up, path, true, NULL, NULL);
        if (!v->textures[i] && ++v->missing_textures <= 5) SDL_Log("texture %s: %s", path, SDL_GetError());
        SDL_free(path);
    }
    if (v->missing_textures > 5) SDL_Log("... %u textures missing in all", v->missing_textures);

    /* The screen transitions' masks and logos (Textures/Effects), relative to the level folder as the textures. */
    v->effect_count = tc_viewer_effect_count(&v->viewer);
    v->effects = SDL_calloc(SDL_max(1u, v->effect_count), sizeof *v->effects);
    for (uint32_t i = 0; v->effects && i < v->effect_count; i++) {
        char *path = path_join(v->level.folder, tc_viewer_effect_texture(&v->viewer, i));
        v->effects[i] = gpu_upload_png(g, &up, path, false, NULL, NULL);
        if (!v->effects[i]) SDL_Log("effect %s: %s", path, SDL_GetError());
        SDL_free(path);
    }

    mesh_builder b;
    SDL_zero(b);
    uint32_t mesh_count = tc_viewer_mesh_count(&v->viewer);
    v->meshes = SDL_calloc(SDL_max(1u, mesh_count), sizeof *v->meshes);
    for (uint32_t i = 0; v->meshes && i < mesh_count; i++) add_mesh(&b, tc_viewer_mesh(&v->viewer, i), &v->meshes[i]);

    v->vertices = gpu_upload_buffer(g, &up, SDL_GPU_BUFFERUSAGE_VERTEX, b.vertices, b.vertex_count * sizeof(tc_vertex));
    v->indices = gpu_upload_buffer(g, &up, SDL_GPU_BUFFERUSAGE_INDEX, b.indices, b.index_count * sizeof(Uint32));
    bool uploaded = gpu_upload_end(g, &up);
    SDL_free(b.vertices);
    SDL_free(b.indices);
    if (!uploaded || !v->meshes || (b.index_count > 0 && (!v->vertices || !v->indices))) {
        SDL_snprintf(err, err_size, "GPU upload: %s", SDL_GetError());
        view_free(v);
        return false;
    }
    return true;
}

void view_free(view *v) {
    if (v->g) {
        SDL_GPUDevice *d = v->g->device;
        for (uint32_t i = 0; v->textures && i < v->texture_count; i++)
            if (v->textures[i]) SDL_ReleaseGPUTexture(d, v->textures[i]);
        for (uint32_t i = 0; v->effects && i < v->effect_count; i++)
            if (v->effects[i]) SDL_ReleaseGPUTexture(d, v->effects[i]);
        if (v->lightmap && v->lightmap != v->g->white) SDL_ReleaseGPUTexture(d, v->lightmap);
        if (v->vertices) SDL_ReleaseGPUBuffer(d, v->vertices);
        if (v->indices) SDL_ReleaseGPUBuffer(d, v->indices);
    }
    SDL_free(v->textures);
    SDL_free(v->effects);
    SDL_free(v->meshes);
    if (v->has_viewer) tc_viewer_free(&v->viewer);
    tv_level_free(&v->level);
    SDL_zerop(v);
}

/* ---- drawing ---- */

static void vec4(float out[4], tc_vec3 v, float w) { out[0] = v.x; out[1] = v.y; out[2] = v.z; out[3] = w; }

typedef struct draw_ctx {
    view *v;
    SDL_GPUCommandBuffer *cmd;
    SDL_GPURenderPass *pass;
    SDL_GPUGraphicsPipeline *bound;
} draw_ctx;

static void bind(draw_ctx *c, SDL_GPUGraphicsPipeline *p) {
    if (c->bound == p) return;
    SDL_BindGPUGraphicsPipeline(c->pass, p);
    c->bound = p;
}

static void draw_mesh(draw_ctx *c, const tc_view_draw *d) {
    view *v = c->v;
    gpu *g = v->g;
    const view_mesh *m = &v->meshes[d->mesh];
    /* d's index range: all of the mesh, or the shown sectors' part of a static (tc_view_draw) */
    if (m->index_count == 0 || d->index_count == 0 || d->first_index + d->index_count > m->index_count) return;
    const tc_surface *s = &tc_viewer_mesh(&v->viewer, d->mesh)->surface;
    bool transparent = (d->flags & TC_FLAG_TRANSPARENT) != 0 || d->alpha < 1; /* a perso's fade: blended */
    bool added = (d->flags & TC_FLAG_ADDITIVE) != 0;
    SDL_GPUTexture *tex = d->texture >= 0 && v->textures ? v->textures[d->texture] : NULL;
    /* one-sided materials: back faces culled (front counter-clockwise; a mirroring matrix reverses it) */
    SDL_GPUGraphicsPipeline *const *culled = (d->flags & TC_FLAG_ONE_SIDED) ? g->culled[(d->flags & TC_FLAG_MIRRORED) ? 1 : 0] : NULL;
    if (tex) {
        SDL_GPUGraphicsPipeline *p = culled ? culled[added ? 4 : transparent ? 2 : 0] : NULL;
        bind(c, p ? p : added ? g->textured_added : transparent ? g->textured_blended : g->textured);
        int wrap = (d->flags & TC_FLAG_WRAP_U ? 1 : 0) | (d->flags & TC_FLAG_WRAP_V ? 2 : 0);
        SDL_GPUTextureSamplerBinding samplers[2] = {{tex, g->level_samplers[wrap]}, {v->lightmap, g->clamp_sampler}};
        SDL_BindGPUFragmentSamplers(c->pass, 0, samplers, 2);
        gpu_flags f = {d->flags, !transparent && g->msaa > 1, {0, 0}};  /* coverage: as the textured pipeline */
        SDL_PushGPUFragmentUniformData(c->cmd, 1, &f, sizeof f);
    } else {
        SDL_GPUGraphicsPipeline *p = culled ? culled[transparent ? 3 : 1] : NULL;
        bind(c, p ? p : transparent ? g->flat_no_depth_write : g->flat);
        SDL_GPUTextureSamplerBinding lightmap = {v->lightmap, g->clamp_sampler};
        SDL_BindGPUFragmentSamplers(c->pass, 0, &lightmap, 1);
    }
    gpu_draw_params params;
    SDL_memcpy(params.model, d->model.m, sizeof params.model);
    params.scroll[0] = s->scroll[0];
    params.scroll[1] = s->scroll[1];
    params.billboard = (d->flags & TC_FLAG_BILLBOARD) ? 1 : 0;
    params.pad = 0;
    vec4(params.ambient, tc_v3(d->ambient[0], d->ambient[1], d->ambient[2]), d->alpha);
    vec4(params.diffuse, tc_v3(d->diffuse[0], d->diffuse[1], d->diffuse[2]), 0);
    vec4(params.water, tc_v3(d->water_z, d->underwater ? 1.0f : 0.0f, (float)d->light_first), (float)d->light_extra);
    SDL_PushGPUVertexUniformData(c->cmd, 1, &params, sizeof params);
    SDL_DrawGPUIndexedPrimitives(c->pass, d->index_count, 1, m->first_index + d->first_index, m->vertex_offset, 0);
}

void view_set_skin(const char *skin) { SDL_strlcpy(skin_id, skin ? skin : "", sizeof skin_id); }

static bool occlusion_on = true;
static uint32_t last_draws, last_triangles;

void view_set_occlusion(bool on) { occlusion_on = on; }
bool view_occlusion(void) { return occlusion_on; }

void view_draw_stats(const view *v, uint32_t *draws, uint32_t *triangles, uint32_t *hidden_draws, uint32_t *hidden_cells) {
    *draws = last_draws;
    *triangles = last_triangles;
    *hidden_draws = v->has_viewer ? v->viewer.occluded_count : 0;
    *hidden_cells = v->has_viewer ? v->viewer.occluded_cells : 0;
}

void view_draw_frame(view *v, gpu_frame *f) {
    tc_view_frame fr;
    tc_viewer_frame(&v->viewer, (float)f->width / (float)SDL_max(f->height, 1u), &fr);
    SDL_FColor clear = {fr.clear_color[0], fr.clear_color[1], fr.clear_color[2], 1};
    /* the particles' vertices go up before the 3D pass (a copy pass can't run inside it) */
    const tc_particle_vertex *pv;
    const tc_particle_batch *pb;
    uint32_t pv_count = 0;
    uint32_t pb_count = tc_viewer_particles(&v->viewer, &pv, &pv_count, &pb);
    if (pb_count && !gpu_particles_upload(v->g, f, pv, pv_count * (Uint32)sizeof *pv)) pb_count = 0;
    SDL_GPURenderPass *pass = gpu_pass_3d(v->g, f, clear);
    if (!pass) return;
    if (!v->vertices || !v->indices) { gpu_pass_3d_end(v->g, f, pass); return; }

    gpu_uniforms u;
    SDL_zero(u);
    SDL_memcpy(u.view_projection, fr.view_projection.m, sizeof u.view_projection);
    u.light_direction[0] = fr.light_direction.x;
    u.light_direction[1] = fr.light_direction.y;
    u.light_direction[2] = fr.light_direction.z;
    u.ambient = fr.ambient;
    u.time = fr.time;
    u.baked_scale = fr.baked_scale;
    u.light_set = fr.light_set;
    u.light_next = fr.light_next;
    u.light_blend = fr.light_blend;
    u.gamma = fr.gamma;
    u.fog[0] = fr.fog_near;
    u.fog[1] = fr.fog_far;
    u.fog[2] = fr.fog_on ? 1 : 0;
    u.fog[3] = fr.fog_strength;
    vec4(u.fog_color, tc_v3(fr.fog_color[0], fr.fog_color[1], fr.fog_color[2]), 0);
    vec4(u.eye, fr.eye, 0);
    vec4(u.cam_right, fr.cam_right, 0);
    vec4(u.cam_up, fr.cam_up, 0);
    u.lighting = fr.lighting;
    vec4(u.ambient_light, tc_v3(fr.ambient_light[0], fr.ambient_light[1], fr.ambient_light[2]), 0);
    vec4(u.sky_light, tc_v3(fr.sky_light[0], fr.sky_light[1], fr.sky_light[2]), fr.special_water ? 1.0f : 0.0f);
    static gpu_lights lights; /* 2.3 KB: off the stack */
    SDL_zero(lights);
    lights.count = fr.light_count;
    SDL_memcpy(lights.light, fr.lights, sizeof lights.light);
    SDL_PushGPUVertexUniformData(f->cmd, 0, &u, sizeof u);
    SDL_PushGPUFragmentUniformData(f->cmd, 0, &u, sizeof u);
    SDL_PushGPUVertexUniformData(f->cmd, 2, &lights, sizeof lights);

    SDL_GPUBufferBinding vb = {v->vertices, 0}, ib = {v->indices, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
    SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);

    /* Opaque draws, Ed's shadow on them, then the transparent ones (their pipelines don't write depth): water drawn
     * over shallow ground stays on top of the shadow. */
    draw_ctx c = {v, f->cmd, pass, NULL};
    uint32_t count, opaque;
    /* the window's shape: levels without sectors leave out what the camera can't see (tc_viewer_set_aspect) */
    tc_viewer_set_aspect(&v->viewer, (float)f->width / (float)SDL_max(f->height, 1u));
    tc_viewer_set_occlusion(&v->viewer, occlusion_on); /* and what is in view but hidden behind solid statics (F5) */
    const tc_view_draw *draws = tc_viewer_draws(&v->viewer, &count, &opaque);
    last_draws = count;
    last_triangles = 0;
    for (uint32_t i = 0; i < count; i++) last_triangles += draws[i].index_count / 3;
    for (uint32_t i = 0; i < opaque; i++) draw_mesh(&c, &draws[i]);
    tc_view_shadow sh;
    if (tc_viewer_shadow(&v->viewer, &sh)) {
        gpu_shadow s = {{0}, {sh.position.x, sh.position.y, sh.position.z}, sh.radius, {sh.normal.x, sh.normal.y, sh.normal.z},
                        sh.inner, sh.alpha, fr.fog_near, fr.fog_far, fr.fog_on, {fr.eye.x, fr.eye.y, fr.eye.z}};
        SDL_memcpy(s.view_projection, fr.view_projection.m, sizeof s.view_projection);
        gpu_draw_shadow(v->g, f, pass, &s);
        /* the shadow bound its own pipeline and replaced the frame's uniforms: the level's again for the rest */
        c.bound = NULL;
        SDL_PushGPUVertexUniformData(f->cmd, 0, &u, sizeof u);
        SDL_PushGPUFragmentUniformData(f->cmd, 0, &u, sizeof u);
        SDL_PushGPUVertexUniformData(f->cmd, 2, &lights, sizeof lights);
        SDL_BindGPUVertexBuffers(pass, 0, &vb, 1);
        SDL_BindGPUIndexBuffer(pass, &ib, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    }
    for (uint32_t i = opaque; i < count; i++) draw_mesh(&c, &draws[i]);
    if (pb_count) { /* Totalski's snow, Land's rain ... (tc_viewer_particles), over the transparent draws */
        gpu_particle_params pp;
        SDL_zero(pp);
        SDL_memcpy(pp.view_projection, fr.view_projection.m, sizeof pp.view_projection);
        pp.fog[0] = fr.fog_near, pp.fog[1] = fr.fog_far, pp.fog[2] = fr.fog_on ? 1.0f : 0.0f, pp.fog[3] = fr.fog_strength;
        vec4(pp.fog_color, tc_v3(fr.fog_color[0], fr.fog_color[1], fr.fog_color[2]), 0);
        vec4(pp.eye, fr.eye, 0);
        vec4(pp.forward, tc_v3_cross(fr.cam_up, fr.cam_right), 0);
        pp.misc[0] = fr.gamma;
        for (uint32_t i = 0; i < pb_count; i++) {
            SDL_GPUTexture *tex = pb[i].texture >= 0 && (uint32_t)pb[i].texture < v->texture_count ? v->textures[pb[i].texture] : NULL;
            pp.misc[1] = tex ? 1.0f : 0.0f;
            pp.misc[2] = pb[i].additive ? 1.0f : 0.0f;
            gpu_draw_particles(v->g, f, pass, &pp, tex, pb[i].additive != 0, pb[i].first, pb[i].count);
        }
    }
    gpu_pass_3d_end(v->g, f, pass);
}

/* The gunsight in first person (tc_viewer_crosshair): the texture's own colours (overlay mode 3). */
bool view_draw_crosshair(view *v, gpu_frame *f, SDL_GPURenderPass *pass) {
    tc_view_overlay o;
    if (!tc_viewer_crosshair(&v->viewer, f->height ? (float)f->width / (float)f->height : 1, &o)) return false;
    SDL_GPUTexture *tex = v->effects && o.texture >= 0 && (uint32_t)o.texture < v->effect_count ? v->effects[o.texture] : NULL;
    if (!tex) return false;
    if (pass) gpu_overlay(v->g, f, pass, tex, o.corners, o.uv, 3, 0);
    return true;
}

void view_draw_overlay(view *v, gpu_frame *f, SDL_GPURenderPass *pass, const tc_view_overlay *o) {
    int mode;
    switch (o->kind) {
    case TC_VO_MASK: mode = 0; break;
    case TC_VO_LOGO: mode = 1; break;
    case TC_VO_BLACK: case TC_VO_LOADING: case TC_VO_PICTURE: mode = 2; break;
    default: return;
    }
    SDL_GPUTexture *tex = v->effects && o->texture >= 0 && (uint32_t)o->texture < v->effect_count ? v->effects[o->texture] : NULL;
    if (!tex) mode = 2;  /* a missing effect texture: plain black, as Renderer.swift */
    bool logo = mode == 1;
    gpu_overlay(v->g, f, pass, tex, logo ? o->corners : NULL, logo ? o->uv : NULL, mode, o->threshold);
}
