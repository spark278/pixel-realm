#version 450
// Post-processing of the whole game view (shader mode only).
// Edit and save while the game runs: it is recompiled to post.frag.spv and reloaded.
// Bindings follow SDL_GPU rules: samplers in set 2, uniform buffers in set 3.

layout(location = 0) in vec4 v_color;
layout(location = 1) in vec2 v_uv;
layout(location = 0) out vec4 o_color;

layout(set = 2, binding = 0) uniform sampler2D u_scene;  // the pixel-art view (nearest)
layout(set = 2, binding = 1) uniform sampler2D u_light;  // light map (linear: smooth)

layout(set = 3, binding = 0) uniform Params {
    vec2 resolution;   // view size in pixels
    float time;        // seconds
    float vignette;    // 0 = off
    float saturation;  // 1 = unchanged
    float contrast;    // 1 = unchanged
    float lightBoost;  // brightness of lit areas
    float useLight;    // 1 = multiply by the light map
};

void main() {
    vec4 scene = texture(u_scene, v_uv) * v_color;
    vec3 c = scene.rgb;

    if (useLight > 0.5) {
        vec3 light = texture(u_light, v_uv).rgb;
        c *= light * lightBoost;
        // A soft warm glow where light is strong, so fires feel bright, not just "less dark".
        float glow = max(0.0, dot(light, vec3(0.333)) - 0.75);
        c += light * glow * 0.25;
    }

    float luma = dot(c, vec3(0.299, 0.587, 0.114));
    c = mix(vec3(luma), c, saturation);
    c = (c - 0.5) * contrast + 0.5;

    vec2 d = v_uv - 0.5;
    c *= clamp(1.0 - dot(d, d) * vignette * 2.0, 0.0, 1.0);

    o_color = vec4(clamp(c, 0.0, 1.0), scene.a);
}
