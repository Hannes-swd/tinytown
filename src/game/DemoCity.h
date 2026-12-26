#pragma once

#include <cstdint>

namespace tt {

class RoadNetwork;
class LotCollection;
class NatureCollection;
class Terrain;
class Transit;
class Railway;
class Trade;
class Districts;
class CityStats;

// Fertige Beispielstadt mit allem (--democity): Wohnen, Gewerbe, Industrie, alle öffentlichen Gebäude,
// Versorgung, Bus-, Straßenbahn- und Zuglinien, Stadtteile, Fluss mit Brücke, Nachbarstädte.
// Erwartet eine leere Welt mit ebenem Gelände (siehe findFlatSeed).
void buildDemoCity(Terrain& terrain, RoadNetwork& roads, LotCollection& lots, NatureCollection& nature, Transit& transit,
                   Railway& railway, Trade& trade, Districts& districts, CityStats& stats);
// Gelände-Startwert, bei dem die Fläche der Beispielstadt möglichst eben und ohne Wasser ist
uint32_t findFlatSeed(uint32_t from, uint32_t to);

// Test (--startertest): ein Bauschritt einer neuen Stadt; false = Geld reicht noch nicht
bool buildStarterStep(int step, RoadNetwork& roads, LotCollection& lots, const CityStats& stats);

} // namespace tt
