#pragma once

#include "city/RoadNetwork.h"
#include "city/Terrain.h"
#include "geometry/Mesh.h"

#include <vector>

namespace tt {

// Brücken über Flüsse, je nach Straßentyp:
//   Gasse       Holzsteg: Bohlen, Geländer, Pfahljoche mit Kreuzstreben
//   Straße      Steinbogenbrücke: Bögen nach Flussbreite, Pfeiler mit Wellenbrechern, Brüstung
//   Hauptstraße breite Brücke: Stahlträger auf Steinpfeilern, Gehwege, Stahlgeländer, Laternen
// Die Fahrbahn selbst (mit Rampen und Wölbung) kommt aus dem Straßennetz.
struct BridgeGeometry {
    MeshData mesh;
    std::vector<RoadNetwork::Lamp> lamps; // Laternen auf den Brücken (Höhe = Standfläche)
};
BridgeGeometry buildBridges(const RoadNetwork& roads, const Terrain& terrain);

} // namespace tt
