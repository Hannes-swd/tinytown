#include "game/DemoCity.h"

#include "city/Civic.h"
#include "city/HouseStyle.h"
#include "city/Lots.h"
#include "city/Nature.h"
#include "city/RoadNetwork.h"
#include "city/Terrain.h"
#include "game/Budget.h"
#include "game/CityStats.h"
#include "game/Districts.h"
#include "game/Railway.h"
#include "game/Trade.h"
#include "game/Transit.h"

#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace tt {

uint32_t findFlatSeed(uint32_t from, uint32_t to) {
    uint32_t best = from;
    int bestBad = 1 << 30;
    for (uint32_t seed = from; seed <= to; ++seed) {
        const Terrain t(seed);
        const int base = t.levelAt({0.0f, 0.0f});
        int bad = 0;
        for (float z = -240.0f; z <= 260.0f; z += 20.0f) {
            for (float x = -420.0f; x <= 420.0f; x += 20.0f) {
                bad += std::abs(t.levelAt({x, z}) - base) + (t.riverEdgeAt({x, z}) < 12.0f ? 6 : 0);
            }
        }
        if (bad < bestBad) {
            bestBad = bad;
            best = seed;
        }
    }
    std::fprintf(stderr, "[Demo] Gelaende %u, Abweichung %d\n", best, bestBad);
    return best;
}

void buildDemoCity(Terrain& terrain, RoadNetwork& roads, LotCollection& lots, NatureCollection& nature, Transit& transit,
                   Railway& railway, Trade& trade, Districts& districts, CityStats& stats) {
    using C = CivicType;
    // Fluss im Osten, die Hauptstraße führt über eine Brücke
    terrain.addRiver(samplePath({{338, -330}, {344, -120}, {338, 60}, {346, 330}}, std::vector<bool>(4, false), 2.0f), 8.0f);

    // --- Straßen: Raster aus Straßen, zwei Hauptstraßen ---
    const auto road = [&](std::vector<glm::vec2> p, RoadType type, int lanes = 1) { roads.addRoad(p, type, {}, lanes, true); };
    road({{-400, 0}, {430, 0}}, RoadType::Avenue);
    road({{0, -160}, {0, 250}}, RoadType::Avenue);
    for (const float z : {-160.0f, -80.0f, 80.0f, 160.0f}) {
        road({{-270, z}, {270, z}}, RoadType::Street);
    }
    for (const float x : {-270.0f, -180.0f, -90.0f, 90.0f, 180.0f, 270.0f}) {
        road({{x, -160}, {x, 160}}, RoadType::Street);
    }
    const auto halfAt = [&](glm::vec2 p) {
        const RoadNetwork::Edge* e = roads.edge(roads.edgeAt(p));
        return e ? RoadNetwork::outerWidth(*e) * 0.5f : 3.5f;
    };
    for (const auto& [id, e] : std::map<uint32_t, RoadNetwork::Edge>(roads.edges())) {
        glm::vec2 lo(1e9f), hi(-1e9f);
        for (const glm::vec2 p : e.path) {
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
        }
        uint8_t bits = RoadNetwork::kUtilityPower | RoadNetwork::kUtilityWater;
        const bool inside = lo.x > -91.0f && hi.x < 91.0f && lo.y > -81.0f && hi.y < 81.0f;
        const bool onRing = (hi.x - lo.x < 1.0f && std::abs(std::abs(lo.x) - 90.0f) < 1.0f) ||
                            (hi.y - lo.y < 1.0f && std::abs(std::abs(lo.y) - 80.0f) < 1.0f);
        if (inside && onRing) {
            bits |= RoadNetwork::kUtilityTram; // Straßenbahn-Ring um die Innenstadt
        }
        roads.setUtilities(id, bits);
    }

    // --- Grundstücke: Kanten auf einer Straßenmitte rücken an den Straßenrand ---
    const float street = halfAt({-45.0f, -80.0f}), avenue = halfAt({-45.0f, 0.0f});
    const auto inset = [&](float v, bool isX) {
        const float a = std::abs(v);
        if (v == 0.0f) {
            return avenue;
        }
        const bool onRoad = isX ? (a == 90.0f || a == 180.0f || a == 270.0f) : (a == 80.0f || a == 160.0f);
        return onRoad ? street : 0.0f;
    };
    int failed = 0;
    const auto rect = [&](float x0, float z0, float x1, float z1, C civic, int level, int style, Zone zone) {
        x0 += inset(x0, true);
        x1 -= inset(x1, true);
        z0 += inset(z0, false);
        z1 -= inset(z1, false);
        const uint32_t id = lots.add({{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}}, roads, style, civic);
        if (id == 0) {
            ++failed;
            std::fprintf(stderr, "[Demo] Grundstueck %.0f %.0f fehlt\n", x0, z0);
            return id;
        }
        if (level > 1) {
            lots.setCivicLevel(id, level, roads);
        }
        if (zone != Zone::None) {
            lots.setZone(id, zone, roads);
        }
        return id;
    };
    struct Half {
        C civic = C::None; // None = Wohnen (fertig gebaut), außer zone
        int level = 1;
        Zone zone = Zone::None;
    };
    const Half R{};
    const Half zoneW{C::None, 1, Zone::Residential}, zoneG{C::None, 1, Zone::Commercial}, zoneI{C::None, 1, Zone::Industrial};
    const Half plan[4][12] = {
        {{C::Factory, 2}, {C::Sawmill, 2}, zoneI, {C::Warehouse, 2}, R, R, {C::School, 3}, R, R, {C::Park, 2}, R, R},
        {{C::Brickworks, 2}, {C::TankFarm, 2}, {C::Office, 2}, {C::Supermarket, 2}, {C::TramDepot, 2}, {C::TownHall, 3},
         {C::Hospital, 3}, {C::Library, 2}, {C::ShopRow, 2}, R, R, {C::Cemetery, 2}},
        {zoneI, R, zoneG, {C::Hotel, 2}, {C::Square, 3}, {C::Church, 2}, {C::Police, 3}, {C::Museum, 2}, {C::Mall, 3}, R, R, R},
        {R, R, R, {C::FireStation, 3}, R, R, {C::Fountain, 2}, R, {C::NursingHome, 2}, {C::Monument, 2}, {C::FireStation, 2}, zoneW},
    };
    const int styles = static_cast<int>(builtinCityStyles().size());
    for (int r = 0; r < 4; ++r) {
        for (int h = 0; h < 12; ++h) {
            const float x = -270.0f + 45.0f * static_cast<float>(h);
            const float z = -160.0f + 80.0f * static_cast<float>(r);
            const Half& p = plan[r][h];
            rect(x, z, x + 45.0f, z + 80.0f, p.civic, p.level, (h / 4 + r / 2) % styles, p.zone);
        }
    }
    // Nordrand: Versorgung und Busbahnhof; Ostrand: Solar; Südrand: Bahnhöfe
    rect(-268, -225, -205, -160, C::PowerCoal, 3, 0, Zone::None);
    rect(-195, -215, -145, -160, C::WaterWorks, 3, 0, Zone::None);
    rect(-135, -215, -80, -160, C::WasteDepot, 3, 0, Zone::None);
    const uint32_t bus = rect(-60, -205, -8, -160, C::BusDepot, 2, 0, Zone::None);
    rect(20, -215, 70, -160, C::WaterWorks, 2, 0, Zone::None);
    rect(80, -215, 135, -160, C::WasteDepot, 3, 0, Zone::None);
    rect(150, -235, 260, -160, C::PowerWind, 2, 0, Zone::None);
    rect(270, -120, 318, -50, C::PowerSolar, 2, 0, Zone::None);
    rect(270, 20, 315, 75, C::Park, 3, 0, Zone::None);
    rect(-85, 160, -10, 188, C::WasteDepot, 3, 0, Zone::None);
    const uint32_t west = rect(-170, 160, -112, 188, C::TrainStation, 2, 0, Zone::None);
    const uint32_t east = rect(112, 160, 170, 188, C::TrainStation, 3, 0, Zone::None);

    // --- Bahn ---
    railway.addTrack({{-300, 196}, {300, 196}}, {true, true});
    if (railway.addLine({west, east}) == 0) {
        std::fprintf(stderr, "[Demo] Zuglinie fehlt\n");
    }

    // --- Busse und Straßenbahn: Ringe im Uhrzeigersinn, Haltestellen innen (rechte Seite) ---
    const auto line = [&](const char* name, uint32_t depot, const std::vector<glm::vec2>& at) {
        std::vector<uint32_t> ids;
        for (const glm::vec2 p : at) {
            if (const uint32_t s = transit.addStop(roads, p)) {
                ids.push_back(s);
            } else {
                std::fprintf(stderr, "[Demo] Haltestelle %.0f %.0f fehlt (%s)\n", p.x, p.y, name);
            }
        }
        if (transit.addLine(depot, ids) == 0) {
            std::fprintf(stderr, "[Demo] Linie fehlt: %s\n", name);
        }
    };
    line("Bus Ring", bus, {{-45, -156}, {45, -156}, {135, -156}, {176, -40}, {176, 120}, {45, 156}, {-45, 156}, {-135, 156}, {-176, 40}, {-176, -120}});
    line("Bus Ost", bus, {{225, -76}, {266, -40}, {266, 40}, {225, 76}, {184, 40}, {184, -40}});
    line("Bus West", bus, {{-225, -76}, {-184, -40}, {-184, 40}, {-225, 76}, {-266, 40}, {-266, -40}});
    const uint32_t tram = lots.lotAt({-65.0f, -40.0f});
    line("Strassenbahn", tram, {{-45, -76}, {45, -76}, {86, -40}, {86, 40}, {45, 76}, {-45, 76}, {-86, 40}});

    // --- Nachbarstädte ---
    for (const glm::vec2 p : {glm::vec2(-400, 0), glm::vec2(430, 0), glm::vec2(0, 250), glm::vec2(-300, 196)}) {
        if (const std::string why = trade.add(p, 8.0f, roads, &railway); !why.empty()) {
            std::fprintf(stderr, "[Demo] Anschluss %.0f %.0f: %s\n", p.x, p.y, why.c_str());
        }
    }

    // --- Stadtteile ---
    const auto district = [&](const char* name, float x0, float z0, float x1, float z1, uint8_t rules) {
        const uint32_t id = districts.add({{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}});
        districts.rename(id, name);
        districts.setRules(id, rules);
    };
    district("Industriegebiet", -270, -160, -90, 0, 0);
    district("Altstadt", -90, -80, 90, 80, 0);
    district("Ostviertel", 180, -160, 270, 160, 1); // Tempo 30

    // --- Bäume rundherum ---
    const char* const trees[] = {"tree_conifer", "tree_fir", "tree_round", "tree_conifer", "tree_poplar", "bush"};
    const glm::vec2 woods[] = {{-330, -90}, {-330, 90}, {-240, 240}, {-60, 235}, {80, 235}, {240, 240}, {300, 130}, {390, -70}, {395, 80}, {300, -190}};
    uint32_t n = 0;
    for (const glm::vec2 w : woods) {
        for (uint32_t i = 0; i < 28; ++i, ++n) {
            const float a = static_cast<float>(i) * 2.39996f;
            NatureItem item;
            item.piece = trees[(n * 7u + i / 3u) % 6u];
            item.position = w + glm::vec2(std::cos(a), std::sin(a)) * (4.0f * std::sqrt(static_cast<float>(i)));
            item.yaw = a * 3.0f;
            item.scale = 0.8f + 0.05f * static_cast<float>((n * 37u) % 10u);
            item.palette = pickNaturePalette(n * 13u);
            nature.add(item);
        }
    }

    // --- Bewohner und Geld ---
    CityStats::Saved s;
    s.money = 500000.0;
    s.fractions = true;
    for (const auto& h : lots.houseHits()) {
        s.residents[(static_cast<uint64_t>(h.lot) << 32) | h.house] = 0.8f;
    }
    stats.restore(s);
    std::fprintf(stderr, "[Demo] Stadt: %zu Grundstuecke (%d fehlen), %zu Haeuser\n", lots.lots().size(), failed, s.residents.size());
}

// Test (--startertest): baut eine neue Stadt Schritt für Schritt wie ein Spieler, nur wenn das Geld reicht.
// Rückgabe false = noch nicht bezahlbar. Abgerechnet wird in main wie bei einer Eingabe.
bool buildStarterStep(int step, RoadNetwork& roads, LotCollection& lots, const CityStats& stats) {
    using C = CivicType;
    const auto road = [&](glm::vec2 a, glm::vec2 b) {
        const double price = glm::distance(a, b) * (roadPricePerMeter(RoadType::Street, 1.0, true) +
                                                    utilityPricePerMeter(RoadNetwork::kUtilityPower | RoadNetwork::kUtilityWater));
        if (!stats.canAfford(price + 1500.0)) {
            return false;
        }
        roads.addRoad({a, b}, RoadType::Street, {}, 1, true);
        for (const auto& [id, e] : std::map<uint32_t, RoadNetwork::Edge>(roads.edges())) {
            roads.setUtilities(id, RoadNetwork::kUtilityPower | RoadNetwork::kUtilityWater);
        }
        return true;
    };
    const auto lot = [&](float x0, float z0, float x1, float z1, C civic, Zone zone) {
        const std::vector<glm::vec2> c{{x0, z0}, {x1, z0}, {x1, z1}, {x0, z1}};
        if (!stats.canAfford((civic != C::None ? estimateLot(c, civic) : estimateZonedLot(c)) + 1500.0)) {
            return false;
        }
        const uint32_t id = lots.add(c, roads, 0, civic);
        if (id != 0 && zone != Zone::None) {
            lots.setZone(id, zone, roads);
        }
        std::fprintf(stderr, "[Start] Schritt %d: %s %s\n", step, civic != C::None ? civicInfo(civic).name : zoneName(zone), id ? "" : "GEHT NICHT");
        return true;
    };
    switch (step) {
    case 0: return road({-120, 0}, {120, 0});
    case 1: return lot(-120, 6, -70, 46, C::None, Zone::Residential);
    case 2: return lot(-66, 6, -16, 46, C::None, Zone::Residential);
    case 3: return lot(-12, 6, 38, 46, C::None, Zone::Residential);
    case 4: return lot(-120, -56, -60, -6, C::PowerWind, Zone::None);
    case 5: return lot(-56, -46, -16, -6, C::WaterWorks, Zone::None);
    case 6: return lot(-12, -40, 28, -6, C::None, Zone::Commercial);
    case 7: return lot(32, -46, 76, -6, C::WasteDepot, Zone::None);
    case 8: return lot(80, -46, 120, -6, C::None, Zone::Industrial);
    case 9: return lot(42, 6, 92, 46, C::None, Zone::Residential);
    case 10: return road({120, 0}, {120, 110}) ;
    case 11: return road({120, 110}, {-120, 110});
    case 12: return lot(-120, 64, -70, 104, C::None, Zone::Residential);
    case 13: return lot(-66, 64, -16, 104, C::None, Zone::Residential);
    case 14: return lot(-12, 64, 38, 104, C::FireStation, Zone::None);
    case 15: return lot(42, 64, 92, 104, C::None, Zone::Residential);
    case 16: return lot(-120, 116, -70, 156, C::None, Zone::Residential);
    case 17: return lot(-66, 116, -16, 156, C::School, Zone::None);
    case 18: return lot(-12, 116, 38, 156, C::None, Zone::Residential);
    case 19: return lot(42, 116, 92, 156, C::Police, Zone::None);
    case 20: return lot(126, 6, 166, 50, C::Park, Zone::None);
    case 21: return lot(126, 54, 166, 104, C::None, Zone::Commercial);
    case 22: return lot(96, 116, 140, 160, C::Hospital, Zone::None);
    default: return false;
    }
}

} // namespace tt
