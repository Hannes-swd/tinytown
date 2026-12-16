#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"

// Partikel als Billboards (Viereck zeigt immer zur Kamera). Mesh: Einheitsquadrat (x, y in -1..1).
//  obj.size.w = 2: Schneeflocken. Instanz-Farbe = vier Zufallswerte. Die Flocken liegen in einer Kiste
//                  um den sichtbaren Bereich, die mit der Kamera wandert; jede Flocke fällt und wird
//                  oben wieder eingesetzt (in der Welt bleiben die Flocken dabei ruhig).
//  obj.size.w = 3: Rauch. model[3] = Oberkante des Schornsteins, color.r = Phase, g = Zufall, b = Stärke.
//  obj.size.w = 4: Baustaub/Einsatz-Effekte: model[3] = Lage, color = Deckkraft, Zufall, Größe, Art (vTint).

layout(location = 0) in vec3 inPosition;
layout(location = 3) in vec4 iModel0;
layout(location = 4) in vec4 iModel1;
layout(location = 5) in vec4 iModel2;
layout(location = 6) in vec4 iModel3;
layout(location = 7) in vec4 iColor;

layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vWorld;
layout(location = 2) out float vAlpha;
layout(location = 3) flat out float vKind; // 0 = Schnee, 1 = Rauch
layout(location = 4) flat out float vSeed;
layout(location = 5) flat out float vTint; // Baustaub-Art: 0..1 Staub..dunkler Rauch, 2..3 Flamme, -1 Wasser

void main() {
    float t = scene.sunColor.w;
    vec3 cam = scene.cameraPos.xyz;
    vTint = 0.0;
    vec3 center;
    float size;
    float alpha;

    if (obj.size.w < 2.5) {
        // ---- Schneeflocke ----
        vec4 s = iColor;
        vec3 target = scene.weather.xyz;
        float camDist = length(cam - target);
        float S = clamp(camDist * 0.95, 26.0, 160.0);
        vec3 box = vec3(S, S * 0.65, S);
        // weit rausgezoomt fällt der Schnee vor der Kamera (nicht als Fleck über der Stadt)
        vec3 boxCenter = cam + (target - cam) * (min(camDist * 0.55, 90.0) / max(camDist, 1e-3));

        float windK = scene.climate.x;                      // Wetter: 0 Flaute .. 1 Schneesturm
        float fall = 1.3 + 1.1 * s.w;                       // Meter pro Sekunde
        vec3 p = s.xyz * box;
        p.y -= fall * t;
        // Wind: climate.w = aufsummierter Windweg (vom Spiel, damit Wetterwechsel nichts springen lassen)
        float drift = scene.climate.w;
        float gust = sin(t * 0.8 + s.y * 5.0) * windK * 2.5; // Böen
        p.x += t * 0.45 + drift + gust + sin(t * 0.9 + s.w * 31.0) * 0.5 * (1.0 - windK * 0.6); // Wind und Taumeln
        p.z += t * 0.15 + drift * 0.33 + gust * 0.4 + sin(t * 0.7 + s.x * 17.0) * 0.5 * (1.0 - windK * 0.6);
        vec3 lo = boxCenter - box * 0.5;
        p = lo + mod(p - lo, box);
        center = p;

        float d = length(p - cam);
        size = 0.012 + 0.016 * s.z + d * 0.0012;           // in der Ferne etwa gleich groß im Bild
        vec3 q = abs(p - boxCenter) / (box * 0.5);
        float edge = 1.0 - smoothstep(0.7, 1.0, max(q.x, max(q.y, q.z)));
        float density = step(fract(s.x * 7.31 + s.y * 13.7 + s.z * 3.3), scene.weather.w);
        alpha = edge * smoothstep(1.5, 6.0, d) * density;
        vKind = 0.0;
    } else if (obj.size.w > 3.5) {
        // ---- Baustaub (Bauanimation): Lage, Größe und Deckkraft rechnet das Spiel je Bild ----
        center = iModel3.xyz;
        size = iColor.b;
        alpha = iColor.r;
        vKind = 2.0;
        vTint = iColor.a;
    } else {
        // ---- Rauchwolke ----
        vec3 base = iModel3.xyz;
        float phase = iColor.r;
        float rnd = iColor.g;
        float life = 10.0;
        float age = fract(t / life + phase);
        vec3 wind = vec3(0.85, 0.0, 0.35) * (0.6 + scene.climate.x * 4.0); // Sturm treibt den Rauch flach weg
        center = base + vec3(0.0, age * 4.8, 0.0) + wind * (age * age * 4.0) +
                 vec3(sin(age * 7.0 + rnd * 9.0), 0.0, cos(age * 5.0 + rnd * 7.0)) * 0.3 * age;
        size = 0.22 + age * 1.6;
        alpha = smoothstep(0.0, 0.07, age) * (1.0 - age) * (1.0 - age) * 0.6 * iColor.b;
        vKind = 1.0;
    }

    vec3 pos = center + (scene.camRight.xyz * inPosition.x + scene.camUp.xyz * inPosition.y) * size;
    vUv = inPosition.xy;
    vWorld = center;
    vAlpha = alpha;
    vSeed = iColor.g;
    // unsichtbare Partikel ganz aus dem Bild schieben (wird dann gar nicht gezeichnet)
    gl_Position = alpha <= 0.002 ? vec4(2.0, 2.0, 2.0, 1.0) : scene.viewProj * vec4(pos, 1.0);
}
