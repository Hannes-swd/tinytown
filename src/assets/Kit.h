#pragma once

#include "geometry/Mesh.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace tt {

// Ein Bauteil aus dem Blender-Kit (Fenster, Laden, Tür ...).
// Farben sind NICHT enthalten: jedes Teilstück trägt nur eine Rolle (Materialname
// in Blender, z. B. "Rahmen"), die beim Zeichnen über eine Farbvariante gefärbt wird.
struct KitPiece {
    struct Part {
        std::string role;
        std::vector<glm::vec3> positions;
        std::vector<glm::vec3> normals;
        std::vector<uint32_t> indices;
    };
    std::string name;
    std::vector<Part> parts;
    glm::vec3 boundsMin{0.0f};
    glm::vec3 boundsMax{0.0f};
};

class Kit {
public:
    // Lädt eine .glb-Datei. Jedes Objekt (Node mit Mesh) wird ein Bauteil, benannt nach dem Objekt.
    bool load(const std::string& path, std::string& error);

    const KitPiece* piece(const std::string& name) const;
    int pieceIndex(const std::string& name) const; // -1 wenn unbekannt
    const std::vector<KitPiece>& pieces() const { return m_pieces; }

    // Mesh eines Bauteils für den Renderer: Eckfarbe = (Rollennummer, -1, 0),
    // die echte Farbe kommt im Shader aus der Farbtabelle.
    MeshData buildMesh(const KitPiece& piece) const;

private:
    std::vector<KitPiece> m_pieces;
    std::map<std::string, int> m_index;
};

} // namespace tt
