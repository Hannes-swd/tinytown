#pragma once

#include <cstdint>

namespace tt {

// Oberflächen-Materialien. Der Shader (scene.frag) berechnet daraus prozedurale
// Muster: Fugen, Struktur, Relief, Glanz. Die Farbe kommt weiterhin aus der Palette.
// Die Nummern müssen zu den MAT_*-Konstanten in shaders/common.glsl passen.
enum class Material : uint8_t {
    None = 0,      // nur Papier-/Kartonstruktur
    Brick = 1,     // Ziegel im Läuferverband
    Plaster = 2,   // Putz mit Flecken und Patina
    RoofTiles = 3, // Dachziegel in Reihen
    Copper = 4,    // Kupferdach mit Stehfalzen und Grünspan
    Cobble = 5,    // Kopfsteinpflaster
    Asphalt = 6,   // Asphalt mit Körnung und Flicken
    Grass = 7,     // Wiese
    Wood = 8,      // Holz mit Maserung
    Stone = 9,     // Naturstein in Blöcken
    Gravel = 10,   // Kies (Flachdach)
    Slabs = 11,    // Gehwegplatten
    Glass = 12,    // Glas: spiegelt den Himmel
    Hedge = 13,    // Hecke (Wolle)
    Metal = 14,    // Metall: leichter Glanz
    Paint = 15,    // lackiertes Holz: glatt, leichter Glanz
    Fabric = 16,   // Stoff (Markisen)
    Emissive = 17, // Lampenglas: leuchtet nachts
    Ice = 18,      // Eis (Eiszapfen): glasig, glänzend, durchscheinend
    Snow = 19,     // Schnee (Schneedecke auf Dächern)
    Bark = 20,     // Baumrinde mit Furchen
    Needle = 21,   // Nadeln/Blätter: feine Körnung
    Turf = 22,     // geräumter Kunstrasen (Sportplatz) mit Mähstreifen, kaum Schnee
    ClearGlass = 23, // klares Glas (Wintergarten, Gewächshaus): man sieht hindurch (Raster-Transparenz)
    Water = 24,    // Fluss: dunkles, fließendes Wasser mit Eisrand und treibenden Schollen (Farbe r = Abstand zum Ufer, gb = Fließrichtung)
    CarPaint = 25, // Autolack: glatt, stark glänzend, ohne Schnee
};

inline float materialValue(Material m) { return static_cast<float>(m); }

} // namespace tt
