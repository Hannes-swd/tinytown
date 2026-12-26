#pragma once

#include "city/Lots.h"
#include "city/Nature.h"
#include "assets/Kit.h"
#include "city/HouseBuilder.h"
#include "city/HouseStyle.h"
#include "city/RoadNetwork.h"

namespace tt::debug {

bool reachable(tt::BuildingType from, tt::BuildingType to);
void climbTo(tt::LotCollection& lots, uint32_t lot, uint32_t house, tt::BuildingType target, int extraFloors);
void applyUpgradeTest(tt::LotCollection& lots);
glm::vec2 onRoadEdge(const tt::RoadNetwork& roads, glm::vec2 p);
glm::vec2 onRoadCorner(const tt::RoadNetwork& roads, glm::vec2 p);
void plantTestForest(tt::NatureCollection& nature);
void buildTestScene(tt::RoadNetwork& roads, tt::LotCollection& lots);
void buildWalkTest(tt::RoadNetwork& roads, tt::LotCollection& lots);
void buildCityTest(tt::RoadNetwork& roads, tt::LotCollection& lots);
void buildStyleTest(const tt::Kit& kit, tt::MeshData& mesh, std::vector<tt::PiecePlacement>& pieces);
void buildRoadTest(tt::RoadNetwork& realRoads);

} // namespace tt::debug
