#pragma once
// A window turning into smoke, on the graphics card: the last pass of a window's frame (d2dshim_gl.cpp's swap), over the
// finished frame's texture (premultiplied, its first row the top). GLSL ES 3.00.
//   frame    the finished frame
//   size     its size in pixels
//   scale    pixels a design unit
//   amount   0 the frame as it is, 1 nothing left
// Each pixel is followed back along an incompressible flow - the curl of a moving noise, so it swirls and folds but never
// piles up - rising as it goes (semi-Lagrangian advection), to where its smoke was in the frame. The smoke thins, frays and
// is lit from above as it goes. Nothing but `amount` drives it: run from 1 to 0, the same smoke gathers into the window.
namespace smoke {
inline constexpr const char* kFragment = R"glsl(#version 300 es
precision highp float;
uniform highp sampler2D frame;
uniform vec2 size;
uniform float scale;
uniform float amount;
out vec4 color;

const int STEPS = 8;       // (of the way back along the flow)
const int TAPS = 10;       // (the smoke's softness: samples round where it was)
const float RISE = 46.0;   // (how far it rises, in design units)
const float SWIRL = 58.0;  // (how far the flow carries it)
const float SPREAD = 0.55; // (how long after the first of it the last begins to go)

float hash(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.x + p.y) * p.z);
}
float noise(vec3 p) {
    vec3 i = floor(p), f = fract(p);
    f = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    return mix(mix(mix(hash(i), hash(i + vec3(1, 0, 0)), f.x), mix(hash(i + vec3(0, 1, 0)), hash(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(hash(i + vec3(0, 0, 1)), hash(i + vec3(1, 0, 1)), f.x), mix(hash(i + vec3(0, 1, 1)), hash(i + vec3(1, 1, 1)), f.x), f.y), f.z);
}
float fbm(vec3 p) {
    float sum = 0.0, part = 0.5;
    for (int i = 0; i < 4; ++i) {
        sum += part * noise(p);
        p = p * 2.03 + vec3(17.1, 9.2, 3.7);
        part *= 0.5;
    }
    return sum / 0.9375;
}
// the flow's potential, and its curl: the flow itself
float potential(vec2 p, float t) { return noise(vec3(p * 0.011, t)) + 0.45 * noise(vec3(p * 0.031 + 40.0, t * 1.7)); }
vec2 flow(vec2 p, float t) {
    const float e = 2.0;
    float here = potential(p, t);
    vec2 d = vec2(potential(p + vec2(e, 0.0), t) - here, potential(p + vec2(0.0, e), t) - here) / e;
    return vec2(d.y, -d.x) * 60.0;
}

void main() {
    vec2 px = vec2(gl_FragCoord.x, size.y - gl_FragCoord.y);
    if (amount <= 0.0) {
        color = texelFetch(frame, ivec2(px), 0);
        return;
    }
    vec2 p = px / scale;   // (design units, from the top left)
    // when this part goes: patches of it before others
    float onset = smoothstep(0.2, 0.8, fbm(vec3(p * 0.009, 4.0)));
    float k = clamp((amount * (1.0 + SPREAD) - onset * SPREAD), 0.0, 1.0);
    // back along the flow
    vec2 q = p;
    float carried = k * k * (3.0 - 2.0 * k);
    for (int i = 0; i < STEPS; ++i) {
        float t = amount * (1.0 - (float(i) + 0.5) / float(STEPS));
        q -= (flow(q, t * 1.6) * SWIRL * carried + vec2(0.0, -RISE * carried)) / float(STEPS);
    }
    // the smoke there, softer the further it has gone
    float soft = 11.0 * carried;
    vec4 c = vec4(0.0);
    for (int i = 0; i < TAPS; ++i) {
        float a = float(i) * 2.39996, r = soft * sqrt(float(i) / float(TAPS));
        c += texture(frame, (q + r * vec2(cos(a), sin(a))) * scale / size);
    }
    c /= float(TAPS);
    // fraying: wisps of it last longer
    float wisp = fbm(vec3(q * 0.026, amount * 1.3));
    float left = smoothstep(k * 1.25 - 0.42, k * 1.25, wisp) * exp(-1.6 * k * k);
    left *= 1.0 - smoothstep(0.72, 1.0, amount);
    left = mix(1.0, left, smoothstep(0.0, 0.12, k));
    // lit from above, where it is thick; its colours going to the smoke's grey
    float lit = clamp(0.70 + 1.6 * (wisp - fbm(vec3((q + vec2(0.0, -7.0)) * 0.026, amount * 1.3))), 0.45, 0.95);
    vec3 grey = vec3(lit) * vec3(0.97, 0.98, 1.0) * c.a;
    vec3 rgb = mix(c.rgb, grey, smoothstep(0.04, 0.5, k) * 0.88);
    color = vec4(rgb, c.a) * left;
}
)glsl";
}
