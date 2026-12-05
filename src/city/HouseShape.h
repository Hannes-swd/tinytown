#pragma once

#include "city/HouseLayout.h"

#include <glm/glm.hpp>

#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tt {

// Selbst geformter Grundriss eines Hauses (Formen-Werkzeug: Kasten aufziehen = anbauen/wegschneiden).
//
// Raster im Rahmen des Hauses: Ursprung = linke vordere Ecke des ursprünglichen Hauses, Zellen etwa 1 m,
// so gewählt, dass das ursprüngliche Haus genau darauf liegt. Der Grundriss besteht aus Flügeln
// (Rechtecke aus Zellen, ohne Überlappung); der erste ist der Hauptflügel.
struct HouseShape {
    glm::vec2 center{0.0f};      // Rahmen des Hauses beim Formen (ändert sich das Haus, gilt die Form nicht mehr)
    glm::vec2 axisX{1.0f, 0.0f}; // entlang der Straßenseite
    glm::vec2 axisY{0.0f, 1.0f}; // von der Straße weg
    glm::vec2 halfSize{1.0f};    // ursprüngliches Haus
    glm::vec2 cell{1.0f};        // Zellgröße entlang axisX / axisY
    std::vector<glm::ivec4> wings; // (i0, j0, i1, j1): Zellen i0..i1-1 und j0..j1-1
    // Höhe je Flügel: Geschosse mehr (+) oder weniger (-) als das Haus (fehlt = 0, so hoch wie das Haus).
    // Relativ, damit die Flügel beim Aufstocken des ganzen Hauses mitwachsen.
    std::vector<int> levels;

    // Freie Blöcke (Ecken frei verschoben, schräge Wände): eigene Baukörper, dürfen die Flügel überlappen.
    // Lokale Meter wie WingBox, gegen den Uhrzeigersinn.
    struct FreeBlock {
        std::vector<glm::vec2> poly;
        int level = 0; // Geschosse relativ zum Haus (wie levels)
    };
    std::vector<FreeBlock> blocks;
    // Schräg weggeschnittene Stücke (lokale Meter): gelten für die Rechteck-Flügel. Ein angeschnittener
    // Flügel wird als freier Baukörper gebaut. (Freie Blöcke werden beim Schneiden direkt zugeschnitten.)
    std::vector<std::vector<glm::vec2>> cuts;
};

// Teile eines Hauses: erst die Rechteck-Flügel, dann die freien Blöcke
inline size_t pieceCount(const HouseShape& shape) { return shape.wings.size() + shape.blocks.size(); }

// Höhenunterschied des Teils i zum Haus (in Geschossen)
inline int wingLevel(const HouseShape& shape, size_t i) {
    if (i >= shape.wings.size()) {
        const size_t b = i - shape.wings.size();
        return b < shape.blocks.size() ? shape.blocks[b].level : 0;
    }
    return i < shape.levels.size() ? shape.levels[i] : 0;
}
// Geschosse des Flügels i bei einem Haus mit houseFloors Geschossen (höchstens maxFloors, mindestens 1)
inline int wingFloors(const HouseShape& shape, size_t i, int houseFloors, int maxFloors) {
    const int top = maxFloors > houseFloors ? maxFloors : houseFloors;
    const int f = houseFloors + wingLevel(shape, i);
    return f < 1 ? 1 : (f > top ? top : f);
}

// Flügel in lokalen Metern (relativ zur Hausmitte, x entlang axisX, y entlang axisY)
struct WingBox {
    glm::vec2 lo{0.0f};
    glm::vec2 hi{0.0f};
    glm::vec2 center() const { return (lo + hi) * 0.5f; }
    glm::vec2 half() const { return (hi - lo) * 0.5f; }
};

// Form, die genau dem ursprünglichen Haus entspricht (ein Flügel)
HouseShape initialShape(const LotLayout::House& house);
// Passt die Form noch zum Haus (gleiche Lage und Größe wie beim Formen)?
bool sameFrame(const HouseShape& shape, const LotLayout::House& house);

glm::vec2 shapeLocal(const HouseShape& shape, glm::vec2 world);
glm::vec2 shapeWorld(const HouseShape& shape, glm::vec2 local);
// Zellen-Rechteck -> lokale Meter
WingBox cellBox(const HouseShape& shape, const glm::ivec4& cells);
std::vector<WingBox> shapeWings(const HouseShape& shape);
float shapeArea(const HouseShape& shape);
// Außenkanten des ganzen Grundrisses (lokal), ohne die Stöße zwischen den Flügeln
std::vector<std::pair<glm::vec2, glm::vec2>> shapeOutline(const HouseShape& shape);

// Ergebnis einer Formänderung (auch für die Vorschau beim Ziehen)
struct ShapeEdit {
    bool ok = false;
    std::string problem;    // warum es nicht geht (leer = in Ordnung)
    glm::ivec4 box{0};      // eingerasteter Kasten in Zellen
    bool boxValid = false;  // box ist gesetzt (auch wenn das Ergebnis nicht geht)
    HouseShape shape;       // neue Form (nur bei ok)
};

// Kasten zwischen zwei Punkten (lokale Meter) anbauen (cut = false) oder wegschneiden.
// allowed(lo, hi): darf auf dieser Zelle (lokale Meter) gebaut werden? (Grundstück, Nachbarhäuser, Anbauten)
// Regeln: Flügel sind mindestens 3 m breit, das Haus bleibt ein zusammenhängender Baukörper.
// Jede Zelle behält ihre Höhe; neue Zellen bekommen die Höhe des Flügels, an dem sie am meisten anliegen.
// forceLevel: neue Zellen bekommen diese Höhe, vorhandene im Kasten werden mindestens so hoch (Block mit Höhe)
ShapeEdit editShape(const HouseShape& shape, glm::vec2 aLocal, glm::vec2 bLocal, bool cut,
                    const std::function<bool(glm::vec2, glm::vec2)>& allowed,
                    std::optional<int> forceLevel = std::nullopt);

// Teil (Flügel oder Block), in dem der Punkt (lokale Meter) liegt; -1 = keiner. Blöcke zuerst (liegen obenauf).
int wingAt(const HouseShape& shape, glm::vec2 local);
// Grundriss des Teils i (lokale Meter, gegen den Uhrzeigersinn): Flügel ohne die schrägen Schnitte, bzw. der Block.
// Leer, wenn alles weggeschnitten ist; mehrere Stücke, wenn ein Schnitt den Flügel teilt.
std::vector<std::vector<glm::vec2>> piecePolygons(const HouseShape& shape, size_t piece);
// Wird der Flügel i von einem schrägen Schnitt getroffen? (dann als freier Baukörper gebaut)
bool wingIsCut(const HouseShape& shape, size_t wing);
// Alle Teile hängen zusammen (überlappen oder berühren sich) und es ist noch etwas übrig?
std::string checkPieces(const HouseShape& shape);

} // namespace tt
