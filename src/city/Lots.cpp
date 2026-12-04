#include "city/Lots.h"

#include "city/RoadNetwork.h"
#include "city/HouseStyle.h"
#include "render/Materials.h"
#include "geometry/Clipping.h"
#include "geometry/Polygon.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

constexpr float kOnBoundary = 0.05f; // so nah muss eine Ecke am Straßenrand liegen

// Platzhalter-Farben, bis es echte Häuser gibt
const glm::vec3 kPlateColors[] = {{0.62f, 0.62f, 0.64f}, {0.60f, 0.60f, 0.63f}, {0.64f, 0.63f, 0.64f}};
const glm::vec3 kGarden(0.42f, 0.66f, 0.32f);
const glm::vec3 kCourtyard(0.56f, 0.76f, 0.40f);
const glm::vec3 kHedge(0.24f, 0.46f, 0.22f);

const glm::vec3 kAwning(0.86f, 0.26f, 0.26f); // Markise: rot
constexpr float kShopFloor = 3.6f;

void appendHouse(MeshData& mesh, const LotLayout::House& h, float baseY) {
    const glm::vec3 color = buildingTypeColor(h.type);
    float y = baseY;
    if (h.shop != LotLayout::Side::None) {
        appendOrientedBox(mesh, h.center, h.axisX, h.axisY, h.halfSize, y, y + kShopFloor, shopColor());
        // Markise auf der Straßenseite des Ladens
        glm::vec2 outward;
        glm::vec2 awningHalf;
        float reach;
        switch (h.shop) {
        case LotLayout::Side::Left: outward = -h.axisX; awningHalf = {0.55f, h.halfSize.y * 0.92f}; reach = h.halfSize.x; break;
        case LotLayout::Side::Right: outward = h.axisX; awningHalf = {0.55f, h.halfSize.y * 0.92f}; reach = h.halfSize.x; break;
        case LotLayout::Side::Back: outward = h.axisY; awningHalf = {h.halfSize.x * 0.92f, 0.55f}; reach = h.halfSize.y; break;
        default: outward = -h.axisY; awningHalf = {h.halfSize.x * 0.92f, 0.55f}; reach = h.halfSize.y; break;
        }
        const glm::vec2 awningCenter = h.center + outward * (reach + 0.5f);
        appendOrientedBox(mesh, awningCenter, h.axisX, h.axisY, awningHalf, y + 2.7f, y + 2.9f, kAwning);
        y += kShopFloor;
    }
    const float top = baseY + h.height;
    if (top > y + 0.5f) {
        appendOrientedBox(mesh, h.center, h.axisX, h.axisY, h.halfSize, y, top, color);
    }
    if (h.attic && h.halfSize.x > 3.0f && h.halfSize.y > 3.0f) {
        const glm::vec2 inset = h.halfSize - glm::vec2(1.6f);
        appendOrientedBox(mesh, h.center, h.axisX, h.axisY, inset, top, top + 2.6f, color * 0.9f);
    }
}

} // namespace

namespace {

struct Bounds {
    glm::vec2 lo{1e30f};
    glm::vec2 hi{-1e30f};
    bool overlaps(const Bounds& o) const {
        return lo.x <= o.hi.x && hi.x >= o.lo.x && lo.y <= o.hi.y && hi.y >= o.lo.y;
    }
};

Bounds boundsOf(const Polyline& p) {
    Bounds b;
    for (glm::vec2 v : p) {
        b.lo = glm::min(b.lo, v);
        b.hi = glm::max(b.hi, v);
    }
    return b;
}

} // namespace

Polyline LotCollection::clipOutline(const Polyline& outline, uint32_t olderThan, const RoadNetwork& roads) const {
    if (outline.size() < 3) {
        return {};
    }
    const Bounds bounds = boundsOf(outline);
    std::vector<Polyline> pieces{outline};
    auto subtract = [&](const Polyline& area) {
        if (!bounds.overlaps(boundsOf(area))) {
            return;
        }
        std::vector<Polyline> next;
        for (const Polyline& piece : pieces) {
            for (Polyline& part : polygonDifference(piece, area)) {
                next.push_back(std::move(part));
            }
        }
        pieces = std::move(next);
    };

    // Straßen und Kreuzungen haben Vorrang
    for (const Polyline& area : roads.areas()) {
        subtract(area);
    }
    // Ältere Grundstücke haben Vorrang (minimal verkleinert, damit bündige Nachbarn sich nicht schneiden)
    for (const auto& [id, other] : m_lots) {
        if (id >= olderThan) {
            break;
        }
        if (other.outline.size() >= 3) {
            subtract(insetPolygon(other.outline, 0.02f));
        }
    }

    // Größtes Stück bleibt das Grundstück
    Polyline best;
    float bestArea = 6.0f; // kleinere Reste verwerfen
    for (Polyline& piece : pieces) {
        const float a = std::abs(signedArea(piece));
        if (a > bestArea) {
            bestArea = a;
            best = std::move(piece);
        }
    }
    return best;
}

Polyline LotCollection::previewOutline(const std::vector<glm::vec2>& corners, const RoadNetwork& roads) const {
    return clipOutline(computeOutline(corners, roads), UINT32_MAX, roads);
}

void LotCollection::updateLot(uint32_t id, Lot& lot, const RoadNetwork& roads) {
    lot.outline = clipOutline(computeOutline(lot.corners, roads), id, roads);
    lot.layout = layoutLot(lot.outline, roads, id);
    // Ausbauten von Häusern, die es nach der Neuberechnung nicht mehr gibt, verwerfen
    for (auto it = lot.upgrades.begin(); it != lot.upgrades.end();) {
        it = it->first >= lot.layout.houses.size() ? lot.upgrades.erase(it) : std::next(it);
    }
    for (auto it = lot.absorbed.begin(); it != lot.absorbed.end();) {
        const bool gone = it->first >= lot.layout.houses.size() || it->second >= lot.layout.houses.size();
        it = gone ? lot.absorbed.erase(it) : std::next(it);
    }
}

namespace {
// Gleiche Ausrichtung (Häuser einer Zeile)
bool sameAxes(const LotLayout::House& a, const LotLayout::House& b) {
    return glm::dot(a.axisX, b.axisX) > 0.999f && glm::dot(a.axisY, b.axisY) > 0.999f;
}
// Grundfläche von h im Rahmen von ref: (min, max) entlang ref.axisX / ref.axisY
std::pair<glm::vec2, glm::vec2> boxIn(const LotLayout::House& ref, const LotLayout::House& h) {
    const glm::vec2 d = h.center - ref.center;
    const glm::vec2 c(glm::dot(d, ref.axisX), glm::dot(d, ref.axisY));
    return {c - h.halfSize, c + h.halfSize};
}
} // namespace

LotLayout::House LotCollection::mergedBase(const Lot& lot, size_t index) {
    const LotLayout::House& primary = lot.layout.houses[index];
    std::vector<const LotLayout::House*> members = {&primary};
    for (const auto& [member, owner] : lot.absorbed) {
        if (owner == index) {
            members.push_back(&lot.layout.houses[member]);
        }
    }
    if (members.size() == 1) {
        return primary;
    }
    // Gemeinsamer Baukörper: Rechteck um alle Grundflächen im Rahmen des Haupthauses
    glm::vec2 lo(1e9f);
    glm::vec2 hi(-1e9f);
    for (const LotLayout::House* m : members) {
        const auto [a, b] = boxIn(primary, *m);
        lo = glm::min(lo, a);
        hi = glm::max(hi, b);
    }
    LotLayout::House h = primary;
    const glm::vec2 mid = (lo + hi) * 0.5f;
    h.center = primary.center + primary.axisX * mid.x + primary.axisY * mid.y;
    h.halfSize = (hi - lo) * 0.5f;
    // Eine Seite ist angebaut, wenn ein Mitglied mit angebauter Seite genau auf dieser Außenkante liegt
    h.attached = {};
    for (const LotLayout::House* m : members) {
        const auto [a, b] = boxIn(primary, *m);
        const float eps = 0.05f;
        h.attached[0] = h.attached[0] || (m->attached[0] && a.y < lo.y + eps);
        h.attached[1] = h.attached[1] || (m->attached[1] && b.y > hi.y - eps);
        h.attached[2] = h.attached[2] || (m->attached[2] && a.x < lo.x + eps);
        h.attached[3] = h.attached[3] || (m->attached[3] && b.x > hi.x - eps);
        h.floors = std::max(h.floors, m->floors);
        if (h.shop == LotLayout::Side::None) {
            h.shop = m->shop;
        }
        h.attic = h.attic || m->attic;
    }
    return h;
}

LotLayout::House LotCollection::applyUpgrade(const Lot& lot, size_t index) {
    LotLayout::House h = mergedBase(lot, index);
    const auto it = lot.upgrades.find(static_cast<uint32_t>(index));
    if (it == lot.upgrades.end()) {
        return h;
    }
    h.type = it->second.type;
    h.floors = it->second.floors;
    if (h.type == BuildingType::Commercial && h.shop == LotLayout::Side::None && !h.attached[0]) {
        h.shop = LotLayout::Side::Front; // Geschäftshaus: Läden zur Straße
    }
    if (h.type == BuildingType::Tower || h.type == BuildingType::Skyscraper) {
        h.attic = false;
    }
    return h;
}

std::optional<LotLayout::House> LotCollection::houseAt(uint32_t lotId, uint32_t house) const {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || house >= it->second.layout.houses.size() || it->second.absorbed.count(house) > 0) {
        return std::nullopt;
    }
    return applyUpgrade(it->second, house);
}

std::vector<LotCollection::Neighbor> LotCollection::neighbors(uint32_t lotId, uint32_t house) const {
    std::vector<Neighbor> result;
    const auto it = m_lots.find(lotId);
    const std::optional<LotLayout::House> self = houseAt(lotId, house);
    if (!self) {
        return result;
    }
    const Lot& lot = it->second;
    for (size_t j = 0; j < lot.layout.houses.size(); ++j) {
        if (j == house || lot.absorbed.count(static_cast<uint32_t>(j)) > 0) {
            continue;
        }
        const LotLayout::House other = applyUpgrade(lot, j);
        if (!sameAxes(*self, other)) {
            continue;
        }
        const auto [a, b] = boxIn(*self, other);
        const glm::vec2 lo = -self->halfSize;
        const glm::vec2 hi = self->halfSize;
        const float touch = 0.35f;
        // Überlappung entlang der jeweils anderen Achse: mindestens die Hälfte des kleineren Hauses
        const float overlapX = std::min(b.x, hi.x) - std::max(a.x, lo.x);
        const float overlapY = std::min(b.y, hi.y) - std::max(a.y, lo.y);
        const bool alongY = overlapY > 0.5f * std::min(b.y - a.y, hi.y - lo.y);
        const bool alongX = overlapX > 0.5f * std::min(b.x - a.x, hi.x - lo.x);
        LotLayout::Side side = LotLayout::Side::None;
        if (alongY && std::abs(a.x - hi.x) < touch) side = LotLayout::Side::Right;
        else if (alongY && std::abs(b.x - lo.x) < touch) side = LotLayout::Side::Left;
        else if (alongX && std::abs(a.y - hi.y) < touch) side = LotLayout::Side::Back;
        else if (alongX && std::abs(b.y - lo.y) < touch) side = LotLayout::Side::Front;
        if (side != LotLayout::Side::None) {
            result.push_back({static_cast<uint32_t>(j), side, other.type});
        }
    }
    return result;
}

bool LotCollection::mergeWith(uint32_t lotId, uint32_t house, uint32_t other) {
    bool ok = false;
    for (const Neighbor& n : neighbors(lotId, house)) {
        ok = ok || n.house == other;
    }
    if (!ok) {
        return false;
    }
    Lot& lot = m_lots[lotId];
    const LotLayout::House before = applyUpgrade(lot, house);
    const LotLayout::House otherHouse = applyUpgrade(lot, other);
    // Was im Nachbarn steckte, gehört jetzt auch zum Haupthaus
    for (auto& [member, owner] : lot.absorbed) {
        if (owner == other) {
            owner = house;
        }
    }
    lot.absorbed[other] = house;
    lot.upgrades.erase(other);
    // Typ des Haupthauses bleibt, Höhe: das höhere der beiden
    const int floors = std::max(before.floors, otherHouse.floors);
    lot.upgrades[house] = {before.type, std::min(floors, stageInfo(before.type).maxFloors)};
    rebuildMesh();
    return true;
}

bool LotCollection::splitHouse(uint32_t lotId, uint32_t house) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end()) {
        return false;
    }
    bool changed = false;
    for (auto a = it->second.absorbed.begin(); a != it->second.absorbed.end();) {
        if (a->second == house) {
            a = it->second.absorbed.erase(a);
            changed = true;
        } else {
            ++a;
        }
    }
    if (changed) {
        rebuildMesh();
    }
    return changed;
}

int LotCollection::mergedCount(uint32_t lotId, uint32_t house) const {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end()) {
        return 0;
    }
    int n = 1;
    for (const auto& [member, owner] : it->second.absorbed) {
        n += owner == house ? 1 : 0;
    }
    return n;
}

bool LotCollection::isUpgraded(uint32_t lotId, uint32_t house) const {
    const auto it = m_lots.find(lotId);
    return it != m_lots.end() && it->second.upgrades.count(house) > 0;
}

bool LotCollection::changeFloors(uint32_t lotId, uint32_t house, int delta) {
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    if (!h) {
        return false;
    }
    const StageInfo& stage = stageInfo(h->type);
    const int floors = std::clamp(h->floors + delta, std::min(stage.minFloors, h->floors), stage.maxFloors);
    if (floors == h->floors) {
        return false;
    }
    m_lots[lotId].upgrades[house] = {h->type, floors};
    rebuildMesh();
    return true;
}

bool LotCollection::upgradeTo(uint32_t lotId, uint32_t house, BuildingType type) {
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    if (!h) {
        return false;
    }
    const std::vector<BuildingType>& next = stageInfo(h->type).next;
    if (std::find(next.begin(), next.end(), type) == next.end()) {
        return false;
    }
    const StageInfo& stage = stageInfo(type);
    m_lots[lotId].upgrades[house] = {type, std::clamp(h->floors + 1, stage.minFloors, stage.maxFloors)};
    rebuildMesh();
    return true;
}

void LotCollection::resetHouse(uint32_t lotId, uint32_t house) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end()) {
        return;
    }
    const bool upgraded = it->second.upgrades.erase(house) > 0;
    if (!splitHouse(lotId, house) && upgraded) {
        rebuildMesh();
    }
}

void LotCollection::buildHighRise(const LotLayout::House& house, const HouseSpec& base, const HouseStyle& style,
                                  int palette) {
    const bool sky = house.type == BuildingType::Skyscraper;
    const int podiumFloors = sky ? 3 : 2;
    const int crownFloors = sky ? std::max(2, house.floors / 6) : 0;
    const int shaftFloors = std::max(1, house.floors - podiumFloors - crownFloors);

    // Sockelbau: volle Grundfläche, Läden/Tür wie das ursprüngliche Haus
    HouseSpec podium = base;
    podium.floors = podiumFloors;
    podium.attic = false;
    float y = base.baseY + buildHouse(m_mesh, m_pieces, *m_kit, style, palette, podium);

    // Nächster Baukörper: zurückgesetzt; an Seiten ohne Rücksprung bleibt die Wand fensterlos (Nachbar)
    auto stacked = [&](float scale, float minHalf, int floors, uint32_t salt, bool attic) {
        const glm::vec2 h = base.halfSize;
        HouseSpec s = base;
        s.halfSize = glm::max(h * scale, glm::min(h, glm::vec2(minHalf)));
        const bool insetX = s.halfSize.x < h.x - 0.3f;
        const bool insetY = s.halfSize.y < h.y - 0.3f;
        s.attached = {base.attached[0] && !insetY, base.attached[1] && !insetY, base.attached[2] && !insetX,
                      base.attached[3] && !insetX};
        s.floors = floors;
        s.baseY = y;
        s.seed = base.seed * 7919u + salt;
        s.shopFacade = -1;
        s.door = false;
        s.attic = attic;
        y += buildHouse(m_mesh, m_pieces, *m_kit, style, palette, s);
    };
    stacked(0.78f, 2.6f, shaftFloors, 11u, !sky);
    if (sky) {
        stacked(0.55f, 2.2f, crownFloors, 23u, true); // Krone mit zurückgesetztem Dachgeschoss
    }
}

bool LotCollection::growRandom(uint32_t random) {
    // Kandidaten: alle Häuser, die in ihrer Stufe noch wachsen können
    // Fertig gewachsene Häuser (ganz hoch) wachsen selten mit einem gleichartigen Nachbarn zusammen
    std::vector<std::pair<uint32_t, uint32_t>> candidates;
    std::vector<std::pair<uint32_t, uint32_t>> grown;
    for (const auto& [id, lot] : m_lots) {
        for (size_t i = 0; i < lot.layout.houses.size(); ++i) {
            if (lot.absorbed.count(static_cast<uint32_t>(i)) > 0) {
                continue;
            }
            const LotLayout::House h = applyUpgrade(lot, i);
            (h.floors < stageInfo(h.type).maxFloors ? candidates : grown).emplace_back(id, static_cast<uint32_t>(i));
        }
    }
    const uint32_t r2 = random * 2654435761u + 97u;
    if (!grown.empty() && (candidates.empty() || (r2 >> 8) % 100u < 12u)) {
        const auto& pick = grown[random % grown.size()];
        const LotLayout::House self = *houseAt(pick.first, pick.second);
        for (const Neighbor& n : neighbors(pick.first, pick.second)) {
            if (n.type == self.type && n.side != LotLayout::Side::Front && n.side != LotLayout::Side::Back) {
                return mergeWith(pick.first, pick.second, n.house);
            }
        }
    }
    if (candidates.empty()) {
        return false;
    }
    const auto& pick = candidates[random % candidates.size()];
    return changeFloors(pick.first, pick.second, 1);
}

Polyline LotCollection::computeOutline(const std::vector<glm::vec2>& corners, const RoadNetwork& roads) {
    Polyline outline;
    const size_t n = corners.size();
    for (size_t i = 0; i < n; ++i) {
        const glm::vec2 c0 = corners[i];
        const glm::vec2 c1 = corners[(i + 1) % n];
        outline.push_back(c0);

        // Liegen beide Ecken auf demselben Straßenrand, folgt die Kante dem Rand
        for (const RoadNetwork::Boundary& boundary : roads.boundaries()) {
            const ClosestPoint p0 = closestPointOnPolyline(boundary.line, c0);
            if (p0.distance > kOnBoundary) {
                continue;
            }
            const ClosestPoint p1 = closestPointOnPolyline(boundary.line, c1);
            if (p1.distance > kOnBoundary) {
                continue;
            }
            const Polyline between = interiorPointsBetween(boundary.line, p0.arcLength, p1.arcLength);
            outline.insert(outline.end(), between.begin(), between.end());
            break;
        }
    }
    return removeDuplicatePoints(outline);
}

uint32_t LotCollection::add(std::vector<glm::vec2> corners, const RoadNetwork& roads) {
    if (corners.size() < 3) {
        return 0;
    }
    const uint32_t id = m_nextId++;
    Lot& lot = m_lots[id];
    lot.corners = std::move(corners);
    lot.color = kPlateColors[id % std::size(kPlateColors)];
    updateLot(id, lot, roads);
    if (lot.outline.empty()) {
        m_lots.erase(id); // liegt ganz auf Straßen oder anderen Grundstücken
        return 0;
    }
    rebuildMesh();
    return id;
}

void LotCollection::remove(uint32_t id) {
    if (m_lots.erase(id) > 0) {
        rebuildMesh();
    }
}

const Lot* LotCollection::lot(uint32_t id) const {
    auto it = m_lots.find(id);
    return it != m_lots.end() ? &it->second : nullptr;
}

uint32_t LotCollection::lotAt(glm::vec2 p) const {
    for (const auto& [id, lot] : m_lots) {
        if (pointInPolygon(lot.outline, p)) {
            return id;
        }
    }
    return 0;
}

std::optional<LotCollection::CornerRef> LotCollection::cornerNear(glm::vec2 p, float radius) const {
    std::optional<CornerRef> best;
    float bestDist = radius;
    for (const auto& [id, lot] : m_lots) {
        for (size_t i = 0; i < lot.corners.size(); ++i) {
            const float d = glm::distance(lot.corners[i], p);
            if (d <= bestDist) {
                bestDist = d;
                best = CornerRef{id, i};
            }
        }
    }
    return best;
}

void LotCollection::moveCorner(CornerRef ref, glm::vec2 position, const RoadNetwork& roads) {
    auto it = m_lots.find(ref.lot);
    if (it == m_lots.end() || ref.index >= it->second.corners.size()) {
        return;
    }
    if (glm::distance(it->second.corners[ref.index], position) < 1e-4f) {
        return; // Maus steht still: nichts neu berechnen
    }
    it->second.corners[ref.index] = position;
    // Dieses und alle jüngeren Grundstücke neu (die jüngeren werden an diesem beschnitten)
    for (auto later = it; later != m_lots.end(); ++later) {
        updateLot(later->first, later->second, roads);
    }
    rebuildMesh();
}

std::optional<glm::vec2> LotCollection::snapToCorner(glm::vec2 p, float radius,
                                                     std::optional<CornerRef> exclude) const {
    std::optional<glm::vec2> best;
    float bestDist = radius;
    for (const auto& [id, lot] : m_lots) {
        for (size_t i = 0; i < lot.corners.size(); ++i) {
            if (exclude && exclude->lot == id && exclude->index == i) {
                continue;
            }
            const float d = glm::distance(lot.corners[i], p);
            if (d <= bestDist) {
                bestDist = d;
                best = lot.corners[i];
            }
        }
    }
    return best;
}

std::optional<glm::vec2> LotCollection::snapToEdge(glm::vec2 p, float radius,
                                                   std::optional<uint32_t> excludeLot) const {
    std::optional<glm::vec2> best;
    float bestDist = radius;
    for (const auto& [id, lot] : m_lots) {
        if (excludeLot && *excludeLot == id) {
            continue;
        }
        Polyline closed = lot.outline;
        if (!closed.empty()) {
            closed.push_back(closed.front());
        }
        const ClosestPoint cp = closestPointOnPolyline(closed, p);
        if (cp.distance <= bestDist) {
            bestDist = cp.distance;
            best = cp.point;
        }
    }
    return best;
}

std::optional<LotCollection::RoadAlign> LotCollection::snapRoadAlong(glm::vec2 p, float radius,
                                                                     float halfWidth) const {
    std::optional<RoadAlign> bestCorner;
    float bestCornerDist = radius * 1.5f; // Ecken haben Vorrang, etwas größerer Fangbereich
    std::optional<RoadAlign> bestLine;
    float bestLineDist = radius;
    constexpr float kExtend = 60.0f; // Linie darf über das Grundstück hinaus weiterlaufen

    for (const auto& [id, lot] : m_lots) {
        const Polyline& o = lot.outline;
        const size_t n = o.size();
        if (n < 3) {
            continue;
        }
        const float orientation = signedArea(o) >= 0.0f ? 1.0f : -1.0f;
        auto dirOf = [&](size_t i) { return glm::normalize(o[(i + 1) % n] - o[i]); };
        auto outward = [&](size_t i) {
            const glm::vec2 d = dirOf(i);
            return glm::vec2(d.y, -d.x) * orientation;
        };

        for (size_t i = 0; i < n; ++i) {
            const glm::vec2 a = o[i];
            const glm::vec2 b = o[(i + 1) % n];
            const float len = glm::distance(a, b);
            if (len < 1.5f) {
                continue;
            }
            const glm::vec2 d = (b - a) / len;
            const glm::vec2 nrm = outward(i);

            // Außenecke: Punkt, an dem die Straße um die Ecke biegt (Gehrung)
            const size_t prev = (i + n - 1) % n;
            const glm::vec2 np = outward(prev);
            const glm::vec2 dp = dirOf(prev);
            const bool convex = (dp.x * d.y - dp.y * d.x) * orientation > 0.0f;
            const float denom = 1.0f + glm::dot(np, nrm);
            if (convex && denom > 0.2f) {
                const glm::vec2 cornerPoint = a + (np + nrm) / denom * halfWidth;
                const float dist = std::min(glm::distance(p, cornerPoint), glm::distance(p, a));
                if (dist < bestCornerDist) {
                    bestCornerDist = dist;
                    bestCorner = RoadAlign{cornerPoint, true};
                }
            }

            // Kante: Straßenmitte im Abstand halfWidth parallel zur Kante (auch verlängert)
            const glm::vec2 lineStart = a + nrm * halfWidth;
            const float t = std::clamp(glm::dot(p - lineStart, d), -kExtend, len + kExtend);
            const glm::vec2 onLine = lineStart + d * t;
            const glm::vec2 onEdge = a + d * t;
            // Fangen, wenn die Maus nahe an der Mittellinie ODER an der Kante selbst ist
            const float dist = std::min(glm::distance(p, onLine), glm::distance(p, onEdge));
            if (dist < bestLineDist) {
                bestLineDist = dist;
                bestLine = RoadAlign{onLine, false};
            }
        }
    }
    return bestCorner ? bestCorner : bestLine;
}

int LotCollection::cutByRoad(const Polyline& centerline, float halfWidth, const RoadNetwork& roads) {
    if (centerline.size() < 2) {
        return 0;
    }
    // Fläche der Straße als Polygon. Minimal schmaler als die Straße, damit
    // Grundstücke, die nur bündig anliegen, nicht berührt werden.
    const float hw = halfWidth - 0.01f;
    Polyline band = offsetPolyline(centerline, hw);
    const Polyline right = offsetPolyline(centerline, -hw);
    band.insert(band.end(), right.rbegin(), right.rend());

    int cut = 0;
    std::vector<uint32_t> ids;
    for (const auto& [id, lot] : m_lots) {
        ids.push_back(id);
    }
    for (uint32_t id : ids) {
        const Lot original = m_lots.at(id);
        const std::vector<Polyline> pieces = polygonDifference(original.outline, band);
        if (pieces.size() == 1 && pieces[0].size() == removeDuplicatePoints(original.outline, 1e-4f).size()) {
            continue; // nicht berührt
        }
        ++cut;
        m_lots.erase(id);
        for (const Polyline& piece : pieces) {
            if (std::abs(signedArea(piece)) < 6.0f) {
                continue; // Splitter
            }
            const uint32_t newId = m_nextId++;
            Lot& lot = m_lots[newId];
            lot.corners = piece; // Ecken = Umriss (Kurvenpunkte am Straßenrand bleiben erhalten)
            lot.color = original.color;
            updateLot(newId, lot, roads);
        }
    }
    if (cut > 0) {
        rebuildMesh();
    }
    return cut;
}

void LotCollection::rebuildOutlines(const RoadNetwork& roads) {
    for (auto& [id, lot] : m_lots) {
        updateLot(id, lot, roads);
    }
    rebuildMesh();
}

void LotCollection::setKit(const Kit* kit) {
    m_kit = kit;
    rebuildMesh();
}

void LotCollection::rebuildMesh() {
    ++m_version;
    m_mesh = {};
    m_pieces.clear();
    m_hits.clear();
    for (const auto& [id, lot] : m_lots) {
        // Bodenplatte über das ganze Grundstück: Gehwegplatten, Rand aus Stein
        size_t mark = m_mesh.vertices.size();
        appendPolygon(m_mesh, lot.outline, kLotHeight, lot.color);
        m_mesh.setMaterial(mark, materialValue(Material::Slabs));
        mark = m_mesh.vertices.size();
        appendPolygonWalls(m_mesh, lot.outline, 0.0f, kLotHeight, lot.color * 0.92f);
        m_mesh.setMaterial(mark, materialValue(Material::Stone));

        // Gärten und Innenhöfe: Wiese
        mark = m_mesh.vertices.size();
        for (const LotLayout::Patch& patch : lot.layout.green) {
            if (patch.outline.size() >= 3) {
                appendPolygon(m_mesh, patch.outline, kLotHeight + 0.02f, patch.courtyard ? kCourtyard : kGarden);
            } else {
                appendFlatQuad(m_mesh, patch.corners[0], patch.corners[1], patch.corners[2], patch.corners[3],
                               kLotHeight + 0.02f, patch.courtyard ? kCourtyard : kGarden);
            }
        }
        m_mesh.setMaterial(mark, materialValue(Material::Grass));

        // Hecken zwischen den Gärten
        mark = m_mesh.vertices.size();
        for (const LotLayout::Hedge& hedge : lot.layout.hedges) {
            appendOrientedBox(m_mesh, hedge.center, lot.layout.axisX, lot.layout.axisY, hedge.halfSize, kLotHeight,
                              kLotHeight + 0.9f, kHedge);
        }
        m_mesh.setMaterial(mark, materialValue(Material::Hedge));

        for (size_t houseIndex = 0; houseIndex < lot.layout.houses.size(); ++houseIndex) {
            if (lot.absorbed.count(static_cast<uint32_t>(houseIndex)) > 0) {
                continue; // steckt in einem zusammengewachsenen Haus
            }
            const LotLayout::House house = applyUpgrade(lot, houseIndex);
            if (m_kit == nullptr || m_kit->pieces().empty()) {
                appendHouse(m_mesh, house, kLotHeight); // ohne Kit: Boxen in Typfarbe
                continue;
            }
            // Echtes Haus aus dem Bauteil-Kit: Stil und Farbvariante je nach Gebäudetyp
            const TypeLook& look = lookFor(house.type);
            const uint32_t colorSeed = look.colorPerUnit ? house.seed * 2654435761u : id * 2246822519u + 17u;
            const int palette = pickPalette(look.families, colorSeed >> 4);

            HouseSpec spec;
            spec.center = house.center;
            spec.axisX = house.axisX;
            spec.axisY = house.axisY;
            spec.halfSize = house.halfSize;
            spec.floors = house.floors;
            spec.baseY = kLotHeight;
            spec.seed = house.seed;
            spec.attached = house.attached;
            spec.attic = house.attic;
            spec.shopFacade = house.shop == LotLayout::Side::None ? -1 : static_cast<int>(house.shop);
            // Tür nur, wenn die Vorderseite frei ist und das Haus vorne an der Straße/am Weg liegt
            spec.door = !house.attached[0];
            const size_t firstVertex = m_mesh.vertices.size();
            const HouseStyle& style = *findStyle(look.style);
            if (house.type == BuildingType::Tower || house.type == BuildingType::Skyscraper) {
                buildHighRise(house, spec, style, palette);
            } else {
                buildHouse(m_mesh, m_pieces, *m_kit, style, palette, spec);
            }

            // Hitbox aus der tatsächlich gebauten Form messen (mit Dach, Erker, Turm)
            HouseHit hit;
            hit.lot = id;
            hit.house = static_cast<uint32_t>(houseIndex);
            hit.center = house.center;
            hit.axisX = house.axisX;
            hit.axisY = house.axisY;
            hit.baseY = kLotHeight;
            glm::vec2 ext = house.halfSize;
            float top = kLotHeight + 1.0f;
            for (size_t v = firstVertex; v < m_mesh.vertices.size(); ++v) {
                const glm::vec3 p = m_mesh.vertices[v].position;
                const glm::vec2 d = glm::vec2(p.x, p.z) - house.center;
                ext.x = std::max(ext.x, std::abs(glm::dot(d, house.axisX)));
                ext.y = std::max(ext.y, std::abs(glm::dot(d, house.axisY)));
                top = std::max(top, p.y);
            }
            hit.halfSize = ext;
            hit.topY = top;
            hit.type = house.type;
            hit.floors = house.floors;
            hit.palette = palette;
            m_hits.push_back(hit);
        }
        if (m_kit != nullptr && !m_kit->pieces().empty()) {
            addNature(id, lot);
        }
    }
}

// ---------------------------------------------------------------------------
// Strahl gegen Haus-Hitboxen (gedrehte Quader)
// ---------------------------------------------------------------------------
namespace {

// Liefert Eintrittsabstand (oder Austritt, wenn der Strahl im Quader beginnt); <0 = kein Treffer
float rayVsHouse(const LotCollection::HouseHit& h, glm::vec3 origin, glm::vec3 dir) {
    const glm::vec2 o2 = glm::vec2(origin.x, origin.z) - h.center;
    const glm::vec2 d2(dir.x, dir.z);
    const glm::vec3 o(glm::dot(o2, h.axisX), origin.y, glm::dot(o2, h.axisY));
    const glm::vec3 d(glm::dot(d2, h.axisX), dir.y, glm::dot(d2, h.axisY));
    const glm::vec3 lo(-h.halfSize.x, h.baseY, -h.halfSize.y);
    const glm::vec3 hi(h.halfSize.x, h.topY, h.halfSize.y);
    float tMin = -1e30f;
    float tMax = 1e30f;
    for (int a = 0; a < 3; ++a) {
        if (std::abs(d[a]) < 1e-8f) {
            if (o[a] < lo[a] || o[a] > hi[a]) {
                return -1.0f;
            }
            continue;
        }
        float t0 = (lo[a] - o[a]) / d[a];
        float t1 = (hi[a] - o[a]) / d[a];
        if (t0 > t1) {
            std::swap(t0, t1);
        }
        tMin = std::max(tMin, t0);
        tMax = std::min(tMax, t1);
        if (tMin > tMax) {
            return -1.0f;
        }
    }
    if (tMax < 0.0f) {
        return -1.0f;
    }
    return tMin >= 0.0f ? tMin : 0.0f; // im Quader gestartet: sofort getroffen
}

} // namespace

std::optional<LotCollection::HouseHit> LotCollection::pickHouse(glm::vec3 origin, glm::vec3 dir, float* tOut) const {
    std::optional<HouseHit> best;
    float bestT = 1e30f;
    for (const HouseHit& h : m_hits) {
        const float t = rayVsHouse(h, origin, dir);
        if (t >= 0.0f && t < bestT) {
            bestT = t;
            best = h;
        }
    }
    if (tOut) {
        *tOut = bestT;
    }
    return best;
}

float LotCollection::firstHit(glm::vec3 origin, glm::vec3 dir, float maxT) const {
    float best = maxT;
    for (const HouseHit& h : m_hits) {
        const float t = rayVsHouse(h, origin, dir);
        if (t > 0.0f && t < best) { // t == 0: Ziel steht im Haus -> ignorieren
            best = t;
        }
    }
    return best;
}

float LotCollection::clearHeightAt(glm::vec2 p, float margin) const {
    float top = 0.0f;
    for (const HouseHit& h : m_hits) {
        const glm::vec2 d = p - h.center;
        const float lx = std::abs(glm::dot(d, h.axisX));
        const float ly = std::abs(glm::dot(d, h.axisY));
        if (lx <= h.halfSize.x + margin && ly <= h.halfSize.y + margin) {
            top = std::max(top, h.topY + 1.0f); // etwas Luft über dem Dach
        }
    }
    return top;
}

// ---------------------------------------------------------------------------
// Winterbäume und -büsche (kahle Laubbäume, Fichten, Eiben, Hagebutten): in Gärten, Innenhöfen
// und als Straßenbäume vorne
// ---------------------------------------------------------------------------
void LotCollection::addNature(uint32_t id, const Lot& lot) {
    auto rnd = [&](uint32_t a, uint32_t b) {
        uint32_t x = id * 2654435761u ^ a * 2246822519u ^ b * 3266489917u;
        x ^= x >> 15;
        x *= 0x2c1b3c6dU;
        x ^= x >> 12;
        x *= 0x297a2d39U;
        x ^= x >> 15;
        return static_cast<float>(x & 0xFFFF) / 65535.0f;
    };
    struct Kind {
        const char* piece;
        float weight;
        float clearance; // Mindestabstand zu Häusern
    };
    const Kind gardenKinds[] = {{"tree_round", 2.5f, 2.6f},   {"tree_round_b", 1.6f, 2.6f}, {"tree_poplar", 0.8f, 1.8f},
                                {"tree_conifer", 1.6f, 2.0f}, {"tree_fir", 0.6f, 2.4f},    {"bush", 2.2f, 1.0f},
                                {"bush_berry", 1.4f, 1.0f}};
    auto pickKind = [&](float r) -> const Kind& {
        float total = 0.0f;
        for (const Kind& k : gardenKinds) total += k.weight;
        float acc = 0.0f;
        for (const Kind& k : gardenKinds) {
            acc += k.weight / total;
            if (r <= acc) return k;
        }
        return gardenKinds[0];
    };

    std::vector<glm::vec2> placed;
    auto houseDistance = [&](glm::vec2 p) {
        float best = 1e30f;
        for (const LotLayout::House& h : lot.layout.houses) {
            const glm::vec2 d = p - h.center;
            const glm::vec2 q(std::abs(glm::dot(d, h.axisX)) - h.halfSize.x, std::abs(glm::dot(d, h.axisY)) - h.halfSize.y);
            best = std::min(best, glm::length(glm::max(q, glm::vec2(0.0f))) + std::min(std::max(q.x, q.y), 0.0f));
        }
        return best;
    };
    auto plant = [&](const char* piece, glm::vec2 p, float scale, uint32_t salt) {
        const int index = m_kit->pieceIndex(piece);
        if (index < 0) {
            return;
        }
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(p.x, kLotHeight + 0.02f, p.y));
        m = glm::rotate(m, rnd(salt, 91u) * 6.2831853f, glm::vec3(0, 1, 0));
        m = glm::scale(m, glm::vec3(scale, scale * (0.9f + 0.25f * rnd(salt, 92u)), scale));
        m_pieces.push_back({index, m, pickNaturePalette(static_cast<uint32_t>(rnd(salt, 93u) * 1000.0f))});
        placed.push_back(p);
    };
    auto tooClose = [&](glm::vec2 p, float d) {
        for (glm::vec2 q : placed) {
            if (glm::distance(p, q) < d) return true;
        }
        return false;
    };

    // Gärten und Innenhöfe: zufällige Punkte in den grünen Flächen
    constexpr float kTreesPerSquareMeter = 0.02f;
    uint32_t salt = 1;
    for (size_t pi = 0; pi < lot.layout.green.size(); ++pi) {
        const LotLayout::Patch& patch = lot.layout.green[pi];
        const glm::vec2 e1 = patch.corners[1] - patch.corners[0];
        const glm::vec2 e2 = patch.corners[3] - patch.corners[0];
        const float area = std::abs(e1.x * e2.y - e1.y * e2.x);
        float expected = area * kTreesPerSquareMeter * (patch.courtyard ? 0.7f : 1.0f);
        while (expected > 0.0f) {
            const uint32_t s = salt++;
            if (expected < 1.0f && rnd(s, 1u) > expected) {
                break;
            }
            expected -= 1.0f;
            const glm::vec2 p = patch.corners[0] + e1 * rnd(s, 2u) + e2 * rnd(s, 3u);
            const Kind& kind = pickKind(rnd(s, 4u));
            const float scale = 0.75f + 0.5f * rnd(s, 5u);
            if (houseDistance(p) < kind.clearance * scale || tooClose(p, 2.2f * scale)) {
                continue;
            }
            bool nearHedge = false;
            for (const LotLayout::Hedge& h : lot.layout.hedges) {
                if (glm::distance(p, h.center) < h.halfSize.y + 0.4f &&
                    std::abs(glm::dot(p - h.center, lot.layout.axisX)) < 0.9f) {
                    nearHedge = true;
                    break;
                }
            }
            if (!nearHedge) {
                plant(kind.piece, p, scale, s);
            }
        }
    }

    // Straßenbäume (Allee) auf dem Gehweg
    for (size_t i = 0; i < lot.layout.streetTrees.size(); ++i) {
        const glm::vec2 p = lot.layout.streetTrees[i];
        if (houseDistance(p) > 0.4f) {
            plant(rnd(static_cast<uint32_t>(i), 7u) < 0.8f ? "tree_round" : "tree_poplar", p, 0.75f + 0.15f * rnd(static_cast<uint32_t>(i), 8u),
                  1000u + static_cast<uint32_t>(i));
        }
    }
}

} // namespace tt
