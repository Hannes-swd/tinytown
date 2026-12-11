#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "materials.glsl"
#include "lights.glsl"

// Schneeflocke: weicher, heller Punkt, nachts im Laternenlicht golden.
// Rauch: weiche, unregelmäßige Wolke, wird nach oben größer und durchsichtiger.

layout(location = 0) in vec2 vUv;
layout(location = 1) in vec3 vWorld;
layout(location = 2) in float vAlpha;
layout(location = 3) flat in float vKind;
layout(location = 4) flat in float vSeed;
layout(location = 5) flat in float vTint;

layout(location = 0) out vec4 outColor;

void main() {
    float r = length(vUv);
    vec3 V = normalize(scene.cameraPos.xyz - vWorld);
    vec3 lampSpec;
    vec3 lamps = localLights(vWorld, V, V, 1.0, 8.0, lampSpec);
    vec3 ambient = vec3(0.62, 0.66, 0.76) * scene.ambient.rgb;

    if (vKind < 0.5) {
        float a = smoothstep(1.0, 0.1, r) * vAlpha;
        vec3 c = vec3(0.96, 0.98, 1.0) * (ambient * 0.95 + scene.sunColor.rgb * 0.30) + lamps * 1.4;
        outColor = vec4(c, a * 0.85);
    } else if (vKind > 1.5 && vTint > 1.5) {
        // Flamme: leuchtet selbst, unten gelb-weiß, oben rot, flackernder Rand
        float t = scene.sunColor.w;
        float heat = clamp(vTint - 2.0, 0.0, 1.0);
        float n = n2(vUv * 2.2 + vSeed * 9.0 + vec2(0.0, -t * 3.0)) * 0.6 + n2(vUv * 5.0 + vSeed * 3.0 - t * 2.0) * 0.4;
        vec2 q = vec2(vUv.x * (1.0 + 0.35 * (vUv.y + 1.0)), vUv.y); // oben schmaler (Zunge)
        float a = smoothstep(1.0, 0.25, length(q) + (n - 0.5) * 0.8) * vAlpha;
        vec3 c = mix(vec3(0.95, 0.22, 0.04), vec3(1.0, 0.78, 0.30), heat);
        c = mix(c, vec3(1.0, 0.95, 0.78), smoothstep(0.55, 0.0, r) * heat);
        outColor = vec4(c * 1.6, min(a, 0.95));
    } else if (vKind > 1.5 && vTint < -0.5) {
        // Löschwasser: helle, bläulich-weiße Tropfen und Sprühnebel
        float a = smoothstep(1.0, 0.2, r) * vAlpha;
        vec3 c = vec3(0.82, 0.90, 1.0) * (ambient * 1.1 + scene.sunColor.rgb * 0.5) + lamps * 0.8;
        outColor = vec4(c, min(a, 0.8));
    } else if (vKind > 1.5) {
        // Baustaub: dicke, helle Wolke (Schnee- und Mörtelstaub), wallt langsam; vTint > 0: Brandrauch (dunkler)
        float t = scene.sunColor.w;
        float n = n2(vUv * 1.6 + vSeed * 11.0 + vec2(t * 0.15, -t * 0.09)) * 0.6 + n2(vUv * 3.7 + vSeed * 7.0 + t * 0.1) * 0.4;
        float a = smoothstep(1.0, 0.2, r + (n - 0.5) * 0.7) * vAlpha;
        float shade = 0.72 + 0.28 * (vUv.y * 0.5 + 0.5) + (n - 0.5) * 0.15;
        // warmes Beige-Grau, damit die Wolke vor dem Schnee zu sehen ist
        vec3 base = mix(vec3(0.80, 0.74, 0.66), vec3(0.16, 0.15, 0.15), clamp(vTint, 0.0, 1.0));
        vec3 c = base * shade * (ambient * 1.0 + scene.sunColor.rgb * 0.45) + lamps * 0.5;
        outColor = vec4(c, min(a, 0.92));
    } else {
        float t = scene.sunColor.w;
        float n = n2(vUv * 1.8 + vSeed * 13.0 + vec2(t * 0.07, -t * 0.11)) * 0.6 + n2(vUv * 4.1 + vSeed * 5.0) * 0.4;
        float a = smoothstep(1.0, 0.15, r + (n - 0.5) * 0.6) * vAlpha;
        float shade = 0.75 + 0.25 * (vUv.y * 0.5 + 0.5);   // oben heller (Licht von oben)
        // Holzrauch: grau mit einem Hauch Braun, vor dem hellen Schnee gut zu sehen
        vec3 c = vec3(0.50, 0.49, 0.52) * shade * (ambient * 0.9 + scene.sunColor.rgb * 0.35) + lamps * 0.4;
        outColor = vec4(c, min(a * 1.3, 0.85));
    }
}
