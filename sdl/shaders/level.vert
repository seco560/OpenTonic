#version 450
#extension GL_GOOGLE_include_directive : require
// Port of level_vertex in Sources/OpenTonic/Shaders.metal.
#define UNIFORM_SET 1
#include "level_common.glsl"

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inColor;   // rgba8 normalised: baked radiosity set 0; a = 0: none (persos), ~0.5: a sky's
layout(location = 4) in vec4 inColor1;  // alternative baked sets (day/night variants); a = 0: absent
layout(location = 5) in vec4 inColor2;
layout(location = 6) in vec2 inUV2;     // lightmap atlas coordinates (.ttlv LMAP); -1 = no lightmap
layout(location = 7) in vec3 inCentre;  // the object's bounding-sphere centre (model space): what lights are culled by

// Must match struct gpu_draw_params in src/renderer.c.
layout(std140, set = 1, binding = 1) uniform DrawParams {
    mat4 model;            // object -> world (identity for static meshes; perso world * channel)
    vec2 scroll;           // UV per second (material scrolling)
    uint billboard;        // 1: sprite quad (TC_FLAG_BILLBOARD), expanded towards the camera
    vec4 ambient;          // rgb: the material's ambient; w: the draw's alpha (tc_view_draw.alpha)
    vec4 diffuse;          // rgb: the material's diffuse
    vec4 water;            // x: the water plane's height, y: 1 drawn under the water effect (tc_view_draw.underwater);
                           // z, w: this draw's own lights, after the frame's (tc_view_draw.light_first, light_extra)
} d;

// The frame's lights (tc_view_light; struct gpu_lights in src/view.c): spherical and parallel, world space.
struct Light {
    vec4 position;         // xyz; w: 2 spherical, 1 parallel
    vec4 direction;        // parallel: xyz the way it shines; w: near
    vec4 color;            // rgb (x its fade); w: far
};
layout(std140, set = 1, binding = 2) uniform Lights {
    uint count;
    Light light[48];       // TC_VIEW_MAX_LIGHTS
} lights;

layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec2 vUV;
layout(location = 2) out vec4 vColor;
layout(location = 3) out vec3 vWorld;   // world position, for fog
layout(location = 4) out vec2 vUV2;     // lightmap atlas coordinates; x < 0: none
layout(location = 5) out float vAlpha;  // the draw's alpha (d.ambient.w = tc_view_draw.alpha: a perso's fade)
layout(location = 6) out float vWaterDepth;  // under the water effect: how far below the plane, before the lift; else 0

// A baked set's colour; objects without that set keep set 0.
vec4 baked(uint s) {
    vec4 c = s == 1u ? inColor1 : s == 2u ? inColor2 : inColor;
    return c.a > 0.25 ? c : inColor;
}

// The original's vertex light (game_light in Shaders.metal; docs/DECOMP.md "Vertex colour"): the baked radiosity (none
// on persos) plus the frame's lights, through the material: min(1, (acc x diffuse + ambient + G x diffuse) x 512 / 255).
// Under the water effect: + the default tint by depth (GLIGLOU_00442ce0; Shaders.metal game_light); the Special
// Edition's (u.skyLight.w): x a tint instead (GLI_vFogWaterPlaneEffect), and 510 for 512.
vec3 game_light(vec4 bakedColor, vec3 world, vec3 n, vec3 centre) {
    // stored (R + 256) / 2 per channel (tc_level.h TC_RADIOSITY): R / 256, signed, as the exe adds it
    vec3 acc = bakedColor.a > 0.25 ? bakedColor.rgb * (510.0 / 256.0) - 1.0 : vec3(0.0);
    bool special = u.skyLight.w > 0.5;
    if (d.water.y > 0.5 && !special) acc += vec3(-0.6, -0.3, -0.4) * clamp((d.water.x - world.z) / 7.0, 0.0, 1.0);
    uint own = lights.count, first = uint(d.water.z), total = own + uint(d.water.w);  // the frame's, then this draw's
    for (uint i = 0u; i < min(total, 48u); i++) {
        uint k = i < own ? i : i + first;
        if (k >= 48u) break;
        Light l = lights.light[k];
        if (l.position.w < 1.5) {  // parallel
            acc += l.color.rgb * max(0.0, -dot(n, l.direction.xyz));
            continue;
        }
        float far2 = l.color.w * l.color.w, near2 = l.direction.w * l.direction.w;
        vec3 c = centre - l.position.xyz;
        if (dot(c, c) > far2) continue;  // the object's centre beyond far: not lit by it (GLIGLOU_00443940)
        vec3 dv = world - l.position.xyz;
        float d2 = dot(dv, dv);
        if (d2 >= far2) continue;
        if (d2 <= 0.0) { acc += l.color.rgb; continue; }
        float nl = -dot(dv, n) * inversesqrt(d2);
        if (nl <= 0.0) continue;
        acc += l.color.rgb * (d2 < near2 ? nl : nl * (far2 - d2) / (far2 - near2));
    }
    if (d.water.y > 0.5 && special) acc *= mix(vec3(1.0), vec3(0.3, 0.8, 0.2), clamp((d.water.x - world.z) / 2.0, 0.0, 1.0));
    vec3 add = d.ambient.rgb + u.ambientLight.rgb * d.diffuse.rgb;
    return clamp((acc * d.diffuse.rgb + add) * ((special ? 510.0 : 512.0) / 255.0), 0.0, 1.0);
}

// The water effect's wobble (GLIGLOU_00442ae0; underwater_wobble in Shaders.metal), in 640 x 480 pixels. The Special
// Edition's (GLI_v2DWaterPlaneEffect): 2 past 1 deep at once, on a table of half a sine.
vec4 underwater_wobble(vec4 clip, float depth, float eyeDepth) {
    bool special = u.skyLight.w > 0.5;
    float amp = special ? ((eyeDepth < 0.0 ? depth > 1.0 : depth < -1.0) ? 2.0 : 0.0)
              : eyeDepth < 0.0 ? (depth > 5.0 ? 1.4 : 0.0) : (depth >= 0.0 ? 0.0 : 1.4 * clamp(-depth / 5.0, 0.0, 1.0));
    if (amp <= 0.0 || clip.w <= 0.25) return clip;
    vec2 px = (clip.xy / clip.w * vec2(0.5, -0.5) + 0.5) * vec2(640.0, 480.0);
    float frame = floor(u.time * 60.0), k = 6.28318531 / 64.0;
    vec2 phase = vec2(floor(px.x + 0.5), floor(px.y + 0.5) + 16.0) + frame;
    px += 2.0 * (special ? sin(mod(phase, 64.0) * (k * 0.5)) : cos(phase * k)) * amp;
    clip.xy = ((px / vec2(640.0, 480.0) - 0.5) / vec2(0.5, -0.5)) * clip.w;
    return clip;
}

void main() {
    vec4 world = d.model * vec4(inPosition, 1.0);
    vNormal = (d.model * vec4(inNormal, 0.0)).xyz;  // shade() renormalises
    if (d.billboard != 0u) {  // centre + corner offset in the camera plane; unlit (zero normal = full light)
        // sized by the model's scale: a perso's sprites shrink and grow with their channel (the Bonus's pickup)
        float s = length(d.model[0].xyz);
        world.xyz += (u.camRight.xyz * inNormal.x + u.camUp.xyz * inNormal.y) * s;
        vNormal = vec3(0.0);
    }
    // The water effect's lift (GLIGLOU_00442da0; Shaders.metal level_vertex): only with the camera not below the water;
    // tint and wobble keep the real depth.
    vec3 real = world.xyz;
    bool water = d.water.y > 0.5 && d.billboard == 0u;
    float eyeDepth = u.eye.z - d.water.x;
    if (water && eyeDepth >= 0.0) world.z += (u.skyLight.w > 0.5 ? 0.6 : 0.7) * max(0.0, d.water.x - world.z);
    gl_Position = u.viewProjection * world;
    vWorld = world.xyz;
    vUV2 = inUV2;
    vAlpha = d.ambient.w;
    vUV = inUV + fract(d.scroll * u.time);             // textures repeat, so wrap to keep precision
    vColor = mix(baked(u.lightSet), baked(u.lightNext), u.lightBlend);  // a change between sets: their lerp
    vWaterDepth = water ? max(0.0, d.water.x - real.z) : 0.0;
    if (u.lighting == 0u) {  // the vertex's light itself (alpha 1); sprites unlit
        vec3 n = length(vNormal) > 0.0 ? normalize(vNormal) : vec3(0.0);
        vColor = d.billboard != 0u ? vec4(1.0)
               : vec4(game_light(vColor, real, n, (d.model * vec4(inCentre, 1.0)).xyz), 1.0);
    }
    // the water effect is the driver's, not the lighting's: under either option (before 2026-12-19 only the original's)
    if (water) gl_Position = underwater_wobble(gl_Position, real.z - d.water.x, eyeDepth);
}
