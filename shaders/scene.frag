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

// Was hinter einer Scheibe zu sehen ist (wird in main() berechnet)
vec3 gInterior = vec3(0.0);
bool gHasInterior = false;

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
    vec3 offsetPos = worldPos + N * (0.03 + 0.08 * slope);

    vec4 lc = scene.lightViewProj * vec4(offsetPos, 1.0);
    vec3 p = lc.xyz / lc.w;
    vec2 uv = p.xy * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || p.z > 1.0) {
        return 1.0;
    }

    if (!soft) {
        return texture(shadowMap, vec3(uv, p.z));
    }

    // Weiche Miniatur-Schatten: viele Proben, leicht gedreht pro Pixel
    float angle = hash13(vec3(gl_FragCoord.xy, 1.0)) * 6.2831853;
    mat2 rot = mat2(cos(angle), -sin(angle), sin(angle), cos(angle));
    float radius = 3.5 * scene.screen.z;
    float sum = 0.0;
    for (int i = 0; i < 16; ++i) {
        sum += texture(shadowMap, vec3(uv + rot * kPoisson[i] * radius, p.z));
    }
    return sum / 16.0;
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
    vec3 c = mix(inside, sky, 0.10 + 0.5 * fr);
    float glint = pow(max(dot(R, L), 0.0), 180.0) * 1.8 * sh;
    return c + scene.sunColor.rgb * glint;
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
                 lampSpec * max(m.spec, 0.04);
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

    // --- Wolle / Filz (Bäume, Büsche, Efeu): faserig, weich, leicht durchscheinend ---
    bool wool = vWool > 0.5;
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
    float wrap = wool ? clamp((ndl + 0.6) / 1.6, 0.0, 1.0) : clamp((ndl + 0.3) / 1.3, 0.0, 1.0);
    float sh = shadowFactor(vWorldPos, N, L, true);
    float lit = wrap * sh;

    vec3 shadowTint = vec3(0.40, 0.36, 0.78);  // blau-violett
    vec3 skyTop = vec3(0.50, 0.55, 0.95);
    vec3 bounce = vec3(0.65, 0.48, 0.45);      // warmes Streulicht vom Boden
    vec3 ambient = mix(bounce, skyTop, N.y * 0.5 + 0.5) * 0.18 * scene.ambient.rgb;

    vec3 light = mix(shadowTint * 0.62 * scene.ambient.rgb, scene.sunColor.rgb, lit) + ambient;
    // Laternen und andere Lichter in der Nähe
    vec3 lampSpec;
    light += localLights(vWorldPos, N, V, wool ? 0.5 : 0.15, max(m.gloss, 16.0), lampSpec);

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
    color += specular(m, N, V, L, sh) + lampSpec * max(m.spec, 0.04);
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
    vec3 N = normalize(vNormal);
    vec3 L = normalize(scene.sunDir.xyz);
    vec3 V = normalize(scene.cameraPos.xyz - vWorldPos);
    vec3 albedo = obj.color.rgb * vColor;

    // Prozedurale Oberfläche: Muster, Relief, Glanz (Größe eines Pixels in Metern fürs Ausblenden)
    int mat = int(vMaterial + 0.5);
    vec3 T;
    vec3 B;
    surfaceFrame(N, T, B);
    vec2 uv = vec2(dot(vWorldPos, T), dot(vWorldPos, B));
    float fw = max(fwidth(uv.x), fwidth(uv.y));
    MatOut m = applyMaterial(mat, vWorldPos, albedo, N, fw, uv, T, B);
    albedo = m.albedo;

    // Lampenglas: tagsüber blass, nachts hell leuchtend
    if (mat == MAT_EMISSIVE) {
        gEmission = albedo * (0.15 + 3.5 * scene.ambient.w);
    }

    // Fenster mit Raum dahinter
    if (mat == MAT_GLASS && vRoomParams.y > 0.0) {
#ifdef FAST_GLASS
        float r = h12(vRoomOrigin.xz * 1.37 + vRoomOrigin.y * 3.1);
        float night = scene.ambient.w;
        float lit = r > 0.45 ? 0.1 + 0.6 * night : 0.04;
        gInterior = mix(vec3(0.05, 0.05, 0.06), vec3(1.0, 0.74, 0.45) * (0.4 + 1.2 * night), lit);
        gHasInterior = true;
#else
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
    outColor = vec4(max(color, 0.0), 1.0);
}
