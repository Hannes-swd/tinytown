#pragma once

#include "assets/Kit.h"
#include "city/HouseStyle.h"
#include "geometry/Mesh.h"

#include <array>
#include <cstdint>
#include <vector>

namespace tt {

// Fassaden eines Hauses im lokalen Rahmen
enum class Facade : int { Front = 0, Back = 1, Left = 2, Right = 3 };

// Was gebaut werden soll: Grundriss (Mitte, Ausrichtung, halbe Maße), Geschosse, Besonderheiten.
// axisY zeigt von der Straße weg, die Vorderseite (mit Tür) liegt also bei -axisY.
struct HouseSpec {
    glm::vec2 center{0.0f};
    glm::vec2 axisX{1.0f, 0.0f};
    glm::vec2 axisY{0.0f, 1.0f};
    glm::vec2 halfSize{5.0f, 4.0f};
    int floors = 2;
    float baseY = 0.0f;
    uint32_t seed = 1;
    std::array<bool, 4> attached{};  // an dieser Fassade steht ein Nachbarhaus (keine Fenster)
    int shopFacade = -1;             // Laden im Erdgeschoss an dieser Fassade (-1 = keiner)
    bool door = true;                // Haustür vorne
    bool attic = false;              // zurückgesetztes Dachgeschoss (nur Flachdach)
};

// Ein Bauteil aus dem Kit an einer Stelle der Welt, mit Farbvariante.
// Der Renderer zeichnet alle Kopien eines Bauteils in einem Aufruf (Instancing).
struct PiecePlacement {
    int piece = -1;      // Index im Kit
    glm::mat4 transform{1.0f};
    int palette = 0;     // Index in builtinPalettes()
    // Raum hinter einem Fenster (für den Fenster-Shader), im Rahmen des Fensters:
    // x = linke, y = rechte Raumgrenze entlang der Fassade (relativ zur Fenstermitte),
    // z = Raumtiefe, w = Code (0 = einfacher Einzelraum; sonst 1 + Fassade + 4 * Außenwände + 64 * Raum-Nr.)
    glm::vec4 room{0.0f};
};

// Setzt ein Haus zusammen:
//  - body: Wände, Sockel, Gesimse, Dach (im Code erzeugt, Farben aus der Palette)
//  - pieces: Fenster, Läden, Türen, Schaufenster, Markisen, Schornsteine, Blumenkästen
// Die Bauteile werden anteilig über die Wandlängen verteilt.
// Rückgabe: Höhe der Wandoberkante über baseY (bei Flachdach: Oberkante des Dachs, zum Aufsetzen
// eines weiteren Baukörpers, z. B. Turm auf Sockelbau).
float buildHouse(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, const HouseStyle& style,
                 int paletteIndex, const HouseSpec& spec);

} // namespace tt
