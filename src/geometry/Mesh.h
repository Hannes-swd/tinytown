#pragma once

#include "geometry/Polyline.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace tt {

struct Vertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec3 color;         // wird mit der Objektfarbe multipliziert
    float material = 0.0f;   // Oberflächen-Material (siehe render/Materials.h)
};

// CPU-Seite eines Meshes. Wird im Code erzeugt, nicht aus Dateien geladen.
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    bool empty() const { return indices.empty(); }

    // Material für alle Ecken ab `firstVertex` setzen (nach dem Anhängen einer Form)
    void setMaterial(size_t firstVertex, float material) {
        for (size_t i = firstVertex; i < vertices.size(); ++i) {
            vertices[i].material = material;
        }
    }
};

// Einheitswürfel von -0.5 bis +0.5, Größe kommt über die Modellmatrix.
MeshData makeUnitBox();

// Ebene in XZ von -0.5 bis +0.5 auf Höhe 0, Normale nach oben.
MeshData makeUnitPlane();

// --- Bausteine, die an ein bestehendes Mesh angehängt werden ---------------

void appendBox(MeshData& mesh, glm::vec3 center, glm::vec3 size, glm::vec3 color);

// Gedrehter Quader auf dem Boden: Grundriss-Mitte, zwei Achsen (Einheitsvektoren), halbe Maße.
void appendOrientedBox(MeshData& mesh, glm::vec2 center, glm::vec2 axisX, glm::vec2 axisY, glm::vec2 halfSize,
                       float y0, float y1, glm::vec3 color);

// --- Grundformen für Assets: base = Mitte der Unterseite, size = Ausdehnung x/y/z ---
void appendCylinder(MeshData& mesh, glm::vec3 base, glm::vec3 size, glm::vec3 color, int sides = 10);
void appendCone(MeshData& mesh, glm::vec3 base, glm::vec3 size, glm::vec3 color, int sides = 10);
void appendSphere(MeshData& mesh, glm::vec3 base, glm::vec3 size, glm::vec3 color, int rings = 6, int segments = 10);
// Satteldach: First entlang x, Neigung zu ±z
void appendGableRoof(MeshData& mesh, glm::vec3 base, glm::vec3 size, glm::vec3 color);

// Flaches Viereck nach oben (Ecken in beliebiger Umlaufrichtung).
void appendFlatQuad(MeshData& mesh, glm::vec2 a, glm::vec2 b, glm::vec2 c, glm::vec2 d, float y, glm::vec3 color);

// Band entlang eines Linienzugs (z. B. Straße, Vorschau-Linie), flach auf Höhe y.
void appendRibbon(MeshData& mesh, const Polyline& line, float width, float y, glm::vec3 color);

// Fläche zwischen zwei gleich langen Linienzügen (linker/rechter Rand).
void appendStrip(MeshData& mesh, const Polyline& left, const Polyline& right, float y, glm::vec3 color);

// Gefüllte Polygonfläche (auch konkav), nach oben zeigend.
void appendPolygon(MeshData& mesh, const Polyline& outline, float y, glm::vec3 color);

// Senkrechte Seitenwände entlang des Polygonrands zwischen y0 und y1.
void appendPolygonWalls(MeshData& mesh, const Polyline& outline, float y0, float y1, glm::vec3 color);

} // namespace tt
