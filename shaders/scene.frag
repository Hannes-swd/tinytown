#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "materials.glsl"
// FAST_GLASS: schnelle Variante beim Start (siehe Renderer: der volle Shader mit den Zimmern
// wird im Hintergrund übersetzt). Fenster zeigen dann nur Spiegelung und warmes Licht.
#ifndef FAST_GLASS
#include "interior.glsl"
#endif
#include "lights.glsl"

// Selbstleuchten (Lampenglas), wird vor der Tonwertanpassung addiert
vec3 gEmission = vec3(0.0);

layout(set = 0, binding = 1) uniform sampler2DShadow shadowMap;

layout(location = 0) in vec3 vWorldPos;
layout(location = 1) in vec3 vNormal;
layout(location = 2) in vec3 vLocalPos;
layout(location = 3) in vec3 vColor;
layout(location = 4) in float vWool;
layout(location = 5) flat in float vMaterial;
layout(location = 6) flat in vec3 vRoomOrigin;
layout(location = 7) flat in vec2 vRoomParams;
layout(location = 8) flat in vec4 vRoomBox;
layout(location = 9) flat in vec3 vRoomTangent;
layout(location = 10) flat in vec3 vRoomOutward;
layout(location = 11) flat in float vUnlit; // 1 = Haus ohne Strom

// Was hinter einer Scheibe zu sehen ist (wird in main() berechnet)
vec3 gInterior = vec3(0.0);
bool gHasInterior = false;
// Winter: wie viel Schnee auf diesem Bildpunkt liegt (0..1) und wie groß ein Pixel in Metern ist
float gSnow = 0.0;
float gFw = 0.01;

layout(location = 0) out vec4 outColor;

// ---------------------------------------------------------------------------
// Rauschen für Karton-/Papierkörnung
// ---------------------------------------------------------------------------
float hash13(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}

float valueNoise(vec3 x) {
    vec3 i = floor(x);
    vec3 f = fract(x);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(mix(hash13(i + vec3(0, 0, 0)), hash13(i + vec3(1, 0, 0)), f.x),
                   mix(hash13(i + vec3(0, 1, 0)), hash13(i + vec3(1, 1, 0)), f.x), f.y),
               mix(mix(hash13(i + vec3(0, 0, 1)), hash13(i + vec3(1, 0, 1)), f.x),
                   mix(hash13(i + vec3(0, 1, 1)), hash13(i + vec3(1, 1, 1)), f.x), f.y),
               f.z);
}

// ---------------------------------------------------------------------------
// Schatten
// ---------------------------------------------------------------------------
const vec2 kPoisson[16] = vec2[](
    vec2(-0.94201624, -0.39906216), vec2(0.94558609, -0.76890725),
    vec2(-0.09418410, -0.92938870), vec2(0.34495938, 0.29387760),
    vec2(-0.91588581, 0.45771432), vec2(-0.81544232, -0.87912464),
    vec2(-0.38277543, 0.27676845), vec2(0.97484398, 0.75648379),
    vec2(0.44323325, -0.97511554), vec2(0.53742981, -0.47373420),
    vec2(-0.26496911, -0.41893023), vec2(0.79197514, 0.19090188),
    vec2(-0.24188840, 0.99706507), vec2(-0.81409955, 0.91437590),
    vec2(0.19984126, 0.78641367), vec2(0.14383161, -0.14100790));

float shadowFactor(vec3 worldPos, vec3 N, vec3 L, bool soft) {
    // Leicht entlang der Normalen versetzen gegen Schattenakne
    float slope = 1.0 - clamp(dot(N, L), 0.0, 1.0);
    // größere Schattenkarte (weit rausgezoomt) = gröbere Texel -> Versatz mitwachsen lassen
    float texelScale = max(scene.view.z / 160.0, 1.0);
    vec3 offsetPos = worldPos + N * ((0.03 + 0.08 * slope) * texelScale);
    // weiche Schatten über viele grobe Texel: zur Sonne hin versetzen, sonst beschattet sich
    // schräg beleuchteter Boden selbst (lila Fläche beim weiten Rauszoomen)
    float texelWorld = 2.0 * scene.view.z * scene.screen.z;
    offsetPos += L * (texelWorld * 4.0 * slope * clamp(texelScale - 1.0, 0.0, 1.0));

    vec4 lc = scene.lightViewProj * vec4(offsetPos, 1.0);
    vec3 p = lc.xyz / lc.w;
    vec2 uv = p.xy * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || p.z > 1.0) {
        return 1.0;
    }
    // Am Rand der Schattenkarte weich ausblenden (weit rausgezoomt sonst harte Kante)
    vec2 edgeD = abs(uv - 0.5) * 2.0;
    float edgeFade = smoothstep(0.85, 1.0, max(edgeD.x, edgeD.y));

    if (!soft) {
        return mix(texture(shadowMap, vec3(uv, p.z)), 1.0, edgeFade);
    }

    // Weiche Miniatur-Schatten: viele Proben, leicht gedreht pro Pixel
    float angle = hash13(vec3(gl_FragCoord.xy, 1.0)) * 6.2831853;
    mat2 rot = mat2(cos(angle), -sin(angle), sin(angle), cos(angle));
    float radius = 3.5 * scene.screen.z;
    float sum = 0.0;
    for (int i = 0; i < 16; ++i) {
        sum += texture(shadowMap, vec3(uv + rot * kPoisson[i] * radius, p.z));
    }
    return mix(sum / 16.0, 1.0, edgeFade);
}

// ---------------------------------------------------------------------------
// Kantennähe auf Quadern (0 = Flächenmitte, 1 = genau auf der Kante)
// ---------------------------------------------------------------------------
float edgeMask(vec3 localPos, vec3 size, float width) {
    vec3 d = size * 0.5 - abs(localPos);
    // Kleinster Wert = Fläche, auf der wir liegen. Zweitkleinster = Abstand zur Kante.
    float a = d.x, b = d.y, c = d.z;
    float lo = min(a, min(b, c));
    float hi = max(a, max(b, c));
    float mid = a + b + c - lo - hi;
    return 1.0 - smoothstep(0.0, width, mid);
}

// ---------------------------------------------------------------------------
// Winter
// ---------------------------------------------------------------------------

// Bodenhöhe um die Kamera (Renderer: binding 6). info = (Ursprung x, Ursprung z, Zellgröße, Seitenlänge)
layout(std430, set = 0, binding = 6) readonly buffer GroundData {
    vec4 groundInfo;
    float groundH[];
};

// Bodenhöhe unter einer Stelle (bilinear); ohne Karte oder außerhalb: 0
float groundAt(vec2 p) {
    float side = groundInfo.w;
    if (side < 2.0) {
        return 0.0;
    }
    vec2 g = (p - groundInfo.xy) / groundInfo.z - 0.5;
    if (any(lessThan(g, vec2(0.0))) || any(greaterThan(g, vec2(side - 1.001)))) {
        return 0.0;
    }
    ivec2 i = ivec2(floor(g));
    vec2 f = g - vec2(i);
    int n = int(side);
    float h00 = groundH[i.y * n + i.x];
    float h10 = groundH[i.y * n + i.x + 1];
    float h01 = groundH[(i.y + 1) * n + i.x];
    float h11 = groundH[(i.y + 1) * n + i.x + 1];
    return mix(mix(h00, h10, f.x), mix(h01, h11, f.x), f.y);
}

// Übersichtskarte (Zufriedenheit usw.) liegt im selben Puffer hinter den Höhen:
// vec4 Kopf (Ursprung x, Ursprung z, Zellgröße, Seitenlänge) + Werte 0..1 (< 0 = keine Angabe).
// Muss zu kGroundSide in src/render/RenderTypes.h passen.
#define GROUND_CELLS (160 * 160)

// x = Wert, y = Deckung (0 = keine Angabe)
vec2 overlayAt(vec2 p) {
    int o = GROUND_CELLS;
    vec4 info = vec4(groundH[o], groundH[o + 1], groundH[o + 2], groundH[o + 3]);
    float side = info.w;
    if (side < 2.0) {
        return vec2(0.0);
    }
    vec2 g = (p - info.xy) / info.z - 0.5;
    if (any(lessThan(g, vec2(0.0))) || any(greaterThan(g, vec2(side - 1.001)))) {
        return vec2(0.0);
    }
    ivec2 i = ivec2(floor(g));
    vec2 f = g - vec2(i);
    int n = int(side);
    int b = o + 4;
    float v[4] = float[4](groundH[b + i.y * n + i.x], groundH[b + i.y * n + i.x + 1], groundH[b + (i.y + 1) * n + i.x],
                          groundH[b + (i.y + 1) * n + i.x + 1]);
    float w[4] = float[4]((1.0 - f.x) * (1.0 - f.y), f.x * (1.0 - f.y), (1.0 - f.x) * f.y, f.x * f.y);
    float sum = 0.0;
    float wsum = 0.0;
    for (int k = 0; k < 4; ++k) {
        if (v[k] >= 0.0) {
            sum += v[k] * w[k];
            wsum += w[k];
        }
    }
    if (wsum < 1e-3) {
        return vec2(0.0);
    }
    return vec2(sum / wsum, smoothstep(0.0, 0.6, wsum));
}

// Übersichtskarte über die fertige Farbe legen: rot (schlecht) - gelb - grün (gut), feine Linien alle 10 %
vec3 applyOverlay(vec3 color, vec3 wp) {
    vec2 ov = overlayAt(wp.xz);
    if (ov.y <= 0.0) {
        return color;
    }
    float v = clamp(ov.x, 0.0, 1.0);
    vec3 bad = vec3(0.86, 0.20, 0.14);
    vec3 mid = vec3(0.98, 0.80, 0.22);
    vec3 good = vec3(0.22, 0.74, 0.34);
    vec3 ramp = v < 0.5 ? mix(bad, mid, v * 2.0) : mix(mid, good, (v - 0.5) * 2.0);
    float lum = dot(color, vec3(0.299, 0.587, 0.114));
    // Helligkeit der Szene behalten (Formen bleiben lesbar), nachts etwas aufhellen
    vec3 tinted = ramp * (0.55 + 0.6 * min(lum, 1.2));
    // Linien gleicher Werte (wie Höhenlinien)
    float band = v * 10.0;
    float fw = max(fwidth(band), 1e-4);
    float line = 1.0 - smoothstep(0.0, fw * 1.2, min(fract(band), 1.0 - fract(band)));
    tinted *= 1.0 - 0.22 * line;
    return mix(color, tinted, 0.8 * ov.y);
}

// Wie viel Schnee auf einer Fläche liegt: alles, was nach oben zeigt, mit unregelmäßigem Rand.
// Ng = Flächennormale (ohne Relief).
float snowCover(vec3 wp, vec3 Ng, int mat) {
    if (mat == MAT_GLASS || mat == MAT_EMISSIVE || mat == MAT_ICE || mat == MAT_WATER || mat == MAT_CARPAINT) {
        return 0.0;
    }
    if (mat == MAT_SNOW) {
        return 1.0;
    }
    float big = fbm2(wp.xz * 0.45 + wp.y * 0.21);
    float small = n2(wp.xz * 6.0 + wp.y * 4.0);
    float up = Ng.y + (big - 0.5) * 0.30 + (small - 0.5) * 0.12;
    float c = smoothstep(0.45, 0.62, up);
    // Schneewehen am Fuß von Mauern, Bordsteinen, Laternen (nicht an Türen und Läden)
    if (mat != MAT_WOOD && mat != MAT_PAINT) {
        // Höhe über dem Boden darunter (Senken, Terrassen, Hänge): etwas vor der Wand nachsehen, sonst läge
        // die Probe in der Wand bzw. auf der höheren Terrasse dahinter
        float ground = groundAt(wp.xz + normalize(Ng.xz + vec2(1e-4)) * 0.6);
        float foot = smoothstep(0.55, 0.05, wp.y - ground - 0.16 + (big - 0.5) * 0.5) * (1.0 - abs(Ng.y));
        c = max(c, foot * 0.9);
    }
    if (mat == MAT_TURF) {
        c *= 0.06 + 0.25 * smoothstep(0.6, 0.85, fbm2(wp.xz * 0.5 + 9.0)); // geräumt, nur Reste am Rand
    } else if (mat == MAT_ASPHALT) {
        // Fahrbahn: festgefahrener Schnee, stellenweise bis auf den nassen Asphalt freigefahren
        float clear = smoothstep(0.42, 0.60, fbm2(wp.xz * 0.30 + 3.0));
        c *= mix(0.95, 0.12, clear);
    } else if (mat == MAT_COBBLE || mat == MAT_SLABS) {
        float trod = smoothstep(0.48, 0.68, fbm2(wp.xz * 0.55 + 5.0)); // ausgetretene Wege
        c *= mix(0.97, 0.5, trod);
    } else if (mat == MAT_NEEDLE) {
        c *= smoothstep(0.28, 0.55, fbm2(wp.xz * 2.2 + wp.y * 1.7)) * 0.95; // Schnee in Polstern auf den Zweigen
    } else if (mat == MAT_BARK) {
        c *= 0.9;
    } else if (mat == MAT_STONE) {
        // steile Felsböschungen: Stein schaut heraus, Schnee nur oben auf Kanten (ohne feines Rauschen -> keine Zacken)
        c = smoothstep(0.74, 0.93, Ng.y + (big - 0.5) * 0.16);
    }
    return clamp(c, 0.0, 1.0);
}

// Glitzern im Schnee: einzelne Kristalle blitzen auf, wenn Sonne und Blick passen.
// Die Kristallgröße folgt der Pixelgröße, damit es auch aus der Ferne funkelt.
vec3 snowGlitter(vec3 N, vec3 V, vec3 L) {
    if (gSnow < 0.4) {
        return vec3(0.0);
    }
    float cellSize = exp2(ceil(log2(max(gFw * 1.4, 0.012))));
    vec3 cell = floor(vWorldPos / cellSize);
    float h = hash13(cell);
    if (h < 0.96) {
        return vec3(0.0);
    }
    vec3 jn = normalize(N + (vec3(hash13(cell + 1.3), hash13(cell + 7.1), hash13(cell + 3.7)) - 0.5) * 1.3);
    vec3 H = normalize(L + V);
    float s = pow(max(dot(jn, H), 0.0), 36.0);
    return scene.sunColor.rgb * s * 2.2 * gSnow;
}

// Eisblumen an den Fensterscheiben: nur kleine Büschel in den unteren Ecken und ein
// hauchdünner Rand unten, damit man weiter gut ins Zimmer sieht
float frostAmount() {
    if (vRoomParams.y <= 0.0) {
        return 0.0;
    }
    float hw = vRoomParams.y;
    vec2 p = vLocalPos.xy;
    float side = max(hw - abs(p.x), 0.0);
    float bottom = max(p.y - (hw > 1.0 ? 0.52 : 0.07), 0.0);
    float fern = fbm2(p * 18.0 + vRoomOrigin.xz * 3.1);
    float veins = n2(p * 70.0 + vRoomOrigin.xz);
    float corner = length(vec2(side * 1.3, bottom)) + (fern - 0.5) * 0.10;
    float band = bottom + (fern - 0.5) * 0.03;
    float m = max(smoothstep(0.13, 0.02, corner), smoothstep(0.035, 0.0, band) * 0.7);
    return clamp(m * (0.55 + 0.45 * veins), 0.0, 1.0) * 0.6;
}

// ---------------------------------------------------------------------------

// Glas: spiegelt einen weichen Himmel, Fresnel an flachen Winkeln, Sonnenglanz
vec3 glassColor(vec3 albedo, vec3 N, vec3 V, vec3 L, float sh) {
    vec3 R = reflect(-V, N);
    // Himmel zum Spiegeln: oben blau, zum Horizont warm, unten dunkler (Straße, Häuser gegenüber)
    float up = R.y;
    vec3 sky = up > 0.0 ? mix(vec3(0.58, 0.48, 0.42), vec3(0.34, 0.46, 0.80), clamp(up * 1.6, 0.0, 1.0))
                        : mix(vec3(0.40, 0.34, 0.32), vec3(0.14, 0.12, 0.14), clamp(-up * 2.5, 0.0, 1.0));
    sky *= scene.ambient.rgb; // nachts spiegelt sich ein dunkler Himmel
    float fr = 0.04 + 0.96 * pow(1.0 - max(dot(N, V), 0.0), 5.0);
    // Innenraum (oder dunkles Glas), darüber eine klare, leichte Spiegelung
    vec3 inside = gHasInterior ? gInterior : albedo * 0.35;
    vec3 c = mix(inside, sky, 0.06 + 0.45 * fr);
    // Eisblumen: weißlich, vom Licht draußen und von innen (Zimmerlampe) erhellt
    float frost = frostAmount();
    if (frost > 0.0) {
        vec3 frostLit = vec3(0.82, 0.88, 0.96) * (scene.ambient.rgb * 0.45 + scene.sunColor.rgb * 0.22 + 0.04);
        if (gHasInterior) {
            frostLit += gInterior * 0.6;
        }
        c = mix(c, frostLit, frost);
    }
    float glint = pow(max(dot(R, L), 0.0), 180.0) * 1.8 * sh;
    return c + scene.sunColor.rgb * glint * (1.0 - frost);
}

// Glanzlicht der Sonne (Blinn-Phong)
vec3 specular(MatOut m, vec3 N, vec3 V, vec3 L, float sh) {
    if (m.spec <= 0.0) {
        return vec3(0.0);
    }
    vec3 H = normalize(L + V);
    return scene.sunColor.rgb * pow(max(dot(N, H), 0.0), m.gloss) * m.spec * sh;
}

vec3 shadeRealistic(vec3 albedo, vec3 N, vec3 L, vec3 V, MatOut m, int mat) {
    float ndl = max(dot(N, L), 0.0);
    float sh = shadowFactor(vWorldPos, N, L, false);
    vec3 ambient = vec3(0.18, 0.19, 0.21) * (0.6 + 0.4 * N.y) * scene.ambient.rgb;
    vec3 lampSpec;
    vec3 lamps = localLights(vWorldPos, N, V, 0.0, max(m.gloss, 16.0), lampSpec);
    vec3 color = albedo * (scene.sunColor.rgb * ndl * sh + ambient + lamps) + specular(m, N, V, L, sh) +
                 lampSpec * max(m.spec, 0.04) + snowGlitter(N, V, L) * sh;
    if (mat == MAT_GLASS) {
        color = glassColor(albedo, N, V, L, sh) + lampSpec * 0.5;
    }
    return color + gEmission;
}

vec3 shadeDream(vec3 albedo, vec3 N, vec3 L, vec3 V, MatOut m, int mat) {
    bool isGround = obj.size.w > 0.5;

    // --- Papier-/Kartonkörnung: schwächer, wenn die Fläche ein eigenes Material hat ---
    vec3 wp = vWorldPos;
    float fine = valueNoise(wp * 38.0);
    float blotch = valueNoise(wp * 3.1 + 7.0);
    float fiber = valueNoise(vec3(wp.x * 90.0, wp.y * 9.0, wp.z * 90.0));
    float grain = 0.55 * fine + 0.30 * blotch + 0.15 * fiber;
    float grainAmount = mat == MAT_NONE ? 0.30 : 0.10;
    albedo *= (1.0 - grainAmount * 0.5) + grainAmount * grain;

    // --- Wolle / Filz (Hecken): faserig, weich, leicht durchscheinend ---
    // Laub/Nadeln (vWool = 0.5): echte Zweige, nur weiches, durchscheinendes Licht
    bool wool = vWool > 0.75;
    bool foliage = vWool > 0.25 && !wool;
    if (wool) {
        vec3 q = wp * 26.0;
        vec3 jitter = vec3(valueNoise(q), valueNoise(q + 17.3), valueNoise(q + 41.7)) - 0.5;
        N = normalize(N + jitter * 0.9);
        float fluff = valueNoise(wp * 70.0) * 0.6 + valueNoise(wp * 13.0) * 0.4;
        albedo *= 0.70 + 0.55 * fluff;
    }

    if (!isGround) {
        // Helle, leicht abgegriffene Kanten wirken wie weiche Kartonkanten
        float edge = edgeMask(vLocalPos, obj.size.xyz, 0.22);
        albedo = mix(albedo, albedo * 1.25 + vec3(0.06, 0.05, 0.03), edge);
    }

    // --- Licht: weich umlaufend, Schatten farbig statt schwarz ---
    float ndl = dot(N, L);
    float wrap = wool ? clamp((ndl + 0.6) / 1.6, 0.0, 1.0)
                      : (foliage ? clamp((ndl + 0.5) / 1.5, 0.0, 1.0) : clamp((ndl + 0.3) / 1.3, 0.0, 1.0));
    wrap = mix(wrap, clamp((ndl + 0.45) / 1.45, 0.0, 1.0), gSnow); // Schnee streut das Licht weich
    float sh = shadowFactor(vWorldPos, N, L, true);
    float lit = wrap * sh;

    vec3 shadowTint = vec3(0.40, 0.36, 0.78);  // blau-violett
    vec3 skyTop = vec3(0.50, 0.55, 0.95);
    vec3 bounce = vec3(0.65, 0.48, 0.45);      // warmes Streulicht vom Boden
    vec3 ambient = mix(bounce, skyTop, N.y * 0.5 + 0.5) * 0.18 * scene.ambient.rgb;

    vec3 light = mix(shadowTint * 0.62 * scene.ambient.rgb, scene.sunColor.rgb, lit) + ambient;
    // Laternen und andere Lichter in der Nähe
    vec3 lampSpec;
    light += localLights(vWorldPos, N, V, (wool || foliage) ? 0.5 : 0.15, max(m.gloss, 16.0), lampSpec);

    // Kontaktschatten: senkrechte Flächen werden zum Boden hin dunkler (wie bei einem echten Modell)
    float vertical = 1.0 - abs(N.y);
    float aboveBase = max(vWorldPos.y - 0.16, 0.0);
    float contact = mix(0.62, 1.0, smoothstep(0.0, 1.4, aboveBase));
    light *= mix(1.0, contact, vertical * (wool ? 0.4 : 1.0));

    vec3 color = albedo * light;

    // Sanfter warmer Rand, als würde Licht um die Kanten streuen
    float rim = pow(1.0 - max(dot(N, V), 0.0), 3.0);
    color += rim * vec3(1.0, 0.75, 0.55) * 0.10 * (isGround ? 0.0 : 1.0) * (1.0 - scene.ambient.w);
    if (wool) {
        // Flaum am Rand und Gegenlicht, das durch die Wolle scheint
        float sheen = pow(1.0 - max(dot(N, V), 0.0), 2.0);
        color += sheen * albedo * scene.sunColor.rgb * 0.35 * sh;
        float through = pow(max(dot(-L, V), 0.0), 4.0);
        color += through * albedo * vec3(1.0, 0.9, 0.6) * 0.35 * (1.0 - scene.ambient.w);
    }
    if (foliage) {
        // Gegenlicht scheint durch Nadeln und Blätter
        float through = pow(max(dot(-L, V), 0.0), 4.0);
        color += through * albedo * scene.sunColor.rgb * 0.3 * sh;
    }
    color += specular(m, N, V, L, sh) + lampSpec * max(m.spec, 0.04) + snowGlitter(N, V, L) * sh;
    if (mat == MAT_GLASS) {
        color = glassColor(albedo, N, V, L, sh) + lampSpec * 0.5;
    }
    color += gEmission;

    // Weiche Tonwerte (keine harten Lichter), Farbsättigung bleibt erhalten
    float peak = max(color.r, max(color.g, color.b));
    color *= (1.0 - exp(-peak * 1.1)) / max(peak, 1e-4);
    color *= vec3(1.02, 0.99, 0.95);

    // Vignette wie bei einem fotografierten Diorama
    vec2 uv = gl_FragCoord.xy / scene.screen.xy;
    float vig = smoothstep(0.95, 0.25, length(uv - 0.5));
    color *= mix(0.72, 1.0, vig);

    // Leichtes Filmkorn
    color += (hash13(vec3(gl_FragCoord.xy, scene.sunColor.w * 60.0)) - 0.5) * 0.015;
    return color;
}

void main() {
    if (buildClip(vWorldPos) < 0.0) {
        discard; // Bauanimation: dieser Teil des Hauses ist noch nicht gebaut
    }
    vec3 N = normalize(vNormal);
    vec3 L = normalize(scene.sunDir.xyz);
    vec3 V = normalize(scene.cameraPos.xyz - vWorldPos);
    vec3 albedo = obj.color.rgb * vColor;

    // Prozedurale Oberfläche: Muster, Relief, Glanz (Größe eines Pixels in Metern fürs Ausblenden)
    int matRaw = int(vMaterial + 0.5);
    bool indoor = matRaw >= 32; // Teile im Inneren (Wintergarten): kein Schnee
    int mat = matRaw & 31;
    // Klares Glas (Wintergarten): von vorn fast durchsichtig, schräg spiegelnd. Ohne Sortierung über
    // ein feines Raster: ein Teil der Pixel wird ausgespart, der Rest wie Glas gezeichnet.
    if (mat == MAT_CLEARGLASS) {
        float f = pow(1.0 - abs(dot(N, V)), 2.5);
        float opacity = 0.2 + 0.7 * f;
        const float bayer[16] = float[16](0.0, 8.0, 2.0, 10.0, 12.0, 4.0, 14.0, 6.0, 3.0, 11.0, 1.0, 9.0, 15.0, 7.0,
                                          13.0, 5.0);
        ivec2 px = ivec2(gl_FragCoord.xy) & 3;
        if ((bayer[px.y * 4 + px.x] + 0.5) / 16.0 > opacity) {
            discard;
        }
        mat = MAT_GLASS;
    }
    vec3 T;
    vec3 B;
    surfaceFrame(N, T, B);
    vec2 uv = vec2(dot(vWorldPos, T), dot(vWorldPos, B));
    float fw = max(fwidth(uv.x), fwidth(uv.y));
    MatOut m = applyMaterial(mat, vWorldPos, albedo, N, fw, uv, T, B);
    albedo = m.albedo;
    gFw = fw;

    // ---- Winter: Schnee auf allem, was nach oben zeigt ----
    vec3 Ng = normalize(vNormal);
    float snow = indoor ? 0.0 : snowCover(vWorldPos, Ng, mat);
    if (snow > 0.002) {
        if (mat != MAT_SNOW) { // eigene Schneedecken bringen Farbe und Relief schon mit
            bool packed = mat == MAT_ASPHALT || mat == MAT_COBBLE;
            vec3 fresh = vec3(0.84, 0.87, 0.93) * (0.94 + 0.06 * n2(vWorldPos.xz * 9.0));
            vec3 dirty = vec3(0.56, 0.57, 0.62) * (0.85 + 0.3 * fbm2(vWorldPos.xz * 1.3));
            albedo = mix(albedo, packed ? dirty : fresh, snow);
            // weiche Verwehungen: Normale nach einem großen Rauschen neigen (nur auf flachen Flächen)
            vec2 q = vWorldPos.xz * 0.9;
            float h0 = fbm2(q);
            float hx = fbm2(q + vec2(0.05, 0.0));
            float hz = fbm2(q + vec2(0.0, 0.05));
            vec3 Ns = normalize(vec3(-(hx - h0) * 5.0, 1.0, -(hz - h0) * 5.0));
            Ns = normalize(mix(Ng, Ns, smoothstep(0.6, 0.95, Ng.y)));
            N = normalize(mix(N, Ns, snow));
            m.spec = mix(m.spec, 0.10, snow);
            m.gloss = mix(m.gloss, 10.0, snow);
        }
        gSnow = snow;
    }

    // ---- Eis: glasig, spiegelt den Himmel, an flachen Winkeln heller ----
    if (mat == MAT_ICE) {
        float fr = pow(1.0 - max(dot(N, V), 0.0), 3.0);
        vec3 skyRef = mix(vec3(0.62, 0.70, 0.82), vec3(0.90, 0.94, 1.0), clamp(reflect(-V, N).y, 0.0, 1.0));
        gEmission += skyRef * scene.ambient.rgb * (0.16 + 0.55 * fr);
        albedo *= 0.55;
    }

    // ---- Fluss: dunkles, fließendes Wasser, Eis am Ufer, treibende Schollen ----
    // Ecken-Farbe: r = Abstand zum Ufer (0 Ufer .. 1 Flussmitte), gb = Fließrichtung
    if (mat == MAT_WATER) {
        float t = scene.sunColor.w;
        float mid = vColor.r;
        vec2 flow = vColor.gb * 2.0 - 1.0;
        flow = dot(flow, flow) > 1e-4 ? normalize(flow) : vec2(1.0, 0.0);
        // Flusskarte: das Muster wird mit der Strömung verschoben, zwei versetzte Phasen werden
        // überblendet, damit es sich in Kurven nicht verzieht
        float speed = 0.25 + 0.45 * mid; // in der Mitte schneller
        vec2 gw = vec2(0.0);
        float floe = 0.0;
        float floeSnow = 0.0;
        for (int k = 0; k < 2; ++k) {
            float phase = fract(t / 24.0 + 0.5 * float(k));
            float wgt = 1.0 - abs(phase * 2.0 - 1.0);
            vec2 pf = vWorldPos.xz - flow * (phase * 24.0 * speed) + float(k) * vec2(13.7, 5.3);
            // Wellen: große Rauschwellen plus feines Kräuseln
            float h0 = fbm2(pf * 0.6) * 0.08 + n2(pf * 3.0) * 0.012;
            float hx = fbm2(pf * 0.6 + vec2(0.06, 0.0)) * 0.08 + n2(pf * 3.0 + vec2(0.3, 0.0)) * 0.012;
            float hz = fbm2(pf * 0.6 + vec2(0.0, 0.06)) * 0.08 + n2(pf * 3.0 + vec2(0.0, 0.3)) * 0.012;
            gw += vec2(hx - h0, hz - h0) / 0.1 * wgt;
            // Schollen: zufällige Platten in einem mitströmenden Raster
            vec2 cell = floor(pf / 3.2);
            float fl = 0.0;
            float fs = 0.0;
            for (int j = -1; j <= 1; ++j) {
                for (int i = -1; i <= 1; ++i) {
                    vec2 id = cell + vec2(i, j);
                    if (h12(id + 9.7 + float(k) * 31.0) > 0.16) {
                        continue;
                    }
                    vec2 c = (id + 0.25 + 0.5 * h22(id)) * 3.2;
                    float ang = h12(id + 4.1) * 6.2832;
                    vec2 d = mat2(cos(ang), sin(ang), -sin(ang), cos(ang)) * (pf - c);
                    float size = 0.45 + 0.85 * h12(id + 3.1);
                    float r = length(d * vec2(1.0, 1.35)) + (n2(d * 1.6 + id * 7.0) - 0.5) * 0.45 * size;
                    float f = smoothstep(size, size - 0.05, r);
                    if (f > fl) {
                        fl = f;
                        fs = smoothstep(size * 0.85, size * 0.35, r); // Schnee in der Mitte der Scholle
                    }
                }
            }
            float vis = smoothstep(0.12, 0.35, wgt); // Schollen tauchen am Phasenwechsel sanft auf und ab
            floe = max(floe, fl * vis);
            floeSnow = max(floeSnow, fs * fl * vis);
        }
        vec3 Nw = normalize(vec3(-gw.x, 1.0, -gw.y));

        // Eisrand: am Ufer festgefroren, ausgefranste Kante
        float rag = fbm2(vWorldPos.xz * 0.32) - 0.5 + (n2(vWorldPos.xz * 2.3) - 0.5) * 0.25;
        float iceLine = mid * 8.0 - 1.5 - rag * 2.2; // in Metern: ~1,5 m Eis am Ufer
        float ice = smoothstep(0.12, -0.12, iceLine);
        float iceEdge = smoothstep(0.5, 0.0, abs(iceLine)) * (1.0 - ice); // dunkle Kante am Wasser
        floe = clamp(floe, 0.0, 1.0);
        floe *= smoothstep(2.6, 3.4, mid * 8.0) * (1.0 - ice); // Schollen nur im offenen Wasser

        // offenes Wasser: dunkel, spiegelt den Himmel (Fresnel) und die Sonne
        float ndv = max(dot(Nw, V), 0.0);
        float fr = 0.02 + 0.98 * pow(1.0 - ndv, 5.0);
        vec3 R = reflect(-V, Nw);
        vec3 sky = mix(scene.skyColor.rgb * 0.9, scene.skyColor.rgb * vec3(0.78, 0.86, 1.0), clamp(R.y, 0.0, 1.0));
        vec3 deep = mix(vec3(0.030, 0.045, 0.050), vec3(0.010, 0.022, 0.032), mid);
        vec3 waterCol = deep * (scene.ambient.rgb * 0.6 + scene.sunColor.rgb * 0.25) + sky * fr * 0.85;
        float sunSpec = pow(max(dot(R, L), 0.0), 220.0) * (1.0 - scene.ambient.w);
        waterCol += scene.sunColor.rgb * sunSpec * 1.6;
        waterCol *= 1.0 - iceEdge * 0.35;

        // Eis und Schollen: bläulich-weiß, mit Schnee bestäubt
        float solid = max(ice, floe);
        float dust = max(ice * smoothstep(-0.15, -0.9, iceLine), floeSnow);
        dust = clamp(dust * (0.6 + 0.6 * fbm2(vWorldPos.xz * 1.7)), 0.0, 1.0);
        vec3 iceCol = mix(vec3(0.55, 0.68, 0.78), vec3(0.84, 0.87, 0.93), dust);

        albedo = mix(vec3(0.0), iceCol, solid);
        N = normalize(mix(Nw, vec3(0.0, 1.0, 0.0), solid));
        m.spec = mix(0.0, mix(0.5, 0.1, dust), solid);
        m.gloss = mix(16.0, mix(60.0, 10.0, dust), solid);
        gEmission += waterCol * (1.0 - solid);
        gSnow = dust * solid;
    }

    // Lampenglas: tagsüber blass, nachts hell leuchtend
    // Licht-Code der Instanz: 1 = ohne Strom, 2..12 = Haus zu 0..10 Zehnteln bewohnt, +20 = ausgewählt
    bool noPower = abs(vUnlit - 1.0) < 0.5;
    float roomLit = vUnlit < 0.5 ? 0.55 : noPower ? 0.0 : clamp((mod(vUnlit, 20.0) - 2.0) / 10.0, 0.0, 1.0) * 0.9;
    float roomShow = vUnlit > 19.5 ? 1.0 : 0.0;
    if (mat == MAT_EMISSIVE && !noPower) { // ohne Strom bleibt die Lampe aus
        gEmission += albedo * (0.15 + 3.5 * scene.ambient.w);
    }

    // Fenster mit Raum dahinter
    if (mat == MAT_GLASS && vRoomParams.y > 0.0) {
#ifdef FAST_GLASS
        float r = h12(vRoomOrigin.xz * 1.37 + vRoomOrigin.y * 3.1);
        float night = scene.ambient.w;
        float lit = (1.0 - r < roomLit) ? 0.1 + 0.6 * max(night, roomShow) : 0.04;
        gInterior = mix(vec3(0.05, 0.05, 0.06), vec3(1.0, 0.74, 0.45) * (0.4 + 1.2 * max(night, roomShow)), lit);
        gHasInterior = true;
#else
        gRoomUnlit = noPower ? 1.0 : 0.0;
        gRoomLit = roomLit;
        gRoomShow = roomShow;
        if (vRoomBox.w > 0.5) {
            gInterior = interiorColor(vWorldPos, vRoomOutward, vRoomTangent, scene.cameraPos.xyz, vRoomOrigin, vRoomParams,
                                      vRoomBox);
        } else {
            gInterior = interiorColor(vWorldPos, normalize(vNormal), T, scene.cameraPos.xyz, vRoomOrigin, vRoomParams,
                                      vec4(0.0));
        }
#endif
        gHasInterior = true;
    }

    vec3 color = scene.cameraPos.w > 0.5 ? shadeDream(albedo, N, L, V, m, mat)
                                         : shadeRealistic(albedo, N, L, V, m, mat);

    // ---- Winterdunst: die Ferne und der Rand des geladenen Geländes verschwimmen im Himmel ----
    float distCam = length(vWorldPos - scene.cameraPos.xyz);
    float focus = scene.view.y;
    // weit rausgezoomt: Dunst dünner (sonst verschwindet die ganze Stadt im Weiß)
    float hazeDensity = 0.003 * 160.0 / max(focus, 160.0);
    float haze = (1.0 - exp(-max(distCam - focus * 0.6, 0.0) * hazeDensity)) * 0.45;
    // endlose Welt: am Rand der Fern-Landschaft in den Dunst übergehen
    float R = scene.view.x;
    float worldEdge = smoothstep(R * 0.7, R, length(vWorldPos.xz - scene.weather.xz));
    float fog = clamp(max(haze * scene.skyColor.w, worldEdge), 0.0, 1.0);
    // Wetter-Nebel: dicht am Boden, nach oben dünner; weit rausgezoomt etwas schwächer, damit die Stadt erkennbar bleibt
    if (scene.climate.y > 0.0) {
        // weit rausgezoomt: dünner und erst ab kurz vor dem Blickpunkt (Nebelmeer um die Stadt)
        float fogD = scene.climate.y * 160.0 / max(focus, 160.0);
        float fogStart = max(focus - 160.0, 0.0) * 0.9;
        float above = max(vWorldPos.y - scene.weather.y, 0.0);
        float ground = exp(-above / 22.0);
        float dense = (1.0 - exp(-max(distCam - fogStart, 0.0) * fogD)) * mix(0.55, 1.0, ground);
        fog = max(fog, min(dense, 0.94));
    }
    color = mix(color, scene.skyColor.rgb, fog);
    color = applyOverlay(color, vWorldPos); // Übersichtskarte nach dem Dunst: auch in der Ferne deutlich
    outColor = vec4(max(color, 0.0), 1.0);
}
