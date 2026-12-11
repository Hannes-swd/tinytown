#pragma once

#include "geometry/Mesh.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace tt {

// Skelett eines Modells (aus einer glTF-Haut). Gelenke sind so sortiert, dass Eltern vor Kindern kommen;
// der Index entspricht NICHT der Reihenfolge in der Datei (siehe SkinnedMesh::skin, dort schon umgerechnet).
struct Skeleton {
    struct Joint {
        std::string name;
        int parent = -1;
        glm::vec3 t{0.0f};       // Ruhelage relativ zum Elterngelenk
        glm::quat r{1, 0, 0, 0};
        glm::vec3 s{1.0f};
        glm::mat4 inverseBind{1.0f};
        glm::mat4 restGlobal{1.0f}; // Ruhelage im Modellraum
    };
    std::string name;
    glm::mat4 root{1.0f}; // Lage des Skeletts (Armature) im Modellraum
    std::vector<Joint> joints;

    int find(const std::string& name) const; // -1 wenn unbekannt (Groß/Klein egal)
};

// Ein Modell mit Haut: Ecken wie Kit-Teile (Farbe = Rolle, -1), dazu je Ecke 4 Knochen + Gewichte.
struct SkinnedMesh {
    std::string name;
    int skeleton = 0;
    MeshData mesh;
    std::vector<glm::uvec2> skin; // x = 4 Gelenk-Indizes à 8 Bit, y = 4 Gewichte à 8 Bit
    glm::vec3 boundsMin{0.0f};
    glm::vec3 boundsMax{0.0f};
};

// Lädt alle Modelle mit Haut aus einer .glb-Datei. Materialnamen = Rollen (siehe roleOf).
class SkinnedModelSet {
public:
    // roleOf: Materialname -> Platz in der Farbtabelle (0..31) und "weich" (0/1 für Stoff-Licht)
    using RoleFn = int (*)(const std::string& material);
    bool load(const std::string& path, RoleFn roleOf, std::string& error);

    const std::vector<Skeleton>& skeletons() const { return m_skeletons; }
    const std::vector<SkinnedMesh>& meshes() const { return m_meshes; }
    int meshIndex(const std::string& name) const;

private:
    std::vector<Skeleton> m_skeletons;
    std::vector<SkinnedMesh> m_meshes;
};

// Pose: lokale Drehung je Gelenk (zusätzlich zur Ruhelage, im Ruhe-Modellraum des Gelenks ausgedrückt,
// siehe composePose) und Verschiebung der Wurzel.
struct Pose {
    std::vector<glm::quat> rot; // je Gelenk: Drehung um Achsen des Charakters (x rechts, y hoch, z vorn)
    glm::vec3 rootOffset{0.0f}; // Verschiebung des Beckens (Modellraum)
};

// Rechnet eine Pose in Knochen-Matrizen um (3 vec4 je Gelenk, Zeilen einer 3x4-Matrix) und hängt sie an out an.
// Die Drehungen der Pose sind in Charakter-Achsen gegeben und werden am Gelenk angesetzt: so gilt
// "Oberschenkel um x drehen" für jedes Skelett gleich, egal wie die Gelenke in der Datei liegen.
void composePose(const Skeleton& skel, const Pose& pose, std::vector<glm::vec4>& out,
                 std::vector<glm::mat4>* globals = nullptr);

} // namespace tt
