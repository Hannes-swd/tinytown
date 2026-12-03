#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// Leuchtstern: heller Kern, weicher Hof und Strahlen wie bei einer Kamera
// (4 lange Strahlen als Kreuz, 4 kurze schräg dazwischen). Wird addiert.

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec3 vColor;
layout(location = 2) in float vSeed;

layout(location = 0) out vec4 outColor;

float ray(vec2 p, float len, float thin) {
    // schmaler Strahl entlang x, zur Spitze hin dünner und schwächer
    float along = clamp(1.0 - abs(p.x) / len, 0.0, 1.0);
    return pow(along, 2.2) * exp(-abs(p.y) * thin / max(along, 0.05));
}

void main() {
    vec2 p = vUv;
    float r = min(length(p), 1.0); // außerhalb des Kreises ist edge = 0 (kein discard nötig)
    float t = scene.sunColor.w;
    float twinkle = 0.9 + 0.1 * sin(t * 2.3 + vSeed * 40.0);

    float core = exp(-r * r * 220.0) * 2.2;          // weißglühender Kern
    float inner = exp(-r * r * 28.0) * 0.55;          // heller Hof
    float halo = exp(-r * 4.5) * 0.22;                // weiter, schwacher Schein

    // Kreuz (leicht gedreht pro Lampe) und kurze Diagonalen
    float a = 0.12 * (vSeed - 0.5);
    mat2 rot = mat2(cos(a), -sin(a), sin(a), cos(a));
    vec2 q = rot * p;
    float cross = ray(q, 1.0, 70.0) + ray(q.yx, 0.95, 70.0);
    vec2 d = mat2(0.7071, -0.7071, 0.7071, 0.7071) * q;
    float diag = (ray(d, 0.5, 90.0) + ray(d.yx, 0.5, 90.0)) * 0.45;

    float edge = smoothstep(1.0, 0.8, r);
    vec3 warm = vColor;
    vec3 white = mix(vColor, vec3(max(vColor.r, max(vColor.g, vColor.b))), 0.75); // Kern fast weiß
    vec3 c = white * core + warm * (inner + halo + (cross * 1.5 + diag * 1.3) * twinkle);
    outColor = vec4(c * edge, 0.0);
}
