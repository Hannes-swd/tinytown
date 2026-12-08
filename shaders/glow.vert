#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// Leuchtstern einer Lampe: ein Viereck, das immer zur Kamera zeigt.
// Mesh: Einheitsquadrat (x, y in -1..1). Instanz: Position (model[3]), Größe (Länge von model[0]),
// Farbe * Helligkeit (rgb), a = Zufallswert fürs Funkeln.

layout(location = 0) in vec3 inPosition;
layout(location = 3) in vec4 iModel0;
layout(location = 4) in vec4 iModel1;
layout(location = 5) in vec4 iModel2;
layout(location = 6) in vec4 iModel3;
layout(location = 7) in vec4 iColor;

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vColor;
layout(location = 2) out float vSeed;

void main() {
    vec3 center = iModel3.xyz;
    float size = length(iModel0.xyz);
    vec3 toCam = normalize(scene.cameraPos.xyz - center);
    // etwas zur Kamera hin, damit das eigene Lampenglas den Stern nicht verdeckt
    vec3 p = center + toCam * 0.45 + (scene.camRight.xyz * inPosition.x + scene.camUp.xyz * inPosition.y) * size;
    vUv = inPosition.xy;
    // nur nachts; a < 0: auch tagsüber sichtbar (Blinker), dann ist -a der Zufallswert
    vColor = iColor.rgb * (iColor.a < 0.0 ? max(scene.ambient.w, 0.55) : scene.ambient.w);
    vSeed = abs(iColor.a);
    gl_Position = scene.viewProj * vec4(p, 1.0);
}
