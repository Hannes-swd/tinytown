// Punktlichter (Laternen) und Lichtkegel (Scheinwerfer). Muss zu Renderer.cpp passen (std430).
// Die Stadt ist in ein Raster geteilt; jede Zelle kennt die Lichter, die sie erreichen.
// So rechnet jeder Bildpunkt nur mit wenigen Lichtern, auch wenn es Hunderte gibt.

layout(std430, set = 0, binding = 3) readonly buffer LightData {
    vec4 grid;    // xy: Ursprung, z: Zellgröße, w: Zellen pro Seite
    uvec4 info;   // x: Anzahl Lichter, y: Plätze pro Zelle
    vec4 lights[3 * 1024]; // [3i] = Position + Radius, [3i+1] = Farbe + Stärke, [3i+2] = Richtung + cos(Kegel)
    uint cells[];
} lightData;

// Licht aller Lampen an diesem Punkt. wrap > 0: weicher um die Kanten (Wolle).
// Liefert das Licht, das auf die Fläche fällt (mit Albedo multiplizieren), spec = Glanz.
vec3 localLights(vec3 wp, vec3 N, vec3 V, float wrap, float gloss, out vec3 spec) {
    spec = vec3(0.0);
    vec3 sum = vec3(0.0);
    if (lightData.info.x == 0u) {
        return sum;
    }
    int side = int(lightData.grid.w);
    ivec2 c = ivec2(floor((wp.xz - lightData.grid.xy) / lightData.grid.z));
    if (c.x < 0 || c.y < 0 || c.x >= side || c.y >= side) {
        return sum;
    }
    uint slots = lightData.info.y;
    uint base = uint(c.y * side + c.x) * slots;
    uint count = lightData.cells[base];
    for (uint i = 0u; i < count; ++i) {
        uint li = lightData.cells[base + 1u + i];
        vec4 pr = lightData.lights[li * 3u];
        vec4 ci = lightData.lights[li * 3u + 1u];
        vec4 dc = lightData.lights[li * 3u + 2u];
        vec3 Lv = pr.xyz - wp;
        float d2 = dot(Lv, Lv);
        float r2 = pr.w * pr.w;
        if (d2 >= r2) {
            continue;
        }
        float d = sqrt(d2);
        vec3 L = Lv / max(d, 1e-4);
        // weich auslaufend bis zum Radius, nah an der Lampe hell (Lichtpfütze)
        float fall = clamp(1.0 - (d2 * d2) / (r2 * r2), 0.0, 1.0);
        float att = fall * fall / (d2 * 0.7 + 1.0);
        float ndl = clamp((dot(N, L) + wrap) / (1.0 + wrap), 0.0, 1.0);
        // Laternen strahlen vor allem nach unten (Schirm/Dach): darüber nur ein schwacher Schein
        float down = mix(0.18, 1.0, smoothstep(0.05, 0.75, L.y));
        if (dc.w > -1.5) {
            // Scheinwerfer: nur im Kegel, zum Rand weich, nah am Auto nicht grell
            down = smoothstep(dc.w, mix(dc.w, 1.0, 0.45), dot(-L, dc.xyz)) * smoothstep(0.6, 2.5, d);
        }
        vec3 col = ci.rgb * ci.w * att * down;
        sum += col * ndl;
        vec3 H = normalize(L + V);
        spec += col * pow(max(dot(N, H), 0.0), gloss) * step(0.0, dot(N, L));
    }
    return sum;
}
