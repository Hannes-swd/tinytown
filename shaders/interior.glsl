// Innenräume hinter Fenstern ("Interior Mapping"):
// Hinter jeder Scheibe liegt ein gedachter Raum. Der Sichtstrahl wird in diesen Raum
// verlängert und trifft Möbel, Rückwand, Seitenwand, Boden oder Decke -> echte Perspektive,
// ohne dass es den Raum als Geometrie gibt. Dazu Vorhänge und Gardinen an der Scheibe.
//
// Gemeinsame Räume: Der Haus-Bau fasst nebeneinanderliegende Fenster zu Räumen zusammen; Eckräume
// gehören zu zwei Fassaden. Jeder Raum wird in seinem eigenen Rahmen (Hausachsen, Ursprung in der
// Raummitte) eingerichtet, deshalb sieht man durch alle seine Fenster dieselbe Einrichtung.
// Ohne Raumdaten (Code 0, z. B. Schaufenster) gibt es wie früher einen Einzelraum je Fenster.
//
// Möbel: Jeder Raumtyp hat einen Katalog (Wohnzimmer, Küche, Schlafzimmer, Bibliothek, Bad, Laden).
// Die längste Innenwand bekommt die großen Stücke, die anderen Innenwände kleinere, dazu etwas
// in der Mitte. Außenwände (mit Fenstern) bleiben frei. Jedes Möbel besteht aus wenigen Quadern;
// das Muster (Bücher, Schubladen, Kissen ...) kommt aus der Teil-Art.
// Benötigt h12() und n2() aus materials.glsl.

// ---------------------------------------------------------------------------
// Raumtypen
// ---------------------------------------------------------------------------
const int ROOM_LIVING = 0;
const int ROOM_KITCHEN = 1;
const int ROOM_BED = 2;
const int ROOM_LIBRARY = 3;
const int ROOM_BATH = 4;
const int ROOM_SHOP = 5;

// Möbel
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
const int K_RUG = 22;
const int K_GOODSHELF = 23;
const int K_PIANO = 24;
const int K_CLOCK = 25;

// Teil-Arten (Farbe und Muster)
const int P_FABRIC = 0;
const int P_WOOD = 1;
const int P_WHITE = 2;
const int P_DARK = 3;
const int P_LAMP = 4;
const int P_BOOKS = 5;
const int P_PLANT = 6;
const int P_POT = 7;
const int P_METAL = 8;
const int P_SCREEN = 9;
const int P_PILLOW = 10;
const int P_BLANKET = 11;
const int P_MIRROR = 12;
const int P_TOWEL = 13;
const int P_GOODS = 14;
const int P_RUG = 15;
const int P_DRAWERS = 16;
const int P_CABINET = 17;
const int P_FABRIC2 = 18;
const int P_WARDROBE = 19;
const int P_FRIDGE = 20;
const int P_TUB = 21;
const int P_PIANO = 22;

// Raumrahmen: Ursprung in der Raummitte am Boden, x/z entlang der Hausachsen.
// Wände: 0 = bei -z, 1 = bei +z, 2 = bei -x, 3 = bei +x; 4 = frei in der Raummitte.
// gMask: Bit w gesetzt = Wand w ist Außenwand (mit Fenstern, bleibt frei von Möbeln).
const int MAXB = 32;
vec3 gBMin[MAXB];
vec3 gBMax[MAXB];
int gBPart[MAXB];
int gBN = 0;
vec2 gHalf = vec2(1.5, 1.7); // halbe Raummaße (x, z)
int gMask = 1;

bool isFacade(int wall) { return ((gMask >> wall) & 1) != 0; }
float wallLength(int wall) { return wall < 2 ? 2.0 * gHalf.x : 2.0 * gHalf.y; }
// Raumtiefe senkrecht zur Wand (wie weit ein Möbel in den Raum ragen darf)
float wallReach(int wall) { return wall < 2 ? 2.0 * gHalf.y : 2.0 * gHalf.x; }

// Größe eines Möbels: x = Breite entlang der Wand, y = Tiefe von der Wand weg, z = Höhe
// Als Tabellen (nicht als if-Ketten): hält den Shader klein, damit er schnell übersetzt wird.
const vec3 KIND_SIZE[26] = vec3[](
    vec3(1.8, 0.85, 0.85), vec3(0.85, 0.8, 0.9), vec3(1.0, 0.6, 0.42), vec3(0.9, 0.35, 2.0),   // Sofa, Sessel, Couchtisch, Regal
    vec3(0.4, 0.4, 1.7), vec3(0.5, 0.5, 1.2), vec3(1.4, 0.45, 1.3), vec3(1.5, 2.0, 1.0),       // Stehlampe, Pflanze, TV, Bett
    vec3(1.2, 0.6, 2.1), vec3(0.5, 0.45, 0.9), vec3(1.0, 0.45, 0.9), vec3(1.8, 0.6, 2.2),      // Schrank, Nachttisch, Kommode, Küche
    vec3(0.65, 0.65, 1.85), vec3(0.6, 0.6, 1.9), vec3(1.2, 0.8, 0.95), vec3(1.7, 0.75, 0.6),   // Kühlschrank, Herd, Esstisch, Wanne
    vec3(0.65, 0.45, 1.9), vec3(0.45, 0.7, 0.85), vec3(0.7, 0.3, 1.6), vec3(1.2, 1.0, 1.05),   // Waschbecken, WC, Handtücher, Schreibtisch
    vec3(1.6, 0.6, 1.25), vec3(1.2, 0.8, 0.95), vec3(1.6, 1.1, 0.02), vec3(1.0, 0.4, 2.0),     // Theke, Auslage, Teppich, Warenregal
    vec3(1.4, 0.6, 1.25), vec3(0.5, 0.35, 2.0));                                               // Klavier, Standuhr
vec3 kindSize(int k) { return KIND_SIZE[clamp(k, 0, 25)]; }

// Quader je Möbel: erster Quader und Anzahl; Quader = (von xyz, Teil-Art), (bis xyz)
// Koordinaten: x entlang der Wand, y Höhe, z von der Wand weg
const int KIND_FIRST[26] = int[](0, 5, 9, 11, 12, 14, 16, 18, 23, 24, 27, 29, 32, 33, 36, 42, 43, 46, 48, 49, 55, 58,
                                 60, 61, 62, 65);
const int KIND_COUNT[26] = int[](5, 4, 2, 1, 2, 2, 2, 5, 1, 3, 2, 3, 1, 3, 6, 1, 3, 2, 1, 6, 3, 2, 1, 1, 3, 2);
const vec4 BOX_A[67] = vec4[](
    // Sofa
    vec4(0.0, 0.0, 0.0, 0), vec4(0.0, 0.45, 0.0, 0), vec4(0.0, 0.45, 0.24, 0), vec4(1.6, 0.45, 0.24, 0), vec4(0.3, 0.45, 0.24, 10),
    // Sessel
    vec4(0.0, 0.0, 0.0, 18), vec4(0.0, 0.42, 0.0, 18), vec4(0.0, 0.42, 0.2, 18), vec4(0.71, 0.42, 0.2, 18),
    // Couchtisch
    vec4(0.0, 0.36, 0.0, 1), vec4(0.1, 0.0, 0.1, 1),
    // Regal
    vec4(0.0, 0.0, 0.0, 5),
    // Stehlampe
    vec4(0.17, 0.0, 0.17, 8), vec4(0.04, 1.35, 0.04, 4),
    // Pflanze
    vec4(0.12, 0.0, 0.12, 7), vec4(0.0, 0.34, 0.0, 6),
    // Fernseher
    vec4(0.0, 0.0, 0.0, 16), vec4(0.2, 0.68, 0.03, 9),
    // Bett
    vec4(0.0, 0.0, 0.0, 1), vec4(0.0, 0.0, 0.08, 1), vec4(0.03, 0.38, 0.08, 11), vec4(0.1, 0.55, 0.12, 10), vec4(0.8, 0.55, 0.12, 10),
    // Kleiderschrank
    vec4(0.0, 0.0, 0.0, 19),
    // Nachttisch
    vec4(0.0, 0.0, 0.0, 16), vec4(0.22, 0.5, 0.19, 8), vec4(0.12, 0.62, 0.09, 4),
    // Kommode
    vec4(0.0, 0.0, 0.0, 16), vec4(0.15, 1.1, 0.0, 12),
    // Küchenzeile
    vec4(0.0, 0.0, 0.0, 17), vec4(0.0, 0.88, 0.0, 3), vec4(0.0, 1.5, 0.0, 17),
    // Kühlschrank
    vec4(0.0, 0.0, 0.0, 20),
    // Herd
    vec4(0.0, 0.0, 0.0, 2), vec4(0.0, 0.88, 0.0, 3), vec4(0.05, 1.55, 0.0, 8),
    // Esstisch mit Stühlen
    vec4(0.0, 0.72, 0.0, 1), vec4(0.52, 0.0, 0.32, 1), vec4(-0.5, 0.0, 0.2, 1), vec4(-0.5, 0.45, 0.2, 1),
    vec4(1.3, 0.0, 0.2, 1), vec4(1.64, 0.45, 0.2, 1),
    // Badewanne
    vec4(0.0, 0.0, 0.0, 21),
    // Waschbecken
    vec4(0.0, 0.0, 0.0, 17), vec4(0.03, 0.82, 0.03, 2), vec4(0.08, 1.15, 0.0, 12),
    // Toilette
    vec4(0.07, 0.0, 0.2, 2), vec4(0.0, 0.42, 0.0, 2),
    // Handtuchregal
    vec4(0.0, 0.0, 0.0, 13),
    // Schreibtisch mit Stuhl
    vec4(0.0, 0.72, 0.0, 1), vec4(0.0, 0.0, 0.0, 1), vec4(0.8, 0.0, 0.0, 16), vec4(0.08, 0.77, 0.1, 4),
    vec4(0.35, 0.0, 0.62, 18), vec4(0.35, 0.45, 0.94, 18),
    // Ladentheke
    vec4(0.0, 0.0, 0.0, 1), vec4(0.2, 1.0, 0.1, 14), vec4(1.0, 1.0, 0.15, 8),
    // Auslagetisch
    vec4(0.0, 0.0, 0.0, 1), vec4(0.1, 0.75, 0.1, 14),
    // Teppich
    vec4(0.0, 0.0, 0.0, 15),
    // Warenregal
    vec4(0.0, 0.0, 0.0, 14),
    // Klavier
    vec4(0.0, 0.0, 0.0, 22), vec4(0.0, 0.7, 0.35, 22), vec4(0.4, 0.0, 0.8, 3),
    // Standuhr
    vec4(0.0, 0.0, 0.0, 1), vec4(0.08, 1.45, 0.35, 2));
const vec3 BOX_B[67] = vec3[](
    vec3(1.8, 0.45, 0.85), vec3(1.8, 0.88, 0.24), vec3(0.2, 0.64, 0.85), vec3(1.8, 0.64, 0.85), vec3(0.68, 0.74, 0.38),
    vec3(0.85, 0.42, 0.8), vec3(0.85, 0.92, 0.2), vec3(0.14, 0.6, 0.8), vec3(0.85, 0.6, 0.8),
    vec3(1.0, 0.42, 0.6), vec3(0.9, 0.36, 0.5),
    vec3(0.9, 2.0, 0.35),
    vec3(0.23, 1.38, 0.23), vec3(0.36, 1.7, 0.36),
    vec3(0.38, 0.38, 0.38), vec3(0.5, 1.2, 0.5),
    vec3(1.4, 0.5, 0.45), vec3(1.2, 1.3, 0.08),
    vec3(1.5, 1.0, 0.08), vec3(1.5, 0.38, 2.0), vec3(1.47, 0.55, 2.0), vec3(0.7, 0.68, 0.5), vec3(1.4, 0.68, 0.5),
    vec3(1.2, 2.1, 0.6),
    vec3(0.5, 0.5, 0.45), vec3(0.28, 0.66, 0.25), vec3(0.38, 0.88, 0.35),
    vec3(1.0, 0.85, 0.45), vec3(0.85, 1.75, 0.03),
    vec3(1.8, 0.88, 0.6), vec3(1.8, 0.93, 0.62), vec3(1.8, 2.2, 0.35),
    vec3(0.65, 1.85, 0.65),
    vec3(0.6, 0.88, 0.6), vec3(0.6, 0.92, 0.6), vec3(0.55, 1.9, 0.45),
    vec3(1.2, 0.78, 0.8), vec3(0.68, 0.72, 0.48), vec3(-0.1, 0.45, 0.6), vec3(-0.44, 0.95, 0.6),
    vec3(1.7, 0.45, 0.6), vec3(1.7, 0.95, 0.6),
    vec3(1.7, 0.58, 0.75),
    vec3(0.65, 0.82, 0.45), vec3(0.62, 0.9, 0.45), vec3(0.57, 1.85, 0.03),
    vec3(0.38, 0.42, 0.7), vec3(0.45, 0.85, 0.2),
    vec3(0.7, 1.6, 0.3),
    vec3(1.2, 0.77, 0.6), vec3(0.08, 0.72, 0.6), vec3(1.2, 0.72, 0.6), vec3(0.3, 1.05, 0.32),
    vec3(0.75, 0.45, 1.0), vec3(0.75, 0.95, 1.0),
    vec3(1.6, 1.0, 0.6), vec3(0.6, 1.25, 0.4), vec3(1.4, 1.12, 0.45),
    vec3(1.2, 0.75, 0.8), vec3(1.1, 0.95, 0.7),
    vec3(1.6, 0.02, 1.1),
    vec3(1.0, 2.0, 0.4),
    vec3(1.4, 1.25, 0.35), vec3(1.4, 0.78, 0.6), vec3(1.0, 0.48, 1.1),
    vec3(0.5, 2.0, 0.35), vec3(0.42, 1.8, 0.37));

// Quader in Wand-Koordinaten (u entlang der Wand, v Höhe, s Abstand von der Wand) einfügen
void addBox(int side, vec2 o, vec3 a, vec3 b, int part) {
    if (gBN >= MAXB) {
        return;
    }
    vec3 p0;
    vec3 p1;
    if (side == 0) {        // Wand bei -z: x = o.x + u, z = -halb + s
        p0 = vec3(o.x + a.x, a.y, -gHalf.y + a.z);
        p1 = vec3(o.x + b.x, b.y, -gHalf.y + b.z);
    } else if (side == 1) { // Wand bei +z
        p0 = vec3(o.x + a.x, a.y, gHalf.y - a.z);
        p1 = vec3(o.x + b.x, b.y, gHalf.y - b.z);
    } else if (side == 2) { // Wand bei -x: z = o.x + u
        p0 = vec3(-gHalf.x + a.z, a.y, o.x + a.x);
        p1 = vec3(-gHalf.x + b.z, b.y, o.x + b.x);
    } else if (side == 3) { // Wand bei +x
        p0 = vec3(gHalf.x - a.z, a.y, o.x + a.x);
        p1 = vec3(gHalf.x - b.z, b.y, o.x + b.x);
    } else {                // Raummitte: x = o.x + u, z = o.y - s (o.y = hintere Kante)
        p0 = vec3(o.x + a.x, a.y, o.y - a.z);
        p1 = vec3(o.x + b.x, b.y, o.y - b.z);
    }
    gBMin[gBN] = min(p0, p1);
    gBMax[gBN] = max(p0, p1);
    gBPart[gBN] = part;
    gBN++;
}

// Ein Möbelstück aus Quadern bauen. o: Ursprung auf der Wand (siehe addBox)
void addObject(int k, int side, vec2 o) {
    int first = KIND_FIRST[clamp(k, 0, 25)];
    int count = KIND_COUNT[clamp(k, 0, 25)];
    for (int i = 0; i < count; ++i) {
        vec4 a = BOX_A[first + i];
        addBox(side, o, a.xyz, BOX_B[first + i], int(a.w + 0.5));
    }
}

// Kataloge: was an der Rückwand, an den Seitenwänden und in der Mitte stehen kann
int backKind(int room, int i) {
    if (room == ROOM_LIVING) { const int a[7] = int[](K_SOFA, K_SHELF, K_TV, K_ARMCHAIR, K_PLANT, K_PIANO, K_FLOORLAMP); return a[i % 7]; }
    if (room == ROOM_KITCHEN) { const int a[5] = int[](K_COUNTER, K_FRIDGE, K_STOVE, K_PLANT, K_SHELF); return a[i % 5]; }
    if (room == ROOM_BED) { const int a[5] = int[](K_BED, K_WARDROBE, K_DRESSER, K_NIGHTSTAND, K_PLANT); return a[i % 5]; }
    if (room == ROOM_LIBRARY) { const int a[6] = int[](K_SHELF, K_DESK, K_SHELF, K_CLOCK, K_FLOORLAMP, K_PIANO); return a[i % 6]; }
    if (room == ROOM_BATH) { const int a[5] = int[](K_BATHTUB, K_SINK, K_TOILET, K_TOWELS, K_PLANT); return a[i % 5]; }
    const int a[4] = int[](K_GOODSHELF, K_SHOPCOUNTER, K_GOODSHELF, K_PLANT); return a[i % 4];
}
int sideKind(int room, int i) {
    if (room == ROOM_LIVING) { const int a[5] = int[](K_ARMCHAIR, K_PLANT, K_FLOORLAMP, K_SHELF, K_CLOCK); return a[i % 5]; }
    if (room == ROOM_KITCHEN) { const int a[4] = int[](K_FRIDGE, K_PLANT, K_SHELF, K_STOVE); return a[i % 4]; }
    if (room == ROOM_BED) { const int a[5] = int[](K_WARDROBE, K_NIGHTSTAND, K_PLANT, K_DRESSER, K_ARMCHAIR); return a[i % 5]; }
    if (room == ROOM_LIBRARY) { const int a[4] = int[](K_SHELF, K_ARMCHAIR, K_PLANT, K_SHELF); return a[i % 4]; }
    if (room == ROOM_BATH) { const int a[4] = int[](K_SINK, K_TOILET, K_TOWELS, K_PLANT); return a[i % 4]; }
    const int a[2] = int[](K_GOODSHELF, K_PLANT); return a[i % 2];
}
int centerKind(int room, int i) {
    if (room == ROOM_LIVING) { const int a[3] = int[](K_COFFEE, K_RUG, K_COFFEE); return a[i % 3]; }
    if (room == ROOM_KITCHEN) return K_DINING;
    if (room == ROOM_BED) return K_RUG;
    if (room == ROOM_LIBRARY) { const int a[2] = int[](K_RUG, K_COFFEE); return a[i % 2]; }
    if (room == ROOM_BATH) return K_RUG;
    return K_DISPLAY;
}

// Zimmer einrichten. rnd(n) liefert verschiedene Zufallswerte pro Fenster.
float gSeed = 0.0;
float gRoomUnlit = 0.0; // 1 = Haus ohne Strom: keine Lampe im Zimmer
float gRoomLit = 0.55;  // Anteil der Zimmer mit Licht (bewohnt)
float gRoomShow = 0.0;  // 1 = Haus ausgewählt: bewohnte Zimmer auch tagsüber hell
float rnd(float n) { return h12(vec2(gSeed * 17.31 + n * 3.7, n * 1.13 + gSeed)); }

// Nachbarwände an den beiden Enden einer Wand (Anfang = kleineres u, Ende = größeres u)
int wallAtStart(int wall) { return wall < 2 ? 2 : 0; }
int wallAtEnd(int wall) { return wall < 2 ? 3 : 1; }
int oppositeWall(int wall) { return wall ^ 1; }

int mainWall() {
    // Längste Innenwand; bei Gleichstand die gegenüber einer Außenwand
    int best = -1;
    float bestScore = -1.0;
    for (int w = 0; w < 4; ++w) {
        if (isFacade(w)) {
            continue;
        }
        float score = wallLength(w) + (isFacade(oppositeWall(w)) ? 0.3 : 0.0);
        if (score > bestScore) {
            bestScore = score;
            best = w;
        }
    }
    return best;
}

// Möbel entlang einer Wand von Anfang bis Ende packen, mit zufälligen Lücken
void fillWall(int room, int wall, bool main, float salt) {
    float halfLen = wallLength(wall) * 0.5;
    // Vor Außenwänden (Fenster) frei lassen; neben der Hauptwand Platz für deren Möbel
    int mw = mainWall();
    float m0 = isFacade(wallAtStart(wall)) ? 0.6 : (!main && wallAtStart(wall) == mw ? 0.95 : 0.0);
    float m1 = isFacade(wallAtEnd(wall)) ? 0.6 : (!main && wallAtEnd(wall) == mw ? 0.95 : 0.0);
    float cursor = -halfLen + m0 + rnd(salt) * 0.3;
    float stop = halfLen - m1;
    int start = int(rnd(salt + 1.0) * 11.0);
    int count = main ? 4 : (rnd(salt + 2.0) < 0.45 ? 2 : 1);
    for (int j = 0; j < 4; ++j) {
        if (j >= count) {
            break;
        }
        int k = main ? backKind(room, start + j * 3) : sideKind(room, start + j * 2);
        vec3 s = kindSize(k);
        if (cursor + s.x > stop || s.y > wallReach(wall) * 0.45) {
            continue;
        }
        addObject(k, wall, vec2(cursor, 0.0));
        cursor += s.x + 0.05 + rnd(salt + 3.0 + float(j)) * 0.45;
    }
}

void furnish(int room) {
    gBN = 0;
    // Mitte (Teppich unter Möbeln zuerst, damit er unten liegt)
    if (rnd(1.0) < 0.75 && min(gHalf.x, gHalf.y) > 1.25) {
        int k = centerKind(room, int(rnd(2.0) * 7.0));
        vec3 s = kindSize(k);
        vec2 jitter = (vec2(rnd(3.0), rnd(4.0)) - 0.5) * 0.4;
        addObject(k, 4, vec2(-s.x * 0.5, s.y * 0.5) + jitter);
    }
    int mw = mainWall();
    for (int w = 0; w < 4; ++w) {
        if (isFacade(w)) {
            continue;
        }
        if (w == mw) {
            fillWall(room, w, true, 10.0);
        } else if (rnd(20.0 + float(w)) < 0.7) {
            fillWall(room, w, false, 30.0 + float(w) * 7.0);
        }
    }
}

// ---------------------------------------------------------------------------
// Farben und Muster der Möbel
// ---------------------------------------------------------------------------
vec3 fabricColor(float r) {
    const vec3 c[7] = vec3[](vec3(0.45, 0.12, 0.10), vec3(0.15, 0.25, 0.42), vec3(0.20, 0.35, 0.22),
                             vec3(0.55, 0.42, 0.20), vec3(0.40, 0.20, 0.35), vec3(0.50, 0.48, 0.44),
                             vec3(0.18, 0.40, 0.42));
    return c[int(r * 6.999)];
}

// fuv: Lage auf der getroffenen Fläche (0..1), size: Maße dieser Fläche in Metern
vec3 partColor(int part, vec2 fuv, vec2 size, vec3 n, out float emit, bool lampOn) {
    emit = 0.0;
    bool front = abs(n.y) < 0.5;
    vec2 m = fuv * size; // Meter auf der Fläche
    if (part == P_FABRIC || part == P_FABRIC2) {
        vec3 c = fabricColor(rnd(part == P_FABRIC ? 30.0 : 31.0));
        return c * (0.9 + 0.1 * n2(m * 40.0));
    }
    if (part == P_WOOD) {
        vec3 c = mix(vec3(0.30, 0.17, 0.08), vec3(0.45, 0.28, 0.14), rnd(32.0));
        return c * (0.85 + 0.15 * sin(m.x * 40.0 + n2(m * 6.0) * 6.0));
    }
    if (part == P_WHITE) return vec3(0.82, 0.82, 0.80);
    if (part == P_DARK) return vec3(0.10, 0.10, 0.11);
    if (part == P_METAL) return vec3(0.45, 0.45, 0.47);
    if (part == P_LAMP) {
        emit = lampOn ? 1.6 : 0.0;
        return vec3(0.95, 0.85, 0.62);
    }
    if (part == P_POT) return vec3(0.55, 0.27, 0.15);
    if (part == P_PLANT) {
        float leaves = n2(m * 9.0) * 0.6 + n2(m * 23.0) * 0.4;
        return mix(vec3(0.10, 0.25, 0.08), vec3(0.30, 0.52, 0.18), leaves);
    }
    if (part == P_BOOKS || part == P_GOODS) {
        bool goods = part == P_GOODS;
        if (!front) return vec3(0.28, 0.17, 0.09);
        float rowH = goods ? 0.45 : 0.38;
        float shelf = fract(m.y / rowH);
        float row = floor(m.y / rowH);
        float slot = floor(m.x / (goods ? 0.16 : 0.05));
        vec3 item = vec3(h12(vec2(slot, row + gSeed)), h12(vec2(slot + 3.0, row)), h12(vec2(slot, row + 7.0)));
        item = mix(vec3(0.3), item, 0.75) * (goods ? 0.95 : 0.6);
        float tall = goods ? 0.55 + 0.3 * h12(vec2(slot, row + 2.0)) : 0.7 + 0.25 * h12(vec2(slot, row + 4.0));
        bool gap = h12(vec2(slot, row + 1.3)) < 0.12 || shelf > tall;
        return shelf < 0.08 ? vec3(0.28, 0.17, 0.09) : (gap ? vec3(0.08, 0.06, 0.05) : item);
    }
    if (part == P_SCREEN) {
        emit = lampOn && rnd(33.0) > 0.4 ? 0.5 : 0.0;
        return mix(vec3(0.03, 0.04, 0.06), vec3(0.25, 0.45, 0.7), emit > 0.0 ? n2(m * 3.0 + gSeed) : 0.0);
    }
    if (part == P_PILLOW) return vec3(0.88, 0.86, 0.82);
    if (part == P_BLANKET) {
        vec3 c = fabricColor(rnd(34.0));
        return c * (0.8 + 0.25 * step(0.5, fract(m.x * 3.0 + m.y * 3.0)));
    }
    if (part == P_MIRROR) return vec3(0.55, 0.66, 0.72) * (0.85 + 0.3 * fuv.y);
    if (part == P_TOWEL) {
        if (!front) return vec3(0.75);
        float band = floor(m.y / 0.27);
        return fract(m.y / 0.27) < 0.12 ? vec3(0.35, 0.3, 0.25) : fabricColor(h12(vec2(band, gSeed))) * 1.4;
    }
    if (part == P_RUG) {
        vec2 c = abs(fuv - 0.5);
        float border = step(0.42, max(c.x, c.y));
        float diamond = step(0.5, fract((c.x + c.y) * 6.0));
        vec3 a = fabricColor(rnd(35.0));
        return mix(mix(a, a * 1.5 + 0.05, diamond * 0.6), a * 0.5, border);
    }
    if (part == P_DRAWERS || part == P_CABINET || part == P_WARDROBE || part == P_FRIDGE) {
        vec3 base = part == P_CABINET ? mix(vec3(0.75, 0.72, 0.65), vec3(0.35, 0.48, 0.45), step(0.5, rnd(36.0)))
                  : part == P_FRIDGE  ? vec3(0.85, 0.85, 0.84)
                                      : mix(vec3(0.32, 0.19, 0.10), vec3(0.50, 0.33, 0.18), rnd(37.0));
        if (!front) return base;
        float line = 0.0;
        float knob = 0.0;
        if (part == P_DRAWERS) {
            line = step(fract(m.y / 0.24), 0.06);
            knob = step(length(vec2(fract(m.x / max(size.x, 0.01)) - 0.5, fract(m.y / 0.24) - 0.55) * vec2(size.x, 0.24)), 0.025);
        } else if (part == P_CABINET) {
            line = step(fract(m.x / 0.6), 0.03) + step(abs(m.y - size.y + 0.02), 0.02);
            knob = step(abs(fract(m.x / 0.6) - 0.85) * 0.6, 0.015) * step(abs(fract(m.y / max(size.y, 0.01)) - 0.8) * size.y, 0.04);
        } else if (part == P_WARDROBE) {
            line = step(abs(fuv.x - 0.5) * size.x, 0.012);
            knob = step(abs(abs(fuv.x - 0.5) * size.x - 0.07), 0.015) * step(abs(m.y - 1.05), 0.08);
        } else {
            line = step(abs(m.y - 1.15), 0.012);
            knob = step(abs(fuv.x - 0.88) * size.x, 0.02) * step(abs(m.y - 1.15), 0.3);
        }
        return mix(mix(base, base * 0.45, clamp(line, 0.0, 1.0)), vec3(0.75, 0.7, 0.55), knob);
    }
    if (part == P_TUB) {
        if (n.y > 0.5 && min(min(fuv.x, 1.0 - fuv.x), min(fuv.y, 1.0 - fuv.y)) > 0.08) {
            return vec3(0.55, 0.68, 0.75); // Wasser / Innenseite
        }
        return vec3(0.88, 0.88, 0.86);
    }
    if (part == P_PIANO) {
        if (front && abs(m.y - 0.74) < 0.04) {
            return step(0.5, fract(m.x / 0.028)) > 0.5 ? vec3(0.9) : vec3(0.05); // Tasten
        }
        return vec3(0.05, 0.04, 0.04);
    }
    return vec3(0.5);
}

// ---------------------------------------------------------------------------
// Wände und Boden
// ---------------------------------------------------------------------------
vec3 roomWall(int motif, vec2 q, float seed) {
    // q: Koordinaten auf der Wand in Metern (x waagerecht, y Höhe über dem Boden)
    if (motif == ROOM_LIVING) { // warme Streifentapete, Farbton je Raum
        vec3 c = mix(vec3(0.50, 0.36, 0.24), vec3(0.36, 0.42, 0.30), fract(seed * 7.3));
        return c * (0.88 + 0.12 * step(0.5, fract(q.x * 5.0)));
    }
    if (motif == ROOM_KITCHEN) { // helle Wand, unten Fliesen
        vec3 c = vec3(0.58, 0.57, 0.52);
        if (q.y < 1.4) {
            vec2 t = fract(q * 6.5);
            float grout = step(0.08, t.x) * step(0.08, t.y);
            c = mix(vec3(0.35, 0.35, 0.33), vec3(0.62, 0.66, 0.70), grout);
        }
        return c;
    }
    if (motif == ROOM_BED) { // zartes Blau oder Rosa mit Muster
        float dots = step(0.82, n2(q * 9.0 + seed));
        vec3 a = mix(vec3(0.26, 0.33, 0.46), vec3(0.48, 0.34, 0.36), step(0.5, fract(seed * 3.1)));
        return mix(a, a * 1.3, dots);
    }
    if (motif == ROOM_LIBRARY) { // dunkles Grün mit Holzvertäfelung unten
        return q.y < 1.0 ? vec3(0.25, 0.15, 0.08) * (0.85 + 0.15 * step(0.5, fract(q.x * 2.0))) : vec3(0.14, 0.22, 0.15);
    }
    if (motif == ROOM_BATH) { // Fliesen
        vec2 t = fract(q * 5.0);
        float grout = step(0.06, t.x) * step(0.06, t.y);
        vec3 tile = mix(vec3(0.62, 0.72, 0.74), vec3(0.78, 0.78, 0.76), step(0.5, fract(seed * 5.7)));
        return mix(tile * 0.6, tile, grout);
    }
    return vec3(0.62, 0.58, 0.52); // Laden: helle Wand
}

vec3 roomFloor(int motif, vec2 q) {
    if (motif == ROOM_KITCHEN || motif == ROOM_SHOP) { // Schachbrett-Fliesen
        vec2 c = floor(q * 2.5);
        return mod(c.x + c.y, 2.0) < 1.0 ? vec3(0.55, 0.53, 0.50) : vec3(0.18, 0.18, 0.20);
    }
    if (motif == ROOM_BATH) {
        vec2 t = fract(q * 6.0);
        return mix(vec3(0.3), vec3(0.6, 0.6, 0.58), step(0.07, t.x) * step(0.07, t.y));
    }
    // Holzdielen
    float plank = floor(q.x * 6.0);
    return vec3(0.26, 0.15, 0.08) * (0.8 + 0.4 * h12(vec2(plank, 2.0))) * (0.9 + 0.1 * n2(vec2(q.y * 8.0, plank)));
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

// box: Raum dieses Fensters (x/y = Grenzen entlang der Fassade relativ zur Fenstermitte, z = Tiefe,
// w = Code, 0 = Einzelraum wie früher)
vec3 interiorColor(vec3 wp, vec3 N, vec3 T, vec3 camPos, vec3 origin, vec2 params, vec4 box) {
    float floorBelow = params.x;
    float glassHalf = max(params.y, 0.3);
    bool sharedRoom = box.w > 0.5;
    bool shop = !sharedRoom && glassHalf > 1.0;
    float roomH = shop ? 3.3 : 2.9;

    // Raum im Fensterrahmen: von ax bis bx entlang der Fassade, Tiefe depth
    float ax = -(glassHalf + 0.9);
    float bx = glassHalf + 0.9;
    float depth = shop ? 4.5 : 3.4;
    int k = 0;
    float roomId;
    if (sharedRoom) {
        int code = int(box.w + 0.5) - 1;
        k = code & 3;
        gMask = (code >> 2) & 15;
        roomId = float(code >> 6);
        ax = box.x;
        bx = box.y;
        depth = max(box.z, 1.2);
    } else {
        gMask = 1;
        roomId = floor(h12(origin.xz * 0.913 + origin.y * 1.71) * 65536.0);
    }
    vec2 Tc;
    vec2 Ic;
    facadeAxes(k, Tc, Ic);
    vec2 halfW = vec2((bx - ax) * 0.5, depth * 0.5);
    gHalf = k < 2 ? halfW : halfW.yx;

    // Zufallswerte pro Raum (alle Fenster eines Raums sehen dasselbe)
    float r1 = h12(vec2(roomId * 0.0173, 1.37));
    float r2 = h12(vec2(roomId * 0.0291, 5.11));
    float r3 = h12(origin.zx * 0.77 + 9.0); // pro Fenster: Vorhang-Öffnung, Gardine
    int motif = shop ? ROOM_SHOP : int(r1 * 4.999);
    bool lampOn = (shop || 1.0 - r2 < gRoomLit) && gRoomUnlit < 0.5;
    gSeed = h12(vec2(roomId * 0.0117, 3.3)) * 100.0;

    // Startpunkt und Richtung: erst im Fensterrahmen (x entlang der Fassade, z in den Raum) ...
    vec3 rel = wp - origin;
    vec3 pw = vec3(dot(rel, T), rel.y + floorBelow, 0.0);
    vec3 dw = normalize(wp - camPos);
    vec3 dwin = vec3(dot(dw, T), dw.y, max(dot(dw, -N), 0.03));
    // ... dann in den Raumrahmen (Mitte des Raums, Hausachsen)
    vec2 c = vec2((ax + bx) * 0.5, depth * 0.5);
    vec2 pr = vec2(pw.x - c.x, pw.z - c.y);
    vec3 p = vec3(pr.x * Tc.x + pr.y * Ic.x, pw.y, pr.x * Tc.y + pr.y * Ic.y);
    vec3 d = vec3(dwin.x * Tc.x + dwin.z * Ic.x, dwin.y, dwin.x * Tc.y + dwin.z * Ic.y);

    // --- Vorhänge und Gardinen direkt an der Scheibe ---
    float xn = pw.x / glassHalf;
    float open = 0.55 + 0.35 * r3;
    vec3 curtainCol = mix(vec3(0.55, 0.12, 0.10), vec3(0.20, 0.30, 0.45), step(0.5, r2)) * (0.6 + 0.6 * r1);
    float night = scene.ambient.w;
    float daylight = 0.55 * (1.0 - 0.85 * night);
    float lampNight = max(night, gRoomShow);
    float lamp = lampOn ? 0.5 + 0.9 * lampNight : 0.0;
    if (!shop && abs(xn) > open) {
        float folds = 0.72 + 0.28 * sin(pw.x * 48.0 + r1 * 10.0);
        return curtainCol * folds * (daylight + lamp);
    }

    // --- Strahl gegen die Raumwände (Quader um die Raummitte) ---
    vec3 dd = vec3(abs(d.x) < 1e-5 ? 1e-5 : d.x, abs(d.y) < 1e-5 ? 1e-5 : d.y, abs(d.z) < 1e-5 ? 1e-5 : d.z);
    float tx = ((d.x > 0.0 ? gHalf.x : -gHalf.x) - p.x) / dd.x;
    float ty = ((d.y > 0.0 ? roomH : 0.0) - p.y) / dd.y;
    float tz = ((d.z > 0.0 ? gHalf.y : -gHalf.y) - p.z) / dd.z;
    float t = min(tx, min(ty, tz));

    // --- Strahl gegen die Möbel ---
    furnish(motif);
    vec3 invD = 1.0 / dd;
    int hitBox = -1;
    vec3 hitN = vec3(0.0);
    for (int i = 0; i < gBN; ++i) {
        vec3 t0 = (gBMin[i] - p) * invD;
        vec3 t1 = (gBMax[i] - p) * invD;
        vec3 tmin = min(t0, t1);
        vec3 tmax = max(t0, t1);
        float tn = max(max(tmin.x, tmin.y), tmin.z);
        float tf = min(min(tmax.x, tmax.y), tmax.z);
        if (tn <= tf && tf > 0.0 && tn > 0.0 && tn < t) {
            t = tn;
            hitBox = i;
            hitN = tn == tmin.x ? vec3(-sign(d.x), 0.0, 0.0)
                                : (tn == tmin.y ? vec3(0.0, -sign(d.y), 0.0) : vec3(0.0, 0.0, -sign(d.z)));
        }
    }
    vec3 h = p + d * t;

    vec3 albedo;
    float edgeDist;
    float emit = 0.0;
    float face = 1.0;
    if (hitBox >= 0) {
        vec3 bmin = gBMin[hitBox];
        vec3 ext = max(gBMax[hitBox] - bmin, vec3(1e-3));
        vec3 q = clamp((h - bmin) / ext, 0.0, 1.0);
        vec2 fuv;
        vec2 fsize;
        if (abs(hitN.z) > 0.5) { fuv = q.xy; fsize = ext.xy; }
        else if (abs(hitN.x) > 0.5) { fuv = q.zy; fsize = ext.zy; }
        else { fuv = q.xz; fsize = ext.xz; }
        albedo = partColor(gBPart[hitBox], fuv, fsize, hitN, emit, lampOn);
        // Oben hell, Seiten je nach Richtung etwas dunkler; unten am Boden etwas Schatten
        face = hitN.y > 0.5 ? 1.0 : (abs(hitN.z) > 0.5 ? 0.88 : 0.74);
        if (hitN.y < 0.5) {
            face *= mix(0.6, 1.0, smoothstep(0.0, 0.3, h.y));
        }
        edgeDist = 1.0;
    } else if (t == tx || t == tz) { // eine der vier Wände
        int wall = t == tx ? (d.x > 0.0 ? 3 : 2) : (d.z > 0.0 ? 1 : 0);
        float along = wall < 2 ? h.x : h.z;
        float halfLen = wall < 2 ? gHalf.x : gHalf.y;
        albedo = roomWall(motif, vec2(along, h.y), r1 * 10.0);
        if (isFacade(wall)) {
            albedo *= 0.8; // Außenwand von innen (gegen das Licht)
        } else if (wall == mainWall() && (motif == ROOM_LIVING || motif == ROOM_BED || motif == ROOM_LIBRARY) &&
                   rnd(40.0) < 0.7) {
            // Bild an der Hauptwand
            float px = (rnd(41.0) - 0.5) * halfLen;
            vec2 f = vec2(along - px, h.y - 1.75);
            vec2 hs = vec2(0.3 + 0.2 * rnd(42.0), 0.22 + 0.12 * rnd(43.0));
            if (abs(f.x) < hs.x && abs(f.y) < hs.y) {
                albedo = (abs(f.x) > hs.x - 0.05 || abs(f.y) > hs.y - 0.05)
                             ? vec3(0.35, 0.25, 0.10)
                             : mix(fabricColor(rnd(44.0)), vec3(0.7, 0.6, 0.4), n2(f * 6.0 + gSeed));
            }
        } else if (wall != mainWall()) {
            albedo *= 0.88;
        }
        edgeDist = min(halfLen - abs(along), min(h.y, roomH - h.y));
    } else if (d.y > 0.0) { // Decke
        albedo = vec3(0.62, 0.60, 0.55);
        edgeDist = min(gHalf.x - abs(h.x), gHalf.y - abs(h.z));
    } else { // Boden
        albedo = roomFloor(motif, h.xz);
        edgeDist = min(gHalf.x - abs(h.x), gHalf.y - abs(h.z));
    }

    // --- Licht im Raum: Tageslicht von den Außenwänden, Lampe an der Decke, dunkle Ecken ---
    float toWindow = 1e3;
    if (isFacade(0)) toWindow = min(toWindow, h.z + gHalf.y);
    if (isFacade(1)) toWindow = min(toWindow, gHalf.y - h.z);
    if (isFacade(2)) toWindow = min(toWindow, h.x + gHalf.x);
    if (isFacade(3)) toWindow = min(toWindow, gHalf.x - h.x);
    float window = (0.18 + 0.45 * (1.0 - clamp(toWindow / 3.4, 0.0, 1.0))) * (1.0 - 0.85 * night);
    vec3 light = vec3(0.55, 0.6, 0.7) * window;
    vec3 lampCol = vec3(1.0, 0.74, 0.45);
    if (lampOn) {
        vec3 lampPos = vec3(0.0, roomH - 0.35, 0.0);
        float dist2 = dot(h - lampPos, h - lampPos);
        // größere Räume: etwas hellere Lampe, damit die Ecken nicht absaufen
        float size = clamp(max(gHalf.x, gHalf.y) / 2.0, 1.0, 2.0);
        light += lampCol * (shop ? 1.4 : 0.9) * size * (1.0 + 1.6 * lampNight) / (1.0 + dist2 * 0.35);
    }
    float corner = smoothstep(0.0, 0.45, edgeDist);
    vec3 color = albedo * light * face * mix(0.45, 1.0, corner) + albedo * lampCol * emit * (0.6 + night);

    // Gardine (halbdurchsichtig) im unteren Teil mancher Fenster
    if (!shop && r3 > 0.78 && pw.y < floorBelow + 1.0) {
        float lace = 0.75 + 0.25 * step(0.5, fract(pw.x * 14.0 + pw.y * 14.0)) * step(0.5, fract(pw.x * 14.0 - pw.y * 14.0));
        color = mix(color, vec3(0.85, 0.83, 0.78) * (daylight + lamp * 0.6) * lace, 0.6);
    }
    // ausgewähltes Haus: bewohnte Zimmer leuchten auch tagsüber deutlich (warm), leere bleiben dunkel
    if (gRoomShow > 0.5) {
        color = lampOn ? color * 1.3 + lampCol * 0.45 : color * 0.35;
    }
    return color;
}
