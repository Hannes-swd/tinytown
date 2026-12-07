#pragma once

#include "geometry/Polyline.h"

#include <array>
#include <cstdint>
#include <vector>

namespace tt {

class RoadNetwork;

enum class BuildingType : uint8_t {
    Hut,        // Hütte: sehr kleines Grundstück
    House,      // Einzelhaus
    Villa,      // Villa: großes Einzelhaus mit Seitenflügel
    RowHouse,   // Reihenhaus: schmal, aneinandergebaut
    Courtyard,  // Innenhof-Block
    Apartment,  // Wohnblock: hoch, Teil eines großen Grundstücks
    // Nur durch Ausbauen erreichbar (nicht vom Haus-Algorithmus gesetzt):
    Mansion,    // Herrenhaus: Villa mit Turm und Erkern
    Commercial, // Geschäftshaus: Läden unten, Büros darüber, Flachdach
    Tower,      // Hochhaus: Sockelbau + schlanker Turm
    Skyscraper, // Wolkenkratzer: Sockel, Schaft und zurückgesetzte Krone
    Count
};

const char* buildingTypeName(BuildingType type);
glm::vec3 buildingTypeColor(BuildingType type);

// Ausbaustufen: wie hoch ein Gebäudetyp werden kann und wozu er sich weiterentwickeln lässt.
struct StageInfo {
    int minFloors = 1;
    int maxFloors = 3;
    std::vector<BuildingType> next; // mögliche nächste Stufen (der Spieler wählt)
    const char* description = "";
};
const StageInfo& stageInfo(BuildingType type);
glm::vec3 shopColor();

// Ergebnis des Haus-Algorithmus für ein Grundstück.
// Regeln (Auftrag, Abschnitt 3.3), ausgebaut:
//   sehr klein                          -> Hütte
//   klein oder schmal                   -> Einzelhaus oder Villa (vorne, Garten dahinter)
//   quadratisch, mittelgroß             -> Innenhof-Block
//   lang an der Straße                  -> durchgehende Häuserzeile (Reihenhäuser oder Wohnzeile),
//                                          jedes Haus mit eigenem Garten, getrennt durch Hecken;
//                                          ist dahinter noch viel Platz, wird dort weitergebaut
//   groß, ohne Straßenfront             -> gleich große Teile mit Gassen
//   an der Straße (nicht Gasse)         -> Läden im Erdgeschoss zur Straße hin (auch Seitenstraße)
struct LotLayout {
    // Ausrichtung des Grundstücks: x entlang der Vorderseite, y von der Straße weg
    glm::vec2 axisX{1.0f, 0.0f};
    glm::vec2 axisY{0.0f, 1.0f};

    enum class Side : int8_t { None = -1, Front = 0, Left = 1, Right = 2, Back = 3 };

    struct House {
        BuildingType type = BuildingType::House;
        glm::vec2 center{0.0f};
        glm::vec2 axisX{1.0f, 0.0f}; // entlang der Straßenseite
        glm::vec2 axisY{0.0f, 1.0f}; // von der Straße weg (Vorderseite = -axisY)
        glm::vec2 halfSize{1.0f};
        float height = 6.0f;
        int floors = 2;
        Side shop = Side::None; // Laden im Erdgeschoss, Markise auf dieser Seite
        bool attic = false;     // zurückgesetztes Dachgeschoss
        // Seiten, an denen direkt ein anderes Haus steht (Reihenfolge: vorne, hinten, links, rechts)
        std::array<bool, 4> attached{};
        uint32_t seed = 0;
    };
    std::vector<House> houses;

    // Hecken zwischen Gärten (flache Quader im Grundstücksrahmen)
    struct Hedge {
        glm::vec2 center{0.0f};
        glm::vec2 halfSize{0.25f};
    };
    std::vector<Hedge> hedges;

    // Plätze für Straßenbäume auf dem Gehweg an der Vorderseite (Allee)
    std::vector<glm::vec2> streetTrees;

    // Grüne Flächen (Garten oder Innenhof) als Vierecke in Weltkoordinaten
    struct Patch {
        std::array<glm::vec2, 4> corners; // Rasterstreifen (für die Verteilung von Bäumen)
        Polyline outline;                 // sichtbare Fläche, am Grundstücksrand exakt abgeschnitten
        bool courtyard = false;
    };
    std::vector<Patch> green;

    // Freie Bauplätze im Garten/Innenhof: dort kann der Spieler etwas hinzubauen
    // (Spielplatz, Wintergarten ...). Gedrehtes Rechteck in Weltkoordinaten.
    struct GardenSlot {
        glm::vec2 center{0.0f};
        glm::vec2 axisX{1.0f, 0.0f};
        glm::vec2 axisY{0.0f, 1.0f};
        glm::vec2 halfSize{1.0f};
        bool courtyard = false;
    };
    std::vector<GardenSlot> gardenSlots;

    // Blockrand (Pariser Art, oder Grundstücke mit runden/spitzen Kanten): Häuser als Streifen entlang der Straße,
    // die jeder Kurve folgen und spitze Ecken ausfüllen. Grundriss als beliebiges Vieleck (Welt x/z).
    struct Block {
        Polyline outline;
        glm::vec2 street{0.0f, -1.0f}; // Richtung zur Straße (Tür, Läden)
        BuildingType type = BuildingType::Apartment;
        int floors = 4;
        bool shop = false;   // Läden im Erdgeschoss zur Straße
        bool corner = false; // Eckhaus (etwas höher)
        uint32_t seed = 0;
    };
    std::vector<Block> blocks;
};

// Normal: Regeln oben. Dense: dichte Altstadt – viele kleine Häuser verschiedener Höhe,
// dazwischen schmale Gassen und kleine Plätze (keine Gärten).
// Perimeter: Blockrand – Häuser umlaufend entlang der Straßen, Innenhof in der Mitte (Pariser Boulevard).
enum class LayoutMode { Normal, Dense, Perimeter };

LotLayout layoutLot(const Polyline& outline, const RoadNetwork& roads, uint32_t seed,
                    LayoutMode mode = LayoutMode::Normal);

} // namespace tt
