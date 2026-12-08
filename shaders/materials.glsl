// Prozedurale Oberflächen: Muster, Relief und Glanz je Material.
// Die Nummern müssen zu src/render/Materials.h passen.
// Alle Maße in Metern (eine Ziegelreihe ist 7 cm hoch usw.).

const int MAT_NONE = 0;
const int MAT_BRICK = 1;
const int MAT_PLASTER = 2;
const int MAT_TILES = 3;
const int MAT_COPPER = 4;
const int MAT_COBBLE = 5;
const int MAT_ASPHALT = 6;
const int MAT_GRASS = 7;
const int MAT_WOOD = 8;
const int MAT_STONE = 9;
const int MAT_GRAVEL = 10;
const int MAT_SLABS = 11;
const int MAT_GLASS = 12;
const int MAT_HEDGE = 13;
const int MAT_METAL = 14;
const int MAT_PAINT = 15;
const int MAT_FABRIC = 16;
const int MAT_EMISSIVE = 17; // Lampenglas: leuchtet nachts selbst
const int MAT_ICE = 18;      // Eiszapfen: glasig, glänzend
const int MAT_SNOW = 19;     // Schneedecke (eigene Geometrie auf Dächern)
const int MAT_BARK = 20;     // Baumrinde mit Längsfurchen
const int MAT_NEEDLE = 21;   // Nadeln/Blätter
const int MAT_TURF = 22;     // geräumter Kunstrasen mit Mähstreifen (kaum Schnee)
const int MAT_CLEARGLASS = 23; // klares Glas: wird im Raster ausgespart, damit man hineinsieht
const int MAT_WATER = 24;      // Fluss mit Eisrand
const int MAT_CARPAINT = 25;   // Autolack: glatt, stark glänzend, kein Schnee (Dach ist eigene Rolle mit Schnee)

// ---------------------------------------------------------------------------
// Rauschen und Zellen in 2D
// ---------------------------------------------------------------------------
float h12(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

vec2 h22(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

float n2(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(h12(i), h12(i + vec2(1, 0)), f.x), mix(h12(i + vec2(0, 1)), h12(i + vec2(1, 1)), f.x), f.y);
}

float fbm2(vec2 p) {
    float sum = 0.0;
    float amp = 0.5;
    for (int i = 0; i < 4; ++i) {
        sum += amp * n2(p);
        p = p * 2.03 + 17.1;
        amp *= 0.5;
    }
    return sum;
}

// Zellen (Pflastersteine, Kies): x = Abstand zur Fuge, y = Zufallswert der Zelle
vec2 cells(vec2 p) {
    vec2 ip = floor(p);
    vec2 fp = fract(p);
    vec2 mr = vec2(0.0);
    vec2 mg = vec2(0.0);
    float md = 8.0;
    for (int j = -1; j <= 1; ++j) {
        for (int i = -1; i <= 1; ++i) {
            vec2 g = vec2(i, j);
            vec2 r = g + h22(ip + g) * 0.85 + 0.075 - fp;
            float d = dot(r, r);
            if (d < md) {
                md = d;
                mr = r;
                mg = g;
            }
        }
    }
    float edge = 8.0;
    for (int j = -2; j <= 2; ++j) {
        for (int i = -2; i <= 2; ++i) {
            vec2 g = mg + vec2(i, j);
            vec2 r = g + h22(ip + g) * 0.85 + 0.075 - fp;
            vec2 diff = r - mr;
            if (dot(diff, diff) > 1e-5) {
                edge = min(edge, dot(0.5 * (mr + r), normalize(diff)));
            }
        }
    }
    return vec2(edge, h12(ip + mg));
}

// ---------------------------------------------------------------------------
// Material-Auswertung
// ---------------------------------------------------------------------------
struct MatOut {
    vec3 albedo;
    float height;  // 0..1, für das Relief
    float relief;  // Tiefe des Reliefs in Metern
    float spec;    // Glanzstärke
    float gloss;   // Glanzschärfe
};

MatOut matDefault(vec3 base) {
    MatOut o;
    o.albedo = base;
    o.height = 0.0;
    o.relief = 0.0;
    o.spec = 0.0;
    o.gloss = 8.0;
    return o;
}

// Fugen in einem versetzten Raster (Ziegel, Steinblöcke). Liefert Maske (1 = Stein) und Zell-Id.
float bondMask(vec2 uv, vec2 size, float offset, float joint, out vec2 id) {
    vec2 b = uv / size;
    float row = floor(b.y);
    b.x += mod(row, 2.0) * offset;
    id = floor(b);
    vec2 f = fract(b);
    vec2 dm = min(f, 1.0 - f) * size;
    return smoothstep(joint * 0.4, joint, min(dm.x, dm.y));
}

MatOut evalMaterial(int m, vec2 uv, vec3 wp, vec3 base) {
    MatOut o = matDefault(base);

    if (m == MAT_BRICK) {
        vec2 id;
        float mask = bondMask(uv, vec2(0.24, 0.07), 0.5, 0.012, id);
        vec3 brick = base * (0.80 + 0.36 * h12(id));
        brick *= h12(id + 7.3) > 0.93 ? 0.70 : 1.0;          // einzelne dunkel gebrannte Steine
        brick *= 0.92 + 0.16 * n2(uv * 38.0);                // Körnung
        vec3 mortar = vec3(0.50, 0.47, 0.42) * (0.88 + 0.24 * n2(uv * 22.0));
        o.albedo = mix(mortar, brick, mask);
        o.height = mask * (0.8 + 0.2 * n2(uv * 30.0));
        o.relief = 0.006;
        o.spec = 0.04;
        o.gloss = 18.0;
    } else if (m == MAT_PLASTER) {
        float blot = fbm2(uv * 0.7);
        float grain = n2(uv * 45.0);
        vec3 c = base * (0.90 + 0.18 * blot) * (0.96 + 0.08 * grain);
        float grime = smoothstep(1.6, 0.0, wp.y - 0.16) * 0.16;               // Schmutz unten
        float streak = smoothstep(0.55, 0.9, n2(vec2(uv.x * 3.0, uv.y * 0.25))) * 0.07; // Regenstreifen
        o.albedo = c * (1.0 - grime - streak);
        o.height = grain * 0.5 + blot * 0.5;
        o.relief = 0.0015;
        o.spec = 0.02;
    } else if (m == MAT_TILES) {
        const float w = 0.24;
        const float h = 0.17;
        float row = floor(uv.y / h);
        float x = uv.x / w + mod(row, 2.0) * 0.5;
        float fx = fract(x);
        float fy = fract(uv.y / h);
        vec2 id = vec2(floor(x), row);
        float curve = sin(fx * 3.14159);                     // Wölbung jedes Ziegels
        float gap = smoothstep(0.0, 0.07, fx) * smoothstep(1.0, 0.93, fx);
        vec3 c = base * (0.84 + 0.30 * h12(id)) * (0.90 + 0.12 * curve);
        c *= mix(1.0, 0.55, smoothstep(0.80, 1.0, fy));      // Schatten unter der nächsten Reihe
        c *= mix(0.6, 1.0, gap);
        float moss = smoothstep(0.62, 0.82, fbm2(uv * 0.9 + 3.0));
        c = mix(c, vec3(0.16, 0.22, 0.08), moss * 0.55);     // etwas Moos
        o.albedo = c;
        o.height = ((1.0 - fy) * 0.55 + curve * 0.45) * gap;
        o.relief = 0.02;
        o.spec = 0.10;
        o.gloss = 26.0;
    } else if (m == MAT_COPPER) {
        float d = abs(fract(uv.x / 0.42 + 0.5) - 0.5) * 0.42;
        float seam = exp(-d * d / (0.012 * 0.012));            // Stehfalze
        float patina = fbm2(uv * vec2(1.5, 0.4));
        vec3 c = base * (0.82 + 0.34 * patina) * (0.92 + 0.08 * n2(vec2(uv.x * 6.0, uv.y * 0.5)));
        o.albedo = mix(c, c * 1.18, seam * 0.6);
        o.height = seam;
        o.relief = 0.012;
        o.spec = 0.14;
        o.gloss = 24.0;
    } else if (m == MAT_COBBLE) {
        vec2 v = cells(uv * 7.0);
        float edge = v.x / 7.0;
        float stone = smoothstep(0.004, 0.014, edge);
        vec3 s = base * (0.70 + 0.55 * v.y) * (0.92 + 0.16 * n2(uv * 40.0));
        vec3 joint = base * 0.45 + vec3(0.03, 0.025, 0.015);
        o.albedo = mix(joint, s, stone);
        o.height = stone * (0.55 + 0.45 * smoothstep(0.0, 0.05, edge));
        o.relief = 0.012;
        o.spec = 0.06;
        o.gloss = 16.0;
    } else if (m == MAT_ASPHALT) {
        float speck = n2(uv * 90.0);
        vec3 c = base * (0.88 + 0.24 * speck) * (0.92 + 0.16 * fbm2(uv * 0.35));
        float repair = smoothstep(0.66, 0.70, fbm2(uv * 0.12 + 3.0));   // Flicken
        o.albedo = c * mix(1.0, 0.82, repair);
        o.height = speck;
        o.relief = 0.001;
        o.spec = 0.03;
    } else if (m == MAT_TURF) {
        float stripe = step(0.5, fract(uv.x / 3.0));
        float fine = n2(uv * 60.0);
        float worn = smoothstep(0.55, 0.8, fbm2(uv * 0.25));
        o.albedo = base * mix(0.9, 1.07, stripe) * (0.88 + 0.24 * fine) * mix(1.0, 0.9, worn);
        o.height = fine;
        o.relief = 0.0008;
        o.spec = 0.03;
    } else if (m == MAT_GRASS) {
        float big = fbm2(uv * 0.18);
        float mid = n2(uv * 2.5);
        float fine = n2(uv * 55.0);
        vec3 c = base * (0.76 + 0.38 * big) * (0.9 + 0.2 * mid) * (0.78 + 0.44 * fine);
        c = mix(c, c * vec3(1.18, 1.08, 0.72), smoothstep(0.6, 0.85, mid) * 0.35); // trockene Stellen
        // Gänseblümchen und Butterblumen
        vec2 cell = floor(uv / 0.35);
        float hf = h12(cell);
        if (hf > 0.965) {
            vec2 fc = fract(uv / 0.35) - 0.5 - (h22(cell) - 0.5) * 0.6;
            float flower = smoothstep(0.10, 0.05, length(fc));
            vec3 fcol = hf > 0.988 ? vec3(1.0, 0.85, 0.2) : (hf > 0.977 ? vec3(0.95, 0.95, 0.9) : vec3(0.95, 0.45, 0.65));
            c = mix(c, fcol, flower);
        }
        o.albedo = c;
        o.height = fine * 0.7 + mid * 0.3;
        o.relief = 0.004;
        o.spec = 0.02;
    } else if (m == MAT_WOOD) {
        const float ph = 0.19;
        float plank = floor(uv.y / ph);
        float fy = fract(uv.y / ph);
        float lines = sin(uv.y * 95.0 + n2(vec2(uv.x * 3.0, plank)) * 7.0) * 0.5 + 0.5;
        float gap = smoothstep(0.0, 0.05, fy) * smoothstep(1.0, 0.95, fy);
        vec3 c = base * (0.84 + 0.22 * h12(vec2(plank, 3.0))) * (0.86 + 0.2 * lines);
        o.albedo = c * mix(0.55, 1.0, gap);
        o.height = gap * (0.7 + 0.3 * lines);
        o.relief = 0.003;
        o.spec = 0.05;
        o.gloss = 14.0;
    } else if (m == MAT_STONE) {
        vec2 id;
        float mask = bondMask(uv, vec2(0.55, 0.28), 0.37, 0.012, id);
        vec3 c = base * (0.84 + 0.26 * h12(id)) * (0.90 + 0.2 * fbm2(uv * 6.0));
        o.albedo = mix(base * 0.68, c, mask);
        o.height = mask * (0.7 + 0.3 * fbm2(uv * 8.0));
        o.relief = 0.006;
        o.spec = 0.04;
    } else if (m == MAT_GRAVEL) {
        vec2 v = cells(uv * 28.0);
        float pebble = smoothstep(0.0, 0.25, v.x);
        o.albedo = base * (0.62 + 0.7 * v.y) * mix(0.55, 1.0, pebble);
        o.height = pebble;
        o.relief = 0.006;
        o.spec = 0.03;
    } else if (m == MAT_SLABS) {
        vec2 id;
        float mask = bondMask(uv, vec2(0.5, 0.5), 0.0, 0.009, id);
        vec3 c = base * (0.90 + 0.14 * h12(id)) * (0.94 + 0.12 * n2(uv * 30.0));
        o.albedo = mix(base * 0.6, c, mask);
        o.height = mask;
        o.relief = 0.003;
        o.spec = 0.03;
    } else if (m == MAT_FABRIC) {
        float weave = sin(uv.x * 600.0) * sin(uv.y * 600.0);
        o.albedo = base * (0.94 + 0.06 * weave) * (0.95 + 0.1 * n2(uv * 8.0));
        o.height = weave * 0.5 + 0.5;
        o.relief = 0.0005;
    } else if (m == MAT_PAINT) {
        o.albedo = base * (0.97 + 0.06 * n2(uv * 20.0));
        o.spec = 0.22;
        o.gloss = 40.0;
    } else if (m == MAT_CARPAINT) {
        o.albedo = base;
        o.spec = 0.45;
        o.gloss = 90.0;
    } else if (m == MAT_METAL) {
        o.albedo = base * (0.92 + 0.12 * n2(uv * 15.0));
        o.spec = 0.4;
        o.gloss = 50.0;
    } else if (m == MAT_GLASS) {
        o.spec = 1.2;
        o.gloss = 180.0;
    } else if (m == MAT_BARK) {
        // Längsfurchen (entlang des Asts = uv.y bei senkrechten Flächen), Flechten-Flecken
        float furrow = n2(vec2(uv.x * 46.0, uv.y * 5.0)) * 0.7 + n2(vec2(uv.x * 110.0, uv.y * 12.0)) * 0.3;
        float ridge = smoothstep(0.32, 0.68, furrow);
        vec3 c = base * (0.55 + 0.6 * ridge) * (0.9 + 0.2 * n2(uv * 30.0));
        float lichen = smoothstep(0.66, 0.82, fbm2(uv * 2.4 + 9.0));
        o.albedo = mix(c, vec3(0.40, 0.46, 0.36), lichen * 0.45);
        o.height = ridge;
        o.relief = 0.004;
        o.spec = 0.02;
    } else if (m == MAT_NEEDLE) {
        float fine = n2(uv * 85.0);
        o.albedo = base * (0.68 + 0.55 * fine) * (0.85 + 0.3 * n2(uv * 9.0));
        o.height = fine;
        o.relief = 0.003;
        o.spec = 0.06;
        o.gloss = 20.0;
    } else if (m == MAT_SNOW) {
        float drift = fbm2(uv * 1.6);
        o.albedo = base * (0.94 + 0.06 * n2(uv * 24.0));
        o.height = drift * 0.8 + n2(uv * 18.0) * 0.2;
        o.relief = 0.025;
        o.spec = 0.10;
        o.gloss = 10.0;
    } else if (m == MAT_ICE) {
        o.albedo = base * (0.9 + 0.1 * n2(uv * 40.0));
        o.spec = 1.6;
        o.gloss = 140.0;
    }
    return o;
}

// Typische Größe des feinsten Musters (für das Ausblenden in der Ferne)
float featureSize(int m) {
    if (m == MAT_BRICK) return 0.07;
    if (m == MAT_TILES) return 0.17;
    if (m == MAT_COBBLE) return 0.14;
    if (m == MAT_STONE) return 0.28;
    if (m == MAT_GRAVEL) return 0.035;
    if (m == MAT_SLABS) return 0.5;
    if (m == MAT_WOOD) return 0.19;
    if (m == MAT_COPPER) return 0.42;
    if (m == MAT_GRASS) return 0.05;
    if (m == MAT_BARK) return 0.03;
    if (m == MAT_NEEDLE) return 0.02;
    if (m == MAT_SNOW) return 0.4;
    return 0.05;
}

// Tangentenrahmen aus der Normalen: T waagerecht, B entlang der Fläche nach oben
void surfaceFrame(vec3 n, out vec3 T, out vec3 B) {
    if (abs(n.y) > 0.92) {
        T = vec3(1.0, 0.0, 0.0);
        B = vec3(0.0, 0.0, 1.0);
    } else {
        T = normalize(cross(vec3(0.0, 1.0, 0.0), n));
        B = cross(n, T);
    }
}

// Wendet Muster und Relief an. fw = Weltgröße eines Pixels (Meter), für das Ausblenden.
MatOut applyMaterial(int m, vec3 wp, vec3 base, inout vec3 N, float fw, vec2 uv, vec3 T, vec3 B) {
    if (m == MAT_NONE || m == MAT_HEDGE) {
        return matDefault(base);
    }
    MatOut o = evalMaterial(m, uv, wp, base);
    // In der Ferne: Muster weich ausblenden statt flimmern
    float feat = featureSize(m);
    float detail = 1.0 - smoothstep(feat * 0.12, feat * 0.5, fw);
    vec3 avg = m == MAT_BRICK ? mix(vec3(0.50, 0.47, 0.42), base * 0.97, 0.82) : base * 0.96;
    o.albedo = mix(avg, o.albedo, detail);
    // Relief: Höhenunterschiede -> geneigte Normale
    if (o.relief > 0.0 && detail > 0.01) {
        const float eps = 0.004;
        float hu = evalMaterial(m, uv + vec2(eps, 0.0), wp, base).height;
        float hv = evalMaterial(m, uv + vec2(0.0, eps), wp, base).height;
        vec2 grad = vec2(hu - o.height, hv - o.height) / eps * o.relief * detail;
        N = normalize(N - (T * grad.x + B * grad.y));
    }
    return o;
}
