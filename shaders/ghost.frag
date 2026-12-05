#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// Durchsichtige Vorschau (Formen-Werkzeug: blauer Kasten zum Anbauen, roter zum Wegschneiden).
// Nur die zur Kamera zeigenden Seiten, an flachen Winkeln dichter (wie Glas), leicht schraffiert.
// Zweimal gezeichnet: erst wo der Kasten hinter Häusern liegt (kHidden, schwach), dann wo er frei ist.

layout(constant_id = 0) const bool kHidden = false;

layout(location = 0) in vec3 vWorldPos;
layout(location = 1) in vec3 vNormal;
layout(location = 3) in vec3 vColor;

layout(location = 0) out vec4 outColor;

void main() {
    vec3 N = normalize(vNormal);
    vec3 V = normalize(scene.cameraPos.xyz - vWorldPos);
    float facing = dot(N, V);
    if (facing < 0.0) {
        discard; // Rückseiten nicht doppelt zeichnen
    }
    float fresnel = pow(1.0 - clamp(facing, 0.0, 1.0), 2.0);
    // feine Schräg-Schraffur, damit man die Fläche auch vor hellem Schnee erkennt
    float stripes = step(0.82, fract((vWorldPos.x + vWorldPos.y + vWorldPos.z) * 1.6));
    float light = 0.75 + 0.25 * max(N.y, 0.0);
    vec3 color = vColor * light + vec3(0.10) * stripes;
    float alpha = clamp(0.26 + 0.38 * fresnel + 0.12 * stripes, 0.0, 0.8);
    if (kHidden) {
        // hinter Wänden: nur ein Hauch, die Schraffur bleibt erkennbar
        alpha = 0.10 + 0.22 * stripes;
        color = mix(color, vec3(1.0), 0.25);
    }
    outColor = vec4(color, alpha);
}
