#include "game/CityStats.h"

#include "city/Civic.h"
#include "city/GardenAddons.h"
#include "city/HouseLayout.h"
#include "city/Lots.h"
#include "city/Nature.h"
#include "game/Districts.h"
#include "game/Trade.h"
#include "city/RoadNetwork.h"
#include "game/Budget.h"
#include "geometry/Polyline.h"
#include "game/Emergency.h"
#include "game/Traffic.h"
#include "game/VehicleCatalog.h"
#include "game/Utilities.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace tt {

namespace {

// Gewichte der Werte in der Zufriedenheit (Summe 1)
constexpr std::array<float, kFactors> kWeights = {
    0.10f, // Sicherheit
    0.07f, // Feuerschutz
    0.09f, // Gesundheit
    0.11f, // Sauberkeit
    0.13f, // Versorgung
    0.08f, // Bildung
    0.05f, // Kultur
    0.09f, // Natur
    0.06f, // Freizeit
    0.07f, // Ruhe
    0.09f, // Arbeit
    0.06f, // Nahverkehr
};

constexpr float kRecomputeEvery = 2.0f;  // Sekunden Spielzeit
constexpr float kIncidentTime = 600.0f;  // so lange drückt ein Einsatz auf die Stimmung
constexpr float kIncidentRadius = 70.0f;
constexpr float kHouseCell = 24.0f;
constexpr float kWorkShare = 0.55f;      // so viele Einwohner wollen arbeiten
constexpr float kRecentWindow = 300.0f;  // Zuzug/Wegzug der letzten 5 Minuten
constexpr float kVanRange = 320.0f;      // Umzugswagen nur so nah an der Kamera, sonst sofort
constexpr int kMaxVans = 5;
constexpr float kVanWait = 18.0f;        // so lange steht der Wagen vor dem Haus

// Reichweite: bis 55 % des Radius voll, dann linear bis 0
float coverage(float d, float r) {
    if (r <= 0.0f) {
        return 0.0f;
    }
    if (d <= 0.55f * r) {
        return 1.0f;
    }
    return std::clamp((r - d) / (0.45f * r), 0.0f, 1.0f);
}

int64_t cellKey(int x, int z) {
    return (static_cast<int64_t>(x) << 32) ^ static_cast<int64_t>(static_cast<uint32_t>(z));
}

// Einwohner je Haushalt (Haushalte = Grundfläche x Geschosse / 90 m², wie bei der Versorgung)
float perHousehold(BuildingType t) {
    switch (t) {
    case BuildingType::Hut: return 2.2f;
    case BuildingType::House: return 3.0f;
    case BuildingType::Villa: return 3.4f;
    case BuildingType::RowHouse: return 2.8f;
    case BuildingType::Courtyard: return 2.3f;
    case BuildingType::Apartment: return 2.1f;
    case BuildingType::Mansion: return 3.2f;
    case BuildingType::Commercial: return 1.4f; // vor allem Büros
    case BuildingType::Tower: return 1.9f;
    case BuildingType::Skyscraper: return 1.8f;
    default: return 2.5f;
    }
}

// Belegung, zu der ein Haus bei dieser Zufriedenheit hinstrebt
float targetOccupancy(float happiness) { return std::clamp((happiness - 0.15f) * 1.8f, 0.1f, 1.0f); }

const char* level3(float c, const char* good, const char* some, const char* none) {
    return c >= 0.99f ? good : c > 0.0f ? some : none;
}

} // namespace

const char* factorName(Factor f) {
    switch (f) {
    case Factor::Safety: return "Sicherheit";
    case Factor::Fire: return "Feuerschutz";
    case Factor::Health: return "Gesundheit";
    case Factor::Clean: return "Sauberkeit";
    case Factor::Supply: return "Versorgung";
    case Factor::Education: return "Bildung";
    case Factor::Culture: return "Kultur";
    case Factor::Nature: return "Natur";
    case Factor::Leisure: return "Freizeit";
    case Factor::Quiet: return "Ruhe";
    case Factor::Jobs: return "Arbeit";
    case Factor::Transit: return "Nahverkehr";
    default: return "?";
    }
}

const char* statMapName(StatMap m) {
    switch (m) {
    case StatMap::Happiness: return "Zufriedenheit";
    case StatMap::Safety: return "Sicherheit";
    case StatMap::Fire: return "Feuerschutz";
    case StatMap::Health: return "Gesundheit";
    case StatMap::Clean: return "Sauberkeit";
    case StatMap::Supply: return "Versorgung";
    case StatMap::Education: return "Bildung";
    case StatMap::Culture: return "Kultur";
    case StatMap::Nature: return "Natur";
    case StatMap::Leisure: return "Freizeit";
    case StatMap::Noise: return "Lärm";
    case StatMap::Jobs: return "Arbeit";
    case StatMap::LandValue: return "Bodenwert";
    case StatMap::Transit: return "Nahverkehr";
    case StatMap::Jam: return "Stau";
    default: return "";
    }
}

const char* statMapHint(StatMap m) {
    switch (m) {
    case StatMap::Happiness: return "Wo die Leute am glücklichsten sind (alle Werte zusammen)";
    case StatMap::Safety: return "Polizei in Reichweite; Einbrüche und Unfälle drücken eine Weile";
    case StatMap::Fire: return "Feuerwehr in Reichweite; Brände drücken eine Weile";
    case StatMap::Health: return "Krankenhaus in Reichweite; Notfälle drücken eine Weile";
    case StatMap::Clean: return "Müllabfuhr in Reichweite; Müllberge, Kraftwerk und Müllhof machen schmutzig";
    case StatMap::Supply: return "Strom und Wasser in den Häusern";
    case StatMap::Education: return "Schule und Bibliothek in der Nähe";
    case StatMap::Culture: return "Kirche, Museum, Rathaus, Denkmal, Brunnen und Stadtplatz in der Nähe";
    case StatMap::Nature: return "Bäume, Gärten, Höfe, Parks und Plätze in der Nähe";
    case StatMap::Leisure: return "Garten-Anbauten (Spielplatz, Eisbahn ...), Parks und Plätze in der Nähe";
    case StatMap::Noise: return "Grün = ruhig, rot = laut (Hauptstraßen, Straßen, Kraftwerke)";
    case StatMap::Jobs: return "Arbeitsplätze in der Nähe (Läden, Büros, öffentliche Gebäude, Werke) und genug Arbeit in der Stadt";
    case StatMap::Transit: return "Haltestellen und Bahnhöfe mit Linie in Gehweite (Bus 300 m, Bahnhof 450 m)";
    case StatMap::Jam: return "Straßen grün = Verkehr fließt, rot = Stau (Mittel der letzten Minuten)";
    case StatMap::LandValue: return "Was ein Grundstück wert ist: Parks, Grün, Ruhe, Kultur, Schulen und Arbeit in der Nähe. Teure Gegenden zahlen mehr Steuern und wachsen höher";
    default: return "";
    }
}

Factor statMapFactor(StatMap m) {
    switch (m) {
    case StatMap::Safety: return Factor::Safety;
    case StatMap::Fire: return Factor::Fire;
    case StatMap::Health: return Factor::Health;
    case StatMap::Clean: return Factor::Clean;
    case StatMap::Supply: return Factor::Supply;
    case StatMap::Education: return Factor::Education;
    case StatMap::Culture: return Factor::Culture;
    case StatMap::Nature: return Factor::Nature;
    case StatMap::Leisure: return Factor::Leisure;
    case StatMap::Noise: return Factor::Quiet;
    case StatMap::Jobs: return Factor::Jobs;
    case StatMap::Transit: return Factor::Transit;
    default: return Factor::Count;
    }
}

// ---------------------------------------------------------------------------
// Punkt-Raster
// ---------------------------------------------------------------------------
void CityStats::PointGrid::add(const Source& s) {
    cells[cellKey(static_cast<int>(std::floor(s.p.x / kCell)), static_cast<int>(std::floor(s.p.y / kCell)))].push_back(s);
}

float CityStats::PointGrid::sum(glm::vec2 p, float maxR) const {
    if (cells.empty()) {
        return 0.0f;
    }
    float total = 0.0f;
    const int x0 = static_cast<int>(std::floor((p.x - maxR) / kCell));
    const int x1 = static_cast<int>(std::floor((p.x + maxR) / kCell));
    const int z0 = static_cast<int>(std::floor((p.y - maxR) / kCell));
    const int z1 = static_cast<int>(std::floor((p.y + maxR) / kCell));
    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            const auto it = cells.find(cellKey(x, z));
            if (it == cells.end()) {
                continue;
            }
            for (const Source& s : it->second) {
                const glm::vec2 d = s.p - p;
                const float dd = d.x * d.x + d.y * d.y;
                if (dd < s.radius * s.radius) {
                    total += s.weight * (1.0f - std::sqrt(dd) / s.radius);
                }
            }
        }
    }
    return total;
}

int CityStats::PointGrid::count(glm::vec2 p, float r) const {
    int n = 0;
    const int x0 = static_cast<int>(std::floor((p.x - r) / kCell));
    const int x1 = static_cast<int>(std::floor((p.x + r) / kCell));
    const int z0 = static_cast<int>(std::floor((p.y - r) / kCell));
    const int z1 = static_cast<int>(std::floor((p.y + r) / kCell));
    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            const auto it = cells.find(cellKey(x, z));
            if (it == cells.end()) {
                continue;
            }
            for (const Source& s : it->second) {
                if (glm::distance(s.p, p) < r) {
                    ++n;
                }
            }
        }
    }
    return n;
}

// ---------------------------------------------------------------------------
// Quellen sammeln
// ---------------------------------------------------------------------------
void CityStats::rebuildSources(const RoadNetwork& roads, const LotCollection& lots, const NatureCollection& nature,
                               const Utilities& utilities) {
    for (auto& v : m_civic) {
        v.clear();
    }
    m_wasteDepots.clear();
    m_green.clear();
    m_leisure.clear();
    m_noise.clear();
    m_dirt.clear();
    m_work.clear();
    m_civicJobs = 0;
    m_industryJobs = 0;
    m_industryLots.clear();
    m_commerceLots.clear();
    m_commerceTypes.clear();
    m_hasCemetery = false;
    m_ageInfo.schoolSeats = 0;
    m_ageInfo.careSeats = 0;
    m_ageInfo.graves = 0;
    m_upkeepServices = 0.0;
    m_upkeepUtilities = 0.0;
    m_upkeepRoads = 0.0;
    // Unterhalt der Straßen und Leitungen (pro Minute)
    for (const auto& [eid, e] : roads.edges()) {
        const double len = polylineLength(e.path);
        m_upkeepRoads += len * roadPricePerMeter(e) * kRoadUpkeep;
        m_upkeepUtilities += len * utilityPricePerMeter(e.utilities) * kLineUpkeep;
    }

    for (const auto& [id, lot] : lots.lots()) {
        // Gärten, Höfe, Straßenbäume
        for (const LotLayout::Patch& g : lot.layout.green) {
            const Polyline& o = g.outline;
            if (o.size() < 3) {
                continue;
            }
            glm::vec2 c(0.0f);
            float area = 0.0f;
            for (size_t i = 0; i < o.size(); ++i) {
                const glm::vec2 a = o[i];
                const glm::vec2 b = o[(i + 1) % o.size()];
                area += a.x * b.y - b.x * a.y;
                c += a;
            }
            c /= static_cast<float>(o.size());
            area = std::abs(area) * 0.5f;
            m_green.add({c, 40.0f, std::clamp(area / 120.0f, 0.2f, 2.0f)});
        }
        for (const glm::vec2& t : lot.layout.streetTrees) {
            m_green.add({t, 30.0f, 0.35f});
        }
        if (lot.plaza && !lot.corners.empty()) {
            glm::vec2 c(0.0f);
            for (const glm::vec2& p : lot.corners) {
                c += p;
            }
            c /= static_cast<float>(lot.corners.size());
            m_green.add({c, 60.0f, 2.0f});
            m_leisure.add({c, 120.0f, 1.5f});
        }
        // Anbauten im Garten/Hof
        for (const auto& [slot, addon] : lot.addons) {
            if (slot >= lot.layout.gardenSlots.size()) {
                continue;
            }
            const glm::vec2 c = lot.layout.gardenSlots[slot].center;
            const float w = 0.6f + 0.4f * static_cast<float>(addon.level);
            m_leisure.add({c, 110.0f, w});
            if (addon.kind == AddonKind::Cemetery) {
                m_ageInfo.graves += 30 * addon.level; // Kirchhof
            }
            if (addon.kind == AddonKind::Vegetable || addon.kind == AddonKind::Pavilion ||
                addon.kind == AddonKind::Cemetery || addon.kind == AddonKind::ReadingGarden ||
                addon.kind == AddonKind::ClinicPark || addon.kind == AddonKind::Sculptures) {
                m_green.add({c, 40.0f, 0.8f});
            }
        }
        // Öffentliche Gebäude und Werke
        if (lot.civic != CivicType::None && !lot.layout.houses.empty()) {
            const glm::vec2 c = lot.layout.houses[0].center;
            const int lvl = std::clamp(lot.civicLevel, 1, 3);
            const float er = Emergency::radiusFor(lvl);    // 140 / 200 / 270
            const float sr = 110.0f + 50.0f * static_cast<float>(lvl); // Schule, Kultur: 160 / 210 / 260
            int slot = -1;
            float radius = er;
            switch (lot.civic) {
            case CivicType::Police: slot = 0; break;
            case CivicType::FireStation: slot = 1; break;
            case CivicType::Hospital: slot = 2; break;
            case CivicType::School: slot = 3; radius = sr; break;
            case CivicType::Library: slot = 4; radius = sr; break;
            case CivicType::Church: slot = 5; radius = sr; break;
            case CivicType::Museum: slot = 6; radius = sr; break;
            case CivicType::TownHall: slot = 7; radius = sr; break;
            case CivicType::PowerCoal:
                m_noise.add({c, 130.0f, 0.75f});
                m_dirt.add({c, 120.0f, 0.55f});
                break;
            case CivicType::PowerWind: m_noise.add({c, 70.0f, 0.3f}); break;
            case CivicType::Park:
                m_green.add({c, 70.0f + 20.0f * lvl, 2.0f + 1.5f * lvl});
                m_leisure.add({c, 120.0f + 20.0f * lvl, 0.8f + 0.5f * lvl});
                break;
            case CivicType::Square:
                m_leisure.add({c, 130.0f + 20.0f * lvl, 1.2f + 0.6f * lvl});
                m_green.add({c, 50.0f, 0.6f});
                m_civic[8].push_back({c, 100.0f + 40.0f * lvl, 0.5f});
                break;
            case CivicType::Fountain:
                m_leisure.add({c, 100.0f + 20.0f * lvl, 0.6f + 0.3f * lvl});
                m_green.add({c, 50.0f, 1.0f});
                m_civic[8].push_back({c, 90.0f + 40.0f * lvl, 0.6f});
                break;
            case CivicType::Monument:
                m_green.add({c, 40.0f, 0.6f});
                m_civic[8].push_back({c, 120.0f + 50.0f * lvl, 1.0f});
                break;
            case CivicType::WasteDepot:
                m_noise.add({c, 70.0f, 0.3f});
                m_dirt.add({c, 70.0f, 0.35f});
                break;
            case CivicType::Factory:
                m_noise.add({c, 100.0f + 15.0f * lvl, 0.55f});
                m_dirt.add({c, 100.0f + 15.0f * lvl, 0.5f});
                break;
            case CivicType::Warehouse:
                m_noise.add({c, 80.0f, 0.4f});
                m_dirt.add({c, 50.0f, 0.15f});
                break;
            case CivicType::TankFarm:
            case CivicType::Sawmill:
            case CivicType::Brickworks:
                m_noise.add({c, 90.0f + 15.0f * lvl, 0.5f});
                m_dirt.add({c, 90.0f + 15.0f * lvl, lot.civic == CivicType::Brickworks ? 0.55f : 0.35f});
                break;
            case CivicType::Supermarket:
            case CivicType::Mall:
                m_noise.add({c, 50.0f + 10.0f * lvl, 0.2f}); // Parkplatz, Lieferverkehr
                break;
            case CivicType::NursingHome: slot = 2; radius = sr; break; // zählt zur Gesundheit
            case CivicType::Cemetery:
                m_cemeteryPos = c;
                m_hasCemetery = true;
                m_green.add({c, 50.0f, 0.8f});
                m_civic[8].push_back({c, 80.0f + 30.0f * lvl, 0.4f});
                break;
            default: break;
            }
            if (slot >= 0) {
                m_civic[slot].push_back({c, radius, 1.0f});
            }
            // Arbeitsplätze je Ausbaustufe (später: Industriegebiete als weitere Quelle hier)
            int perLevel = 0;
            switch (lot.civic) {
            case CivicType::FireStation: perLevel = 15; break;
            case CivicType::Hospital: perLevel = 40; break;
            case CivicType::School: perLevel = 20; break;
            case CivicType::Police: perLevel = 15; break;
            case CivicType::TownHall: perLevel = 25; break;
            case CivicType::Church: perLevel = 4; break;
            case CivicType::Library: perLevel = 8; break;
            case CivicType::Museum: perLevel = 12; break;
            case CivicType::PowerCoal: perLevel = 40; break;
            case CivicType::PowerWind: perLevel = 6; break;
            case CivicType::PowerSolar: perLevel = 4; break;
            case CivicType::WaterWorks: perLevel = 15; break;
            case CivicType::WasteDepot: perLevel = 20; break;
            case CivicType::Factory: perLevel = 45; break;
            case CivicType::Warehouse: perLevel = 20; break;
            case CivicType::TankFarm: perLevel = 18; break;
            case CivicType::Sawmill: perLevel = 25; break;
            case CivicType::Brickworks: perLevel = 30; break;
            case CivicType::ShopRow: perLevel = 10; break;
            case CivicType::Supermarket: perLevel = 18; break;
            case CivicType::Office: perLevel = 35; break;
            case CivicType::Hotel: perLevel = 20; break;
            case CivicType::Mall: perLevel = 30; break;
            case CivicType::NursingHome: perLevel = 15; break;
            case CivicType::Cemetery: perLevel = 3; break;
            default: break;
            }
            // Unterhalt: ein kleiner Teil des Baupreises pro Minute (Industrie gehört Firmen: zahlt Steuern statt Unterhalt)
            // Plätze für Kinder, Senioren und Gräber
            switch (lot.civic) {
            case CivicType::School: m_ageInfo.schoolSeats += 80 * lvl; break;
            case CivicType::NursingHome: m_ageInfo.careSeats += 50 * lvl; break;
            case CivicType::Hospital: m_ageInfo.careSeats += 20 * lvl; break;
            case CivicType::Cemetery: m_ageInfo.graves += 150 * lvl; break;
            default: break;
            }
            if (isIndustry(lot.civic)) {
                m_industryJobs += perLevel * lvl;
                m_industryLots.push_back({id, c, lvl, lot.civic != CivicType::Warehouse});
            } else if (isCommerce(lot.civic)) {
                m_commerceLots.push_back({id, c, lvl, lot.civic == CivicType::Office || lot.civic == CivicType::Hotel});
                m_commerceTypes[id] = static_cast<uint8_t>(lot.civic);
            } else {
                const double upkeep = civicPrice(lot.civic, lvl, 0.0f) * kCivicUpkeep;
                (utilityOf(lot.civic) != UtilityService::None ? m_upkeepUtilities : m_upkeepServices) += upkeep;
            }
            if (perLevel > 0) {
                const int jobs = perLevel * lvl;
                m_civicJobs += jobs;
                m_work.add({c, 350.0f, static_cast<float>(jobs)});
            }
        }
    }
    for (const PlantInfo& p : utilities.plants()) {
        if (p.service == UtilityService::Waste) {
            m_wasteDepots.push_back({p.position, p.radius, 1.0f});
        }
    }
    // Müllberge
    for (const HouseSupply& h : utilities.houses()) {
        if (!h.plant && h.garbage > 1.0f) {
            m_dirt.add({h.center, 35.0f, 0.25f * std::min(h.garbage - 0.6f, 2.0f)});
        }
    }
    // Von Hand gesetzte Bäume und Büsche
    for (const NatureItem& n : nature.items()) {
        if (n.piece == "street_lamp") {
            continue;
        }
        m_green.add({n.position, 30.0f, 0.4f});
    }
    // Straßenlärm: Punkte alle 6 m entlang der Mittellinie
    for (const auto& [id, e] : roads.edges()) {
        float radius = 0.0f;
        float weight = 0.0f;
        switch (e.type) {
        case RoadType::Avenue:
            radius = 45.0f;
            weight = 0.07f + 0.02f * static_cast<float>(std::max(0.0f, static_cast<float>(RoadNetwork::lanesPerDirection(e)) * (e.oneWay ? 0.5f : 1.0f) - 1.0f));
            break;
        case RoadType::Street:
            radius = 25.0f;
            weight = 0.045f + 0.02f * static_cast<float>(std::max(0.0f, static_cast<float>(RoadNetwork::lanesPerDirection(e)) * (e.oneWay ? 0.5f : 1.0f) - 1.0f));
            break;
        default: break;
        }
        if (weight <= 0.0f || e.path.size() < 2) {
            continue;
        }
        float carry = 0.0f;
        for (size_t i = 0; i + 1 < e.path.size(); ++i) {
            const glm::vec2 a = e.path[i];
            const glm::vec2 b = e.path[i + 1];
            const float len = glm::length(b - a);
            float t = carry;
            while (t < len) {
                m_noise.add({a + (b - a) * (t / std::max(len, 1e-4f)), radius, weight});
                t += 6.0f;
            }
            carry = t - len;
        }
    }
}

// ---------------------------------------------------------------------------
// Werte an einer Stelle
// ---------------------------------------------------------------------------
void CityStats::spatial(glm::vec2 p, std::array<float, kFactors>& f, std::array<std::string, kFactors>* why) const {
    const auto best = [&](int slot) {
        float c = 0.0f;
        for (const Source& s : m_civic[slot]) {
            c = std::max(c, coverage(glm::distance(s.p, p), s.radius));
        }
        return c;
    };
    // Einsätze in der Nähe
    float hit[kFactors] = {};
    for (const Incident& in : m_incidents) {
        const float d = glm::distance(in.p, p);
        if (d < kIncidentRadius) {
            hit[in.factor] += 0.35f * (1.0f - in.age / kIncidentTime) * (1.0f - d / kIncidentRadius);
        }
    }
    const auto incident = [&](Factor fac) { return std::min(hit[static_cast<int>(fac)], 0.5f); };

    const float police = best(0);
    const float fire = best(1);
    const float hospital = best(2);
    const float school = best(3);
    const float library = best(4);
    const float church = best(5);
    const float museum = best(6);
    const float hall = best(7);
    float memorial = 0.0f; // Denkmal, Brunnen, Stadtplatz (gewichtet)
    for (const Source& s : m_civic[8]) {
        memorial = std::max(memorial, s.weight * coverage(glm::distance(s.p, p), s.radius));
    }

    f[static_cast<size_t>(Factor::Safety)] = std::clamp(0.3f + 0.7f * police - incident(Factor::Safety), 0.0f, 1.0f);
    f[static_cast<size_t>(Factor::Fire)] = std::clamp(0.3f + 0.7f * fire - incident(Factor::Fire), 0.0f, 1.0f);
    f[static_cast<size_t>(Factor::Health)] = std::clamp(0.3f + 0.7f * hospital - incident(Factor::Health), 0.0f, 1.0f);
    f[static_cast<size_t>(Factor::Education)] = std::clamp(0.2f + 0.55f * school + 0.25f * library, 0.0f, 1.0f);
    f[static_cast<size_t>(Factor::Culture)] =
        std::clamp(0.2f + 0.8f * std::min(1.0f, 0.45f * church + 0.45f * museum + 0.35f * hall + 0.4f * memorial), 0.0f, 1.0f);
    const float green = m_green.sum(p, 60.0f);
    f[static_cast<size_t>(Factor::Nature)] = 0.15f + 0.85f * (1.0f - std::exp(-green / 5.0f));
    const float fun = m_leisure.sum(p, 120.0f);
    f[static_cast<size_t>(Factor::Leisure)] = 0.15f + 0.85f * (1.0f - std::exp(-fun / 2.5f));
    const float noise = m_noise.sum(p, 130.0f);
    f[static_cast<size_t>(Factor::Quiet)] = std::clamp(1.0f - noise, 0.0f, 1.0f);
    float transit = 0.0f; // Haltestelle/Bahnhof in Gehweite
    for (const auto& [tp, tr] : m_transitSources) {
        transit = std::max(transit, coverage(glm::distance(tp, p), tr));
    }
    f[static_cast<size_t>(Factor::Transit)] = 0.2f + 0.8f * transit;
    float waste = 0.0f;
    for (const Source& s : m_wasteDepots) {
        waste = std::max(waste, coverage(glm::distance(s.p, p), s.radius * 1.6f)); // Abfuhr reicht ganz bis zum Rand
        if (glm::distance(s.p, p) < s.radius) {
            waste = 1.0f;
        }
    }
    const float dirt = m_dirt.sum(p, 120.0f);
    f[static_cast<size_t>(Factor::Clean)] =
        std::clamp(0.35f + 0.55f * waste - std::min(dirt, 0.6f) + 0.1f * (f[static_cast<size_t>(Factor::Nature)] - 0.15f), 0.0f, 1.0f);
    f[static_cast<size_t>(Factor::Supply)] = 1.0f;
    // Arbeit: genug Stellen in der ganzen Stadt + Arbeitsplätze in der Nähe (kurzer Weg)
    const float nearJobs = m_work.sum(p, 350.0f);
    f[static_cast<size_t>(Factor::Jobs)] =
        std::clamp(0.2f + 0.5f * m_employment + 0.3f * std::min(1.0f, nearJobs / 40.0f), 0.0f, 1.0f);
    // Regeln des Stadtteils (Districts.h)
    const uint8_t rules = m_districts != nullptr ? m_districts->rulesAt(p) : 0;
    if (rules != 0) {
        const auto bump = [&](Factor fac, float d) {
            float& v = f[static_cast<size_t>(fac)];
            v = std::clamp(v + d, 0.0f, 1.0f);
        };
        if (rules & kRuleSpeed30) {
            bump(Factor::Quiet, 0.12f);
            bump(Factor::Safety, 0.08f);
        }
        if (rules & kRuleNoThrough) {
            bump(Factor::Quiet, 0.22f);
        }
        if (rules & kRuleNoSmoking) {
            bump(Factor::Health, 0.10f);
            bump(Factor::Clean, 0.08f);
            bump(Factor::Leisure, -0.05f);
        }
        if (rules & kRuleNightQuiet) {
            bump(Factor::Quiet, 0.10f);
        }
    }

    if (why) {
        auto& w = *why;
        std::string job = m_employment >= 0.99f  ? "Genug Arbeit in der Stadt"
                          : m_employment > 0.6f ? "Nicht für alle Arbeit in der Stadt"
                                                : "Viele Arbeitslose: Läden, Geschäftshäuser, öffentliche Gebäude bauen";
        job += nearJobs > 30.0f ? "\nArbeitsplätze in der Nähe" : nearJobs > 5.0f ? "\nEin paar Arbeitsplätze in der Nähe"
                                                                                 : "\nWeiter Weg zur Arbeit";
        w[static_cast<size_t>(Factor::Jobs)] = job;
        w[static_cast<size_t>(Factor::Safety)] =
            level3(police, "Polizei in Reichweite", "Polizei am Rand ihrer Reichweite", "Keine Polizei in der Nähe");
        w[static_cast<size_t>(Factor::Fire)] =
            level3(fire, "Feuerwehr in Reichweite", "Feuerwehr am Rand ihrer Reichweite", "Keine Feuerwehr in der Nähe");
        w[static_cast<size_t>(Factor::Health)] =
            level3(hospital, "Krankenhaus in Reichweite", "Krankenhaus am Rand seiner Reichweite", "Kein Krankenhaus in der Nähe");
        if (incident(Factor::Safety) > 0.03f) {
            w[static_cast<size_t>(Factor::Safety)] += "\nEinbruch, Diebstahl oder Unfall in der Nähe";
        }
        if (incident(Factor::Fire) > 0.03f) {
            w[static_cast<size_t>(Factor::Fire)] += "\nKürzlich hat es in der Nähe gebrannt";
        }
        if (incident(Factor::Health) > 0.03f) {
            w[static_cast<size_t>(Factor::Health)] += "\nNotfall in der Nähe";
        }
        std::string edu = school > 0.0f ? "Schule in der Nähe" : "Keine Schule in der Nähe";
        edu += library > 0.0f ? ", Bibliothek in der Nähe" : ", keine Bibliothek";
        w[static_cast<size_t>(Factor::Education)] = edu;
        std::string cul;
        const auto addCul = [&](float c, const char* name) {
            if (c > 0.0f) {
                cul += cul.empty() ? name : std::string(", ") + name;
            }
        };
        addCul(church, "Kirche");
        addCul(museum, "Museum");
        addCul(hall, "Rathaus");
        addCul(memorial, "Denkmal/Brunnen/Platz");
        w[static_cast<size_t>(Factor::Culture)] = cul.empty() ? "Keine Kirche, kein Museum, kein Rathaus in der Nähe" : cul + " in der Nähe";
        w[static_cast<size_t>(Factor::Nature)] = green > 6.0f   ? "Viel Grün: Gärten, Bäume, Höfe"
                                                 : green > 2.0f ? "Etwas Grün in der Nähe"
                                                                : "Kaum Grün: Bäume pflanzen, Gärten anlegen";
        w[static_cast<size_t>(Factor::Leisure)] = fun > 2.5f   ? "Viel zu tun: Spielplätze, Eisbahnen, Plätze"
                                                  : fun > 0.5f ? "Ein paar Freizeitangebote in der Nähe"
                                                               : "Nichts los: Garten-Anbauten bauen (Spielplatz, Eisbahn ...)";
        w[static_cast<size_t>(Factor::Quiet)] = noise > 0.5f    ? "Laut: Hauptstraße oder Kraftwerk direkt daneben"
                                                : noise > 0.15f ? "Etwas Verkehrslärm"
                                                                : "Ruhige Lage";
        std::string clean = waste >= 0.99f ? "Müllabfuhr in Reichweite" : "Kein Müllhof in Reichweite";
        if (dirt > 0.15f) {
            clean += "\nMüllberge oder Kraftwerk/Müllhof in der Nähe";
        }
        w[static_cast<size_t>(Factor::Clean)] = clean;
        if (rules & (kRuleSpeed30 | kRuleNoThrough | kRuleNightQuiet)) {
            w[static_cast<size_t>(Factor::Quiet)] += "\nStadtteil-Regel: ";
            w[static_cast<size_t>(Factor::Quiet)] += (rules & kRuleNoThrough) ? "Durchfahrt verboten" : (rules & kRuleSpeed30) ? "Tempo 30" : "Nachtruhe";
        }
        if (rules & kRuleSpeed30) {
            w[static_cast<size_t>(Factor::Safety)] += "\nTempo 30 im Stadtteil";
        }
        if (rules & kRuleNoSmoking) {
            w[static_cast<size_t>(Factor::Health)] += "\nRauchverbot im Stadtteil";
            w[static_cast<size_t>(Factor::Leisure)] += "\nRauchverbot im Stadtteil (etwas weniger)";
        }
    }
}

float CityStats::combine(const std::array<float, kFactors>& f) {
    float h = 0.0f;
    for (int i = 0; i < kFactors; ++i) {
        h += kWeights[static_cast<size_t>(i)] * f[static_cast<size_t>(i)];
    }
    return std::clamp(h, 0.0f, 1.0f);
}

float landValueOf(const std::array<float, kFactors>& f) {
    const auto v = [&](Factor x) { return f[static_cast<size_t>(x)]; };
    const float lv = 0.19f * v(Factor::Nature) + 0.13f * v(Factor::Leisure) + 0.18f * v(Factor::Quiet) + 0.12f * v(Factor::Culture) +
                     0.06f * v(Factor::Transit) +
                     0.08f * v(Factor::Education) + 0.08f * v(Factor::Safety) + 0.08f * v(Factor::Clean) + 0.08f * v(Factor::Jobs);
    return std::clamp((lv - 0.2f) / 0.55f, 0.0f, 1.0f); // gespreizt: typische Lagen 0.2..0.75
}

// ---------------------------------------------------------------------------
// Häuser
// ---------------------------------------------------------------------------
void CityStats::recompute(const LotCollection& lots, const Utilities& utilities) {
    // Typ und Geschosse je Haus (erster Treffer = Hauptteil)
    struct Info {
        BuildingType type = BuildingType::House;
        int floors = 1;
        float topY = 0.0f;
    };
    std::map<uint64_t, Info> info;
    for (const LotCollection::HouseHit& hit : lots.houseHits()) {
        const uint64_t k = key(hit.lot, hit.house);
        auto it = info.find(k);
        if (it == info.end()) {
            info[k] = {hit.type, hit.floors, hit.topY};
        } else {
            it->second.floors = std::max(it->second.floors, hit.floors);
            it->second.topY = std::max(it->second.topY, hit.topY);
        }
    }

    std::vector<HouseStats> houses;
    std::map<uint64_t, size_t> index;
    int houseJobs = 0;
    for (const HouseSupply& s : utilities.houses()) {
        if (s.plant) {
            continue;
        }
        const Lot* lot = lots.lot(s.lot);
        if (!lot || lot->civic != CivicType::None) {
            continue; // öffentliche Gebäude: keine Einwohner (Arbeitsplätze: rebuildSources)
        }
        const uint64_t k = key(s.lot, s.house);
        const auto in = info.find(k);
        if (in == info.end()) {
            continue;
        }
        const BuildingType type = in->second.type;
        HouseStats h;
        h.lot = s.lot;
        h.house = s.house;
        h.center = s.center;
        {
            const float ext = std::abs(glm::dot(s.toRoad, s.axisX)) * s.half.x + std::abs(glm::dot(s.toRoad, s.axisY)) * s.half.y;
            h.front = s.center + s.toRoad * (ext + 2.0f);
        }
        h.topY = in->second.topY;
        h.shop = lots.isShop(s.lot, s.house);
        h.supplied = s.power && s.water;
        h.family = (type == BuildingType::House || type == BuildingType::Villa || type == BuildingType::Mansion ||
                    type == BuildingType::RowHouse)
                       ? 1
                   : type == BuildingType::Courtyard ? 2
                                                     : 0;
        const int floors = std::max(1, in->second.floors);
        float people = static_cast<float>(s.demand) * perHousehold(type);
        if (h.shop) {
            people *= floors > 1 ? static_cast<float>(floors - 1) / static_cast<float>(floors) : 0.0f;
        }
        h.capacity = std::max(h.shop ? 0 : 1, static_cast<int>(std::lround(people)));
        // Arbeitsplätze im Haus: Laden im Erdgeschoss, Büros im Geschäftshaus
        if (h.shop) {
            h.jobs += (type == BuildingType::Tower || type == BuildingType::Skyscraper || type == BuildingType::Commercial) ? 8 : 4;
        }
        if (type == BuildingType::Commercial) {
            h.jobs += s.demand * 3;
        }
        houseJobs += h.jobs;

        spatial(h.center, h.factors, &h.reasons);
        // Versorgung und Müll aus dem Haus selbst
        const float supply = (s.power ? 0.5f : 0.0f) + (s.water ? 0.5f : 0.0f);
        h.factors[static_cast<size_t>(Factor::Supply)] = supply;
        h.reasons[static_cast<size_t>(Factor::Supply)] =
            s.power && s.water ? "Strom und Wasser"
            : s.power          ? "Kein Wasser"
            : s.water          ? "Kein Strom"
                               : "Weder Strom noch Wasser";
        float clean = h.factors[static_cast<size_t>(Factor::Clean)];
        if (s.garbage > 1.0f) {
            clean -= 0.25f * std::min(s.garbage - 1.0f + 0.4f, 1.6f);
            h.reasons[static_cast<size_t>(Factor::Clean)] += "\nMüllberg vor dem Haus";
        }
        h.factors[static_cast<size_t>(Factor::Clean)] = std::clamp(clean, 0.0f, 1.0f);
        // Alter: Kinder ohne Schulplatz, Senioren ohne Pflegeplatz, volle Friedhöfe
        if (const auto a = m_ages.find(k); a != m_ages.end()) {
            const int kids = static_cast<int>(a->second & 0xFFFFu);
            const int seniors = static_cast<int>(a->second >> 16);
            const AgeInfo& ai = m_ageInfo;
            if (kids > 0 && ai.kids > ai.schoolSeats) {
                const float cover = ai.kids > 0 ? static_cast<float>(ai.schoolSeats) / static_cast<float>(ai.kids) : 1.0f;
                h.factors[static_cast<size_t>(Factor::Education)] *= 0.4f + 0.6f * cover;
                h.reasons[static_cast<size_t>(Factor::Education)] += "\nZu wenig Schulplätze für die Kinder";
            }
            if (seniors > 0 && ai.seniors > ai.careSeats * 3) { // ein Pflegeplatz reicht für drei Senioren
                const float cover = static_cast<float>(ai.careSeats * 3) / static_cast<float>(std::max(1, ai.seniors));
                h.factors[static_cast<size_t>(Factor::Health)] *= 0.5f + 0.5f * cover;
                h.reasons[static_cast<size_t>(Factor::Health)] += "\nZu wenig Pflegeplätze (Pflegeheim, Krankenhaus)";
            }
            if (ai.deaths > 0 && ai.gravesUsed >= ai.graves) {
                h.factors[static_cast<size_t>(Factor::Culture)] *= 0.7f;
                h.reasons[static_cast<size_t>(Factor::Culture)] += "\nKein Platz auf dem Friedhof";
            }
        }
        h.happiness = combine(h.factors);
        h.landValue = landValueOf(h.factors);
        // Steuern: über 9 % unzufriedener, darunter etwas zufriedener
        h.happiness = std::clamp(h.happiness - (m_taxes[0] - kDefaultTax) * 0.012f + m_weatherMood, 0.0f, 1.0f);

        // Einwohner: gemerkt; alter Spielstand: aus der Belegung; Start ohne Daten: passend zur Laune; neu: leer
        if (const auto r = m_residents.find(k); r != m_residents.end()) {
            h.residents = std::min(r->second, h.capacity);
        } else if (const auto f = m_restoreFraction.find(k); f != m_restoreFraction.end()) {
            h.residents = static_cast<int>(std::lround(std::clamp(f->second, 0.0f, 1.0f) * static_cast<float>(h.capacity)));
        } else if (!m_haveResidents) {
            const float fill = std::clamp((h.happiness - 0.15f) * 1.8f, 0.1f, 1.0f);
            h.residents = static_cast<int>(std::lround(fill * static_cast<float>(h.capacity)));
        } else {
            h.residents = 0;
        }
        // Altersgruppen: gemerkt, sonst gemischt nach Familiengröße
        if (const auto a = m_ages.find(k); a != m_ages.end()) {
            h.kids = static_cast<int>(a->second & 0xFFFFu);
            h.seniors = static_cast<int>(a->second >> 16);
            ageMove(h, 0);
        } else {
            ageMove(h, h.residents);
        }
        m_residents[k] = h.residents;
        index[k] = houses.size();
        houses.push_back(std::move(h));
    }
    // laufende Umzüge wieder zuordnen
    for (const Move& m : m_moves) {
        if (m.delta == 0) {
            continue;
        }
        if (const auto it = index.find(m.house); it != index.end()) {
            (m.delta > 0 ? houses[it->second].incoming : houses[it->second].outgoing) += std::abs(m.delta);
        }
    }
    // Noch keine Häuser berechnet (z. B. gleich nach dem Laden): gespeicherte Einwohner behalten
    if (!houses.empty()) {
        m_haveResidents = true;
        m_restoreFraction.clear();
        for (auto it = m_residents.begin(); it != m_residents.end();) {
            it = index.count(it->first) ? std::next(it) : m_residents.erase(it); // abgerissen
        }
    }
    m_jobs = houseJobs + m_civicJobs;
    m_houses = std::move(houses);
    m_index = std::move(index);
    m_houseGrid.clear();
    for (size_t i = 0; i < m_houses.size(); ++i) {
        const glm::vec2 c = m_houses[i].center;
        m_houseGrid[cellKey(static_cast<int>(std::floor(c.x / kHouseCell)), static_cast<int>(std::floor(c.y / kHouseCell)))]
            .push_back(static_cast<uint32_t>(i));
    }
    // Läden und Büros als Arbeitsplätze in der Nähe (öffentliche: rebuildSources)
    for (const HouseStats& h : m_houses) {
        if (h.jobs > 0) {
            m_work.add({h.center, 350.0f, static_cast<float>(h.jobs)});
        }
    }
    ++m_version;
}

float CityStats::rndf() {
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return static_cast<float>(m_random >> 8) / 16777216.0f;
}

// Einwohner wirklich ein- bzw. austragen (Wagen ist da, oder ohne Wagen sofort)
void CityStats::applyMove(uint64_t k, int delta) {
    const auto it = m_index.find(k);
    if (it == m_index.end()) {
        return; // Haus gibt es nicht mehr
    }
    HouseStats& h = m_houses[it->second];
    const int before = h.residents;
    if (delta > 0) {
        h.incoming = std::max(0, h.incoming - delta);
        h.residents = std::min(h.capacity, h.residents + delta);
    } else {
        h.outgoing = std::max(0, h.outgoing + delta);
        h.residents = std::max(0, h.residents + delta);
    }
    const int real = h.residents - before;
    m_residents[k] = h.residents;
    ageMove(h, real);
    if (real != 0) {
        m_events.push_back({glm::vec3(h.center.x, h.topY + 1.5f, h.center.y), real, 0.0f});
        m_noteSeed = m_noteSeed * 1664525u + 1013904223u;
        if (real >= 3 && (m_noteSeed >> 24) < 40u && (m_clock - m_topicLast[static_cast<size_t>(NoteTopic::MoveIn)]) > 40.0f) {
            pushNote(glm::vec3(h.center.x, h.topY + 2.5f, h.center.y), NoteKind::Event, NoteTopic::MoveIn,
                     (m_noteSeed >> 16) % 2u ? "Endlich eingezogen!" : "Sch\xc3\xb6ne neue Wohnung!");
        }
        m_recent.emplace_back(m_clock, real);
    }
}

void CityStats::startMove(HouseStats& h, int delta, Traffic& traffic) {
    const uint64_t k = key(h.lot, h.house);
    (delta > 0 ? h.incoming : h.outgoing) += std::abs(delta);
    int vans = 0;
    for (const Move& m : m_moves) {
        vans += m.state < 3 ? 1 : 0;
    }
    const float d = glm::distance(glm::vec3(h.center.x, m_eye.y > 1e5f ? 0.0f : m_eye.y, h.center.y), m_eye);
    if (vans < kMaxVans && d < kVanRange) {
        // Umzugswagen kommt von außer Sicht: kleine Haushalte Lieferwagen, große Familien Koffer-Lkw
        glm::vec2 from(0.0f);
        if (traffic.randomRoadSpot(from, true)) {
            const bool big = std::abs(delta) >= 4;
            const int model = vehicleModelIndex(big ? "truck_box" : "van_delivery");
            const int palette = std::max(0, vehiclePaletteIndex(big ? "Lkw weiß" : "Lieferwagen weiß"));
            if (const uint32_t id = traffic.dispatch(model, palette, from, h.front, false)) {
                Move m;
                m.house = k;
                m.delta = delta;
                m.vehicle = id;
                m.stop = h.front;
                m_moves.push_back(m);
                return;
            }
        }
    }
    applyMove(k, delta); // weit weg oder kein Wagen möglich: gleich
}

// ---------------------------------------------------------------------------
// Alter: Kinder, Erwachsene, Senioren je Haus
// ---------------------------------------------------------------------------
float CityStats::ageRandom() {
    m_ageSeed ^= m_ageSeed << 13;
    m_ageSeed ^= m_ageSeed >> 17;
    m_ageSeed ^= m_ageSeed << 5;
    return static_cast<float>(m_ageSeed >> 8) / 16777216.0f;
}

void CityStats::ageMove(HouseStats& h, int delta) {
    if (delta > 0) {
        // Wer einzieht: kleine Haushalte eher Paare und Ältere, Familien mit Kindern, gemischt dazwischen
        static constexpr float kKids[3] = {0.05f, 0.42f, 0.22f};
        static constexpr float kSeniors[3] = {0.18f, 0.04f, 0.12f};
        const size_t f = std::min<size_t>(h.family, 2);
        for (int i = 0; i < delta; ++i) {
            const float r = ageRandom();
            if (r < kKids[f]) {
                ++h.kids;
            } else if (r < kKids[f] + kSeniors[f]) {
                ++h.seniors;
            }
        }
    } else if (delta < 0) {
        // Auszug: alle Gruppen anteilig
        const int before = h.residents - delta;
        if (before > 0) {
            h.kids -= static_cast<int>(std::lround(static_cast<float>(h.kids) * static_cast<float>(-delta) / static_cast<float>(before)));
            h.seniors -= static_cast<int>(std::lround(static_cast<float>(h.seniors) * static_cast<float>(-delta) / static_cast<float>(before)));
        }
    }
    h.kids = std::clamp(h.kids, 0, h.residents);
    h.seniors = std::clamp(h.seniors, 0, h.residents - h.kids);
    m_ages[key(h.lot, h.house)] = static_cast<uint32_t>(h.kids) | (static_cast<uint32_t>(h.seniors) << 16);
}

void CityStats::ageTick(float dt) {
    // Ein "Jahr" alle 2 Spielminuten: Kinder werden erwachsen, Erwachsene alt, Senioren sterben; Paare bekommen Kinder.
    // Gleichgewicht (ohne Zuzug): Senioren etwa 30 % der Erwachsenen, Geburten etwa so viele wie Tote
    m_ageTimer += dt;
    if (m_ageTimer < 120.0f) {
        return;
    }
    m_ageTimer = 0.0f;
    AgeInfo& ai = m_ageInfo;
    const bool careShort = ai.seniors > ai.careSeats * 3;
    for (HouseStats& h : m_houses) {
        if (h.residents <= 0) {
            continue;
        }
        int adults = h.residents - h.kids - h.seniors;
        int grownUp = 0, aged = 0, died = 0, born = 0;
        for (int i = 0; i < h.kids; ++i) {
            grownUp += ageRandom() < 0.06f ? 1 : 0;
        }
        for (int i = 0; i < adults; ++i) {
            aged += ageRandom() < 0.015f ? 1 : 0;
        }
        const float deathChance = careShort ? 0.075f : 0.05f; // ohne Pflege sterben Senioren früher
        for (int i = 0; i < h.seniors; ++i) {
            died += ageRandom() < deathChance ? 1 : 0;
        }
        const int couples = adults / 2;
        for (int i = 0; i < couples && h.residents + born < h.capacity; ++i) {
            born += ageRandom() < 0.036f * (0.5f + h.happiness) ? 1 : 0;
        }
        h.kids += born - grownUp;
        h.seniors += aged - died;
        h.residents += born - died;
        adults = h.residents - h.kids - h.seniors;
        ai.births += born;
        if (born > 0 && (m_clock - m_topicLast[static_cast<size_t>(NoteTopic::Baby)]) > 90.0f) {
            pushNote(glm::vec3(h.center.x, h.topY + 2.5f, h.center.y), NoteKind::Event, NoteTopic::Baby, "Ein Baby ist da!");
        }
        ai.deaths += died;
        // Sterbefälle brauchen Gräber (voll: die Leute sind unzufrieden, siehe recompute)
        ai.gravesUsed = std::min(ai.graves, ai.gravesUsed + died);
        if (born != died) {
            m_residents[key(h.lot, h.house)] = h.residents;
        }
        ageMove(h, 0);
        (void)adults;
    }
    // Gräber werden nach einiger Zeit wieder frei (Ruhezeit)
    ai.gravesUsed = std::max(0, ai.gravesUsed - std::max(1, ai.gravesUsed / 25));
}

void CityStats::deliverGoods(float dt, Traffic& traffic) {
    for (Delivery& d : m_deliveries) {
        d.timer += dt;
        const Traffic::MissionState ms = traffic.missionState(d.vehicle);
        if (d.state == 0) {
            if (ms == Traffic::MissionState::Arrived) {
                d.state = 1;
                d.timer = 0.0f;
                ++m_deliveriesDone;
            } else if (ms == Traffic::MissionState::Gone || d.timer > 240.0f) {
                if (ms != Traffic::MissionState::Gone) {
                    traffic.release(d.vehicle);
                }
                d.state = 3;
            }
        } else if (d.state == 1) {
            if (ms == Traffic::MissionState::Gone) {
                d.state = 3;
            } else if (d.timer > 8.0f) { // abladen
                glm::vec2 exit(0.0f);
                if (traffic.randomRoadSpot(exit, true) && traffic.sendTo(d.vehicle, exit, false)) {
                    d.state = 2;
                    d.timer = 0.0f;
                } else {
                    traffic.release(d.vehicle);
                    d.state = 3;
                }
            }
        } else if (d.state == 2 && (ms == Traffic::MissionState::Gone || d.timer > 300.0f)) {
            if (ms != Traffic::MissionState::Gone) {
                traffic.release(d.vehicle);
            }
            d.state = 3;
        }
    }
    std::erase_if(m_deliveries, [](const Delivery& d) { return d.state == 3; });

    // Neue Lieferung: je mehr Industrie, desto öfter (höchstens 4 Lkw gleichzeitig)
    if (m_industryLots.empty()) {
        return;
    }
    m_deliveryTimer -= dt;
    if (m_deliveryTimer > 0.0f || m_deliveries.size() >= 4) {
        return;
    }
    m_deliveryTimer = 40.0f / static_cast<float>(std::min<size_t>(m_industryLots.size(), 6));
    std::vector<const HouseStats*> shops;
    for (const HouseStats& h : m_houses) {
        if (h.shop) {
            shops.push_back(&h);
        }
    }
    // Ziele: Läden in Häusern und Gewerbebauten (ohne Büros/Hotels)
    std::vector<glm::vec2> targets;
    for (const HouseStats* h : shops) {
        targets.push_back(h->front);
    }
    for (const IndustryLot& l : m_commerceLots) {
        if (!l.factory) {
            targets.push_back(l.center);
        }
    }
    if (targets.empty()) {
        return;
    }
    m_deliverySeed = m_deliverySeed * 1664525u + 1013904223u;
    const IndustryLot& from = m_industryLots[(m_deliverySeed >> 8) % m_industryLots.size()];
    const glm::vec2 toPos = targets[(m_deliverySeed >> 16) % targets.size()];
    const int model = vehicleModelIndex(from.factory ? "truck_box" : "van_delivery");
    const int palette = std::max(0, vehiclePaletteIndex(from.factory ? "Lkw weiß" : "Lieferwagen weiß"));
    if (const uint32_t id = traffic.dispatch(model, palette, from.center, toPos, false)) {
        m_deliveries.push_back({id, 0, 0.0f});
    }
}

void CityStats::migrate(float dt, Traffic& traffic) {
    // --- Umzugswagen ---
    for (Move& m : m_moves) {
        m.timer += dt;
        const Traffic::MissionState ms = traffic.missionState(m.vehicle);
        if (m.state == 0) {
            if (ms == Traffic::MissionState::Arrived) {
                applyMove(m.house, m.delta);
                m.delta = 0;
                m.state = 1;
                m.timer = 0.0f;
            } else if (ms == Traffic::MissionState::Gone || m.timer > 240.0f) {
                applyMove(m.house, m.delta); // kam nicht durch: trotzdem umgezogen
                m.delta = 0;
                if (ms != Traffic::MissionState::Gone) {
                    traffic.release(m.vehicle);
                }
                m.state = 3;
            }
        } else if (m.state == 1) {
            if (ms == Traffic::MissionState::Gone) {
                m.state = 3;
            } else if (m.timer > kVanWait) {
                glm::vec2 exit(0.0f);
                if (traffic.randomRoadSpot(exit, true) && traffic.sendTo(m.vehicle, exit, false)) {
                    m.state = 2;
                    m.timer = 0.0f;
                } else {
                    traffic.release(m.vehicle);
                    m.state = 3;
                }
            }
        } else if (m.state == 2) {
            if (ms == Traffic::MissionState::Gone || m.timer > 300.0f) {
                if (ms != Traffic::MissionState::Gone) {
                    traffic.release(m.vehicle);
                }
                m.state = 3;
            }
        }
    }
    std::erase_if(m_moves, [](const Move& m) { return m.state == 3; });

    if (m_houses.empty()) {
        return;
    }

    // --- Zuzug von außerhalb: je beliebter die Stadt, desto mehr Familien ---
    int freeTotal = 0;
    double wsum = 0.0;
    double happySum = 0.0;
    std::vector<double> weight(m_houses.size(), 0.0);
    for (size_t i = 0; i < m_houses.size(); ++i) {
        const HouseStats& h = m_houses[i];
        const int free = h.capacity - h.residents - h.incoming;
        if (free <= 0) {
            continue;
        }
        freeTotal += free;
        // die besten Wohnungen zuerst; ohne Strom und Wasser will kaum jemand hin
        const double w = std::pow(static_cast<double>(h.happiness), 3.0) * free * (h.supplied ? 1.0 : 0.08);
        weight[i] = w;
        wsum += w;
        happySum += static_cast<double>(h.happiness) * free;
    }
    m_free = freeTotal;
    const float happyRef = m_population > 0 ? m_happiness : (freeTotal > 0 ? static_cast<float>(happySum / freeTotal) : 0.0f);
    float jobAppeal = 1.0f;
    if (m_workers >= 1) {
        jobAppeal = std::clamp(0.2f + 0.8f * static_cast<float>(m_jobs) / static_cast<float>(m_workers), 0.2f, 1.0f);
    } else if (m_jobs == 0) {
        jobAppeal = 0.6f;
    }
    m_appeal = std::clamp((happyRef - 0.25f) / 0.45f, 0.0f, 1.0f) * (0.4f + 0.6f * jobAppeal);
    const float perMinute = m_appeal * std::min(30.0f, 1.5f + static_cast<float>(freeTotal) / 20.0f) * m_moveRate;
    m_arrivals = std::min(m_arrivals + perMinute * dt / 60.0f, 3.0f);
    while (m_arrivals >= 1.0f && wsum > 0.0) {
        m_arrivals -= 1.0f;
        double pick = rndf() * wsum;
        size_t idx = 0;
        for (; idx + 1 < weight.size(); ++idx) {
            if (pick < weight[idx]) {
                break;
            }
            pick -= weight[idx];
        }
        HouseStats& h = m_houses[idx];
        const int free = h.capacity - h.residents - h.incoming;
        if (free <= 0) {
            continue;
        }
        const float r = rndf();
        int size = h.family == 1 ? 2 + static_cast<int>(r * 3.999f) : h.family == 2 ? 1 + static_cast<int>(r * 3.999f)
                                                                                     : 1 + static_cast<int>(r * r * 2.999f);
        size = std::min(size, free);
        startMove(h, size, traffic);
        wsum -= weight[idx];
        weight[idx] = 0.0; // nicht zweimal im selben Bild
    }
    if (wsum <= 0.0) {
        m_arrivals = std::min(m_arrivals, 1.0f);
    }

    // --- Wegzug: unglückliche Familien, Arbeitslose, Häuser ohne Strom/Wasser ---
    const float jobless = m_employment < 0.85f ? (0.85f - m_employment) * 0.4f : 0.0f;
    for (HouseStats& h : m_houses) {
        const int stay = h.residents - h.outgoing;
        if (stay <= 0) {
            continue;
        }
        const float perHousehold = std::max(0.0f, 0.42f - h.happiness) * 2.0f + jobless + (h.supplied ? 0.0f : 0.1f);
        if (perHousehold <= 0.0f) {
            continue;
        }
        const float households = std::ceil(static_cast<float>(stay) / 2.6f);
        if (rndf() < households * perHousehold * dt / 60.0f * m_moveRate) {
            const int size = std::min(stay, 1 + static_cast<int>(rndf() * 3.999f));
            startMove(h, -size, traffic);
        }
    }
}

void CityStats::update(float dt, const RoadNetwork& roads, const LotCollection& lots, const NatureCollection& nature,
                       const Utilities& utilities, const Emergency& emergency, Traffic& traffic) {
    m_clock += dt;
    // Einsätze merken (neue Ereignisse) und altern lassen
    for (const EventMarker& m : emergency.markers()) {
        if (m_seenEvents.count(m.id)) {
            continue;
        }
        m_seenEvents[m.id] = true;
        Factor f = Factor::Safety;
        switch (m.kind) {
        case EventKind::HouseFire:
        case EventKind::ChimneyFire: f = Factor::Fire; break;
        case EventKind::Medical:
        case EventKind::IceFall: f = Factor::Health; break;
        default: f = Factor::Safety; break;
        }
        m_incidents.push_back({glm::vec2(m.position.x, m.position.z), static_cast<int>(f), 0.0f});
        // Sprechblase der Nachbarn
        const glm::vec3 np = m.position + glm::vec3(0.0f, 2.5f, 0.0f);
        switch (m.kind) {
        case EventKind::HouseFire: pushNote(np, NoteKind::Event, NoteTopic::Fire, "Feuer! Ruft die Feuerwehr!"); break;
        case EventKind::ChimneyFire: pushNote(np, NoteKind::Event, NoteTopic::Fire, "Der Schornstein brennt!"); break;
        case EventKind::Burglary: pushNote(np, NoteKind::Event, NoteTopic::Crime, "Bei uns wurde eingebrochen!"); break;
        case EventKind::Shoplifting: pushNote(np, NoteKind::Event, NoteTopic::Crime, "Haltet den Dieb!"); break;
        case EventKind::CarCrash: pushNote(np, NoteKind::Event, NoteTopic::Crime, "Unfall auf der Stra\xc3\x9f" "e!"); break;
        case EventKind::IceFall: pushNote(np, NoteKind::Event, NoteTopic::Health, "Ausgerutscht auf dem Eis!"); break;
        default: break;
        }
    }
    updateNotes(dt);
    for (Incident& in : m_incidents) {
        in.age += dt;
    }
    std::erase_if(m_incidents, [](const Incident& in) { return in.age >= kIncidentTime; });
    if (m_seenEvents.size() > 4000) {
        m_seenEvents.clear();
    }

    m_timer += dt;
    const uint32_t sig = lots.version() * 2654435761u + roads.utilityVersion() * 40503u + nature.version() * 97u +
                         utilities.statusVersion() * 131u + utilities.meshVersion() * 7u;
    if (m_timer >= kRecomputeEvery || sig != m_sourceSig) {
        m_timer = 0.0f;
        m_sourceSig = sig;
        rebuildSources(roads, lots, nature, utilities);
        recompute(lots, utilities);
    }

    // Zuzug, Wegzug, Umzugswagen
    migrate(dt, traffic);
    deliverGoods(dt, traffic); // Lkw bringen Waren aus der Industrie zu den Läden
    tradeTraffic(dt, traffic); // Pendler und Handels-Lkw über die Anschlüsse
    ageTick(dt); // Älterwerden, Geburten, Sterbefälle
    for (MoveEvent& e : m_events) {
        e.age += dt;
    }
    std::erase_if(m_events, [](const MoveEvent& e) { return e.age > 4.0f; });
    std::erase_if(m_recent, [&](const std::pair<float, int>& r) { return m_clock - r.first > kRecentWindow; });
    m_movedInRecent = 0;
    m_movedOutRecent = 0;
    for (const auto& [t, d] : m_recent) {
        (d > 0 ? m_movedInRecent : m_movedOutRecent) += std::abs(d);
    }

    // Einwohner, Arbeit, Steuern zählen; Licht je Haus
    bool lightsChanged = false;
    int population = 0;
    int capacity = 0;
    int shops = 0;
    double weighted = 0.0;
    std::array<double, kFactors> avg{};
    double incomePerSec = 0.0;
    // Steuersatz: 9 % = wie bisher; höher bringt mehr, macht aber unzufrieden (siehe recompute)
    const double resTax = m_taxes[0] / kDefaultTax;
    const double comTax = m_taxes[1] / kDefaultTax;
    int kidsTotal = 0;
    int seniorsTotal = 0;
    BudgetLines lines;
    for (HouseStats& h : m_houses) {
        population += h.residents;
        kidsTotal += h.kids;
        seniorsTotal += h.seniors;
        capacity += h.capacity;
        const double mood = 0.5 + h.happiness;
        // Steuern: je Einwohner 1,8 €/min, je Laden 6 €/min, zufriedene zahlen mehr (x0,5 .. x1,5)
        const double res = (static_cast<double>(h.residents) * 1.8 / 60.0) * mood * resTax * (0.6 + 0.8 * h.landValue);
        incomePerSec += res;
        lines.residential += res * 60.0;
        if (h.shop) {
            ++shops;
            // Läden ohne Waren verdienen weniger (Waren aus der Industrie, sonst teure Einfuhr)
            const double com = (6.0 / 60.0) * mood * comTax * (0.6 + 0.8 * h.landValue) * (0.5 + 0.5 * m_goods) *
                               ((m_districts != nullptr && (m_districts->rulesAt(h.center) & kRuleNightQuiet)) ? 0.9 : 1.0);
            incomePerSec += com;
            lines.commercial += com * 60.0;
        }
        weighted += static_cast<double>(h.residents) * h.happiness;
        for (int i = 0; i < kFactors; ++i) {
            avg[static_cast<size_t>(i)] += static_cast<double>(h.residents) * h.factors[static_cast<size_t>(i)];
        }
        const int level = h.capacity > 0 ? static_cast<int>(std::lround(h.occupancy() * 10.0f)) : 10;
        int& known = m_lightLevels[key(h.lot, h.house)];
        if (known != level + 1) { // +1: 0 = noch nicht bekannt
            known = level + 1;
            lightsChanged = true;
        }
    }
    if (lightsChanged) {
        ++m_lightVersion;
    }
    if (m_lightLevels.size() > m_houses.size() * 2 + 64) {
        m_lightLevels.clear(); // abgerissene Häuser vergessen
        ++m_lightVersion;
    }
    m_population = population;
    m_ageInfo.kids = kidsTotal;
    m_ageInfo.seniors = seniorsTotal;
    m_ageInfo.adults = population - kidsTotal - seniorsTotal;
    m_capacity = capacity;
    // Gewerbebauten: zahlen Gewerbesteuer und zählen als Läden (je Stufe zwei); Büros/Hotels brauchen keine Waren
    for (const IndustryLot& l : m_commerceLots) {
        const double goods = l.factory ? 1.0 : (0.5 + 0.5 * m_goods);
        const double com = (7.0 * l.level / 60.0) * comTax * goods;
        incomePerSec += com;
        lines.commercial += com * 60.0;
        shops += l.factory ? 0 : 2 * l.level;
    }
    m_shops = shops;
    m_workers = static_cast<int>(std::lround(static_cast<float>(population) * kWorkShare));
    // Pendler: mit Anschluss arbeiten Arbeitslose draußen, freie Stellen holen Leute von außen
    int commuteOut = 0, commuteIn = 0;
    if (m_trade != nullptr && m_trade->connected()) {
        const int cap = static_cast<int>(150.0f * m_trade->capacity());
        commuteOut = std::min(cap, static_cast<int>(static_cast<float>(std::max(0, m_workers - m_jobs)) * 0.7f));
        commuteIn = std::min(cap, static_cast<int>(static_cast<float>(std::max(0, m_jobs - m_workers)) * 0.6f));
    }
    m_employment = m_workers > 0 ? std::min(1.0f, static_cast<float>(m_jobs + commuteOut) / static_cast<float>(m_workers)) : 1.0f;
    // Touristen: Hotels füllen sich mit Gästen von außen (schöne, kulturreiche Stadt = mehr)
    int tourists = 0;
    if (m_trade != nullptr && m_trade->connected()) {
        int rooms = 0;
        for (const IndustryLot& l : m_commerceLots) {
            rooms += l.factory && m_commerceTypes.count(l.lot) && m_commerceTypes.at(l.lot) == static_cast<uint8_t>(CivicType::Hotel) ? 20 * l.level : 0;
        }
        const float attract = std::clamp(0.3f + 0.4f * static_cast<float>(population > 0 ? avg[static_cast<size_t>(Factor::Culture)] / population : 0.0) +
                                             0.3f * static_cast<float>(population > 0 ? avg[static_cast<size_t>(Factor::Nature)] / population : 0.0),
                                         0.0f, 1.0f);
        tourists = static_cast<int>(static_cast<float>(rooms) * attract);
        const double perMin = tourists * 0.3;
        incomePerSec += perMin / 60.0;
        lines.trade += perMin;
        m_trade->stats.touristPerMin = perMin;
    }
    if (m_trade != nullptr) {
        m_trade->stats.commutersOut = commuteOut;
        m_trade->stats.commutersIn = commuteIn;
        m_trade->stats.tourists = tourists;
    }
    m_commuteIn = commuteIn;
    m_happiness = population > 0 ? static_cast<float>(weighted / population) : 0.0f;
    for (int i = 0; i < kFactors; ++i) {
        m_average[static_cast<size_t>(i)] = population > 0 ? static_cast<float>(avg[static_cast<size_t>(i)] / population) : 0.0f;
    }
    // Industrie: Steuern je Arbeitsplatz (nur besetzte zählen)
    {
        const double indTax = m_taxes[2] / kDefaultTax;
        const double ind = static_cast<double>(m_industryJobs) * m_employment * 0.35 * indTax / 60.0;
        incomePerSec += ind;
        lines.industrial = ind * 60.0;
    }
    // Waren: Fabriken stellen her, Lager verteilen; Läden brauchen je 6 Einheiten
    {
        double made = 0.0;
        for (const IndustryLot& l : m_industryLots) {
            made += (l.factory ? 12.0 : 6.0) * l.level;
        }
        const double need = std::max(1.0, 6.0 * shops);
        float target = std::clamp(0.35f + static_cast<float>(made / need) * 0.65f, 0.0f, 1.0f);
        // Handel mit den Nachbarstädten: Überschuss verkaufen, Fehlendes teurer einkaufen
        if (m_trade != nullptr) {
            TradeStats& ts = m_trade->stats;
            ts.exportUnits = ts.importUnits = ts.exportPerMin = ts.importPerMin = 0.0;
            if (m_trade->connected()) {
                const double cap = 60.0 * m_trade->capacity();
                if (made > need) {
                    ts.exportUnits = std::min(made - need, cap);
                    ts.exportPerMin = ts.exportUnits * 0.9;
                } else if (shops > 0) {
                    ts.importUnits = std::min(need - made, cap);
                    ts.importPerMin = ts.importUnits * 1.4;
                    target = std::clamp(0.35f + static_cast<float>((made + ts.importUnits) / need) * 0.65f, 0.0f, 1.0f);
                }
                incomePerSec += ts.exportPerMin / 60.0;
                lines.trade += ts.exportPerMin;
                lines.imports += ts.importPerMin;
            }
        }
        m_goods += (target - m_goods) * std::min(1.0f, dt * 0.05f);
    }
    // Nachfrage W/G/I: freie Wohnungen bremsen Wohnen, Arbeitslose und fehlende Läden/Waren treiben Gewerbe und Industrie
    {
        const float freeShare = capacity > 0 ? static_cast<float>(m_free) / static_cast<float>(capacity) : 0.0f;
        // Pendler von außen füllen Stellen, Pendler nach draußen nehmen Arbeitslose mit
        const int workersEff = m_workers + m_commuteIn - (m_trade != nullptr ? m_trade->stats.commutersOut : 0);
        const float jobGap = static_cast<float>(workersEff - m_jobs) / static_cast<float>(std::max(30, m_workers));
        const float shopGap = (static_cast<float>(population) / 40.0f - static_cast<float>(shops)) /
                              std::max(3.0f, static_cast<float>(population) / 40.0f);
        // Wohnen: Leerstand über 15 % bremst; mehr Arbeitsplätze als Arbeiter ziehen Leute an
        const float r = 0.35f + m_appeal * 0.8f - std::max(0.0f, freeShare - 0.15f) * 2.5f - jobGap * 0.8f;
        // Gewerbe/Industrie: Arbeitsplatz-Überschuss (z. B. viele öffentliche Gebäude) bremst nur mäßig
        const float jobPull = std::clamp(jobGap, -0.3f, 1.0f);
        const float cm = 0.1f + jobPull * 1.0f + shopGap * 0.8f;
        // mit Anschluss: Nachbarstädte kaufen Waren (Industrie hat immer etwas Nachfrage)
        const float exportPull = m_trade != nullptr && m_trade->connected() ? 0.25f : 0.0f;
        const float in = jobPull * 1.0f + (1.0f - m_goods) * 0.7f - 0.1f + exportPull;
        m_demand = {std::clamp(r, -1.0f, 1.0f), std::clamp(cm, -1.0f, 1.0f), std::clamp(in, -1.0f, 1.0f)};
    }
    // Ausgaben: Unterhalt und Kreditraten
    lines.services = m_upkeepServices;
    lines.utilities = m_upkeepUtilities;
    lines.roads = m_upkeepRoads;
    // Starthilfe: das Land übernimmt in kleinen Städten einen Teil des Unterhalts
    lines.aid = 0.6 * startHelp() * (lines.services + lines.utilities + lines.roads);
    incomePerSec += lines.aid / 60.0;
    double fullRate = 0.0;
    for (const Loan& l : m_loans) {
        fullRate += l.perMinute;
    }
    m_loanScale = g_startHelp && fullRate > 0.0 ? std::min(1.0, kLoanShare * incomePerSec * 60.0 / fullRate) : 1.0;
    for (Loan& l : m_loans) {
        const double pay = std::min(l.remaining, l.perMinute * m_loanScale * dt / 60.0);
        l.remaining -= pay;
        lines.loans += l.perMinute * m_loanScale;
        if (!m_sandbox) {
            m_money -= pay;
        }
    }
    std::erase_if(m_loans, [](const Loan& l) { return l.remaining < 0.5; });
    m_budget = lines;
    m_incomePerMin = static_cast<float>(incomePerSec * 60.0);
    m_expensePerMin = static_cast<float>(lines.expenses());
    m_money += incomePerSec * dt;
    m_earned += incomePerSec * dt;
    if (!m_sandbox) {
        m_money -= (lines.services + lines.utilities + lines.roads + lines.imports) * dt / 60.0;
    }

    // Verlauf (Statistik-Fenster)
    if (m_clock >= m_historyNext && !m_houses.empty()) {
        m_historyNext = m_clock + m_historyStep;
        m_history.push_back({m_clock, static_cast<float>(m_population), static_cast<float>(m_money), m_happiness,
                             static_cast<float>(m_jobs), static_cast<float>(m_workers), m_incomePerMin, m_expensePerMin});
        if (m_history.size() >= 480) { // zu viele: je zwei zusammenfassen, Abstand verdoppeln
            std::vector<HistoryPoint> half;
            for (size_t i = 0; i + 1 < m_history.size(); i += 2) {
                half.push_back(m_history[i + 1]);
            }
            m_history = std::move(half);
            m_historyStep *= 2.0f;
        }
    }
}

void CityStats::clear() {
    m_history.clear();
    m_historyStep = 10.0f;
    m_loans.clear();
    m_taxes = {kDefaultTax, kDefaultTax, kDefaultTax};
    m_deliveries.clear();
    m_goods = 0.35f;
    m_ages.clear();
    m_ageInfo = {};
    m_budget = {};
    m_historyNext = 0.0f;
    m_clock = 0.0f;
    m_charges.clear();
    m_spent = 0.0;
    m_sandbox = false;
    m_houses.clear();
    m_index.clear();
    m_houseGrid.clear();
    m_residents.clear();
    m_restoreFraction.clear();
    m_haveResidents = false;
    m_lightLevels.clear();
    m_moves.clear(); // Fahrzeuge räumt der Verkehr beim Stadtwechsel selbst ab
    m_events.clear();
    m_notes.clear();
    m_noteLog.clear();
    m_topicLast = {};
    m_recordPop = -1;
    m_recent.clear();
    m_incidents.clear();
    m_seenEvents.clear();
    m_money = 0.0;
    m_earned = 0.0;
    m_incomePerMin = 0.0f;
    m_population = 0;
    m_capacity = 0;
    m_free = 0;
    m_jobs = 0;
    m_workers = 0;
    m_employment = 1.0f;
    m_arrivals = 0.0f;
    m_appeal = 0.0f;
    m_happiness = 0.0f;
    m_timer = 1e9f;
    m_sourceSig = 0xFFFFFFFFu;
    ++m_version;
    ++m_lightVersion;
}

bool CityStats::takeLoan(double amount) {
    if (amount <= 0.0 || static_cast<int>(m_loans.size()) >= kMaxLoans || m_sandbox) {
        return false;
    }
    const double total = amount * 1.10; // 10 % Zinsen
    m_loans.push_back({amount, total, total / (g_startHelp ? 60.0 : 40.0)});
    m_money += amount;
    return true;
}

bool CityStats::repayLoan(size_t index) {
    if (index >= m_loans.size() || m_money < m_loans[index].remaining) {
        return false;
    }
    m_money -= m_loans[index].remaining;
    m_loans.erase(m_loans.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

void CityStats::ageCharges(float realDt) {
    for (Charge& c : m_charges) {
        c.age += realDt;
    }
    std::erase_if(m_charges, [](const Charge& c) { return c.age > 3.5f; });
}

void CityStats::spend(double cost) {
    if (m_sandbox || std::abs(cost) < 0.5) {
        return;
    }
    m_money -= cost;
    m_spent += cost;
    // mehrere Buchungen kurz hintereinander (z. B. Ziehen) zusammenfassen
    if (!m_charges.empty() && m_charges.back().age < 0.6f && (m_charges.back().amount > 0.0) == (cost > 0.0)) {
        m_charges.back().amount += cost;
        m_charges.back().age = 0.0f;
    } else {
        m_charges.push_back({cost, 0.0f});
    }
}

CityStats::Saved CityStats::save() const {
    Saved s;
    s.sandbox = m_sandbox;
    s.hasBudget = true;
    s.ages = m_ages;
    s.graves = m_ageInfo.gravesUsed;
    s.taxes = m_taxes;
    for (const Loan& l : m_loans) {
        s.loans.push_back(static_cast<float>(l.amount));
        s.loans.push_back(static_cast<float>(l.remaining));
        s.loans.push_back(static_cast<float>(l.perMinute));
    }
    s.money = m_money;
    s.earned = m_earned;
    for (const auto& [k, r] : m_residents) {
        s.residents[k] = static_cast<float>(r);
    }
    s.fractions = false;
    return s;
}

void CityStats::restore(const Saved& s) {
    clear();
    m_sandbox = s.sandbox;
    m_ages = s.ages;
    m_ageInfo.gravesUsed = s.graves;
    if (s.hasBudget) {
        m_taxes = s.taxes;
        for (size_t i = 0; i + 2 < s.loans.size(); i += 3) {
            m_loans.push_back({s.loans[i], s.loans[i + 1], s.loans[i + 2]});
        }
    }
    m_money = s.money;
    m_earned = s.earned;
    if (s.fractions) {
        m_restoreFraction = s.residents; // Version 8: Belegung 0..1
    } else {
        for (const auto& [k, r] : s.residents) {
            m_residents[k] = std::max(0, static_cast<int>(std::lround(r)));
        }
    }
    // Häuser ohne gespeicherten Eintrag sind neu (leer)
    m_haveResidents = true;
}

const HouseStats* CityStats::house(uint32_t lot, uint32_t house) const {
    const auto it = m_index.find(key(lot, house));
    return it != m_index.end() ? &m_houses[it->second] : nullptr;
}

float CityStats::growChance(uint32_t lot, uint32_t house) const {
    const HouseStats* h = this->house(lot, house);
    if (!h) {
        return 1.0f;
    }
    // unter 30 % Zufriedenheit wächst nichts, ab 70 % immer; teure Lage wächst schneller
    return std::clamp((h->happiness - 0.3f) / 0.4f, 0.0f, 1.0f) * (0.4f + 1.2f * h->landValue);
}

int CityStats::maxFloors(uint32_t lot, uint32_t house) const {
    const HouseStats* h = this->house(lot, house);
    // Bodenwert begrenzt die Höhe: billige Lage 3 Geschosse, beste Lage unbegrenzt
    return h ? 3 + static_cast<int>(h->landValue * 30.0f) : 99;
}

int CityStats::lightLevel(uint32_t lot, uint32_t house) const {
    const HouseStats* h = this->house(lot, house);
    if (!h || h->capacity <= 0) {
        return -1;
    }
    return std::clamp(static_cast<int>(std::lround(h->occupancy() * 10.0f)), 0, 10);
}

const HouseStats* CityStats::nearestHouse(glm::vec2 p, float maxDist) const {
    const HouseStats* best = nullptr;
    float bestD = maxDist;
    const int x0 = static_cast<int>(std::floor((p.x - maxDist) / kHouseCell));
    const int x1 = static_cast<int>(std::floor((p.x + maxDist) / kHouseCell));
    const int z0 = static_cast<int>(std::floor((p.y - maxDist) / kHouseCell));
    const int z1 = static_cast<int>(std::floor((p.y + maxDist) / kHouseCell));
    for (int x = x0; x <= x1; ++x) {
        for (int z = z0; z <= z1; ++z) {
            const auto it = m_houseGrid.find(cellKey(x, z));
            if (it == m_houseGrid.end()) {
                continue;
            }
            for (uint32_t i : it->second) {
                const float d = glm::distance(m_houses[i].center, p);
                if (d < bestD) {
                    bestD = d;
                    best = &m_houses[i];
                }
            }
        }
    }
    return best;
}

float CityStats::activityAt(glm::vec2 p) const {
    const HouseStats* h = nearestHouse(p, 30.0f);
    if (!h) {
        return 0.7f;
    }
    return std::clamp(h->occupancy() * (0.35f + 0.9f * h->happiness), 0.08f, 1.0f);
}

float CityStats::mapValueAt(StatMap map, glm::vec2 p) const {
    if (map == StatMap::None) {
        return -1.0f;
    }
    const HouseStats* near = nearestHouse(p, 40.0f);
    if (map == StatMap::Jam) { // Stau: zeichnet main.cpp als Bänder auf den Spuren (scharf); hier nur Ausnahme-Raster
        return -1.0f;
    }
    if (false) {
        const int cx = static_cast<int>(std::floor(p.x / 6.0f));
        const int cz = static_cast<int>(std::floor(p.y / 6.0f));
        float jam = -1.0f;
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int64_t k = (static_cast<int64_t>(cx + dx) << 32) ^ static_cast<uint32_t>(cz + dz);
                const auto it = m_jamGrid.find(k);
                if (it != m_jamGrid.end()) {
                    jam = std::max(jam, it->second);
                }
            }
        }
        return jam < 0.0f ? -1.0f : 1.0f - jam;
    }
    if (map == StatMap::Supply) {
        return near ? near->factors[static_cast<size_t>(Factor::Supply)] : -1.0f;
    }
    // Zufriedenheit nur dort, wo Leute wohnen (Häuser bis 60 m), sonst bliebe leeres Land einfarbig
    if ((map == StatMap::Happiness || map == StatMap::LandValue) && !near && !nearestHouse(p, 60.0f)) {
        return -1.0f;
    }
    std::array<float, kFactors> f{};
    spatial(p, f, nullptr);
    if (near) {
        // Versorgung und Müll vom nächsten Haus (nicht ortsfest)
        f[static_cast<size_t>(Factor::Supply)] = near->factors[static_cast<size_t>(Factor::Supply)];
        const float dn = glm::distance(near->center, p);
        const float t = std::clamp(1.0f - dn / 40.0f, 0.0f, 1.0f);
        f[static_cast<size_t>(Factor::Clean)] =
            glm::mix(f[static_cast<size_t>(Factor::Clean)], near->factors[static_cast<size_t>(Factor::Clean)], t);
    }
    if (map == StatMap::Happiness) {
        return combine(f);
    }
    if (map == StatMap::LandValue) {
        return landValueOf(f);
    }
    return f[static_cast<size_t>(statMapFactor(map))];
}

void CityStats::buildMap(StatMap map, glm::vec2 center, int side, float cell, std::vector<float>& out,
                         glm::vec2& origin, int rowBegin, int rowEnd) const {
    origin = center - glm::vec2(static_cast<float>(side) * cell * 0.5f);
    // auf das Raster einrasten, damit die Karte beim Kamerafahren nicht flimmert
    origin = glm::floor(origin / cell) * cell;
    const size_t cells = static_cast<size_t>(side) * static_cast<size_t>(side);
    if (out.size() != cells) {
        out.assign(cells, -1.0f);
    }
    rowEnd = rowEnd < 0 ? side : std::min(rowEnd, side);
    for (int z = std::max(rowBegin, 0); z < rowEnd; ++z) {
        for (int x = 0; x < side; ++x) {
            const glm::vec2 p = origin + (glm::vec2(static_cast<float>(x), static_cast<float>(z)) + 0.5f) * cell;
            out[static_cast<size_t>(z) * static_cast<size_t>(side) + static_cast<size_t>(x)] = mapValueAt(map, p);
        }
    }
}

std::string CityStats::report() const {
    char buf[1400];
    std::snprintf(buf, sizeof(buf),
                  "Einwohner %d / %d, Laeden %d, Geld %.0f (+%.0f/min), Zufriedenheit %.0f %% | Sich %.0f Feuer %.0f Gesund %.0f "
                  "Sauber %.0f Versorg %.0f Bildung %.0f Kultur %.0f Natur %.0f Freizeit %.0f Ruhe %.0f Arbeit %.0f | Haeuser %zu, Jobs %d / %d, frei %d, Anreiz %.0f %%, +%d -%d, Wagen %zu | W %.2f G %.2f I %.2f, Waren %.0f %%, Industrie-Jobs %d, Lieferungen %d | Kinder %d Erw %d Senioren %d, Schule %d Pflege %d Graeber %d/%d, Geburten %d Tote %d",
                  m_population, m_capacity, m_shops, m_money, m_incomePerMin, m_happiness * 100.0f, m_average[0] * 100.0f,
                  m_average[1] * 100.0f, m_average[2] * 100.0f, m_average[3] * 100.0f, m_average[4] * 100.0f,
                  m_average[5] * 100.0f, m_average[6] * 100.0f, m_average[7] * 100.0f, m_average[8] * 100.0f,
                  m_average[9] * 100.0f, m_average[10] * 100.0f, m_houses.size(), m_jobs, m_workers, m_free, m_appeal * 100.0f,
                  m_movedInRecent, m_movedOutRecent, m_moves.size(), m_demand[0], m_demand[1], m_demand[2],
                  m_goods * 100.0f, m_industryJobs, m_deliveriesDone, m_ageInfo.kids, m_ageInfo.adults,
                  m_ageInfo.seniors, m_ageInfo.schoolSeats, m_ageInfo.careSeats, m_ageInfo.gravesUsed, m_ageInfo.graves,
                  m_ageInfo.births, m_ageInfo.deaths);
    return buf;
}

} // namespace tt

namespace tt {
float CityStats::transitShare() const {
    // Wert Nahverkehr 0.2 (keine Haltestelle) .. 1 (überall): bis zu 35 % fahren dann mit Bus und Bahn
    return std::clamp((m_average[static_cast<size_t>(Factor::Transit)] - 0.2f) / 0.8f, 0.0f, 1.0f) * 0.35f;
}
} // namespace tt

// ===========================================================================
// Bürger-Meldungen (Sprechblasen über Häusern)
// ===========================================================================
namespace tt {

void CityStats::pushNote(glm::vec3 pos, NoteKind kind, NoteTopic topic, std::string text) {
    CitizenNote n;
    n.pos = pos;
    n.text = std::move(text);
    n.kind = kind;
    n.topic = topic;
    n.stamp = m_clock;
    m_topicLast[static_cast<size_t>(topic)] = m_clock;
    // höchstens 6 Blasen gleichzeitig: die älteste macht Platz
    if (m_notes.size() >= 6) {
        m_notes.erase(m_notes.begin());
    }
    m_notes.push_back(n);
    m_noteLog.insert(m_noteLog.begin(), n);
    if (m_noteLog.size() > 40) {
        m_noteLog.pop_back();
    }
}

void CityStats::pushNoteNear(glm::vec2 p, NoteKind kind, NoteTopic topic, std::string text) {
    const HouseStats* best = nullptr;
    float bestD = 1e30f;
    for (const HouseStats& h : m_houses) {
        const float d = glm::distance(h.center, p);
        if (d < bestD) {
            bestD = d;
            best = &h;
        }
    }
    const glm::vec3 pos = best != nullptr && bestD < 60.0f ? glm::vec3(best->center.x, best->topY + 2.5f, best->center.y)
                                                          : glm::vec3(p.x, (best != nullptr ? best->topY : 8.0f) + 2.5f, p.y);
    pushNote(pos, kind, topic, std::move(text));
}

void CityStats::ageNotes(float realDt) {
    for (CitizenNote& n : m_notes) {
        n.age += realDt;
    }
    std::erase_if(m_notes, [](const CitizenNote& n) { return n.age > kNoteLife; });
}

void CityStats::updateNotes(float dt) {
    if (m_houses.empty()) {
        return;
    }
    const auto rnd = [this]() {
        m_noteSeed = m_noteSeed * 1664525u + 1013904223u;
        return static_cast<float>((m_noteSeed >> 8) & 0xffffu) / 65536.0f;
    };
    const auto ready = [this](NoteTopic t, float gap) {
        const float last = m_topicLast[static_cast<size_t>(t)];
        return last <= 0.0f || m_clock - last >= gap;
    };
    const auto above = [](const HouseStats& h) { return glm::vec3(h.center.x, h.topY + 2.5f, h.center.y); };

    // --- Einwohner-Rekord (je 100) ---
    if (m_recordPop < 0) {
        m_recordPop = m_population > 0 ? m_population / 100 * 100 : -1;
    } else if (m_population >= std::max(100, m_recordPop + 100)) {
        m_recordPop = m_population / 100 * 100;
        const HouseStats& h = m_houses[static_cast<size_t>(rnd() * static_cast<float>(m_houses.size())) % m_houses.size()];
        pushNote(above(h), NoteKind::Event, NoteTopic::Record, "Wir sind jetzt " + std::to_string(m_recordPop) + " Einwohner!");
    }

    // --- Beschwerden: ein unzufriedenes Haus meldet sich ---
    m_noteTimer -= dt;
    if (m_noteTimer <= 0.0f) {
        m_noteTimer = 40.0f + rnd() * 30.0f;
        struct Pick {
            const HouseStats* house = nullptr;
            NoteTopic topic = NoteTopic::Noise;
            const char* text = "";
            float score = 1.0f; // je kleiner, desto dringender
        } pick;
        const auto consider = [&](const HouseStats& h, NoteTopic t, float value, float limit, const char* a, const char* b) {
            if (value >= limit || !ready(t, 50.0f) || value >= pick.score) {
                return;
            }
            pick = {&h, t, rnd() < 0.5f ? a : b, value};
        };
        const double taxOver = m_taxes[0] - kDefaultTax;
        for (int i = 0; i < 14; ++i) {
            const HouseStats& h = m_houses[static_cast<size_t>(rnd() * static_cast<float>(m_houses.size())) % m_houses.size()];
            if (h.residents <= 0) {
                continue;
            }
            const auto f = [&](Factor x) { return h.factors[static_cast<size_t>(x)]; };
            if (!h.supplied) {
                consider(h, rnd() < 0.5f ? NoteTopic::Power : NoteTopic::Water, 0.05f, 0.5f, "Kein Strom seit Stunden!",
                         "Aus der Leitung kommt kein Wasser!");
            }
            consider(h, NoteTopic::Noise, f(Factor::Quiet), 0.3f, "Zu laut hier!", "Der L\xc3\xa4rm macht mich verr\xc3\xbc" "ckt!");
            consider(h, NoteTopic::Garbage, f(Factor::Clean), 0.3f, "Der M\xc3\xbcll stinkt!", "Hier riecht's nach Fabrik.");
            consider(h, NoteTopic::Jobs, f(Factor::Jobs), 0.3f, "Ich finde keine Arbeit.", "Gibt's hier keine Jobs?");
            if (h.kids > 0) {
                consider(h, NoteTopic::School, f(Factor::Education), 0.25f, "Keine Schule f\xc3\xbcr unsere Kinder!",
                         "Der Schulweg ist viel zu weit.");
            }
            consider(h, NoteTopic::Safety, f(Factor::Safety), 0.22f, "Ich f\xc3\xbchle mich hier nicht sicher.", "Wo bleibt die Polizei?");
            consider(h, NoteTopic::Health, f(Factor::Health), 0.22f, "Kein Arzt weit und breit.", "Wir brauchen ein Krankenhaus!");
            consider(h, NoteTopic::Nature, f(Factor::Nature), 0.15f, "Hier gibt's gar kein Gr\xc3\xbcn.", "Ein Park w\xc3\xa4re sch\xc3\xb6n.");
            if (taxOver > 2.5) {
                consider(h, NoteTopic::Taxes, 0.3f - static_cast<float>(taxOver) * 0.02f, 0.3f, "Die Steuern sind zu hoch!",
                         "So viel Steuern? Ich zieh weg!");
            }
        }
        if (pick.house != nullptr) {
            pushNote(above(*pick.house), NoteKind::Complaint, pick.topic, pick.text);
        }
    }

    // --- Warnungen der Stadt ---
    m_warnTimer -= dt;
    if (m_warnTimer <= 0.0f) {
        m_warnTimer = 60.0f;
        const HouseStats& any = m_houses[static_cast<size_t>(rnd() * static_cast<float>(m_houses.size())) % m_houses.size()];
        const AgeInfo& ai = m_ageInfo;
        if (!m_sandbox && m_money < 2000.0 && m_incomePerMin < m_expensePerMin && ready(NoteTopic::Money, 120.0f)) {
            pushNote(above(any), NoteKind::Warning, NoteTopic::Money, "Die Stadtkasse ist fast leer!");
        } else if (ai.deaths > 0 && ai.graves == 0 && ready(NoteTopic::Graves, 150.0f)) {
            pushNote(above(any), NoteKind::Warning, NoteTopic::Graves, "Wir brauchen einen Friedhof!");
        } else if (ai.graves > 0 && ai.gravesUsed >= ai.graves && ready(NoteTopic::Graves, 150.0f)) {
            if (m_hasCemetery) {
                pushNoteNear(m_cemeteryPos, NoteKind::Warning, NoteTopic::Graves, "Der Friedhof ist voll!");
            } else {
                pushNote(above(any), NoteKind::Warning, NoteTopic::Graves, "Der Friedhof ist voll!");
            }
        } else if (m_shops > 0 && m_goods < 0.4f && ready(NoteTopic::Goods, 150.0f)) {
            const HouseStats* shop = nullptr;
            for (const HouseStats& h : m_houses) {
                if (h.shop) {
                    shop = &h;
                    break;
                }
            }
            pushNote(above(shop != nullptr ? *shop : any), NoteKind::Warning, NoteTopic::Goods, "Den L\xc3\xa4" "den gehen die Waren aus!");
        } else if (ai.kids > 10 && ai.kids > ai.schoolSeats && ready(NoteTopic::Seats, 150.0f)) {
            pushNote(above(any), NoteKind::Warning, NoteTopic::Seats, "Es fehlen Schulpl\xc3\xa4tze!");
        } else if (ai.seniors > 10 && ai.seniors > ai.careSeats * 3 && ready(NoteTopic::Care, 150.0f)) {
            pushNote(above(any), NoteKind::Warning, NoteTopic::Care, "Es fehlen Pflegepl\xc3\xa4tze f\xc3\xbcr die Alten!");
        }
    }
}

} // namespace tt

// ===========================================================================
// Verkehr über die Anschlüsse: Pendlerautos und Handels-Lkw
// ===========================================================================
namespace tt {

void CityStats::tradeTraffic(float dt, Traffic& traffic) {
    for (Delivery& d : m_tradeTrips) {
        d.timer += dt;
        const Traffic::MissionState ms = traffic.missionState(d.vehicle);
        if (ms == Traffic::MissionState::Gone) {
            d.state = 3;
        } else if ((ms == Traffic::MissionState::Arrived && d.timer > 2.0f) || d.timer > 240.0f) {
            traffic.release(d.vehicle); // angekommen: fährt in die Garage bzw. aus der Stadt
            d.state = 3;
        }
    }
    std::erase_if(m_tradeTrips, [](const Delivery& d) { return d.state == 3; });
    if (m_trade == nullptr || !m_trade->connected() || m_houses.empty()) {
        return;
    }
    const TradeStats& ts = m_trade->stats;
    const double activity = ts.commutersIn + ts.commutersOut + ts.tourists + (ts.exportUnits + ts.importUnits) * 2.0;
    if (activity < 1.0 || m_tradeTrips.size() >= 6) {
        return;
    }
    m_tradeTimer -= dt;
    if (m_tradeTimer > 0.0f) {
        return;
    }
    m_tradeTimer = std::clamp(static_cast<float>(400.0 / activity), 6.0f, 40.0f);
    m_deliverySeed = m_deliverySeed * 1664525u + 1013904223u;
    const uint32_t r = m_deliverySeed;
    const std::vector<Connection>& conns = m_trade->connections();
    std::vector<const Connection*> roadConns;
    for (const Connection& c : conns) {
        if (!c.rail) {
            roadConns.push_back(&c);
        }
    }
    if (roadConns.empty()) {
        return; // nur Bahn: Pendler und Waren fahren mit dem Zug
    }
    const Connection& con = *roadConns[(r >> 4) % roadConns.size()];
    const glm::vec2 gate = con.pos - con.dir * 4.0f;
    const HouseStats& house = m_houses[(r >> 10) % m_houses.size()];
    const bool truck = (ts.exportUnits + ts.importUnits) > 0.0 && (r >> 20) % 3u == 0u;
    glm::vec2 from = gate, to = house.front;
    if (truck) {
        if (ts.exportUnits > 0.0 && !m_industryLots.empty()) {
            from = m_industryLots[(r >> 12) % m_industryLots.size()].center;
            to = gate;
        }
    } else if (((r >> 16) & 1u) && ts.commutersOut > 0) {
        from = house.front; // Pendler fährt hinaus
        to = gate;
    }
    static const char* kCars[] = {"car_compact", "car_sedan", "car_wagon", "car_suv", "car_small"};
    static const char* kCarColors[] = {"Auto schwarz", "Auto silber", "Auto grau", "Auto anthrazit", "Auto dunkelblau", "Auto blau"};
    const int model = vehicleModelIndex(truck ? "truck_box" : kCars[(r >> 24) % 5u]);
    const int palette = truck ? std::max(0, vehiclePaletteIndex("Lkw weiß")) : std::max(0, vehiclePaletteIndex(kCarColors[(r >> 8) % 6u]));
    if (model < 0) {
        return;
    }
    if (const uint32_t id = traffic.dispatch(model, palette, from, to, false)) {
        m_tradeTrips.push_back({id, 0, 0.0f});
    }
}

} // namespace tt
