// Innenräume hinter Fenstern ("Interior Mapping"), realistische Fassung:
// Hinter jeder Scheibe liegt ein gedachter Raum. Der Sichtstrahl wird in diesen Raum verlängert und trifft
// Möbel, Wände, Boden oder Decke -> echte Perspektive, ohne dass es den Raum als Geometrie gibt.
//
// Möbel sind Abstandsfunktionen (SDF): runde Polster, gedrechselte Beine, Lampenschirme, Armaturen ...
// Der Strahl wird erst gegen die Hüllquader aller Möbel geprüft und nur in den getroffenen fein abgetastet.
// Danach: Material (Holz, Stoff, Leder, Keramik, Metall), Licht vom Fenster und von der Deckenlampe mit
// Schatten, Glanzlichter, weiche Abdunklung in Ecken und unter Möbeln.
//
// Gemeinsame Räume: Der Haus-Bau fasst nebeneinanderliegende Fenster zu Räumen zusammen; Eckräume gehören zu
// zwei Fassaden. Jeder Raum wird in seinem eigenen Rahmen (Hausachsen, Ursprung in der Raummitte)
// eingerichtet, deshalb sieht man durch alle seine Fenster dieselbe Einrichtung.
// Ohne Raumdaten (Code 0, z. B. Schaufenster) gibt es einen Einzelraum je Fenster.
//
// Neues Möbel: Konstante K_..., Größe in KIND_SIZE, Form in furnitureMap, Platz in den Katalogen (wallSet ...).
// Die Form muss in ihrem Hüllquader bleiben. Benötigt h12(), n2(), fbm2() aus materials.glsl.

// ---------------------------------------------------------------------------
// Raumtypen, Möbel, Materialien
// ---------------------------------------------------------------------------
const int ROOM_LIVING = 0;
const int ROOM_KITCHEN = 1;
const int ROOM_BED = 2;
const int ROOM_LIBRARY = 3;
const int ROOM_BATH = 4;
const int ROOM_DINING = 5;
const int ROOM_KIDS = 6;
const int ROOM_SHOP = 7;      // Lebensmittel / Bäckerei
const int ROOM_BOUTIQUE = 8;  // Kleidung
const int ROOM_BOOKSHOP = 9;

const int K_SOFA = 0;
const int K_ARMCHAIR = 1;
const int K_COFFEE = 2;
const int K_SHELF = 3;
const int K_FLOORLAMP = 4;
const int K_PLANT = 5;
const int K_TV = 6;
const int K_BED = 7;
const int K_WARDROBE = 8;
const int K_NIGHTSTAND = 9;
const int K_DRESSER = 10;
const int K_COUNTER = 11;
const int K_FRIDGE = 12;
const int K_STOVE = 13;
const int K_DINING = 14;
const int K_BATHTUB = 15;
const int K_SINK = 16;
const int K_TOILET = 17;
const int K_TOWELS = 18;
const int K_DESK = 19;
const int K_SHOPCOUNTER = 20;
const int K_DISPLAY = 21;
const int K_FIREPLACE = 22;
const int K_GOODSHELF = 23;
const int K_PIANO = 24;
const int K_CLOCK = 25;
const int K_CEILLAMP = 26;
const int K_SILL = 27;
const int K_TOYS = 28;
const int K_KIDBED = 29;
const int K_RACK = 30;
const int K_SIDEBOARD = 31;
const int K_NONE = -1;

// x = Breite entlang der Wand, y = Tiefe von der Wand weg, z = Höhe
const vec3 KIND_SIZE[32] = vec3[](
    vec3(2.05, 0.95, 0.90), vec3(0.88, 0.90, 1.05), vec3(1.10, 0.66, 0.72), vec3(1.00, 0.36, 2.25),  // Sofa, Sessel, Couchtisch, Bücherregal
    vec3(0.50, 0.50, 1.75), vec3(0.90, 0.90, 1.75), vec3(1.65, 0.46, 1.35), vec3(1.75, 2.15, 1.20),  // Stehlampe, Pflanze, TV, Bett
    vec3(1.40, 0.64, 2.25), vec3(0.50, 0.46, 1.05), vec3(1.10, 0.52, 1.90), vec3(1.50, 0.66, 2.25),  // Schrank, Nachttisch, Kommode, Küchenzeile
    vec3(0.72, 0.72, 1.95), vec3(0.64, 0.66, 2.35), vec3(1.60, 1.80, 1.05), vec3(1.80, 0.82, 1.00),  // Kühlschrank, Herd, Esstisch, Wanne
    vec3(0.80, 0.52, 1.95), vec3(0.44, 0.72, 0.95), vec3(0.60, 0.34, 1.70), vec3(1.40, 1.25, 1.20),  // Waschtisch, WC, Handtücher, Schreibtisch
    vec3(1.90, 0.75, 1.50), vec3(1.40, 0.90, 1.15), vec3(1.50, 0.50, 2.20), vec3(1.10, 0.46, 2.15),  // Theke, Auslage, Kamin, Warenregal
    vec3(1.50, 1.20, 1.40), vec3(0.52, 0.36, 2.15), vec3(0.90, 0.90, 0.95), vec3(0.62, 0.20, 0.45),  // Klavier, Standuhr, Deckenlampe, Fensterbank
    vec3(0.95, 0.60, 1.00), vec3(1.05, 2.00, 0.95), vec3(1.35, 0.56, 1.65), vec3(1.60, 0.50, 1.40)); // Spielzeug, Kinderbett, Kleiderständer, Anrichte

const int M_WOOD = 0;
const int M_WOODV = 1;   // Maserung senkrecht
const int M_FABRIC = 2;
const int M_FABRIC2 = 3;
const int M_LINEN = 4;
const int M_BLANKET = 5;
const int M_LEATHER = 6;
const int M_CERAMIC = 7;
const int M_STEEL = 8;
const int M_BRASS = 9;
const int M_BLACK = 10;
const int M_SHADE = 11;  // Lampenschirm
const int M_LEAF = 12;
const int M_TERRA = 13;
const int M_BOOK = 14;
const int M_SCREEN = 15;
const int M_MIRROR = 16;
const int M_LACQUER = 17; // lackierte Fronten (Küche, Schrank)
const int M_MARBLE = 18;
const int M_FIRE = 19;
const int M_BRICK = 20;
const int M_GOODS = 21;
const int M_TOWEL = 22;
const int M_PIANO = 23;
const int M_KEYS = 24;
const int M_TOY = 25;
const int M_SOIL = 26;
const int M_CLOTHES = 27;
const int M_FLOWER = 28;
const int M_PAPER = 29;
const int M_WATER = 30;
const int M_BREAD = 31;
const int M_DIAL = 32;

float gSeed = 0.0;
float gRoomUnlit = 0.0; // 1 = Haus ohne Strom: keine Lampe im Zimmer
float gRoomLit = 0.55;  // Anteil der Zimmer mit Licht (bewohnt)
float gRoomShow = 0.0;  // 1 = Haus ausgewählt: bewohnte Zimmer auch tagsüber hell
#ifdef ROOM_PREVIEW
int gPreviewRoom = 0;
#endif
float gFoot = 0.001;    // Größe eines Bildpunkts am Treffer (m): feine Muster darunter ausblenden
float rnd(float n) { return h12(vec2(gSeed * 17.31 + n * 3.7, n * 1.13 + gSeed)); }
// 1 = Muster dieser Größe (m) ist noch zu erkennen, 0 = feiner als ein Bildpunkt
float seen(float size) { return 1.0 - smoothstep(0.35, 0.9, gFoot / size); }

// ---------------------------------------------------------------------------
// Grundformen (Mitte c, halbe Maße h, Rundung r)
// ---------------------------------------------------------------------------
float bx(vec3 p, vec3 c, vec3 h, float r) {
    vec3 d = abs(p - c) - h + r;
    return length(max(d, 0.0)) + min(max(d.x, max(d.y, d.z)), 0.0) - r;
}
float cy(vec3 p, vec3 c, float rad, float h, float r) { // stehend
    vec2 d = vec2(length(p.xz - c.xz) - rad, abs(p.y - c.y) - h) + r;
    return length(max(d, 0.0)) + min(max(d.x, d.y), 0.0) - r;
}
float cx(vec3 p, vec3 c, float rad, float h, float r) { return cy(p.yxz, c.yxz, rad, h, r); } // entlang x
float cz(vec3 p, vec3 c, float rad, float h, float r) { return cy(p.xzy, c.xzy, rad, h, r); } // entlang z
float el(vec3 p, vec3 c, vec3 r) {
    vec3 q = p - c;
    float k0 = length(q / r);
    float k1 = length(q / (r * r));
    return k0 * (k0 - 1.0) / max(k1, 1e-4);
}
float sp(vec3 p, vec3 c, float r) { return length(p - c) - r; }
// Kegelstumpf mit Boden bei c, unten r0, oben r1, Höhe h; hohl = dünne Wand
float cone(vec3 p, vec3 c, float r0, float r1, float h, bool hollow) {
    vec3 q = p - c;
    float r = mix(r0, r1, clamp(q.y / h, 0.0, 1.0));
    float d = length(q.xz) - r;
    if (hollow) {
        d = abs(d) - 0.008;
    }
    return max(d * 0.92, abs(q.y - h * 0.5) - h * 0.5);
}
// Stab von a nach b
float rodSd(vec3 p, vec3 a, vec3 b, float r) {
    vec3 pa = p - a;
    vec3 ba = b - a;
    return length(pa - ba * clamp(dot(pa, ba) / dot(ba, ba), 0.0, 1.0)) - r;
}
void U(inout vec2 r, float d, int m) {
    if (d < r.x) {
        r = vec2(d, float(m));
    }
}
// Vier Beine (gespiegelt), nach unten schmaler
float legs(vec3 p, vec2 at, float h, float rad) {
    vec3 q = vec3(abs(p.x) - at.x, p.y, abs(p.z) - at.y);
    return max(length(q.xz) - mix(rad * 0.6, rad, clamp(q.y / h, 0.0, 1.0)), abs(q.y - h * 0.5) - h * 0.5);
}
// Stuhl: Sitzmitte im Ursprung am Boden, Lehne bei +z
float chairSd(vec3 p, out float cushion) {
    float d = legs(p, vec2(0.17, 0.17), 0.45, 0.02);
    d = min(d, bx(p, vec3(0.0, 0.445, 0.0), vec3(0.21, 0.02, 0.21), 0.015));
    vec3 q = p;
    q.z -= 0.19 + max(p.y - 0.45, 0.0) * 0.14;
    q.x = abs(q.x);
    d = min(d, bx(q, vec3(0.185, 0.71, 0.0), vec3(0.016, 0.27, 0.014), 0.01));
    d = min(d, bx(q, vec3(0.0, 0.95, 0.0), vec3(0.2, 0.04, 0.014), 0.012));
    d = min(d, bx(q, vec3(0.0, 0.66, 0.0), vec3(0.18, 0.02, 0.01), 0.008));
    q.x = abs(q.x - 0.06) ;
    d = min(d, bx(q, vec3(0.035, 0.8, 0.0), vec3(0.01, 0.14, 0.007), 0.006));
    cushion = bx(p, vec3(0.0, 0.48, -0.01), vec3(0.19, 0.028, 0.19), 0.026);
    return d;
}
// Strauß in einer Vase (Fuß im Ursprung)
void vaseSd(inout vec2 r, vec3 p, float s, int body) {
    p /= s;
    float prof = 0.045 + 0.028 * sin(clamp(p.y / 0.2, 0.0, 1.0) * 4.3 + 0.2);
    U(r, max((length(p.xz) - prof) * 0.8, abs(p.y - 0.1) - 0.1) * s, body);
    float d = 1.0;
    for (int i = 0; i < 3; ++i) {
        float a = float(i) * 2.1 + 0.5;
        vec3 c = vec3(cos(a) * 0.07, 0.29 + 0.035 * float(i), sin(a) * 0.07);
        U(r, rodSd(p, vec3(0.0, 0.16, 0.0), c, 0.004) * s, M_LEAF);
        d = min(d, sp(p, c, 0.042) + 0.008 * sin(p.x * 90.0) * sin(p.y * 90.0) * sin(p.z * 90.0));
    }
    U(r, d * 0.7 * s, M_FLOWER);
    U(r, (el(p, vec3(0.0, 0.225, 0.0), vec3(0.08, 0.035, 0.08)) + 0.006 * sin(p.x * 70.0) * sin(p.z * 70.0)) * 0.7 * s, M_LEAF);
}
// Tischlampe: Fuß im Ursprung
void lampSd(inout vec2 r, vec3 p, float h) {
    U(r, cy(p, vec3(0.0, 0.012, 0.0), 0.065, 0.012, 0.006), M_BRASS);
    U(r, cy(p, vec3(0.0, h * 0.35, 0.0), 0.008, h * 0.35, 0.002), M_BRASS);
    U(r, el(p, vec3(0.0, h * 0.25, 0.0), vec3(0.05, h * 0.2, 0.05)), M_CERAMIC);
    U(r, cone(p, vec3(0.0, h * 0.58, 0.0), 0.125, 0.075, h * 0.4, false), M_SHADE);
}
// Wiederholte Reihen (Bücher, Waren ...): Abstand bis zur nächsten Zelle. Begrenzt nur die Schrittweite.
float gCell = 1e3;
// Reihe aus Büchern oder Waren: x entlang des Bretts, y ab Brett, z = Rückwand 0 bis Tiefe
float rowSd(vec3 p, float cell, float maxH, float dep, float salt, float fill) {
    float id = floor(p.x / cell);
    float a = h12(vec2(id, salt));
    float b = h12(vec2(id + 31.0, salt + 5.0));
    float edge = cell * 0.5 - abs(p.x - (id + 0.5) * cell);
    float d = 1.0;
    if (h12(vec2(floor(id / 5.0), salt + 9.0)) < fill) {
        float hgt = maxH * (0.72 + 0.28 * a);
        d = bx(p, vec3((id + 0.5) * cell, hgt * 0.5, dep * 0.5 * (0.8 + 0.2 * b)), vec3(cell * 0.46, hgt * 0.5, dep * 0.5 * (0.8 + 0.2 * b)),
               0.004);
    }
    gCell = edge + 0.006;
    return d;
}

// ---------------------------------------------------------------------------
// Formen der Möbel. q: x entlang der Wand ab Mitte, y Höhe, z Abstand von der Wand. s: Zufall 0..1
// Ergebnis: x = Abstand, y = Material
// ---------------------------------------------------------------------------
vec2 furnitureMap(int k, vec3 q, float s) {
    vec2 r = vec2(1.0, 0.0);
    vec3 a = vec3(abs(q.x), q.yz);
    switch (k) {
    case K_SOFA: {
        int cloth = s < 0.3 ? M_LEATHER : M_FABRIC;
        U(r, bx(q, vec3(0.0, 0.24, 0.49), vec3(0.98, 0.12, 0.43), 0.04), cloth);
        vec3 b = q;
        b.z += (b.y - 0.4) * 0.16; // Lehne schräg
        U(r, bx(b, vec3(0.0, 0.52, 0.16), vec3(0.98, 0.33, 0.11), 0.08), cloth);
        U(r, bx(a, vec3(0.90, 0.38, 0.50), vec3(0.10, 0.25, 0.42), 0.085), cloth);
        U(r, bx(a, vec3(0.40, 0.42, 0.58), vec3(0.393, 0.085, 0.36), 0.055) - 0.008 * cos(a.x * 4.0 - 1.6), cloth);
        b.x = a.x;
        U(r, bx(b, vec3(0.40, 0.66, 0.31), vec3(0.385, 0.19, 0.085), 0.075), cloth);
        vec3 k1 = q - vec3(-0.62, 0.63, 0.46); // Kissen
        k1.xy = vec2(k1.x * 0.94 + k1.y * 0.34, k1.y * 0.94 - k1.x * 0.34);
        U(r, el(k1, vec3(0.0), vec3(0.24, 0.23, 0.09)), M_FABRIC2);
        U(r, el(q, vec3(0.64, 0.62, 0.46), vec3(0.22, 0.21, 0.09)), M_LINEN);
        if (s > 0.55) { // Decke über der Armlehne
            U(r, bx(q, vec3(0.90, 0.42, 0.62), vec3(0.125, 0.235, 0.17), 0.09) + 0.004 * sin(q.z * 60.0), M_BLANKET);
        }
        U(r, legs(q - vec3(0.0, 0.0, 0.5), vec2(0.88, 0.34), 0.13, 0.026), M_WOODV);
        break;
    }
    case K_ARMCHAIR: {
        int cloth = s < 0.5 ? M_LEATHER : M_FABRIC2;
        U(r, bx(q, vec3(0.0, 0.26, 0.48), vec3(0.36, 0.10, 0.36), 0.05), cloth);
        U(r, bx(q, vec3(0.0, 0.40, 0.52), vec3(0.265, 0.075, 0.34), 0.06), cloth);
        vec3 b = q;
        b.z += (b.y - 0.4) * 0.18;
        U(r, bx(b, vec3(0.0, 0.70, 0.22), vec3(0.34, 0.33, 0.085), 0.08), cloth);
        vec3 w = vec3(abs(b.x), b.yz);
        U(r, bx(w, vec3(0.355, 0.78, 0.33), vec3(0.05, 0.19, 0.13), 0.048), cloth); // Ohren
        U(r, bx(a, vec3(0.355, 0.43, 0.50), vec3(0.068, 0.16, 0.35), 0.065), cloth);
        U(r, el(q, vec3(0.03, 0.58, 0.40), vec3(0.19, 0.16, 0.08)), M_LINEN);
        U(r, legs(q - vec3(0.0, 0.0, 0.48), vec2(0.30, 0.30), 0.17, 0.024), M_WOODV);
        break;
    }
    case K_COFFEE: {
        vec3 p = q - vec3(0.0, 0.0, 0.33);
        if (s < 0.45) { // runder Marmortisch
            U(r, cy(p, vec3(0.0, 0.40, 0.0), 0.32, 0.013, 0.008), M_MARBLE);
            U(r, cy(p, vec3(0.0, 0.2, 0.0), 0.022, 0.19, 0.004), M_BRASS);
            U(r, cy(p, vec3(0.0, 0.012, 0.0), 0.18, 0.012, 0.006), M_BRASS);
        } else {
            U(r, bx(p, vec3(0.0, 0.40, 0.0), vec3(0.54, 0.02, 0.32), 0.012), M_WOOD);
            U(r, bx(p, vec3(0.0, 0.16, 0.0), vec3(0.47, 0.012, 0.25), 0.008), M_WOOD);
            U(r, legs(p, vec2(0.48, 0.26), 0.39, 0.025), M_WOODV);
            U(r, bx(p, vec3(0.2, 0.2, 0.0), vec3(0.13, 0.025, 0.1), 0.004), M_BOOK);
        }
        U(r, bx(p, vec3(-0.17, 0.432, 0.08), vec3(0.11, 0.012, 0.08), 0.003), M_BOOK);
        U(r, bx(p, vec3(-0.16, 0.452, 0.07), vec3(0.09, 0.008, 0.065), 0.003), M_PAPER);
        vaseSd(r, p - vec3(0.12, 0.418, -0.06), 0.8, M_CERAMIC);
        U(r, max(cy(p, vec3(0.1, 0.45, 0.16), 0.035, 0.032, 0.006), -cy(p, vec3(0.1, 0.47, 0.16), 0.029, 0.03, 0.0)), M_CERAMIC);
        break;
    }
    case K_SHELF: {
        U(r, bx(a, vec3(0.485, 1.11, 0.175), vec3(0.014, 1.11, 0.17), 0.003), M_WOODV);
        U(r, bx(q, vec3(0.0, 1.11, 0.012), vec3(0.485, 1.1, 0.008), 0.001), M_WOODV);
        U(r, bx(q, vec3(0.0, 2.215, 0.18), vec3(0.5, 0.02, 0.18), 0.008), M_WOOD);
        float row = clamp(floor(q.y / 0.365), 0.0, 5.0);
        vec3 p = vec3(q.x, q.y - row * 0.365, q.z);
        float bi = clamp(floor(q.y / 0.365 + 0.5), 0.0, 6.0);
        U(r, bx(q, vec3(0.0, 0.02 + bi * 0.365, 0.175), vec3(0.475, 0.013, 0.16), 0.003), M_WOOD);
        float inside = bx(p, vec3(0.0, 0.19, 0.16), vec3(0.47, 0.17, 0.16), 0.0);
        U(r, max(rowSd(p - vec3(0.0, 0.035, 0.02), 0.042, 0.29, 0.24, row + floor(s * 90.0), 0.8), inside) * 0.8, M_BOOK);
        if (inside > 0.04) {
            gCell = 1e3; // vor dem Regal: normal weit springen
        }
        // dazwischen Deko: Kugel, Dose
        U(r, sp(p, vec3(0.3 - 0.55 * h12(vec2(row, s)), 0.10, 0.27), 0.055), h12(vec2(row, s + 2.0)) < 0.5 ? M_BRASS : M_CERAMIC);
        break;
    }
    case K_FLOORLAMP: {
        vec3 p = q - vec3(0.0, 0.0, 0.25);
        U(r, cy(p, vec3(0.0, 0.015, 0.0), 0.15, 0.015, 0.01), M_BRASS);
        if (s < 0.5) { // Dreibein
            for (int i = 0; i < 3; ++i) {
                float w = float(i) * 2.0944 + 0.4;
                U(r, rodSd(p, vec3(cos(w) * 0.2, 0.01, sin(w) * 0.2), vec3(0.0, 1.35, 0.0), 0.014), M_WOODV);
            }
        } else {
            U(r, cy(p, vec3(0.0, 0.7, 0.0), 0.011, 0.7, 0.003), M_BRASS);
        }
        U(r, cone(p, vec3(0.0, 1.36, 0.0), 0.235, 0.17, 0.34, false), M_SHADE);
        break;
    }
    case K_PLANT: {
        vec3 p = q - vec3(0.0, 0.0, 0.45);
        U(r, cone(p, vec3(0.0, 0.0, 0.0), 0.13, 0.185, 0.34, false), s < 0.5 ? M_TERRA : M_CERAMIC);
        U(r, cy(p, vec3(0.0, 0.335, 0.0), 0.165, 0.01, 0.0), M_SOIL);
        if (s < 0.65) { // große Blätter in Etagen
            U(r, rodSd(p, vec3(0.0, 0.3, 0.0), vec3(0.03, 1.45, 0.02), 0.014), M_LEAF);
            float d = 1.0;
            for (int j = 0; j < 4; ++j) {
                float fj = float(j);
                float n = 7.0 - fj;
                float w = atan(p.z, p.x) + fj * 0.7 + s * 6.0;
                float c = 6.28318 / n;
                w = mod(w + c * 0.5, c) - c * 0.5;
                float rad = length(p.xz);
                vec3 l = vec3(cos(w) * rad, p.y - (0.62 + fj * 0.25), sin(w) * rad);
                float len = 0.21 - 0.022 * fj;
                float t = 0.45 + 0.13 * fj; // Neigung
                l.xy = vec2(l.x * cos(t) + l.y * sin(t), l.y * cos(t) - l.x * sin(t));
                l.y += l.x * l.x * 0.9 - abs(l.z) * 0.35;
                d = min(d, el(l, vec3(len, 0.0, 0.0), vec3(len, 0.014, 0.075)));
            }
            U(r, d * 0.55, M_LEAF);
        } else { // Bäumchen mit dichter Krone
            U(r, rodSd(p, vec3(0.0, 0.3, 0.0), vec3(0.0, 1.1, 0.0), 0.02), M_WOODV);
            float d = sp(p, vec3(0.0, 1.32, 0.0), 0.33);
            if (d < 0.12) {
                d += 0.045 * sin(p.x * 37.0) * sin(p.y * 41.0) * sin(p.z * 35.0) + 0.02 * sin(p.x * 83.0 + p.y * 71.0) * sin(p.z * 79.0);
            }
            U(r, d * 0.5, M_LEAF);
        }
        break;
    }
    case K_TV: {
        U(r, bx(q, vec3(0.0, 0.31, 0.22), vec3(0.80, 0.16, 0.20), 0.012), M_WOOD);
        U(r, bx(a, vec3(0.40, 0.31, 0.415), vec3(0.385, 0.135, 0.010), 0.004), M_LACQUER);
        U(r, legs(q - vec3(0.0, 0.0, 0.22), vec2(0.7, 0.14), 0.15, 0.02), M_WOODV);
        U(r, bx(q, vec3(0.0, 0.94, 0.12), vec3(0.62, 0.36, 0.018), 0.008), M_BLACK);
        U(r, bx(q, vec3(0.0, 0.945, 0.137), vec3(0.605, 0.343, 0.003), 0.001), M_SCREEN);
        U(r, bx(q, vec3(0.0, 0.52, 0.12), vec3(0.05, 0.07, 0.012), 0.004), M_BLACK);
        U(r, bx(q, vec3(0.0, 0.48, 0.13), vec3(0.17, 0.008, 0.10), 0.004), M_BLACK);
        U(r, bx(q, vec3(0.0, 0.505, 0.30), vec3(0.33, 0.028, 0.04), 0.02), M_BLACK);
        vaseSd(r, q - vec3(-0.71, 0.47, 0.2), 0.85, M_CERAMIC);
        break;
    }
    case K_BED: {
        U(r, bx(q, vec3(0.0, 0.62, 0.055), vec3(0.86, 0.50, 0.045), 0.04) + 0.008 * cos(q.x * 14.5) * step(0.5, q.y), s < 0.6 ? M_FABRIC2 : M_WOOD);
        U(r, bx(q, vec3(0.0, 0.25, 1.11), vec3(0.83, 0.10, 1.02), 0.02), s < 0.6 ? M_FABRIC2 : M_WOOD);
        U(r, bx(q, vec3(0.0, 0.43, 1.11), vec3(0.80, 0.11, 1.00), 0.06), M_LINEN);
        // Bettdecke mit Falten, hängt seitlich über
        float fold = 0.012 * sin(q.x * 7.0 + sin(q.z * 5.0) * 1.5) + 0.008 * sin(q.z * 13.0 + q.x * 5.0);
        U(r, (bx(q, vec3(0.0, 0.445, 1.38), vec3(0.85, 0.155, 0.76), 0.09) - fold) * 0.85, M_BLANKET);
        U(r, (bx(q, vec3(0.0, 0.47, 0.70), vec3(0.85, 0.145, 0.14), 0.08) - fold * 0.6) * 0.85, M_LINEN); // umgeschlagen
        vec3 p = a - vec3(0.41, 0.66, 0.33);
        p.yz = vec2(p.y * 0.85 + p.z * 0.52, p.z * 0.85 - p.y * 0.52);
        U(r, el(p, vec3(0.0), vec3(0.35, 0.11, 0.24)) * 0.8, M_LINEN);
        U(r, el(q, vec3(0.05, 0.70, 0.52), vec3(0.24, 0.17, 0.09)), M_FABRIC);
        U(r, legs(q - vec3(0.0, 0.0, 1.1), vec2(0.76, 0.95), 0.16, 0.028), M_WOODV);
        break;
    }
    case K_WARDROBE: {
        int front = s < 0.5 ? M_LACQUER : M_WOODV;
        U(r, bx(q, vec3(0.0, 1.13, 0.30), vec3(0.67, 1.05, 0.29), 0.008), front);
        U(r, bx(q, vec3(0.0, 2.20, 0.31), vec3(0.70, 0.035, 0.32), 0.015), front);
        float door = bx(a, vec3(0.335, 1.13, 0.60), vec3(0.322, 1.0, 0.012), 0.004);
        door = max(door, -bx(a, vec3(0.335, 1.55, 0.615), vec3(0.235, 0.48, 0.009), 0.004)); // Kassetten
        door = max(door, -bx(a, vec3(0.335, 0.58, 0.615), vec3(0.235, 0.34, 0.009), 0.004));
        U(r, door, front);
        U(r, cy(a, vec3(0.055, 1.05, 0.628), 0.006, 0.09, 0.003), M_BRASS);
        U(r, legs(q - vec3(0.0, 0.0, 0.3), vec2(0.58, 0.22), 0.09, 0.03), M_WOODV);
        break;
    }
    case K_NIGHTSTAND: {
        U(r, bx(q, vec3(0.0, 0.36, 0.22), vec3(0.235, 0.17, 0.20), 0.01), M_WOOD);
        vec3 p = vec3(q.x, abs(q.y - 0.36), q.z);
        U(r, bx(p, vec3(0.0, 0.08, 0.422), vec3(0.215, 0.072, 0.009), 0.004), M_WOOD);
        U(r, sp(p, vec3(0.0, 0.08, 0.44), 0.013), M_BRASS);
        U(r, legs(q - vec3(0.0, 0.0, 0.22), vec2(0.19, 0.15), 0.2, 0.018), M_WOODV);
        lampSd(r, q - vec3(-0.04, 0.53, 0.2), 0.46);
        U(r, bx(q, vec3(0.14, 0.545, 0.29), vec3(0.055, 0.013, 0.08), 0.003), M_BOOK);
        break;
    }
    case K_DRESSER: {
        U(r, bx(q, vec3(0.0, 0.50, 0.24), vec3(0.54, 0.36, 0.23), 0.012), M_WOOD);
        float i = clamp(floor((q.y - 0.16) / 0.23), 0.0, 2.0);
        vec3 p = vec3(a.x, q.y - 0.16 - i * 0.23 - 0.115, q.z);
        U(r, bx(p, vec3(0.26, 0.0, 0.472), vec3(0.247, 0.103, 0.010), 0.005), M_WOOD);
        U(r, sp(p, vec3(0.26, 0.0, 0.492), 0.014), M_BRASS);
        U(r, legs(q - vec3(0.0, 0.0, 0.24), vec2(0.47, 0.17), 0.15, 0.024), M_WOODV);
        U(r, cz(q, vec3(0.0, 1.40, 0.035), 0.42, 0.018, 0.01), M_BRASS); // runder Spiegel
        U(r, cz(q, vec3(0.0, 1.40, 0.055), 0.395, 0.004, 0.001), M_MIRROR);
        vaseSd(r, q - vec3(-0.40, 0.865, 0.25), 0.9, M_CERAMIC);
        U(r, cy(q, vec3(0.36, 0.91, 0.26), 0.028, 0.045, 0.01), M_MIRROR);
        U(r, cy(q, vec3(0.27, 0.895, 0.30), 0.035, 0.03, 0.008), M_BRASS);
        U(r, bx(q, vec3(0.32, 0.868, 0.27), vec3(0.13, 0.006, 0.10), 0.004), M_MARBLE);
        break;
    }
    case K_COUNTER: {
        U(r, bx(q, vec3(0.0, 0.48, 0.29), vec3(0.75, 0.39, 0.28), 0.004), M_LACQUER);
        U(r, bx(q, vec3(0.0, 0.05, 0.26), vec3(0.75, 0.05, 0.25), 0.002), M_BLACK);
        float ix = clamp(floor(q.x / 0.5 + 0.5), -1.0, 1.0);
        vec3 p = vec3(q.x - ix * 0.5, q.yz);
        float d = bx(p, vec3(0.0, 0.48, 0.578), vec3(0.243, 0.375, 0.011), 0.003);
        d = max(d, -bx(p, vec3(0.0, 0.46, 0.592), vec3(0.18, 0.29, 0.008), 0.003));
        U(r, d, M_LACQUER);
        U(r, cx(p, vec3(0.0, 0.81, 0.606), 0.006, 0.07, 0.002), M_BRASS);
        float top = bx(q, vec3(0.0, 0.895, 0.31), vec3(0.75, 0.02, 0.31), 0.006);
        float bowl = bx(q, vec3(0.35, 0.87, 0.31), vec3(0.23, 0.12, 0.19), 0.04);
        U(r, max(top, -bowl), M_MARBLE);
        U(r, max(abs(bx(q, vec3(0.35, 0.87, 0.31), vec3(0.235, 0.12, 0.195), 0.04)) - 0.004, q.y - 0.912), M_STEEL);
        // Armatur
        U(r, rodSd(q, vec3(0.35, 0.91, 0.09), vec3(0.35, 1.18, 0.09), 0.012), M_STEEL);
        U(r, rodSd(q, vec3(0.35, 1.18, 0.09), vec3(0.35, 1.20, 0.27), 0.010), M_STEEL);
        // Hängeschränke
        U(r, bx(q, vec3(0.0, 1.88, 0.17), vec3(0.75, 0.36, 0.165), 0.004), M_LACQUER);
        U(r, bx(p, vec3(0.0, 1.88, 0.342), vec3(0.243, 0.35, 0.010), 0.004), M_LACQUER);
        U(r, cx(p, vec3(0.0, 1.57, 0.364), 0.006, 0.05, 0.002), M_BRASS);
        // Kleinkram: Brett, Kanne, Dosen, Obst
        U(r, bx(q - vec3(0.0, 0.0, 0.06 - (q.y - 0.9) * 0.2), vec3(-0.12, 1.08, 0.0), vec3(0.11, 0.165, 0.010), 0.01), M_WOODV);
        U(r, cone(q, vec3(-0.38, 0.915, 0.28), 0.085, 0.06, 0.17, false), M_STEEL);
        U(r, rodSd(q, vec3(-0.31, 0.98, 0.28), vec3(-0.25, 1.06, 0.28), 0.012), M_STEEL);
        U(r, cy(q, vec3(-0.62, 0.985, 0.16), 0.048, 0.07, 0.012), M_CERAMIC);
        U(r, cy(q, vec3(-0.51, 0.965, 0.14), 0.042, 0.05, 0.012), M_CERAMIC);
        U(r, sp(q, vec3(-0.6, 0.955, 0.42), 0.04), M_TOY);
        U(r, sp(q, vec3(-0.53, 0.95, 0.46), 0.036), M_TOY);
        break;
    }
    case K_FRIDGE: {
        U(r, bx(q, vec3(0.0, 0.96, 0.33), vec3(0.345, 0.94, 0.31), 0.03), s < 0.5 ? M_STEEL : M_LACQUER);
        U(r, bx(q, vec3(0.0, 1.38, 0.652), vec3(0.340, 0.51, 0.022), 0.02), s < 0.5 ? M_STEEL : M_LACQUER);
        U(r, bx(q, vec3(0.0, 0.45, 0.652), vec3(0.340, 0.41, 0.022), 0.02), s < 0.5 ? M_STEEL : M_LACQUER);
        U(r, cy(q, vec3(0.27, 1.17, 0.695), 0.010, 0.20, 0.004), M_STEEL);
        U(r, cy(q, vec3(0.27, 0.70, 0.695), 0.010, 0.12, 0.004), M_STEEL);
        U(r, bx(q, vec3(-0.1, 1.52, 0.676), vec3(0.06, 0.08, 0.002), 0.001), M_PAPER);
        U(r, bx(q, vec3(0.05, 1.44, 0.676), vec3(0.045, 0.035, 0.002), 0.001), M_TOY);
        break;
    }
    case K_STOVE: {
        U(r, bx(q, vec3(0.0, 0.46, 0.30), vec3(0.315, 0.44, 0.29), 0.008), M_STEEL);
        U(r, bx(q, vec3(0.0, 0.43, 0.598), vec3(0.27, 0.23, 0.010), 0.006), M_BLACK);
        U(r, cx(q, vec3(0.0, 0.69, 0.632), 0.010, 0.25, 0.004), M_STEEL);
        float ix = clamp(floor(q.x / 0.12 + 0.5), -2.0, 2.0);
        U(r, cz(vec3(q.x - ix * 0.12, q.yz), vec3(0.0, 0.81, 0.61), 0.022, 0.016, 0.004), M_BLACK);
        U(r, bx(q, vec3(0.0, 0.906, 0.30), vec3(0.315, 0.008, 0.29), 0.004), M_BLACK);
        vec3 p = vec3(q.x - 0.14, q.y - 0.915, q.z - 0.20); // Topf
        U(r, cy(p, vec3(0.0, 0.075, 0.0), 0.105, 0.072, 0.012), M_TOY);
        U(r, el(p, vec3(0.0, 0.148, 0.0), vec3(0.106, 0.022, 0.106)), M_STEEL);
        U(r, sp(p, vec3(0.0, 0.18, 0.0), 0.016), M_BLACK);
        U(r, cx(p, vec3(0.0, 0.11, 0.0), 0.012, 0.145, 0.004), M_STEEL);
        U(r, cy(q, vec3(-0.15, 0.935, 0.40), 0.095, 0.02, 0.008), M_BLACK); // Pfanne
        // Dunstabzug: Haube und Schacht
        vec3 h = q - vec3(0.0, 1.62, 0.0);
        float w = mix(0.31, 0.11, smoothstep(0.05, 0.28, h.y));
        U(r, max(max(abs(h.x) - w, h.z - (0.10 + w * 1.15)) * 0.7, max(abs(h.y - 0.36) - 0.36, -h.z)), M_STEEL);
        break;
    }
    case K_DINING: {
        vec3 p = q - vec3(0.0, 0.0, 0.90);
        U(r, bx(p, vec3(0.0, 0.745, 0.0), vec3(0.76, 0.020, 0.42), 0.012), M_WOOD);
        U(r, bx(vec3(abs(p.x), p.y, abs(p.z)), vec3(0.0, 0.68, 0.36), vec3(0.66, 0.045, 0.012), 0.004), M_WOOD);
        U(r, legs(p, vec2(0.68, 0.35), 0.73, 0.036), M_WOODV);
        vec3 c = vec3(abs(p.x) - 0.36, p.y, abs(p.z) - 0.56);
        float cushion;
        float ch = chairSd(c, cushion);
        U(r, ch, M_WOODV);
        U(r, cushion, M_FABRIC2);
        // gedeckt: Teller, Gläser, Schale mit Obst
        vec3 t = vec3(abs(p.x) - 0.36, p.y - 0.766, abs(p.z) - 0.27);
        U(r, el(t, vec3(0.0, 0.006, 0.0), vec3(0.115, 0.010, 0.115)), M_CERAMIC);
        U(r, cy(t, vec3(0.16, 0.05, -0.08), 0.028, 0.05, 0.004), M_MIRROR);
        if (s < 0.5) {
            vaseSd(r, p - vec3(0.0, 0.765, 0.0), 0.75, M_CERAMIC);
        } else {
            U(r, max(sp(p, vec3(0.0, 0.88, 0.0), 0.13), p.y - 0.84), M_CERAMIC);
            U(r, sp(vec3(abs(p.x), p.y, p.z), vec3(0.045, 0.86, 0.02), 0.042), M_TOY);
            U(r, sp(p, vec3(0.0, 0.87, -0.05), 0.042), M_TOY);
        }
        break;
    }
    case K_BATHTUB: {
        vec3 p = q - vec3(0.0, 0.0, 0.42);
        float w = 1.0 + 0.10 * smoothstep(0.15, 0.6, p.y); // oben weiter
        vec3 e = vec3(p.x / w, p.y, p.z / w);
        float o = bx(e, vec3(0.0, 0.37, 0.0), vec3(0.78, 0.23, 0.34), 0.22);
        float i = bx(e, vec3(0.0, 0.46, 0.0), vec3(0.73, 0.25, 0.29), 0.19);
        U(r, max(o, -i) * 0.9, M_CERAMIC);
        U(r, max(i, p.y - 0.47), M_WATER);
        U(r, sp(vec3(abs(p.x) - 0.52, p.y, abs(p.z) - 0.2), vec3(0.0, 0.07, 0.0), 0.06), M_BRASS); // Löwenfüße
        U(r, rodSd(p, vec3(0.80, 0.55, -0.30), vec3(0.80, 0.86, -0.30), 0.016), M_BRASS);
        U(r, rodSd(p, vec3(0.80, 0.86, -0.30), vec3(0.62, 0.80, -0.20), 0.014), M_BRASS);
        U(r, bx(p, vec3(-0.25, 0.625, 0.0), vec3(0.09, 0.010, 0.39), 0.006), M_WOOD); // Ablage
        U(r, cy(p, vec3(-0.25, 0.68, 0.12), 0.025, 0.05, 0.006), M_CERAMIC);
        U(r, bx(p, vec3(0.30, 0.52, 0.375), vec3(0.17, 0.14, 0.014), 0.012), M_TOWEL);
        break;
    }
    case K_SINK: {
        U(r, bx(q, vec3(0.0, 0.42, 0.24), vec3(0.37, 0.33, 0.22), 0.008), M_LACQUER);
        U(r, bx(a, vec3(0.185, 0.42, 0.468), vec3(0.178, 0.315, 0.008), 0.004), M_LACQUER);
        U(r, sp(a, vec3(0.04, 0.55, 0.482), 0.011), M_BRASS);
        U(r, bx(q, vec3(0.0, 0.77, 0.25), vec3(0.40, 0.018, 0.25), 0.006), M_MARBLE);
        float o = el(q, vec3(0.0, 0.86, 0.27), vec3(0.22, 0.13, 0.17));
        U(r, max(max(o, q.y - 0.88), -el(q, vec3(0.0, 0.875, 0.27), vec3(0.20, 0.10, 0.15))), M_CERAMIC);
        U(r, rodSd(q, vec3(0.0, 0.79, 0.06), vec3(0.0, 1.02, 0.06), 0.012), M_BRASS);
        U(r, rodSd(q, vec3(0.0, 1.02, 0.06), vec3(0.0, 1.00, 0.20), 0.010), M_BRASS);
        U(r, bx(q, vec3(0.0, 1.52, 0.02), vec3(0.32, 0.40, 0.016), 0.015), M_BLACK);
        U(r, bx(q, vec3(0.0, 1.52, 0.036), vec3(0.302, 0.382, 0.003), 0.001), M_MIRROR);
        U(r, cy(q, vec3(0.31, 0.84, 0.16), 0.028, 0.05, 0.01), M_CERAMIC);
        U(r, cy(q, vec3(-0.31, 0.83, 0.20), 0.03, 0.04, 0.008), M_MIRROR);
        break;
    }
    case K_TOILET: {
        U(r, bx(q, vec3(0.0, 0.66, 0.10), vec3(0.20, 0.19, 0.085), 0.03), M_CERAMIC);
        U(r, bx(q, vec3(0.0, 0.862, 0.10), vec3(0.21, 0.016, 0.095), 0.012), M_CERAMIC);
        U(r, cy(q, vec3(0.0, 0.885, 0.10), 0.022, 0.008, 0.003), M_STEEL);
        U(r, el(q, vec3(0.0, 0.32, 0.42), vec3(0.18, 0.17, 0.26)), M_CERAMIC);
        U(r, bx(q, vec3(0.0, 0.17, 0.32), vec3(0.11, 0.17, 0.18), 0.07), M_CERAMIC);
        U(r, max(el(q, vec3(0.0, 0.435, 0.43), vec3(0.195, 0.05, 0.27)), 0.415 - q.y), M_CERAMIC);
        break;
    }
    case K_TOWELS: {
        U(r, bx(a, vec3(0.28, 0.84, 0.16), vec3(0.012, 0.84, 0.15), 0.004), M_WOODV);
        float i = clamp(floor((q.y - 0.1) / 0.38), 0.0, 3.0);
        vec3 p = vec3(q.x, q.y - 0.1 - i * 0.38, q.z);
        U(r, bx(p, vec3(0.0, 0.0, 0.16), vec3(0.28, 0.012, 0.15), 0.004), M_WOOD);
        float fold = clamp(floor(p.y / 0.055), 0.0, 3.0);
        if (i < 2.5) {
            U(r, bx(vec3(a.x, p.y - fold * 0.055, p.z), vec3(0.135, 0.042, 0.16), vec3(0.12, 0.026, 0.13), 0.024), M_TOWEL);
        } else {
            U(r, cy(p, vec3(-0.12, 0.09, 0.16), 0.045, 0.075, 0.012), M_CERAMIC);
            vaseSd(r, p - vec3(0.12, 0.012, 0.16), 0.8, M_CERAMIC);
        }
        U(r, bx(q, vec3(0.0, 1.66, 0.16), vec3(0.29, 0.012, 0.155), 0.004), M_WOOD);
        break;
    }
    case K_DESK: {
        U(r, bx(q, vec3(0.0, 0.745, 0.32), vec3(0.69, 0.018, 0.31), 0.008), M_WOOD);
        U(r, bx(q, vec3(0.47, 0.41, 0.31), vec3(0.20, 0.32, 0.28), 0.008), M_WOOD);
        float i = clamp(floor((q.y - 0.1) / 0.21), 0.0, 2.0);
        vec3 p = vec3(q.x, q.y - 0.1 - i * 0.21 - 0.105, q.z);
        U(r, bx(p, vec3(0.47, 0.0, 0.592), vec3(0.185, 0.095, 0.008), 0.004), M_WOOD);
        U(r, sp(p, vec3(0.47, 0.0, 0.608), 0.012), M_BRASS);
        U(r, legs(vec3(q.x + 0.35, q.y, q.z - 0.32), vec2(0.29, 0.26), 0.73, 0.024), M_WOODV);
        // Bildschirm, Tastatur, Lampe, Bücherstapel
        U(r, bx(q, vec3(-0.12, 1.00, 0.14), vec3(0.27, 0.165, 0.010), 0.006), M_BLACK);
        U(r, bx(q, vec3(-0.12, 1.00, 0.151), vec3(0.258, 0.152, 0.002), 0.001), M_SCREEN);
        U(r, bx(q, vec3(-0.12, 0.80, 0.14), vec3(0.025, 0.04, 0.01), 0.004), M_BLACK);
        U(r, bx(q, vec3(-0.12, 0.772, 0.42), vec3(0.19, 0.007, 0.06), 0.004), M_BLACK);
        lampSd(r, q - vec3(0.50, 0.763, 0.18), 0.42);
        U(r, bx(q, vec3(-0.55, 0.80, 0.22), vec3(0.09, 0.035, 0.12), 0.003), M_BOOK);
        float cushion;
        vec3 c = q - vec3(-0.15, 0.0, 0.86);
        U(r, chairSd(c, cushion), M_WOODV);
        U(r, cushion, M_LEATHER);
        break;
    }
    case K_SHOPCOUNTER: {
        U(r, bx(q, vec3(0.0, 0.42, 0.37), vec3(0.93, 0.42, 0.34), 0.008), M_WOOD);
        float ix = clamp(floor(q.x / 0.45 + 0.5), -1.0, 1.0);
        U(r, bx(vec3(q.x - ix * 0.6, q.yz), vec3(0.0, 0.45, 0.715), vec3(0.26, 0.30, 0.010), 0.008), M_LACQUER);
        U(r, bx(q, vec3(0.0, 0.86, 0.37), vec3(0.95, 0.022, 0.37), 0.008), M_MARBLE);
        // Vitrine mit Gebäck
        U(r, bx(vec3(abs(q.x + 0.4) - 0.46, q.yz), vec3(0.0, 1.08, 0.40), vec3(0.010, 0.20, 0.24), 0.003), M_BRASS);
        U(r, bx(q, vec3(-0.4, 1.285, 0.40), vec3(0.47, 0.010, 0.25), 0.003), M_MARBLE);
        U(r, bx(q, vec3(-0.4, 1.08, 0.40), vec3(0.45, 0.008, 0.20), 0.002), M_MIRROR);
        float i = floor(q.x / 0.13);
        float lv = q.y > 1.08 ? 1.115 : 0.91;
        vec3 p = vec3(q.x - (i + 0.5) * 0.13, q.y - lv, abs(q.z - 0.42) - 0.09);
        float hh = h12(vec2(i, lv + s));
        float g = max(el(p, vec3(0.0), vec3(0.048 + 0.012 * hh, 0.030 + 0.014 * hh, 0.055)), abs(q.x + 0.4) - 0.44);
        if (abs(q.x + 0.4) < 0.47 && abs(q.y - 1.05) < 0.2 && q.z < 0.62) {
            gCell = 0.075 - abs(p.x);
        }
        U(r, g * 0.8, M_BREAD);
        // Kasse
        U(r, bx(q, vec3(0.45, 0.96, 0.32), vec3(0.17, 0.075, 0.16), 0.02), M_BLACK);
        vec3 k1 = q - vec3(0.45, 1.13, 0.30);
        U(r, bx(k1, vec3(0.0), vec3(0.14, 0.095, 0.02), 0.01), M_BLACK);
        U(r, bx(k1, vec3(0.0, 0.0, -0.022), vec3(0.125, 0.08, 0.002), 0.001), M_SCREEN);
        vaseSd(r, q - vec3(0.80, 0.882, 0.40), 1.0, M_CERAMIC);
        break;
    }
    case K_DISPLAY: {
        vec3 p = q - vec3(0.0, 0.0, 0.45);
        U(r, bx(p, vec3(0.0, 0.70, 0.0), vec3(0.68, 0.022, 0.43), 0.01), M_WOOD);
        U(r, legs(p, vec2(0.60, 0.36), 0.69, 0.035), M_WOODV);
        U(r, bx(p, vec3(0.0, 0.18, 0.0), vec3(0.62, 0.015, 0.37), 0.006), M_WOOD);
        U(r, bx(p, vec3(0.0, 0.83, 0.0), vec3(0.36, 0.11, 0.20), 0.008), M_WOOD); // Podest
        vec2 id = clamp(floor(p.xz / vec2(0.21, 0.20)), vec2(-3.0, -2.0), vec2(2.0, 1.0));
        vec2 c = (id + 0.5) * vec2(0.21, 0.20);
        bool up = abs(c.x) < 0.36 && abs(c.y) < 0.20;
        vec3 l = vec3(p.x - c.x, p.y - (up ? 0.94 : 0.722), p.z - c.y);
        float h = h12(id + s * 40.0);
        float d = h < 0.4 ? cy(l, vec3(0.0, 0.07, 0.0), 0.055, 0.07, 0.012)
                          : (h < 0.75 ? bx(l, vec3(0.0, 0.05, 0.0), vec3(0.075, 0.05, 0.06), 0.008) : el(l, vec3(0.0, 0.04, 0.0), vec3(0.08, 0.042, 0.06)));
        float e = min(0.115 - abs(l.x), 0.11 - abs(l.z)) + 0.01; // Zellgrenze: nicht über den Nachbarn springen
        if (e > 0.015 && l.y < 0.2) {
            gCell = e;
        }
        U(r, d * 0.85, M_GOODS);
        break;
    }
    case K_FIREPLACE: {
        float body = bx(q, vec3(0.0, 0.55, 0.19), vec3(0.70, 0.55, 0.18), 0.01);
        float hole = bx(q, vec3(0.0, 0.40, 0.24), vec3(0.36, 0.36, 0.20), 0.02);
        U(r, max(body, -hole), M_MARBLE);
        U(r, bx(a, vec3(0.52, 0.52, 0.385), vec3(0.10, 0.50, 0.02), 0.012), M_MARBLE);
        U(r, bx(q, vec3(0.0, 0.93, 0.385), vec3(0.62, 0.075, 0.02), 0.012), M_MARBLE);
        U(r, bx(q, vec3(0.0, 1.125, 0.23), vec3(0.75, 0.028, 0.23), 0.012), M_MARBLE);
        U(r, bx(q, vec3(0.0, 0.40, 0.06), vec3(0.36, 0.36, 0.02), 0.0), M_BRICK);
        U(r, bx(q, vec3(0.0, 0.018, 0.30), vec3(0.72, 0.018, 0.20), 0.004), M_MARBLE);
        U(r, cx(q, vec3(0.0, 0.10, 0.21), 0.045, 0.24, 0.01), M_WOOD);
        U(r, cx(q - vec3(0.0, 0.05 * q.x, 0.0), vec3(0.0, 0.17, 0.17), 0.04, 0.20, 0.01), M_WOOD);
        float tm = scene.sunColor.w * 3.0;
        vec3 f = q;
        f.x += 0.03 * sin(q.y * 14.0 - tm * 2.0 + s * 9.0);
        float fl = min(el(f, vec3(0.0, 0.27, 0.19), vec3(0.10, 0.20, 0.05)), min(el(f, vec3(-0.13, 0.22, 0.19), vec3(0.06, 0.13, 0.04)),
                                                                               el(f, vec3(0.14, 0.20, 0.19), vec3(0.06, 0.12, 0.04))));
        U(r, fl * 0.7, M_FIRE);
        // Sims: Spiegel, Kerzen, Uhr
        U(r, bx(q, vec3(0.0, 1.66, 0.025), vec3(0.44, 0.42, 0.018), 0.012), M_BRASS);
        U(r, bx(q, vec3(0.0, 1.66, 0.044), vec3(0.405, 0.385, 0.003), 0.001), M_MIRROR);
        vec3 c = vec3(a.x - 0.58, q.y, q.z);
        U(r, cy(c, vec3(0.0, 1.17, 0.22), 0.03, 0.02, 0.008), M_BRASS);
        U(r, cy(c, vec3(0.0, 1.27, 0.22), 0.012, 0.09, 0.003), M_PAPER);
        U(r, el(c, vec3(0.0, 1.385, 0.22), vec3(0.008, 0.022, 0.008)), M_SHADE);
        U(r, cz(q, vec3(0.22, 1.235, 0.22), 0.08, 0.035, 0.012), M_BRASS);
        U(r, cz(q, vec3(0.22, 1.235, 0.256), 0.065, 0.003, 0.001), M_DIAL);
        break;
    }
    case K_GOODSHELF: {
        U(r, bx(a, vec3(0.535, 1.05, 0.22), vec3(0.014, 1.05, 0.21), 0.004), M_WOODV);
        U(r, bx(q, vec3(0.0, 1.05, 0.015), vec3(0.535, 1.05, 0.010), 0.001), M_WOODV);
        float bi = clamp(floor(q.y / 0.42 + 0.5), 0.0, 5.0);
        U(r, bx(q, vec3(0.0, 0.03 + bi * 0.41, 0.22), vec3(0.53, 0.014, 0.21), 0.004), M_WOOD);
        float row = clamp(floor((q.y - 0.03) / 0.41), 0.0, 4.0);
        float cell = h12(vec2(row, s)) < 0.5 ? 0.105 : 0.15;
        float id = floor(q.x / cell);
        vec3 p = vec3(q.x - (id + 0.5) * cell, q.y - 0.045 - row * 0.41, q.z);
        float h = h12(vec2(floor(id / 2.0) + row * 7.0, s * 31.0));
        float hh = 0.10 + 0.07 * h;
        float d = h < 0.5 ? min(cy(p, vec3(0.0, hh, 0.27), cell * 0.40, hh, 0.012), cy(p, vec3(0.0, hh * 2.0 + 0.015, 0.27), cell * 0.27, 0.02, 0.004))
                          : bx(p, vec3(0.0, hh, 0.22), vec3(cell * 0.45, hh, 0.16), 0.006);
        d = max(d, abs(q.x) - 0.51);
        gCell = cell * 0.5 - abs(p.x) + 0.012;
        U(r, d * 0.85, M_GOODS);
        break;
    }
    case K_PIANO: {
        U(r, bx(q, vec3(0.0, 0.63, 0.17), vec3(0.73, 0.61, 0.15), 0.010), M_PIANO);
        U(r, bx(q, vec3(0.0, 1.25, 0.18), vec3(0.75, 0.015, 0.18), 0.008), M_PIANO);
        U(r, bx(q, vec3(0.0, 0.66, 0.42), vec3(0.73, 0.055, 0.17), 0.012), M_PIANO);
        U(r, bx(q, vec3(0.0, 0.722, 0.48), vec3(0.62, 0.010, 0.085), 0.003), M_KEYS);
        U(r, bx(a, vec3(0.67, 0.31, 0.53), vec3(0.03, 0.31, 0.03), 0.012), M_PIANO);
        vec3 n = q - vec3(0.0, 0.93, 0.37 + (0.93 - q.y) * 0.25);
        U(r, bx(n, vec3(0.0), vec3(0.20, 0.14, 0.006), 0.002), M_PAPER);
        U(r, bx(a, vec3(0.55, 0.62, 0.335), vec3(0.006, 0.006, 0.02), 0.003), M_BRASS);
        vec3 h = q - vec3(0.0, 0.0, 0.98); // Hocker
        U(r, bx(h, vec3(0.0, 0.48, 0.0), vec3(0.33, 0.045, 0.17), 0.035), M_LEATHER);
        U(r, legs(h, vec2(0.27, 0.12), 0.45, 0.022), M_PIANO);
        lampSd(r, q - vec3(0.55, 1.265, 0.18), 0.13);
        U(r, bx(q, vec3(-0.45, 1.32, 0.16), vec3(0.07, 0.055, 0.008), 0.004), M_BRASS);
        break;
    }
    case K_CLOCK: {
        U(r, bx(q, vec3(0.0, 0.20, 0.17), vec3(0.24, 0.20, 0.16), 0.012), M_WOODV);
        U(r, bx(q, vec3(0.0, 0.93, 0.15), vec3(0.17, 0.55, 0.12), 0.010), M_WOODV);
        U(r, bx(q, vec3(0.0, 0.95, 0.270), vec3(0.11, 0.42, 0.006), 0.004), M_BLACK);
        U(r, cz(q, vec3(0.05 * sin(scene.sunColor.w * 3.14), 0.68, 0.284), 0.052, 0.005, 0.003), M_BRASS);
        U(r, cy(q, vec3(0.0, 0.98, 0.282), 0.004, 0.28, 0.001), M_BRASS);
        U(r, bx(q, vec3(0.0, 1.74, 0.17), vec3(0.235, 0.255, 0.155), 0.012), M_WOODV);
        U(r, max(cz(q, vec3(0.0, 1.93, 0.17), 0.20, 0.17, 0.01), 1.93 - q.y), M_WOOD);
        U(r, cz(q, vec3(0.0, 1.74, 0.327), 0.185, 0.008, 0.004), M_BRASS);
        U(r, cz(q, vec3(0.0, 1.74, 0.336), 0.165, 0.004, 0.001), M_DIAL);
        break;
    }
    case K_CEILLAMP: { // hängt: Decke bei y = 0,95
        vec3 p = q - vec3(0.0, 0.0, 0.45);
        U(r, cy(p, vec3(0.0, 0.935, 0.0), 0.06, 0.015, 0.006), M_BRASS);
        if (s < 0.35) { // Kronleuchter
            U(r, cy(p, vec3(0.0, 0.62, 0.0), 0.012, 0.32, 0.003), M_BRASS);
            U(r, sp(p, vec3(0.0, 0.34, 0.0), 0.055), M_BRASS);
            float w = atan(p.z, p.x);
            w = mod(w + 0.5236, 1.0472) - 0.5236;
            float rad = length(p.xz);
            vec3 l = vec3(cos(w) * rad, p.y, sin(w) * rad);
            U(r, rodSd(l, vec3(0.03, 0.34, 0.0), vec3(0.20, 0.25, 0.0), 0.009), M_BRASS);
            U(r, rodSd(l, vec3(0.20, 0.25, 0.0), vec3(0.32, 0.33, 0.0), 0.009), M_BRASS);
            U(r, cy(l, vec3(0.32, 0.34, 0.0), 0.035, 0.007, 0.003), M_BRASS);
            U(r, cone(l, vec3(0.32, 0.38, 0.0), 0.055, 0.032, 0.09, false), M_SHADE);
        } else if (s < 0.7) { // großer Stoffschirm
            U(r, cy(p, vec3(0.0, 0.65, 0.0), 0.005, 0.28, 0.001), M_BLACK);
            U(r, cy(p, vec3(0.0, 0.26, 0.0), 0.30, 0.125, 0.008), M_SHADE);
        } else { // Glaskugel mit Messingfassung
            U(r, cy(p, vec3(0.0, 0.65, 0.0), 0.006, 0.28, 0.001), M_BRASS);
            U(r, cy(p, vec3(0.0, 0.40, 0.0), 0.05, 0.03, 0.008), M_BRASS);
            U(r, sp(p, vec3(0.0, 0.23, 0.0), 0.155), M_SHADE);
        }
        break;
    }
    case K_SILL: { // auf der Fensterbank
        vec3 p = q - vec3(0.0, 0.0, 0.10);
        if (s < 0.4) { // Kräuter- oder Blumentopf
            U(r, cone(p, vec3(0.0), 0.05, 0.068, 0.11, false), M_TERRA);
            float d = sp(p, vec3(0.0, 0.19, 0.0), 0.085);
            U(r, (d + 0.018 * sin(p.x * 95.0) * sin(p.y * 90.0) * sin(p.z * 99.0)) * 0.55, M_LEAF);
            U(r, sp(vec3(abs(p.x), p.y, p.z), vec3(0.045, 0.26, -0.03), 0.02), M_FLOWER);
        } else if (s < 0.7) {
            vaseSd(r, p, 1.0, M_CERAMIC);
        } else { // Kerzen und Bücher
            U(r, cy(p, vec3(-0.12, 0.07, 0.0), 0.028, 0.07, 0.004), M_PAPER);
            U(r, cy(p, vec3(-0.04, 0.045, 0.02), 0.028, 0.045, 0.004), M_PAPER);
            U(r, el(p, vec3(-0.12, 0.158, 0.0), vec3(0.007, 0.02, 0.007)), M_SHADE);
            U(r, el(p, vec3(-0.04, 0.108, 0.02), vec3(0.007, 0.02, 0.007)), M_SHADE);
            U(r, bx(p, vec3(0.13, 0.02, 0.0), vec3(0.10, 0.02, 0.07), 0.003), M_BOOK);
            U(r, bx(p, vec3(0.12, 0.053, 0.0), vec3(0.085, 0.012, 0.06), 0.003), M_BOOK);
        }
        break;
    }
    case K_TOYS: {
        // Teddy
        vec3 p = q - vec3(-0.22, 0.0, 0.30);
        vec3 m = vec3(abs(p.x), p.yz);
        U(r, el(p, vec3(0.0, 0.20, 0.0), vec3(0.15, 0.19, 0.13)), M_FABRIC2);
        U(r, sp(p, vec3(0.0, 0.45, 0.02), 0.12), M_FABRIC2);
        U(r, sp(m, vec3(0.095, 0.545, 0.0), 0.042), M_FABRIC2);
        U(r, el(p, vec3(0.0, 0.42, 0.13), vec3(0.055, 0.045, 0.04)), M_LINEN);
        U(r, sp(m, vec3(0.042, 0.48, 0.13), 0.013), M_BLACK);
        U(r, sp(p, vec3(0.0, 0.44, 0.168), 0.015), M_BLACK);
        U(r, rodSd(m, vec3(0.13, 0.30, 0.03), vec3(0.19, 0.14, 0.10), 0.045), M_FABRIC2);
        U(r, rodSd(m, vec3(0.08, 0.07, 0.05), vec3(0.13, 0.06, 0.22), 0.055), M_FABRIC2);
        // Bauklötze, Ball
        U(r, bx(q, vec3(0.20, 0.07, 0.25), vec3(0.07, 0.07, 0.07), 0.008), M_TOY);
        U(r, bx(q, vec3(0.36, 0.07, 0.30), vec3(0.07, 0.07, 0.07), 0.008), M_TOY);
        U(r, bx(q, vec3(0.28, 0.21, 0.27), vec3(0.07, 0.07, 0.07), 0.008), M_TOY);
        U(r, sp(q, vec3(0.12, 0.09, 0.47), 0.09), M_TOY);
        break;
    }
    case K_KIDBED: {
        U(r, bx(q, vec3(0.0, 0.47, 0.045), vec3(0.50, 0.46, 0.025), 0.02), M_LACQUER);
        U(r, bx(a, vec3(0.47, 0.31, 1.955), vec3(0.028, 0.31, 0.028), 0.014), M_LACQUER);
        U(r, bx(q, vec3(0.0, 0.585, 1.955), vec3(0.46, 0.022, 0.018), 0.01), M_LACQUER);
        U(r, bx(q, vec3(0.0, 0.22, 1.955), vec3(0.46, 0.05, 0.016), 0.01), M_LACQUER);
        U(r, bx(vec3(q.x - clamp(floor(q.x / 0.11 + 0.5), -3.0, 3.0) * 0.11, q.yz), vec3(0.0, 0.4, 1.955), vec3(0.011, 0.18, 0.011), 0.008), M_LACQUER);
        U(r, bx(a, vec3(0.485, 0.32, 1.0), vec3(0.018, 0.13, 0.94), 0.012), M_LACQUER);
        U(r, bx(q, vec3(0.0, 0.34, 1.0), vec3(0.46, 0.10, 0.93), 0.05), M_LINEN);
        float fold = 0.012 * sin(q.x * 9.0 + q.z * 4.0) + 0.006 * sin(q.z * 17.0);
        U(r, (bx(q, vec3(0.0, 0.40, 1.25), vec3(0.465, 0.10, 0.66), 0.07) - fold) * 0.85, M_BLANKET);
        U(r, el(q, vec3(0.0, 0.50, 0.30), vec3(0.32, 0.085, 0.19)), M_LINEN);
        U(r, sp(q, vec3(0.22, 0.60, 0.42), 0.07), M_FABRIC2);
        U(r, el(q, vec3(0.22, 0.52, 0.50), vec3(0.07, 0.06, 0.09)), M_FABRIC2);
        break;
    }
    case K_RACK: {
        vec3 p = q - vec3(0.0, 0.0, 0.28);
        U(r, cx(p, vec3(0.0, 1.55, 0.0), 0.014, 0.64, 0.004), M_BRASS);
        U(r, cy(a - vec3(0.0, 0.0, 0.28), vec3(0.62, 0.78, 0.0), 0.014, 0.78, 0.004), M_BRASS);
        U(r, cz(a - vec3(0.0, 0.0, 0.28), vec3(0.62, 0.02, 0.0), 0.014, 0.24, 0.004), M_BRASS);
        float id = floor(p.x / 0.075);
        float h = h12(vec2(id, s * 50.0));
        vec3 c = vec3(p.x - (id + 0.5) * 0.075, p.yz);
        float len = 0.30 + 0.16 * h;
        float w = 0.20 - 0.09 * smoothstep(1.26, 1.44, p.y);
        float d = bx(c, vec3(0.0, 1.45 - len, 0.0), vec3(0.024, len, w), 0.02) + 0.004 * sin(p.z * 45.0);
        d = max(d, abs(p.x) - 0.57);
        if (abs(p.y - 1.0) < 0.5) {
            gCell = 0.0375 - abs(c.x) + 0.008;
        }
        U(r, d * 0.7, M_CLOTHES);
        U(r, bx(vec3(abs(q.x) - 0.3, q.yz), vec3(0.0, 0.07, 0.28), vec3(0.15, 0.065, 0.11), 0.01), M_GOODS); // Schuhkartons
        break;
    }
    case K_SIDEBOARD: {
        U(r, bx(q, vec3(0.0, 0.48, 0.24), vec3(0.79, 0.29, 0.22), 0.012), M_WOOD);
        U(r, bx(vec3(abs(a.x - 0.395), q.yz), vec3(0.195, 0.48, 0.463), vec3(0.188, 0.262, 0.009), 0.004), M_LACQUER);
        U(r, sp(vec3(abs(a.x - 0.395), q.yz), vec3(0.03, 0.54, 0.482), 0.012), M_BRASS);
        U(r, legs(q - vec3(0.0, 0.0, 0.24), vec2(0.70, 0.16), 0.2, 0.022), M_WOODV);
        lampSd(r, q - vec3(-0.58, 0.77, 0.22), 0.55);
        vaseSd(r, q - vec3(0.55, 0.77, 0.22), 1.1, M_CERAMIC);
        U(r, bx(q - vec3(0.0, 0.0, 0.09 - (q.y - 0.9) * 0.15), vec3(0.08, 0.92, 0.0), vec3(0.11, 0.14, 0.010), 0.005), M_BRASS);
        U(r, bx(q - vec3(0.0, 0.0, 0.09 - (q.y - 0.9) * 0.15), vec3(0.08, 0.92, 0.011), vec3(0.09, 0.12, 0.002), 0.001), M_PAPER);
        U(r, bx(q, vec3(-0.18, 0.79, 0.24), vec3(0.10, 0.02, 0.075), 0.003), M_BOOK);
        U(r, sp(q, vec3(-0.18, 0.855, 0.24), 0.045), M_BRASS);
        break;
    }
    }
    return r;
}

// ---------------------------------------------------------------------------
// Raum einrichten
// ---------------------------------------------------------------------------
// Raumrahmen: Ursprung in der Raummitte am Boden, x/z entlang der Hausachsen.
// Wände: 0 = bei -z, 1 = bei +z, 2 = bei -x, 3 = bei +x.
// gMask: Bit w gesetzt = Wand w ist Außenwand (mit Fenstern, bleibt frei von Möbeln).
const int MAXO = 14;
vec3 gObjO[MAXO];   // Ursprung (Mitte der Rückseite, unten)
vec4 gObjAx[MAXO];  // xy = Achse entlang der Wand, zw = von der Wand weg (jeweils x, z)
int gObjK[MAXO];
float gObjS[MAXO];
int gObjN = 0;
vec2 gHalf = vec2(1.5, 1.7); // halbe Raummaße (x, z)
int gMask = 1;
vec4 gRug = vec4(0.0);     // Teppich: Mitte, halbe Maße (0 = keiner)
float gPicU = 0.0;         // Bild an der Hauptwand: Mitte entlang der Wand
bool gPic = false;
int gWallUsed = 0;         // Bit w = an Wand w stehen Möbel
vec4 gSmallLamp = vec4(0.0); // Steh-/Tischlampe oder Kamin: Ort, w = Stärke
vec3 gSmallCol = vec3(1.0, 0.72, 0.42);

bool isFacade(int wall) { return ((gMask >> wall) & 1) != 0; }
float wallLength(int wall) { return wall < 2 ? 2.0 * gHalf.x : 2.0 * gHalf.y; }
float wallReach(int wall) { return wall < 2 ? 2.0 * gHalf.y : 2.0 * gHalf.x; }
int wallAtStart(int wall) { return wall < 2 ? 2 : 0; }
int wallAtEnd(int wall) { return wall < 2 ? 3 : 1; }

int mainWall() { // längste Innenwand; bei Gleichstand die gegenüber einer Außenwand
    int best = -1;
    float bestScore = -1.0;
    for (int w = 0; w < 4; ++w) {
        if (isFacade(w)) {
            continue;
        }
        float score = wallLength(w) + (isFacade(w ^ 1) ? 0.3 : 0.0);
        if (score > bestScore) {
            bestScore = score;
            best = w;
        }
    }
    return best;
}

// Möbel an Wand w: u = Mitte entlang der Wand, off = Abstand von der Wand
void place(int k, int w, float u, float off, float y, float salt) {
    if (gObjN >= MAXO || k < 0) {
        return;
    }
    gWallUsed |= off < 0.01 ? 1 << w : 0;
    vec2 A = w < 2 ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    vec2 S = w == 0 ? vec2(0.0, 1.0) : (w == 1 ? vec2(0.0, -1.0) : (w == 2 ? vec2(1.0, 0.0) : vec2(-1.0, 0.0)));
    vec2 o = A * u - S * (wallReach(w) * 0.5 - off);
    gObjO[gObjN] = vec3(o.x, y, o.y);
    gObjAx[gObjN] = vec4(A, S);
    gObjK[gObjN] = k;
    gObjS[gObjN] = rnd(salt);
    // kleine Lichtquellen merken (eine genügt)
    if (gSmallLamp.w <= 0.0) {
        if (k == K_FLOORLAMP) gSmallLamp = vec4(o + S * 0.25, 1.45, 1.0).xzyw;
        if (k == K_NIGHTSTAND) gSmallLamp = vec4(o + S * 0.35, 0.95, 0.7).xzyw;
        if (k == K_SIDEBOARD) gSmallLamp = vec4(o + S * 0.35 - A * 0.58, 1.2, 0.7).xzyw;
        if (k == K_FIREPLACE) { gSmallLamp = vec4(o + S * 0.55, 0.45, 1.3).xzyw; gSmallCol = vec3(1.0, 0.42, 0.13); }
    }
    gObjN++;
}

// Zusammenstellung an der Hauptwand, von links nach rechts. Vorrang: Mitte, dann nach außen.
int wallSet(int room, int v, int i) {
    const int L[15] = int[](K_PLANT, K_FLOORLAMP, K_SOFA, K_SIDEBOARD, K_SHELF,
                            K_SHELF, K_ARMCHAIR, K_FIREPLACE, K_ARMCHAIR, K_PLANT,
                            K_FLOORLAMP, K_SHELF, K_TV, K_ARMCHAIR, K_PLANT);
    const int KI[15] = int[](K_PLANT, K_COUNTER, K_STOVE, K_COUNTER, K_FRIDGE,
                             K_COUNTER, K_STOVE, K_COUNTER, K_FRIDGE, K_PLANT,
                             K_SHELF, K_FRIDGE, K_COUNTER, K_STOVE, K_SIDEBOARD);
    const int B[15] = int[](K_DRESSER, K_NIGHTSTAND, K_BED, K_NIGHTSTAND, K_WARDROBE,
                            K_WARDROBE, K_NIGHTSTAND, K_BED, K_PLANT, K_DRESSER,
                            K_PLANT, K_NIGHTSTAND, K_BED, K_NIGHTSTAND, K_ARMCHAIR);
    const int LI[15] = int[](K_SHELF, K_SHELF, K_DESK, K_SHELF, K_CLOCK,
                             K_SHELF, K_ARMCHAIR, K_FIREPLACE, K_SHELF, K_SHELF,
                             K_CLOCK, K_SHELF, K_PIANO, K_SHELF, K_FLOORLAMP);
    const int BA[15] = int[](K_PLANT, K_SINK, K_BATHTUB, K_TOILET, K_TOWELS,
                             K_TOWELS, K_BATHTUB, K_SINK, K_TOILET, K_PLANT,
                             K_TOILET, K_TOWELS, K_SINK, K_SINK, K_PLANT);
    const int D[15] = int[](K_CLOCK, K_PLANT, K_SIDEBOARD, K_FLOORLAMP, K_SHELF,
                            K_PLANT, K_CLOCK, K_FIREPLACE, K_SHELF, K_PLANT,
                            K_SHELF, K_SHELF, K_SIDEBOARD, K_PLANT, K_CLOCK);
    const int C[15] = int[](K_WARDROBE, K_TOYS, K_KIDBED, K_NIGHTSTAND, K_SHELF,
                            K_SHELF, K_NIGHTSTAND, K_KIDBED, K_TOYS, K_DRESSER,
                            K_TOYS, K_SHELF, K_DESK, K_SHELF, K_TOYS);
    int n = v * 5 + i;
    if (room == ROOM_LIVING) return L[n];
    if (room == ROOM_KITCHEN) return KI[n];
    if (room == ROOM_BED) return B[n];
    if (room == ROOM_LIBRARY) return LI[n];
    if (room == ROOM_BATH) return BA[n];
    if (room == ROOM_DINING) return D[n];
    if (room == ROOM_KIDS) return C[n];
    if (room == ROOM_BOUTIQUE) return i == 2 ? K_DRESSER : (i == 4 ? K_GOODSHELF : K_RACK);
    if (room == ROOM_BOOKSHOP) return i == 2 ? K_DESK : K_SHELF;
    return i == 2 ? K_SHOPCOUNTER : K_GOODSHELF;
}
int sideSet(int room, int i) {
    const int a[40] = int[](K_SHELF, K_PIANO, K_ARMCHAIR, K_PLANT,  K_FRIDGE, K_SIDEBOARD, K_SHELF, K_PLANT,
                            K_WARDROBE, K_DRESSER, K_PLANT, K_ARMCHAIR,  K_SHELF, K_SHELF, K_ARMCHAIR, K_PLANT,
                            K_TOWELS, K_SINK, K_PLANT, K_TOWELS,  K_SHELF, K_PLANT, K_CLOCK, K_SIDEBOARD,
                            K_SHELF, K_TOYS, K_WARDROBE, K_SHELF,  K_GOODSHELF, K_GOODSHELF, K_GOODSHELF, K_PLANT,
                            K_RACK, K_RACK, K_GOODSHELF, K_PLANT,  K_SHELF, K_SHELF, K_SHELF, K_ARMCHAIR);
    return a[clamp(room, 0, 9) * 4 + (i & 3)];
}

void furnish(int room) {
    gObjN = 0;
    gRug = vec4(0.0);
    gSmallLamp = vec4(0.0);
    gPic = false;
    gWallUsed = 0;
    int mw = mainWall();
    if (mw < 0) {
        return; // Pavillon: rundum Fenster
    }
    // --- Hauptwand: Gruppe auswählen, die auf die Wand passt, und gleichmäßig verteilen ---
    float len = wallLength(mw);
    float reach = wallReach(mw);
    float m0 = isFacade(wallAtStart(mw)) ? 0.45 : 0.12;
    float m1 = isFacade(wallAtEnd(mw)) ? 0.45 : 0.12;
    float room0 = len - m0 - m1;
    int v = int(rnd(1.0) * 2.999);
    int set[5];
    bool use[5];
    float used = 0.0;
    int count = 0;
    const int order[5] = int[](2, 1, 3, 0, 4);
    for (int i = 0; i < 5; ++i) {
        set[i] = wallSet(room, v, i);
        use[i] = false;
    }
    for (int i = 0; i < 5; ++i) {
        int j = order[i];
        vec3 s = KIND_SIZE[set[j]];
        if (used + s.x <= room0 && s.y < reach * 0.68) {
            use[j] = true;
            used += s.x;
            count++;
        }
    }
    float gap = min((room0 - used) / float(count + 1), 0.55);
    bool tight = room == ROOM_KITCHEN; // Küchenzeile ohne Lücken
    if (tight) {
        gap = 0.0;
    }
    float total = used + gap * float(max(count - 1, 0));
    float cur = -len * 0.5 + m0 + (room0 - total) * (tight ? 0.0 : 0.5);
    float focusU = 0.0;
    float focusD = 0.6;
    int focusK = K_NONE;
    for (int i = 0; i < 5; ++i) {
        if (!use[i]) {
            continue;
        }
        vec3 s = KIND_SIZE[set[i]];
        float u = cur + s.x * 0.5;
        place(set[i], mw, u, 0.0, 0.0, 10.0 + float(i));
        if (i == 2 || focusK == K_NONE) {
            focusU = u;
            focusD = s.y;
            focusK = set[i];
        }
        cur += s.x + gap;
    }
    gPic = focusK != K_NONE && KIND_SIZE[focusK].z < 1.25;
    gPicU = focusU;

    // --- Raummitte: Tisch und Teppich vor dem wichtigsten Möbel ---
    vec2 A = mw < 2 ? vec2(1.0, 0.0) : vec2(0.0, 1.0);
    vec2 S = mw == 0 ? vec2(0.0, 1.0) : (mw == 1 ? vec2(0.0, -1.0) : (mw == 2 ? vec2(1.0, 0.0) : vec2(-1.0, 0.0)));
    float freeD = reach - focusD;
    float midU = 0.0;
    float midOff = -1.0;
    int mid = K_NONE;
    if (room == ROOM_LIVING) { mid = K_COFFEE; midU = focusU; midOff = focusD + 0.42; }
    if (room == ROOM_KITCHEN || room == ROOM_DINING) { mid = K_DINING; midOff = max(focusD + 0.45, reach * 0.5 - 0.55); }
    if (room == ROOM_SHOP || room == ROOM_BOUTIQUE || room == ROOM_BOOKSHOP) { mid = K_DISPLAY; midOff = focusD + 0.9; }
    if (mid != K_NONE && midOff + KIND_SIZE[mid].y < reach - 0.12 && KIND_SIZE[mid].x < len - 0.5) {
        place(mid, mw, midU, midOff, 0.0, 20.0);
    } else {
        mid = K_NONE;
    }
    if (room == ROOM_LIVING || room == ROOM_BED || room == ROOM_LIBRARY || room == ROOM_DINING || room == ROOM_KIDS) {
        float cd = room == ROOM_BED || room == ROOM_KIDS ? focusD * 0.75 : (mid != K_NONE ? midOff + KIND_SIZE[mid].y * 0.5 : reach * 0.55);
        vec2 hs = vec2(min(1.35, len * 0.40), min(0.95, reach * 0.36));
        vec2 c = A * midU - S * (reach * 0.5 - cd);
        gRug = vec4(c, mw < 2 ? hs : hs.yx);
    }

    // --- übrige Innenwände: ein bis zwei Stücke mit Abstand zur Hauptwand ---
    for (int w = 0; w < 4; ++w) {
        if (isFacade(w) || w == mw || w == (mw ^ 1)) {
            continue;
        }
        float hl = wallLength(w) * 0.5;
        float lo = -hl + (wallAtStart(w) == mw ? max(focusD, 0.7) + 0.15 : 0.45);
        float hi = hl - (wallAtEnd(w) == mw ? max(focusD, 0.7) + 0.15 : 0.45);
        if (!isFacade(w ^ 1) && rnd(25.0 + float(w >> 1)) < 0.6 && (w & 1) == int(rnd(27.0) * 1.999)) {
            continue; // zwei freie Seitenwände: eine bleibt oft leer für Tür oder Bild
        }
        int k = sideSet(room, int(rnd(30.0 + float(w)) * 3.999));
        vec3 s = KIND_SIZE[k];
        float from = lo;
        for (int j = 0; j < 2; ++j) { // ein großes Stück, dahinter noch eins, wenn Platz ist
            if (s.x < hi - from && s.y < wallReach(w) * 0.34) {
                float u = from + s.x * 0.5 + (hi - from - s.x) * (0.15 + 0.35 * rnd(35.0 + float(w * 2 + j)));
                place(k, w, u, 0.0, 0.0, 40.0 + float(w * 2 + j));
                from = u + s.x * 0.5 + 0.2;
            }
            k = sideSet(room, int(rnd(60.0 + float(w)) * 3.999));
            s = KIND_SIZE[k];
        }
    }
}

// ---------------------------------------------------------------------------
// Farben und Muster
// ---------------------------------------------------------------------------
vec3 fabricColor(float r) {
    const vec3 c[10] = vec3[](vec3(0.34, 0.10, 0.08), vec3(0.09, 0.16, 0.28), vec3(0.13, 0.22, 0.14), vec3(0.52, 0.36, 0.13),
                              vec3(0.27, 0.12, 0.20), vec3(0.42, 0.38, 0.32), vec3(0.10, 0.25, 0.26), vec3(0.55, 0.47, 0.37),
                              vec3(0.20, 0.20, 0.22), vec3(0.50, 0.24, 0.16));
    return c[int(clamp(r, 0.0, 0.999) * 10.0)];
}
vec3 woodColor(float r) {
    const vec3 c[5] = vec3[](vec3(0.30, 0.155, 0.070), vec3(0.42, 0.25, 0.12), vec3(0.17, 0.085, 0.045), vec3(0.52, 0.35, 0.19),
                             vec3(0.36, 0.20, 0.10));
    return c[int(clamp(r, 0.0, 0.999) * 5.0)];
}
// Holz: Jahresringe als gestreckte Wellen, feine Poren. g.x = entlang der Faser
vec3 woodGrain(vec2 g, vec3 base, float id) {
    float warp = fbm2(vec2(g.x * 1.3, g.y * 5.0) + id * 7.0);
    float ring = 0.5 + 0.5 * sin((g.y * 26.0 + warp * 9.0) * 2.2);
    float pore = n2(vec2(g.x * 14.0, g.y * 420.0) + id);
    float k = mix(1.0, 0.74 + 0.30 * ring + 0.14 * (warp - 0.5), seen(0.03));
    k *= mix(1.0, 0.86 + 0.28 * pore, seen(0.004));
    return base * k;
}
vec3 marbleColor(vec2 p, float id) {
    float w = fbm2(p * 2.3 + id * 13.0);
    float v1 = pow(1.0 - abs(sin((p.x * 1.7 + p.y * 2.4 + w * 4.5) * 2.0)), 9.0);
    float v2 = pow(1.0 - abs(sin((p.x * 4.1 - p.y * 3.2 + w * 6.0) * 2.3)), 14.0);
    vec3 dark = vec3(0.30, 0.29, 0.29);
    vec3 base = id < 0.6 ? vec3(0.74, 0.72, 0.68) : vec3(0.10, 0.11, 0.11);
    if (id >= 0.6) dark = vec3(0.55, 0.52, 0.45);
    return mix(base * (0.92 + 0.16 * w), dark, clamp(v1 * 0.55 + v2 * 0.3, 0.0, 0.7) * seen(0.01));
}

struct Surf {
    vec3 col;
    float gloss; // Schärfe des Glanzes
    float spec;  // Stärke (0,04 = Kunststoff, 0,6 = Metall)
    vec3 emit;
    float metal;
};

// q: Lage am Möbel (x ab Mitte), n: Normale im Möbelrahmen
Surf surfaceOf(int m, vec3 q, vec3 n, int kind, float s, bool lampOn) {
    Surf f = Surf(vec3(0.5), 24.0, 0.03, vec3(0.0), 0.0);
    vec3 an = abs(n);
    // Lage auf der Fläche, der die Normale am nächsten kommt
    vec2 uv = an.y > max(an.x, an.z) ? q.xz : (an.x > an.z ? q.zy : q.xy);
    vec3 wood = woodColor(rnd(32.0));
    float id = floor(s * 97.0);
    if (m == M_WOOD || m == M_WOODV) {
        vec2 g = m == M_WOODV ? uv.yx : uv;
        f.col = woodGrain(g, wood, id);
        f.gloss = 38.0;
        f.spec = 0.05;
    } else if (m == M_FABRIC || m == M_FABRIC2) {
        f.col = kind == K_TOYS || kind == K_KIDBED ? vec3(0.36, 0.20, 0.09) : fabricColor(rnd(m == M_FABRIC ? 30.0 : 31.0));
        float weave = sin(uv.x * 900.0) * sin(uv.y * 900.0);
        f.col *= 1.0 + 0.22 * weave * seen(0.006);
        f.col *= 0.90 + 0.20 * n2(uv * 34.0);
        f.spec = 0.0;
    } else if (m == M_LINEN) {
        f.col = vec3(0.74, 0.71, 0.66) * (0.94 + 0.08 * n2(uv * 22.0)) * (1.0 + 0.06 * sin(uv.x * 800.0) * sin(uv.y * 800.0) * seen(0.007));
        f.spec = 0.0;
    } else if (m == M_BLANKET) {
        vec3 a = fabricColor(rnd(34.0)) * 1.15 + 0.03;
        vec2 t = uv * 5.0;
        float st = kind == K_KIDBED ? step(0.6, fract(t.x)) : smoothstep(0.80, 0.84, fract(t.x)) + 0.6 * smoothstep(0.88, 0.90, fract(t.y));
        f.col = mix(a, mix(a * 2.0 + 0.10, vec3(0.75, 0.70, 0.62), 0.5), clamp(st, 0.0, 1.0) * 0.55 * step(0.35, rnd(38.0)) * seen(0.05));
        f.col *= 1.0 + 0.16 * sin(uv.x * 420.0) * seen(0.012);
        f.spec = 0.0;
    } else if (m == M_LEATHER) {
        f.col = mix(vec3(0.20, 0.085, 0.035), vec3(0.055, 0.045, 0.04), step(0.6, rnd(39.0))) * (0.82 + 0.36 * fbm2(uv * 16.0));
        f.gloss = 22.0;
        f.spec = 0.07;
    } else if (m == M_CERAMIC) {
        bool bath = kind == K_TOILET || kind == K_BATHTUB || kind == K_SINK || kind == K_DINING;
        f.col = bath || s < 0.4 ? vec3(0.80, 0.79, 0.76) : mix(fabricColor(fract(s * 7.7)) * 1.6, vec3(0.6), 0.15);
        f.gloss = 160.0;
        f.spec = 0.10;
    } else if (m == M_STEEL) {
        f.col = vec3(0.56, 0.57, 0.58) * (0.94 + 0.10 * n2(vec2(uv.x * 6.0, uv.y * 420.0)) * seen(0.005));
        f.gloss = 46.0;
        f.spec = 0.55;
        f.metal = 1.0;
    } else if (m == M_BRASS) {
        f.col = vec3(0.62, 0.44, 0.19);
        f.gloss = 70.0;
        f.spec = 0.6;
        f.metal = 1.0;
    } else if (m == M_BLACK) {
        f.col = vec3(0.028, 0.028, 0.031);
        f.gloss = 90.0;
        f.spec = 0.06;
    } else if (m == M_SHADE) {
        bool flame = kind == K_FIREPLACE || (kind == K_SILL);
        f.col = vec3(0.78, 0.68, 0.52);
        float hot = kind == K_CEILLAMP ? 1.25 : 1.05;
        f.emit = lampOn ? vec3(1.0, 0.74, 0.44) * hot * (0.75 + 0.35 * n.y * n.y) : (flame ? vec3(0.0) : vec3(0.0));
        f.spec = 0.0;
    } else if (m == M_LEAF) {
        float v = n2(q.xz * 9.0 + q.y * 5.0);
        f.col = mix(vec3(0.035, 0.105, 0.030), vec3(0.13, 0.26, 0.07), v * 0.7 + 0.3 * n2(uv * 60.0) * seen(0.02));
        f.gloss = 30.0;
        f.spec = 0.05;
    } else if (m == M_TERRA) {
        f.col = vec3(0.46, 0.20, 0.10) * (0.85 + 0.3 * n2(uv * 30.0)) * (q.y > 0.29 ? 1.12 : 1.0);
        f.spec = 0.01;
    } else if (m == M_BOOK) {
        float row = floor(q.y / 0.365);
        float slot = kind == K_SHELF ? floor(q.x / 0.042) : floor(q.y / 0.025);
        float a = h12(vec2(slot, row + id));
        float b = h12(vec2(slot + 9.0, row + id * 2.0));
        const vec3 c[6] = vec3[](vec3(0.28, 0.07, 0.05), vec3(0.06, 0.12, 0.22), vec3(0.08, 0.17, 0.10), vec3(0.42, 0.32, 0.18),
                                 vec3(0.55, 0.50, 0.42), vec3(0.09, 0.08, 0.08));
        f.col = mix(c[int(a * 5.999)], c[int(b * 5.999)], 0.25) * (0.75 + 0.5 * b);
        if (kind == K_SHELF && n.z > 0.5) { // Rücken: Titelfeld und Goldlinien
            float y = fract(q.y / 0.365) * 0.365;
            float gold = step(abs(y - 0.075), 0.003) + step(abs(y - 0.225), 0.003) + 0.8 * step(abs(y - 0.18), 0.012) * step(0.4, a);
            f.col = mix(f.col, vec3(0.62, 0.48, 0.22), clamp(gold, 0.0, 1.0) * 0.8 * seen(0.008));
        } else if (n.y > 0.5 && kind == K_SHELF) {
            f.col = vec3(0.62, 0.57, 0.47); // Seiten von oben
        }
        f.gloss = 30.0;
        f.spec = 0.03;
    } else if (m == M_SCREEN) {
        bool on = lampOn && rnd(33.0) > 0.35;
        vec2 p = q.xy;
        vec3 pic = mix(vec3(0.02, 0.10, 0.26), vec3(0.75, 0.42, 0.20), smoothstep(0.75, 1.25, p.y + 0.12 * n2(vec2(p.x * 4.0 + scene.sunColor.w * 0.06, 3.0))));
        pic = mix(pic, vec3(0.03, 0.10, 0.05), step(p.y - 0.78, 0.13 * fbm2(vec2(p.x * 5.0 + scene.sunColor.w * 0.04, 1.0))));
        f.col = vec3(0.012);
        f.emit = on ? pic * 0.9 : vec3(0.0);
        f.gloss = 200.0;
        f.spec = 0.09;
    } else if (m == M_MIRROR) {
        f.col = vec3(0.30, 0.34, 0.36);
        f.gloss = 300.0;
        f.spec = 0.8;
        f.metal = 1.0;
    } else if (m == M_LACQUER) {
        const vec3 c[6] = vec3[](vec3(0.70, 0.68, 0.62), vec3(0.17, 0.24, 0.21), vec3(0.13, 0.19, 0.27), vec3(0.62, 0.63, 0.62),
                                 vec3(0.44, 0.47, 0.40), vec3(0.62, 0.52, 0.40));
        f.col = c[int(rnd(36.0) * 5.999)];
        f.gloss = 60.0;
        f.spec = 0.045;
    } else if (m == M_MARBLE) {
        f.col = marbleColor(uv, rnd(37.0));
        f.gloss = 130.0;
        f.spec = 0.08;
    } else if (m == M_FIRE) {
        float y = clamp((q.y - 0.12) / 0.32, 0.0, 1.0);
        f.col = vec3(0.0);
        f.emit = lampOn ? mix(vec3(3.2, 1.9, 0.55), vec3(2.0, 0.45, 0.05), y) * (0.8 + 0.4 * n2(vec2(q.x * 20.0, q.y * 12.0 - scene.sunColor.w * 4.0)))
                        : vec3(0.05, 0.012, 0.002);
        f.spec = 0.0;
    } else if (m == M_BRICK) {
        vec2 b = q.xy / vec2(0.21, 0.07);
        b.x += 0.5 * mod(floor(b.y), 2.0);
        vec2 e = fract(b);
        float joint = step(0.05, e.x) * step(0.12, e.y);
        f.col = mix(vec3(0.10), vec3(0.17, 0.075, 0.045) * (0.7 + 0.6 * h12(floor(b))), mix(1.0, joint, seen(0.02)));
        f.spec = 0.0;
    } else if (m == M_GOODS) {
        vec2 c = kind == K_DISPLAY ? floor(vec2(q.x, q.z - 0.45) / vec2(0.21, 0.20)) : vec2(floor(q.x / 0.21), floor((q.y - 0.03) / 0.41));
        float a = h12(c + id);
        f.col = mix(fabricColor(a) * 1.5, vec3(0.68, 0.62, 0.50), h12(c + 4.0) * 0.6);
        float y = kind == K_DISPLAY ? fract(q.y * 5.0) : fract((q.y - 0.03) / 0.41) * 2.4;
        float label = step(0.22, y) * step(y, 0.52) * step(0.5, an.z + an.x);
        f.col = mix(f.col, vec3(0.80, 0.75, 0.63) * (0.8 + 0.2 * step(0.5, fract(q.y * 90.0)) * seen(0.01)), label * 0.85);
        f.gloss = 60.0;
        f.spec = 0.05;
    } else if (m == M_TOWEL) {
        float band = floor(q.y / 0.055);
        f.col = mix(vec3(0.72, 0.70, 0.66), fabricColor(rnd(45.0)) * 1.5 + 0.08, step(0.5, h12(vec2(floor(band / 2.0), id))));
        f.col *= 0.86 + 0.28 * n2(uv * 240.0) * seen(0.008);
        f.spec = 0.0;
    } else if (m == M_PIANO) {
        f.col = rnd(46.0) < 0.6 ? vec3(0.012, 0.011, 0.012) : woodGrain(uv, vec3(0.15, 0.06, 0.03), id);
        f.gloss = 220.0;
        f.spec = 0.09;
    } else if (m == M_KEYS) {
        float x = q.x / 0.0236;
        float w = mod(floor(x), 7.0);
        float black = step(abs(fract(x + 0.5) - 0.5), 0.28) * step(q.z, 0.50) * (1.0 - step(abs(w - 0.0), 0.1)) * (1.0 - step(abs(w - 3.0), 0.1));
        float line = step(fract(x), 0.06);
        f.col = mix(vec3(0.78, 0.76, 0.70), vec3(0.02), mix(0.33, clamp(black + line * 0.6, 0.0, 1.0), seen(0.02)));
        f.gloss = 120.0;
        f.spec = 0.06;
    } else if (m == M_TOY) {
        vec3 c = floor(q * 7.0 + 3.0);
        const vec3 t[5] = vec3[](vec3(0.55, 0.06, 0.04), vec3(0.06, 0.20, 0.45), vec3(0.62, 0.42, 0.05), vec3(0.10, 0.34, 0.12), vec3(0.62, 0.24, 0.05));
        f.col = t[int(h12(c.xz + c.y * 3.0 + id) * 4.999)];
        f.gloss = 70.0;
        f.spec = 0.05;
    } else if (m == M_SOIL) {
        f.col = vec3(0.045, 0.028, 0.018);
        f.spec = 0.0;
    } else if (m == M_CLOTHES) {
        float a = h12(vec2(floor(q.x / 0.075), id));
        f.col = fabricColor(a) * (0.8 + 0.6 * h12(vec2(a, 3.0)));
        f.col *= 1.0 + 0.2 * sin(q.z * 70.0) * seen(0.05);
        f.spec = 0.0;
    } else if (m == M_FLOWER) {
        const vec3 t[4] = vec3[](vec3(0.70, 0.10, 0.10), vec3(0.78, 0.66, 0.60), vec3(0.76, 0.42, 0.08), vec3(0.46, 0.20, 0.44));
        f.col = t[int(fract(s * 5.3) * 3.999)];
        f.spec = 0.0;
    } else if (m == M_PAPER) {
        float line = step(0.55, fract(uv.y * 55.0)) * step(abs(fract(uv.x * 5.0) - 0.5), 0.42);
        f.col = mix(vec3(0.74, 0.70, 0.60), vec3(0.32), line * 0.4 * seen(0.012));
    } else if (m == M_WATER) {
        f.col = vec3(0.30, 0.42, 0.45);
        f.gloss = 300.0;
        f.spec = 0.12;
    } else if (m == M_BREAD) {
        f.col = mix(vec3(0.42, 0.20, 0.06), vec3(0.66, 0.42, 0.17), n2(q.xz * 40.0) * 0.6 + 0.4 * h12(vec2(floor(q.x / 0.13), id)));
        f.spec = 0.03;
    } else if (m == M_DIAL) {
        vec2 c = kind == K_CLOCK ? q.xy - vec2(0.0, 1.74) : q.xy - vec2(0.22, 1.235);
        float R = kind == K_CLOCK ? 0.165 : 0.065;
        c /= R;
        float w = atan(c.x, c.y);
        float tick = step(abs(fract(w / 0.5236 + 0.5) - 0.5), 0.06) * step(0.72, length(c)) * step(length(c), 0.9);
        float h1 = step(abs(c.x * 0.5 - c.y * 0.866), 0.035) * step(0.0, c.x) * step(length(c), 0.5);
        float h2 = step(abs(c.x), 0.028) * step(0.0, c.y) * step(length(c), 0.72);
        f.col = mix(vec3(0.76, 0.73, 0.64), vec3(0.03), clamp(tick + h1 + h2, 0.0, 1.0) * seen(R * 0.1));
        f.gloss = 160.0;
        f.spec = 0.06;
    }
    return f;
}

// ---------------------------------------------------------------------------
// Wände, Boden, Decke
// ---------------------------------------------------------------------------
// Gemälde: Landschaft, Abstraktes oder Pflanzenstudie (p: -1..1 in beiden Richtungen)
vec3 painting(vec2 p, float s) {
    float kind = fract(s * 5.7);
    if (kind < 0.5) { // Berge am See
        vec3 sky = mix(vec3(0.72, 0.50, 0.32), vec3(0.26, 0.38, 0.52), smoothstep(-0.2, 0.9, p.y));
        vec3 c = sky + 0.12 * fbm2(p * vec2(1.6, 4.0) + s * 9.0);
        for (int i = 0; i < 3; ++i) {
            float fi = float(i);
            float ridge = 0.35 - fi * 0.32 + 0.42 * (fbm2(vec2(p.x * (1.2 + fi * 0.6) + s * 20.0 + fi * 5.0, fi)) - 0.45);
            vec3 hill = mix(vec3(0.30, 0.36, 0.42), vec3(0.07, 0.12, 0.07), fi * 0.5);
            c = mix(c, hill * (0.8 + 0.4 * n2(p * 14.0)), smoothstep(0.02, -0.02, p.y - ridge));
        }
        return c;
    }
    if (kind < 0.8) { // Abstrakt: Farbflächen
        vec3 a = fabricColor(fract(s * 3.1)) * 1.4;
        vec3 b = fabricColor(fract(s * 9.7)) * 1.5;
        float w = fbm2(p * 1.4 + s * 30.0);
        vec3 c = mix(vec3(0.68, 0.62, 0.52), a, smoothstep(0.42, 0.46, w + 0.2 * p.x));
        c = mix(c, b, smoothstep(0.03, 0.0, length(p - vec2(0.3, 0.1)) - 0.42));
        return mix(c, vec3(0.05), step(abs(p.x * 0.7 + p.y * 0.4 - 0.1), 0.02));
    }
    vec3 paper = vec3(0.68, 0.63, 0.52); // Zweig auf Papier
    vec2 q = p;
    q.x += 0.15 * sin(q.y * 2.0);
    float leaf = 1.0;
    for (int i = 0; i < 4; ++i) {
        float y = -0.45 + float(i) * 0.33;
        vec2 l = vec2(abs(q.x) - 0.2, q.y - y - abs(q.x) * 0.7);
        leaf = min(leaf, length(l * vec2(1.0, 2.6)) - 0.18);
    }
    paper = mix(paper, vec3(0.10, 0.20, 0.09), step(leaf, 0.0));
    return mix(paper, vec3(0.12, 0.15, 0.07), step(abs(q.x), 0.012) * step(abs(p.y), 0.75));
}

// q: Koordinaten auf der Wand in Metern (x waagerecht, y Höhe). gloss/spec zurück für Fliesen
vec3 roomWall(int motif, vec2 q, float seed, float roomH, inout float gloss, inout float spec) {
    float v = fract(seed * 7.3);
    vec3 plaster = vec3(0.95 + 0.07 * (fbm2(q * 5.0) - 0.5));
    vec3 c;
    bool tiled = motif == ROOM_BATH || (motif == ROOM_KITCHEN && q.y < 1.55);
    if (tiled) {
        // Metro-Fliesen im Verband, gewölbter Rand, Glasur leicht unterschiedlich
        vec2 sz = motif == ROOM_BATH && v > 0.5 ? vec2(0.30, 0.30) : vec2(0.20, 0.10);
        vec2 t = q / sz;
        if (sz.x > sz.y) t.x += 0.5 * mod(floor(t.y), 2.0);
        vec2 e = min(fract(t), 1.0 - fract(t)) * sz;
        float edge = min(e.x, e.y);
        float grout = mix(0.0, 1.0 - smoothstep(0.0015, 0.004, edge), seen(0.006));
        float bevel = mix(1.0, 0.86 + 0.14 * smoothstep(0.0, 0.014, edge), seen(0.015));
        const vec3 tc[5] = vec3[](vec3(0.76, 0.76, 0.73), vec3(0.18, 0.33, 0.30), vec3(0.70, 0.66, 0.58), vec3(0.20, 0.29, 0.40), vec3(0.64, 0.70, 0.70));
        c = tc[int(fract(seed * 5.9) * 4.999)] * (0.92 + 0.14 * h12(floor(t))) * bevel;
        c = mix(c, vec3(0.42, 0.41, 0.38), grout);
        gloss = 120.0;
        spec = 0.08 * (1.0 - grout);
        if (motif == ROOM_BATH && q.y > 2.05) { // oben Putz
            c = vec3(0.70, 0.71, 0.68) * plaster;
            spec = 0.0;
        }
    } else if (motif == ROOM_KITCHEN) {
        c = mix(vec3(0.70, 0.66, 0.57), vec3(0.50, 0.56, 0.50), step(0.5, v)) * plaster;
    } else if (motif == ROOM_LIBRARY || motif == ROOM_DINING && v < 0.5) {
        // Holzvertäfelung mit Kassetten, darüber dunkle Farbe
        if (q.y < 1.05) {
            vec2 p = vec2(mod(q.x, 0.62) - 0.31, q.y - 0.56);
            float d = max(abs(p.x) - 0.23, abs(p.y) - 0.32);
            float relief = smoothstep(-0.03, -0.012, d) * (1.0 - smoothstep(0.0, 0.018, d));
            float light = clamp(p.y * 4.0, -1.0, 1.0);
            c = motif == ROOM_LIBRARY ? woodGrain(q.yx, vec3(0.20, 0.10, 0.05), 3.0) : vec3(0.62, 0.60, 0.54);
            c *= 1.0 - relief * (0.25 + 0.25 * light);
            c *= 1.0 + 0.35 * smoothstep(1.0, 1.02, q.y);
            gloss = 40.0;
            spec = 0.05;
        } else {
            c = (motif == ROOM_LIBRARY ? vec3(0.10, 0.17, 0.13) : vec3(0.20, 0.27, 0.32)) * plaster;
        }
    } else if (motif == ROOM_KIDS) {
        c = mix(vec3(0.58, 0.66, 0.70), vec3(0.72, 0.62, 0.52), step(0.5, v)) * plaster;
        vec2 g = q * 4.0;
        g.x += 0.5 * mod(floor(g.y), 2.0);
        vec2 l = fract(g) - 0.5;
        float star = length(l) - 0.10 - 0.03 * cos(atan(l.y, l.x) * 5.0);
        c = mix(c, vec3(0.80, 0.70, 0.40), smoothstep(0.02, 0.0, star) * 0.8 * seen(0.05));
    } else if (motif >= ROOM_SHOP) {
        c = (motif == ROOM_BOUTIQUE ? vec3(0.66, 0.58, 0.54) : (motif == ROOM_BOOKSHOP ? vec3(0.24, 0.30, 0.27) : vec3(0.68, 0.62, 0.50))) * plaster;
        c = mix(c, woodGrain(q.yx, vec3(0.30, 0.17, 0.08), 5.0), step(q.y, 0.95));
    } else if (v < 0.45) { // Tapete mit Ornament
        const vec3 tc[4] = vec3[](vec3(0.40, 0.46, 0.41), vec3(0.55, 0.47, 0.36), vec3(0.30, 0.38, 0.47), vec3(0.52, 0.40, 0.38));
        vec3 a = tc[int(fract(seed * 3.7) * 3.999)];
        vec2 g = q / vec2(0.21, 0.30);
        g.x += 0.5 * mod(floor(g.y), 2.0);
        vec2 l = (fract(g) - 0.5) * vec2(0.32, 0.46);
        float fine = seen(0.02);
        float r = length(l * vec2(1.0, 0.72));
        float w = atan(abs(l.x), l.y);
        float orn = smoothstep(0.006, 0.0, abs(r - 0.075 - 0.028 * cos(w * 5.0)) - 0.007) + smoothstep(0.005, 0.0, abs(r - 0.03 - 0.012 * cos(w * 4.0)) - 0.006);
        c = mix(a, a * 1.20 + 0.015, mix(0.3, clamp(orn, 0.0, 1.0), fine)) * plaster;
        gloss = 24.0;
        spec = 0.02;
    } else { // gestrichen, warme und kühle Töne
        const vec3 tc[5] = vec3[](vec3(0.72, 0.67, 0.58), vec3(0.45, 0.52, 0.47), vec3(0.62, 0.48, 0.38), vec3(0.42, 0.49, 0.56), vec3(0.68, 0.64, 0.61));
        c = tc[int(fract(seed * 9.1) * 4.999)] * plaster;
    }
    // Fußleiste und Stuckprofil
    if (motif != ROOM_BATH && motif < ROOM_SHOP) {
        if (q.y < 0.13) {
            c = vec3(0.70, 0.68, 0.63) * (0.80 + 0.20 * smoothstep(0.0, 0.02, 0.13 - q.y)) * (0.9 + 0.1 * step(q.y, 0.10));
            gloss = 50.0;
            spec = 0.04;
        }
        float top = roomH - q.y;
        if (top < 0.15) {
            c = vec3(0.74, 0.72, 0.68) * (0.82 + 0.18 * sin(top * 95.0) * seen(0.03));
        }
    }
    return c;
}

vec3 roomFloor(int motif, vec2 q, float seed, inout float gloss, inout float spec) {
    float v = fract(seed * 11.3);
    gloss = 60.0;
    spec = 0.07;
    if (motif == ROOM_BATH || motif == ROOM_KITCHEN || motif == ROOM_SHOP) { // Fliesen
        float sz = motif == ROOM_BATH ? 0.20 : 0.34;
        vec2 p = v < 0.5 ? vec2(q.x + q.y, q.x - q.y) * 0.7071 : q;
        vec2 t = p / sz;
        vec2 e = min(fract(t), 1.0 - fract(t)) * sz;
        float grout = (1.0 - smoothstep(0.002, 0.005, min(e.x, e.y))) * seen(0.008);
        vec2 c = floor(t);
        float chk = mod(c.x + c.y, 2.0);
        vec3 a = marbleColor(p + c * 3.0, 0.2) * 0.85;
        vec3 b = v < 0.65 ? marbleColor(p + c * 5.0, 0.8) : a * 0.93;
        gloss = 110.0;
        return mix(mix(a, b, chk), vec3(0.28, 0.27, 0.25), grout);
    }
    vec3 base = woodColor(fract(seed * 4.7)) * 0.95;
    vec2 id;
    vec2 l; // Lage im Stab: x entlang, y quer (Meter)
    float L;
    float W;
    if (v < 0.5) { // Fischgrät
        W = 0.085;
        float n = 6.0;
        vec2 p = vec2(q.x + q.y, q.y - q.x) * 0.7071 / W;
        vec2 i = floor(p);
        float m = mod(i.x - i.y, 2.0 * n);
        if (m < n) {
            id = vec2(i.x - m, i.y);
            l = vec2(p.x - id.x, p.y - i.y) * W;
        } else {
            id = vec2(i.x + 0.5, i.y - (2.0 * n - 1.0 - m));
            l = vec2(p.y - id.y, p.x - i.x) * W;
        }
        L = n * W;
    } else { // Dielen, versetzt
        W = 0.15;
        L = 1.4;
        float row = floor(q.x / W);
        float y = q.y + h12(vec2(row, 3.0)) * L;
        id = vec2(row, floor(y / L));
        l = vec2(y - id.y * L, q.x - row * W);
    }
    float edge = min(min(l.x, L - l.x), min(l.y, W - l.y));
    vec3 c = woodGrain(l + id * 1.7, base * (0.80 + 0.42 * h12(id + 2.0)), h12(id) * 9.0);
    return c * mix(1.0, 0.45 + 0.55 * smoothstep(0.0, 0.004, edge), seen(0.012));
}

vec3 rugColor(vec2 p, vec2 hs, float s) { // p: Meter ab Mitte
    vec3 a = fabricColor(rnd(35.0)) * 1.1;
    vec3 b = fabricColor(rnd(47.0)) * 1.3 + 0.03;
    vec3 cream = vec3(0.62, 0.55, 0.43);
    vec2 d = hs - abs(p);
    float e = min(d.x, d.y);
    vec3 c = a;
    float kind = rnd(48.0);
    if (kind < 0.55) { // Orientteppich: Medaillon, Ranken, Bordüre
        float r = length(p / hs);
        float w = atan(p.y, p.x);
        c = mix(a, b, smoothstep(0.02, 0.0, r - 0.42 - 0.05 * cos(w * 8.0)));
        c = mix(c, cream, smoothstep(0.02, 0.0, abs(r - 0.42 - 0.05 * cos(w * 8.0)) - 0.012));
        c = mix(c, a * 0.6, smoothstep(0.02, 0.0, r - 0.18 - 0.04 * cos(w * 6.0)));
        vec2 g = fract(p * 7.0) - 0.5;
        c = mix(c, cream, smoothstep(0.03, 0.0, abs(length(g) - 0.24) - 0.035) * 0.5 * seen(0.04));
        if (e < 0.20) {
            float t = d.x < d.y ? p.y : p.x;
            c = mix(b * 0.8, cream, step(0.5, fract(t * 6.0 + floor(e * 30.0) * 0.25)) * 0.55 * seen(0.05));
        }
        c = mix(c, cream, step(abs(e - 0.20), 0.008) + step(abs(e - 0.04), 0.008));
    } else if (kind < 0.8) { // Berber: Rauten auf Creme
        vec2 g = abs(fract(p * vec2(1.7, 2.3)) - 0.5);
        c = mix(cream * 1.12, vec3(0.10, 0.09, 0.08), step(abs(g.x + g.y - 0.42), 0.03) * seen(0.03));
    } else { // breite Streifen
        c = mix(cream, a, step(0.5, fract(p.x * 2.2)));
        c = mix(c, b, step(0.86, fract(p.x * 2.2 + 0.18)));
    }
    return c * (0.82 + 0.32 * n2(p * 260.0) * seen(0.007) + 0.08 * n2(p * 9.0));
}

// Liefert die Farbe dessen, was man durch die Scheibe sieht.
// Fensterrahmen -> Raumrahmen: Richtung der Fassade (T) und in den Raum hinein (I) als (x, z)
// je Fassade des Hauses (0 vorne, 1 hinten, 2 links, 3 rechts; passt zu HouseBuilder.cpp)
void facadeAxes(int k, out vec2 Tc, out vec2 Ic) {
    if (k == 0) { Tc = vec2(-1.0, 0.0); Ic = vec2(0.0, 1.0); }
    else if (k == 1) { Tc = vec2(1.0, 0.0); Ic = vec2(0.0, -1.0); }
    else if (k == 2) { Tc = vec2(0.0, 1.0); Ic = vec2(1.0, 0.0); }
    else { Tc = vec2(0.0, -1.0); Ic = vec2(-1.0, 0.0); }
}

// Punkt bzw. Richtung aus dem Raum in den Rahmen von Möbel i
vec3 toObj(int i, vec3 v) { return vec3(dot(v.xz, gObjAx[i].xy), v.y, dot(v.xz, gObjAx[i].zw)); }

// box: Raum dieses Fensters (x/y = Grenzen entlang der Fassade relativ zur Fenstermitte, z = Tiefe,
// w = Code, 0 = Einzelraum)
vec3 interiorColor(vec3 wp, vec3 N, vec3 T, vec3 camPos, vec3 origin, vec2 params, vec4 box) {
    if (dot(wp - camPos, N) > 0.0) {
        return vec3(0.02); // Fenster der abgewandten Hausseite: verdeckt, nicht ausrechnen
    }
    float floorBelow = params.x;
    float glassHalf = max(params.y, 0.3);
    bool sharedRoom = box.w > 0.5;
    bool shop = !sharedRoom && glassHalf > 1.0;
    float roomH = shop ? 3.3 : 2.9;
    float camDist = length(wp - camPos);
    float pixel = 0.85 / max(scene.screen.y, 1.0); // Winkel eines Bildpunkts

    // Raum im Fensterrahmen: von ax bis bx entlang der Fassade, Tiefe depth
    float ax = -(glassHalf + 0.9);
    float bx2 = glassHalf + 0.9;
    float depth = shop ? 4.6 : 3.6;
    int k = 0;
    float roomId;
    if (sharedRoom) {
        int code = int(box.w + 0.5) - 1;
        k = code & 3;
        gMask = (code >> 2) & 15;
        roomId = float(code >> 6);
        ax = box.x;
        bx2 = box.y;
        depth = max(box.z, 1.2);
    } else {
        gMask = 1;
        roomId = floor(h12(origin.xz * 0.913 + origin.y * 1.71) * 65536.0);
    }
    vec2 Tc;
    vec2 Ic;
    facadeAxes(k, Tc, Ic);
    vec2 halfW = vec2((bx2 - ax) * 0.5, depth * 0.5);
    gHalf = k < 2 ? halfW : halfW.yx;

    // Zufallswerte pro Raum (alle Fenster eines Raums sehen dasselbe)
    float r1 = h12(vec2(roomId * 0.0173, 1.37));
    float r2 = h12(vec2(roomId * 0.0291, 5.11));
    float r3 = h12(origin.zx * 0.77 + 9.0); // pro Fenster: Vorhang-Öffnung, Fensterbank
    const int ROOMS[10] = int[](ROOM_LIVING, ROOM_KITCHEN, ROOM_BED, ROOM_LIBRARY, ROOM_BATH, ROOM_DINING, ROOM_KIDS, ROOM_LIVING, ROOM_BED, ROOM_KITCHEN);
    int motif = shop ? ROOM_SHOP + int(r1 * 2.999) : ROOMS[int(r1 * 9.999)];
#ifdef ROOM_PREVIEW
    motif = gPreviewRoom;
#endif
    bool lampOn = (shop || 1.0 - r2 < gRoomLit) && gRoomUnlit < 0.5;
    gSeed = h12(vec2(roomId * 0.0117, 3.3)) * 100.0;

    // Startpunkt und Richtung: erst im Fensterrahmen (x entlang der Fassade, z in den Raum) ...
    vec3 rel = wp - origin;
    vec3 pw = vec3(dot(rel, T), rel.y + floorBelow, 0.0);
    vec3 dw = normalize(wp - camPos);
    vec3 dwin = vec3(dot(dw, T), dw.y, max(dot(dw, -N), 0.03));
    // ... dann in den Raumrahmen (Mitte des Raums, Hausachsen)
    vec2 c = vec2((ax + bx2) * 0.5, depth * 0.5);
    vec2 pr = vec2(pw.x - c.x, pw.z - c.y);
    vec3 p = vec3(pr.x * Tc.x + pr.y * Ic.x, pw.y, pr.x * Tc.y + pr.y * Ic.y);
    vec3 d = normalize(vec3(dwin.x * Tc.x + dwin.z * Ic.x, dwin.y, dwin.x * Tc.y + dwin.z * Ic.y));

    float night = scene.ambient.w;
    float daylight = 0.55 * (1.0 - 0.85 * night);
    float lampNight = max(night, gRoomShow);
    float lamp = lampOn ? 0.5 + 0.9 * lampNight : 0.0;
    vec3 lampCol = vec3(1.0, 0.74, 0.45);
    vec3 dayCol = vec3(0.86, 0.94, 1.06);

    // --- Vorhänge direkt an der Scheibe: schwerer Stoff in Falten, dazu Gardine oder Rollo ---
    gFoot = camDist * pixel;
    float xn = pw.x / glassHalf;
    float open = 0.60 + 0.34 * r3;
    float style = fract(r2 * 7.0);
#ifdef ROOM_PREVIEW
    style = 0.9;
    open = 9.0;
    pw.z = 0.0;
#endif
    vec3 curtainCol = mix(fabricColor(fract(r1 * 13.7)) * 1.25, vec3(0.66, 0.61, 0.53), step(0.45, fract(r2 * 31.0)));
    bool bathGlass = motif == ROOM_BATH && open < 5.0;
    if (!shop && !bathGlass && style < 0.72 && abs(xn) > open) {
        // Raffung: unten etwas weiter zur Seite; Falten als Wellen mit Licht und Schatten
        float ph = pw.x * 62.0 + 1.6 * sin(pw.y * 1.7 + r1 * 9.0) + 0.7 * sin(pw.x * 23.0);
        float wave = sin(ph);
        float shade = 0.62 + 0.26 * wave + 0.12 * sin(ph * 0.5 + 1.0);
        float weave = 1.0 + 0.10 * sin(pw.x * 1500.0) * sin(pw.y * 1500.0) * seen(0.004);
        float edge = 0.75 + 0.25 * smoothstep(0.0, 0.05, abs(xn) - open);
        vec3 through = curtainCol * (dayCol * daylight * 0.85 + lampCol * lamp * (0.55 + 0.25 * wave));
        return through * mix(0.75, shade, seen(0.05)) * weave * edge;
    }
    bool roller = !shop && open < 5.0 && !bathGlass && style >= 0.72 && style < 0.86 && rel.y > 1.02 + 0.35 * r3;
    if (roller) { // Rollo mit Saumleiste
        float hem = smoothstep(0.03, 0.0, rel.y - (1.02 + 0.35 * r3));
        vec3 cc = mix(curtainCol, vec3(0.66, 0.62, 0.55), 0.55) * (1.0 + 0.05 * sin(pw.y * 700.0) * seen(0.009));
        return cc * (dayCol * daylight + lampCol * lamp * 0.8) * (1.0 - 0.35 * hem);
    }

    // --- Strahl gegen die Raumwände ---
    vec3 dd = vec3(abs(d.x) < 1e-5 ? 1e-5 : d.x, abs(d.y) < 1e-5 ? 1e-5 : d.y, abs(d.z) < 1e-5 ? 1e-5 : d.z);
    float tx = ((d.x > 0.0 ? gHalf.x : -gHalf.x) - p.x) / dd.x;
    float ty = ((d.y > 0.0 ? roomH : 0.0) - p.y) / dd.y;
    float tz = ((d.z > 0.0 ? gHalf.y : -gHalf.y) - p.z) / dd.z;
    float tWall = min(tx, min(ty, tz));

    // --- Einrichten: Möbel, Deckenlampe, Fensterbank ---
    furnish(motif);
    int solid = gObjN;
    if (gObjN < MAXO) { // Deckenlampe hängt in der Mitte
        gObjO[gObjN] = vec3(0.0, roomH - 0.95, -0.45);
        gObjAx[gObjN] = vec4(1.0, 0.0, 0.0, 1.0);
        gObjK[gObjN] = K_CEILLAMP;
        gObjS[gObjN] = shop ? 0.5 : rnd(50.0);
        gObjN++;
    }
    if (!shop && floorBelow > 0.45 && fract(r3 * 9.0) < 0.55 && gObjN < MAXO) {
        vec2 o = vec2(glassHalf * (fract(r3 * 23.0) - 0.5) - c.x, 0.02 - c.y);
        gObjO[gObjN] = vec3(o.x * Tc.x + o.y * Ic.x, floorBelow + 0.02, o.x * Tc.y + o.y * Ic.y);
        gObjAx[gObjN] = vec4(Tc, Ic);
        gObjK[gObjN] = K_SILL;
        gObjS[gObjN] = fract(r3 * 51.0);
        gObjN++;
    }

    // Hauptlicht: Deckenlampe, sonst das Fenster (Mitte der ersten Außenwand)
    vec3 lampPos = vec3(0.0, roomH - 0.72, 0.0);
    vec3 winPos = isFacade(0) ? vec3(0.0, 1.6, -gHalf.y) : (isFacade(1) ? vec3(0.0, 1.6, gHalf.y)
                : (isFacade(2) ? vec3(-gHalf.x, 1.6, 0.0) : vec3(gHalf.x, 1.6, 0.0)));

    // --- Abtasten: Phase 0 Sichtstrahl, 1 Normale (vier Punkte), 2 Schattenstrahl zum Hauptlicht (nur nah) ---
    // Eine einzige Schleife mit nur einem Aufruf von furnitureMap: der Shader wird sonst dreimal so groß.
    int maxSteps = camDist < 30.0 ? 56 : (camDist < 60.0 ? 34 : 20);
    bool shadows = camDist < 38.0;
    vec3 ro = p;
    vec3 rd = dd;
    float best = tWall;
    int hitObj = -1;
    int hitMat = 0;
    float shadow = 1.0;
    vec3 h = p + d * tWall;
    vec3 nrm = vec3(0.0, 1.0, 0.0);
    vec3 hq = vec3(0.0); // Treffer im Möbelrahmen
    vec3 hn = vec3(0.0, 1.0, 0.0);
    int wall = -1;
    int phase = 0;
    int near = -1;
    bool scan = true;
    vec2 boxT[MAXO]; // Eintritt und Austritt je Möbel
    int steps = 0;
    bool pick = true;
    vec3 q0 = vec3(0.0);
    vec3 qd = vec3(0.0);
    vec3 grad = vec3(0.0);
    float t = 0.0;
    float stop = 0.0;
    float eps = 0.002;
    float ne = 0.002;
    for (int it = 0; it < maxSteps * 4; ++it) {
        bool lightNext = false; // Sichtstrahl fertig: Schattenstrahl vorbereiten
        if (pick) {
            if (scan) { // Hüllquader einmal je Strahl schneiden, danach nur noch der Reihe nach auswählen
                scan = false;
                for (int i = 0; i < gObjN; ++i) {
                    vec3 s = KIND_SIZE[gObjK[i]];
                    vec4 ax4 = gObjAx[i];
                    vec3 w = ro - gObjO[i];
                    vec3 q = vec3(dot(w.xz, ax4.xy), w.y, dot(w.xz, ax4.zw));
                    vec3 e = vec3(dot(rd.xz, ax4.xy), rd.y, dot(rd.xz, ax4.zw));
                    e = 1.0 / vec3(abs(e.x) < 1e-5 ? 1e-5 : e.x, e.y, abs(e.z) < 1e-5 ? 1e-5 : e.z);
                    vec3 t0 = (vec3(-s.x * 0.5, 0.0, 0.0) - q) * e;
                    vec3 t1 = (vec3(s.x * 0.5, s.z, s.y) - q) * e;
                    vec3 a = min(t0, t1);
                    vec3 b = max(t0, t1);
                    float tn = max(max(a.x, a.y), max(a.z, 0.0));
                    float tf = min(b.x, min(b.y, b.z));
                    bool hit = tn < tf && tn < best && !(phase == 2 && i >= solid);
                    boxT[i] = hit ? vec2(tn, tf) : vec2(1e9);
                }
            }
            // nächster Hüllquader, der vor dem bisher besten Treffer liegt
            near = -1;
            float nt = best;
            float nf = 0.0;
            for (int i = 0; i < gObjN; ++i) {
                if (boxT[i].x < nt) {
                    nt = boxT[i].x;
                    nf = boxT[i].y;
                    near = i;
                }
            }
            pick = false;
            steps = 0;
            if (near >= 0) {
                boxT[near] = vec2(1e9);
                q0 = toObj(near, ro - gObjO[near]);
                qd = toObj(near, rd);
                t = nt + (phase == 2 ? 0.015 : 0.0);
                eps = max(0.0012, phase == 0 ? (camDist + t) * pixel * 0.5 : 0.004);
                stop = min(nf, best);
            } else if (phase == 2) {
                break;
            } else {
                h = p + dd * best;
                gFoot = (camDist + best) * pixel;
                if (hitObj >= 0) {
                    phase = 1;
                    near = hitObj;
                    hq = toObj(hitObj, h - gObjO[hitObj]);
                    ne = max(0.0015, gFoot * 0.7);
                } else {
                    if (tWall == ty) {
                        nrm = vec3(0.0, d.y > 0.0 ? -1.0 : 1.0, 0.0);
                    } else {
                        wall = tWall == tx ? (d.x > 0.0 ? 3 : 2) : (d.z > 0.0 ? 1 : 0);
                        nrm = wall == 0 ? vec3(0, 0, 1) : (wall == 1 ? vec3(0, 0, -1) : (wall == 2 ? vec3(1, 0, 0) : vec3(-1, 0, 0)));
                    }
                    lightNext = true;
                }
            }
        }
        if (!lightNext) {
            vec3 o = 0.5773 * (2.0 * vec3(float(((steps + 3) >> 1) & 1), float((steps >> 1) & 1), float(steps & 1)) - 1.0);
            vec3 at = phase == 1 ? hq + o * ne : q0 + qd * t;
            gCell = 1e3;
            vec2 r = furnitureMap(gObjK[near], at, gObjS[near]);
            steps++;
            if (phase == 1) {
                grad += o * r.x;
                if (steps < 4) {
                    continue;
                }
                hn = length(grad) > 1e-7 ? normalize(grad) : vec3(0.0, 1.0, 0.0);
                vec2 nx = gObjAx[hitObj].xy * hn.x + gObjAx[hitObj].zw * hn.z;
                nrm = vec3(nx.x, hn.y, nx.y);
                lightNext = true;
            } else {
                if (phase == 2) {
                    shadow = min(shadow, clamp(0.25 + 9.0 * r.x / max(t, 0.05), 0.0, 1.0));
                }
                if (r.x < eps) {
                    if (phase == 2) {
                        shadow = 0.0;
                        break;
                    }
                    best = t;
                    hitObj = near;
                    hitMat = int(r.y + 0.5);
                    pick = true;
                }
                t += min(r.x, max(gCell, eps));
                if (t > stop || steps >= maxSteps) {
                    pick = true;
                }
                continue;
            }
        }
        // hier nur, wenn der Treffer mit Normale feststeht
        if (!shadows) {
            break;
        }
        phase = 2;
        pick = true;
        scan = true;
        vec3 to = (lampOn ? lampPos : winPos) - h;
        ro = h + nrm * 0.02;
        best = max(length(to) - 0.15, 0.01);
        rd = normalize(to);
        rd = vec3(abs(rd.x) < 1e-5 ? 1e-5 : rd.x, abs(rd.y) < 1e-5 ? 1e-5 : rd.y, abs(rd.z) < 1e-5 ? 1e-5 : rd.z);
    }

    // --- Material am Treffer ---
    Surf f = Surf(vec3(0.6), 20.0, 0.0, vec3(0.0), 0.0);
    if (hitObj >= 0) {
        f = surfaceOf(hitMat, hq, hn, gObjK[hitObj], gObjS[hitObj], lampOn);
    } else if (wall >= 0) {
        float along = wall < 2 ? h.x : h.z;
        float halfLen = wall < 2 ? gHalf.x : gHalf.y;
        f.gloss = 16.0;
        f.col = roomWall(motif, vec2(along, h.y), r1 * 10.0 + 0.137, roomH, f.gloss, f.spec);
        int mw = mainWall();
        bool dwelling = motif != ROOM_BATH && motif < ROOM_SHOP;
        if (!isFacade(wall)) {
            // Bild mit Rahmen und Passepartout, wirft einen weichen Schatten
            bool onMain = wall == mw;
            float px = onMain ? gPicU : (rnd(41.0 + float(wall)) - 0.5) * halfLen * 0.6;
            bool freeWall = ((gWallUsed >> wall) & 1) == 0;
            bool pic = dwelling && motif != ROOM_KITCHEN && (onMain ? gPic : freeWall && rnd(52.0 + float(wall)) < 0.55);
            vec2 hs = vec2(0.30 + 0.24 * rnd(42.0 + float(wall)), 0.24 + 0.10 * rnd(43.0 + float(wall)));
            vec2 q = vec2(along - px, h.y - 1.72);
            // Tür an einer Seitenwand ohne Möbel davor
            bool door = !onMain && freeWall && motif < ROOM_SHOP && !pic && halfLen > 0.9;
            if (pic) {
                vec2 a = abs(q) - hs;
                float o = max(a.x, a.y);
                float sh = length(max(abs(q + vec2(0.0, 0.03)) - hs, 0.0));
                f.col *= 1.0 - 0.45 * smoothstep(0.07, 0.0, sh) * step(0.0, o);
                if (o < 0.0) {
                    vec2 in2 = q / (hs - 0.085);
                    if (o > -0.035) { // Rahmen: Profil
                        float t = -o / 0.035;
                        f.col = (rnd(49.0) < 0.5 ? vec3(0.50, 0.36, 0.15) : woodColor(rnd(53.0)) * 0.8) * (0.65 + 0.5 * sin(t * 3.14));
                        f.spec = 0.10;
                        f.gloss = 50.0;
                    } else if (max(abs(in2.x), abs(in2.y)) > 1.0) {
                        f.col = vec3(0.74, 0.72, 0.67);
                    } else {
                        f.col = painting(in2, rnd(44.0 + float(wall)));
                        f.spec = 0.05;
                        f.gloss = 200.0;
                    }
                }
            } else if (door) {
                vec2 t = vec2(along, h.y);
                float ox = abs(t.x);
                if (ox < 0.52 && t.y < 2.15) {
                    vec3 paint = vec3(0.70, 0.68, 0.62);
                    if (ox > 0.44 || t.y > 2.06) {
                        f.col = paint * (0.86 + 0.14 * sin((ox > 0.44 ? ox : t.y) * 160.0));
                    } else { // Türblatt mit vier Füllungen
                        vec2 g = vec2(ox - 0.21, t.y > 1.02 ? t.y - 1.52 : t.y - 0.56);
                        float e = max(abs(g.x) - 0.145, abs(g.y) - (t.y > 1.02 ? 0.40 : 0.34));
                        float relief = smoothstep(-0.03, -0.01, e) * (1.0 - smoothstep(0.0, 0.012, e));
                        f.col = paint * (0.95 - relief * (0.18 + 0.14 * clamp(g.y * 5.0, -1.0, 1.0)));
                        f.col *= 1.0 - 0.5 * smoothstep(0.012, 0.0, 0.44 - ox);
                        if (length(vec2(t.x - 0.37, t.y - 1.02) * vec2(1.0, 2.2)) < 0.045) {
                            f.col = vec3(0.60, 0.43, 0.19);
                            f.spec = 0.5;
                            f.metal = 1.0;
                        }
                    }
                    f.gloss = 60.0;
                    f.spec = max(f.spec, 0.04);
                }
            }
        }
    } else if (d.y > 0.0) { // Decke mit Stuckrosette und Randprofil
        f.col = vec3(0.76, 0.74, 0.70);
        float r = length(h.xz);
        float rim = min(gHalf.x - abs(h.x), gHalf.y - abs(h.z));
        if (motif < ROOM_SHOP) {
            f.col *= 1.0 - 0.14 * smoothstep(0.02, 0.0, abs(r - 0.36 - 0.02 * cos(atan(h.z, h.x) * 12.0)) - 0.012) * seen(0.03);
            f.col *= 1.0 - 0.18 * step(abs(rim - 0.22), 0.012) * seen(0.03);
        }
    } else {
        f.col = roomFloor(motif, h.xz, r1 * 10.0 + 0.31, f.gloss, f.spec);
        if (gRug.z > 0.0) {
            vec2 q = h.xz - gRug.xy;
            vec2 a = abs(q) - gRug.zw;
            float o = max(a.x, a.y);
            if (o < 0.0) {
                f.col = rugColor(gRug.z > gRug.w ? q : q.yx, gRug.z > gRug.w ? gRug.zw : gRug.wz, gSeed);
                f.spec = 0.0;
            } else {
                f.col *= 1.0 - 0.35 * smoothstep(0.03, 0.0, o);
            }
        }
    }

    // --- Umgebungsverdeckung: Raumkanten und die Nähe zu Möbeln ---
    vec3 rim = vec3(gHalf.x - abs(h.x), min(h.y, roomH - h.y), gHalf.y - abs(h.z));
    vec3 room = mix(vec3(0.55), vec3(1.0), smoothstep(vec3(0.0), vec3(0.55), rim));
    vec3 an = abs(nrm);
    float ao = mix(room.x, 1.0, an.x) * mix(room.y, 1.0, an.y) * mix(room.z, 1.0, an.z);
    int aoCount = camDist < 38.0 ? solid : 0; // weiter weg nicht mehr zu erkennen
    for (int i = 0; i < aoCount; ++i) {
        if (i == hitObj) {
            continue;
        }
        vec3 s = KIND_SIZE[gObjK[i]];
        vec3 q = toObj(i, h - gObjO[i]);
        vec3 a = abs(q - vec3(0.0, s.z * 0.5, s.y * 0.5)) - vec3(s.x, s.z, s.y) * 0.5;
        float o = length(max(a, 0.0)) - min(max(a.x, max(a.y, a.z)), 0.0) * -0.6;
        ao *= mix(0.55, 1.0, smoothstep(-0.25, 0.32, o));
    }
    if (hitObj >= 0 && gObjK[hitObj] != K_CEILLAMP && gObjK[hitObj] != K_SILL) {
        // unter und zwischen den Teilen dunkler: Abstand in Richtung der Normalen nachmessen
        ao *= mix(0.60, 1.0, smoothstep(0.0, 0.35, hq.y + 0.25 * max(hn.y, 0.0)));
        ao *= 0.80 + 0.20 * clamp(hn.y * 0.6 + 0.6, 0.0, 1.0);
    }

    // --- Licht ---
    vec3 V = -d;
    vec3 diff = vec3(0.0);
    vec3 gl = vec3(0.0);
    float winSh = lampOn ? 1.0 : mix(0.55, 1.0, shadow);
    vec3 F0 = f.metal > 0.5 ? f.col * f.spec * 1.4 : vec3(f.spec);
    vec3 R = reflect(d, nrm);
    for (int w = 0; w < 4; ++w) { // Tageslicht je Außenwand: große weiche Fläche
        if (!isFacade(w)) {
            continue;
        }
        vec3 o = w == 0 ? vec3(0, 0, -1) : (w == 1 ? vec3(0, 0, 1) : (w == 2 ? vec3(-1, 0, 0) : vec3(1, 0, 0)));
        float hs = w < 2 ? gHalf.y : gHalf.x;
        float dist = max(hs - dot(h, o), 0.0);
        vec3 L = normalize(o * max(dist, 0.25) + vec3(0.0, (1.7 - h.y) * 0.7, 0.0));
        float ndl = clamp(dot(nrm, L) * 0.75 + 0.25, 0.0, 1.0);
        diff += dayCol * (1.0 - 0.85 * night) * ndl * winSh * 0.92 / (1.0 + dist * dist * 0.16);
        // helles Fenster spiegelt sich in glatten Flächen
        float rn = dot(R, o);
        if (rn > 0.02 && f.spec > 0.0) {
            vec3 at = h + R * (dist / rn);
            float side = w < 2 ? gHalf.x - abs(at.x) : gHalf.y - abs(at.z);
            float soft = 24.0 / max(f.gloss, 10.0);
            float vis = smoothstep(-soft, soft, at.y - 0.85) * smoothstep(-soft, soft, 2.35 - at.y) * smoothstep(-soft, soft, side);
            gl += dayCol * (1.0 - 0.9 * night) * vis * 0.9 * clamp(f.gloss / 90.0, 0.25, 1.0);
        }
    }
    diff += dayCol * 0.16 * (1.0 - 0.85 * night) * ao; // Streulicht im Raum
    if (lampOn) {
        vec3 L = lampPos - h;
        float dist2 = dot(L, L);
        L = normalize(L);
        float size = clamp(max(gHalf.x, gHalf.y) / 2.0, 1.0, 2.0); // größere Räume: hellere Lampe
        float power = (shop ? 1.25 : 1.0) * size * (0.70 + 0.62 * lampNight);
        float ndl = max(dot(nrm, L), 0.0);
        if (hitObj >= 0 && gObjK[hitObj] == K_CEILLAMP) ndl = 0.4;
        vec3 pl = lampCol * power / (1.0 + dist2 * 0.33);
        diff += pl * ndl * 1.45 * mix(0.25, 1.0, shadow);
        diff += lampCol * power * 0.17 * ao * (nrm.y < -0.5 ? 1.15 : 1.0); // indirekt, Decke etwas heller
        vec3 H = normalize(L + V);
        gl += pl * pow(max(dot(nrm, H), 0.0), f.gloss) * (f.gloss * 0.05 + 0.6) * shadow;
        if (gSmallLamp.w > 0.0) { // Stehlampe, Nachttischlampe oder Kamin
            vec3 l = gSmallLamp.xyz - h;
            float q2 = dot(l, l);
            l = normalize(l);
            float flick = gSmallCol.y < 0.5 ? 0.85 + 0.15 * sin(scene.sunColor.w * 9.0 + sin(scene.sunColor.w * 23.0)) : 1.0;
            vec3 sl = gSmallCol * gSmallLamp.w * flick * (0.35 + 0.75 * lampNight) / (0.35 + q2 * 1.3);
            diff += sl * (0.25 + 0.75 * max(dot(nrm, l), 0.0));
            gl += sl * pow(max(dot(nrm, normalize(l + V)), 0.0), f.gloss) * 1.5;
        }
    }
    float fres = pow(1.0 - clamp(dot(nrm, V), 0.0, 1.0), 5.0);
    vec3 color = f.col * (f.metal > 0.5 ? 0.35 : 1.0) * diff * mix(ao, 1.0, 0.15) + gl * (F0 + (1.0 - F0) * fres * min(f.spec * 6.0, 0.6));
    if (f.metal > 0.5) { // Metall und Spiegel zeigen das helle Zimmer
        color += f.col * f.spec * (dayCol * daylight * 0.45 + lampCol * lamp * 0.30) * (0.55 + 0.45 * R.y);
    }
    color += f.emit * (0.55 + 0.75 * lampNight);

    // --- Gardine: feiner Stoff in Falten über dem unteren Teil oder dem ganzen Fenster; Bad: Milchglas unten ---
    if (!shop && style > 0.45 && style < 0.72 && !bathGlass) {
        bool full = r3 > 0.5;
        if (full || rel.y < 0.95) {
            float ph = pw.x * 85.0 + sin(pw.y * 2.0);
            float folds = 0.80 + 0.20 * sin(ph) * seen(0.04);
            float lace = 1.0 - 0.16 * step(0.55, n2(pw.xy * 34.0)) * seen(0.03);
            vec3 cloth = vec3(0.86, 0.85, 0.81) * (dayCol * daylight + lampCol * lamp * 0.55) * folds;
            color = mix(color, cloth, (full ? 0.34 : 0.55) * lace);
        }
    }
    if (bathGlass && rel.y < 1.05) {
        vec3 fog = vec3(0.74, 0.79, 0.80) * (dayCol * daylight + lampCol * lamp * 0.8);
        color = mix(color, fog, 0.80);
    }
    // ausgewähltes Haus: bewohnte Zimmer leuchten auch tagsüber deutlich (warm), leere bleiben dunkel
    if (gRoomShow > 0.5) {
        color = lampOn ? color * 1.25 + lampCol * 0.22 : color * 0.35;
    }
    return max(color, vec3(0.0));
}
