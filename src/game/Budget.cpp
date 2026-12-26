#include "game/Budget.h"

#include "city/Lots.h"
#include "city/Nature.h"
#include "geometry/Polyline.h"

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

float polygonArea(const std::vector<glm::vec2>& p) {
    float a = 0.0f;
    for (size_t i = 0; i < p.size(); ++i) {
        const glm::vec2 u = p[i];
        const glm::vec2 v = p[(i + 1) % p.size()];
        a += u.x * v.y - v.x * u.y;
    }
    return std::abs(a) * 0.5f;
}

double civicBase(CivicType t) {
    switch (t) {
    case CivicType::FireStation: return 6000.0;
    case CivicType::Hospital: return 14000.0;
    case CivicType::School: return 8000.0;
    case CivicType::Police: return 6000.0;
    case CivicType::TownHall: return 12000.0;
    case CivicType::Church: return 5000.0;
    case CivicType::Library: return 4000.0;
    case CivicType::Museum: return 7000.0;
    case CivicType::PowerCoal: return 12000.0;
    case CivicType::PowerWind: return 3000.0;
    case CivicType::PowerSolar: return 2500.0;
    case CivicType::WaterWorks: return 8000.0;
    case CivicType::WasteDepot: return 6000.0;
    case CivicType::Park: return 1500.0;
    case CivicType::Square: return 2000.0;
    case CivicType::Fountain: return 1800.0;
    case CivicType::Monument: return 2500.0;
    case CivicType::BusDepot: return 7000.0;
    case CivicType::Factory: return 9000.0;
    case CivicType::Warehouse: return 6000.0;
    case CivicType::NursingHome: return 9000.0;
    case CivicType::Cemetery: return 3000.0;
    case CivicType::TramDepot: return 12000.0;
    case CivicType::TrainStation: return 15000.0;
    case CivicType::TankFarm: return 8000.0;
    case CivicType::Sawmill: return 7000.0;
    case CivicType::Brickworks: return 8000.0;
    case CivicType::ShopRow: return 4000.0;
    case CivicType::Supermarket: return 7000.0;
    case CivicType::Office: return 8000.0;
    case CivicType::Hotel: return 9000.0;
    case CivicType::Mall: return 12000.0;
    default: return 0.0;
    }
}

} // namespace

namespace {
double g_priceFactor = 1.0;
}
double buildPriceFactor() { return g_priceFactor; }
void setBuildPriceFactor(double factor) { g_priceFactor = std::clamp(factor, 0.05, 1.0); }

double roadPricePerMeter(const RoadNetwork::Edge& e) {
    const double lanes = RoadNetwork::lanesPerDirection(e) * (e.oneWay ? 0.5 : 1.0);
    return roadPricePerMeter(e.type, lanes, e.sidewalk > 0.0f);
}

double roadPricePerMeter(RoadType type, double lanes, bool sidewalk) {
    const double extra = std::max(-0.5, lanes - 1.0);
    double p = 0.0;
    switch (type) {
    case RoadType::Alley: p = 8.0; break;
    case RoadType::Street: p = 14.0 + 6.0 * extra; break;
    case RoadType::Avenue: p = 22.0 + 8.0 * extra; break;
    default: p = 4.0; break; // Gehweg
    }
    return p + (sidewalk ? 4.0 : 0.0);
}

double utilityPricePerMeter(uint8_t bits) {
    return ((bits & RoadNetwork::kUtilityPower) ? 3.0 : 0.0) + ((bits & RoadNetwork::kUtilityWater) ? 4.0 : 0.0) +
           ((bits & RoadNetwork::kUtilityTram) ? 25.0 : 0.0);
}

double housePricePerSquareMeter(BuildingType type) {
    switch (type) {
    case BuildingType::Hut: return 1.5;
    case BuildingType::House:
    case BuildingType::RowHouse:
    case BuildingType::Courtyard:
    case BuildingType::Apartment: return 2.0;
    case BuildingType::Villa: return 2.5;
    case BuildingType::Mansion:
    case BuildingType::Commercial: return 3.5;
    case BuildingType::Tower: return 4.5;
    case BuildingType::Skyscraper: return 5.5;
    default: return 2.0;
    }
}

double civicPrice(CivicType type, int level, float area) {
    const double base = civicBase(type);
    if (base <= 0.0) {
        return 0.0;
    }
    const int lvl = std::clamp(level, 1, kCivicMaxLevel);
    // jede weitere Stufe kostet 70 % des Neubaus; Wind- und Solarparks wachsen mit der Fläche
    const double perArea = (type == CivicType::PowerWind || type == CivicType::PowerSolar) ? 2.0 : 1.0;
    return base * (1.0 + 0.7 * (lvl - 1)) + perArea * area;
}

double lotPrice(float area, bool plaza) { return (plaza ? 6.0 : 1.5) * area; }

double naturePrice(const std::string& piece) {
    if (piece == "street_lamp") {
        return 80.0;
    }
    if (piece.rfind("bush", 0) == 0) {
        return 10.0;
    }
    return 25.0;
}

double addonPrice(int level) { return 500.0 + 300.0 * std::max(0, level - 1); }

double terrainPrice(float brushRadius) { return std::max(60.0, 6.0 * brushRadius * brushRadius); }
double fillPrice(float brushRadius) { return std::max(30.0, 3.0 * brushRadius * brushRadius); }
double riverPrice(float length, float halfWidth) { return length * halfWidth * 4.0; }

void cityValues(const RoadNetwork& roads, const LotCollection& lots, const NatureCollection& nature, PartValues& out) {
    out.clear();
    for (const auto& [id, e] : roads.edges()) {
        const double len = polylineLength(e.path);
        out[partKey(PartKind::Road, id)] +=
            len * (roadPricePerMeter(e) + utilityPricePerMeter(e.utilities));
    }
    for (const auto& [id, lot] : lots.lots()) {
        const float area = polygonArea(lot.corners);
        double& v = out[partKey(PartKind::Lot, id)];
        if (lot.civic != CivicType::None) {
            v += civicPrice(lot.civic, lot.civicLevel, area);
            continue;
        }
        v += lotPrice(area, lot.plaza);
        for (const auto& [slot, a] : lot.addons) {
            v += addonPrice(a.level);
        }
        for (const auto& [house, f] : lot.facades) {
            v += kWindowPrice * static_cast<double>(f.windows.size());
            v += kDecoPrice * static_cast<double>(f.deco.size());
            v += kRoofItemPrice * static_cast<double>(f.roofItems.size());
            v += f.roof.isAuto() ? 0.0 : kRoofStylePrice;
            for (const auto& [k, r] : f.wingRoofs) {
                v += r.isAuto() ? 0.0 : kRoofStylePrice * 0.5;
            }
        }
    }
    // Häuser: Geschossfläche (jeder Flügel/Block einzeln), nicht auf öffentlichen Grundstücken, keine Ruinen
    for (const LotCollection::HouseHit& h : lots.houseHits()) {
        if (h.ruin) {
            continue;
        }
        const Lot* lot = lots.lot(h.lot);
        if (!lot || lot->civic != CivicType::None) {
            continue;
        }
        const double floorArea = 4.0 * h.halfSize.x * h.halfSize.y * std::max(1, h.floors);
        out[partKey(PartKind::House, h.lot, h.house)] += floorArea * housePricePerSquareMeter(h.type);
    }
    for (const NatureItem& n : nature.items()) {
        out[partKey(PartKind::Nature, 0)] += naturePrice(n.piece);
    }
}

double cityValue(const RoadNetwork& roads, const LotCollection& lots, const NatureCollection& nature) {
    PartValues v;
    cityValues(roads, lots, nature, v);
    double sum = 0.0;
    for (const auto& [k, x] : v) {
        sum += x;
    }
    return sum;
}

// ---------------------------------------------------------------------------
// Bezahlt-Buchhaltung
// ---------------------------------------------------------------------------
void BuildLedger::reset(const PartValues& values, bool assumePaid) {
    m_values = values;
    m_paid.clear();
    if (assumePaid) {
        for (const auto& [k, v] : values) {
            if (v > 0.5) {
                m_paid[k] = v;
            }
        }
    }
}

void BuildLedger::absorb(const PartValues& values) {
    // Von selbst: mehr wert = geschenkt (nicht bezahlt); weniger (Brand) = Bezahltes geht mit verloren
    for (auto it = m_paid.begin(); it != m_paid.end();) {
        const auto v = values.find(it->first);
        const double now = v != values.end() ? v->second : 0.0;
        it->second = std::min(it->second, now);
        it = it->second > 0.5 ? std::next(it) : m_paid.erase(it);
    }
    m_values = values;
}

double BuildLedger::settle(const PartValues& values, double& refund, double factor) {
    refund = 0.0;
    double diff = 0.0;
    double released = 0.0;  // bezahlter Wert, der weggefallen ist
    double decreased = 0.0; // weggefallener Wert insgesamt
    double increased = 0.0;
    std::vector<std::pair<uint64_t, double>> gains;
    const auto visit = [&](uint64_t k, double before, double now) {
        diff += now - before;
        if (now > before + 1e-6) {
            gains.emplace_back(k, now - before);
            increased += now - before;
        } else if (now < before - 1e-6) {
            decreased += before - now;
            // Unbezahltes (von selbst gewachsen) fällt zuerst weg
            const auto p = m_paid.find(k);
            if (p != m_paid.end()) {
                const double rel = std::max(0.0, p->second - now);
                released += rel;
                p->second -= rel;
                if (p->second <= 0.5) {
                    m_paid.erase(p);
                }
            }
        }
    };
    for (const auto& [k, now] : values) {
        const auto o = m_values.find(k);
        visit(k, o != m_values.end() ? o->second : 0.0, now);
    }
    for (const auto& [k, before] : m_values) {
        if (!values.count(k)) {
            visit(k, before, 0.0);
        }
    }
    double cost = 0.0;
    double give = 0.0; // wird den gewachsenen Teilen als bezahlt gutgeschrieben
    if (diff >= -0.5) {
        // Bauen (oder Umbauen, z. B. Grundstück von einer Straße geteilt): Unterschied bezahlen,
        // das freigewordene Bezahlte wandert mit
        cost = std::max(0.0, diff) * factor;
        give = released + cost;
    } else {
        // Abriss: das Bezahlte, das nicht in Neues gewandert ist, kommt zur Hälfte zurück; Bagger kostet
        const double moved = decreased > 0.0 ? released * std::min(1.0, increased / decreased) : 0.0;
        give = moved;
        refund = kRefundShare * (released - moved);
        cost = kDemolishFee - refund;
    }
    if (increased > 0.0 && give > 0.0) {
        for (const auto& [k, g] : gains) {
            double& p = m_paid[k];
            const auto v = values.find(k);
            p = std::min(p + give * (g / increased), v != values.end() ? v->second : 0.0);
            if (p <= 0.5) {
                m_paid.erase(k);
            }
        }
    }
    m_values = values;
    return cost;
}

double BuildLedger::paidTotal() const {
    double s = 0.0;
    for (const auto& [k, p] : m_paid) {
        s += p;
    }
    return s;
}

double estimateLot(const std::vector<glm::vec2>& corners, CivicType civic) {
    const float area = polygonArea(corners);
    if (civic != CivicType::None) {
        return civicPrice(civic, 1, area);
    }
    // etwa 40 % der Fläche bebaut, im Schnitt zwei Geschosse
    return lotPrice(area, false) + area * 0.4 * 2.0 * housePricePerSquareMeter(BuildingType::House);
}

double estimateZonedLot(const std::vector<glm::vec2>& corners) { return lotPrice(polygonArea(corners), false); }

std::string euro(double v) {
    const long long n = std::llround(std::abs(v));
    std::string digits = std::to_string(n);
    std::string out;
    const int len = static_cast<int>(digits.size());
    for (int i = 0; i < len; ++i) {
        out += digits[static_cast<size_t>(i)];
        const int rest = len - 1 - i;
        if (rest > 0 && rest % 3 == 0) {
            out += '.';
        }
    }
    return (v < -0.5 ? "\xe2\x88\x92" : "") + out + " \xe2\x82\xac";
}

} // namespace tt
