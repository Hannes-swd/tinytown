#include "city/Lots.h"

#include "city/RoadNetwork.h"
#include "city/Terrain.h"
#include "city/HouseStyle.h"
#include "render/Materials.h"
#include "game/Hitch.h"
#include "geometry/Clipping.h"
#include "geometry/Polygon.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <deque>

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

Polyline LotCollection::clipOutline(const Polyline& outline, uint32_t olderThan, const RoadNetwork& roads,
                                    ClipReport* report) const {
    if (outline.size() < 3) {
        return {};
    }
    if (report != nullptr) {
        report->simple = isSimplePolygon(outline);
    }
    const Bounds bounds = boundsOf(outline);
    std::vector<Polyline> pieces{outline};
    auto subtract = [&](const Polyline& area) {
        if (!bounds.overlaps(boundsOf(area))) {
            return;
        }
        std::vector<Polyline> next;
        for (const Polyline& piece : pieces) {
            bool ok = true;
            for (Polyline& part : polygonDifference(piece, area, &ok)) {
                next.push_back(std::move(part));
            }
            if (!ok && report != nullptr) {
                report->clipOk = false;
            }
        }
        pieces = std::move(next);
    };

    // Straßen und Kreuzungen haben Vorrang
    for (const Polyline& area : roads.areas()) {
        subtract(area);
    }
    if (report != nullptr) {
        report->roadPieces = 0;
        for (const Polyline& piece : pieces) {
            report->roadPieces += std::abs(signedArea(piece)) > 6.0f ? 1 : 0;
        }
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

Polyline LotCollection::previewOutline(const std::vector<glm::vec2>& corners, const RoadNetwork& roads,
                                       const std::vector<bool>& curved, ClipReport* report) const {
    return clipOutline(computeOutline(corners, roads, curved), UINT32_MAX, roads, report);
}

namespace {
// Runder Platz: in der Mitte ein Bauplatz (Brunnen), Bäume im Ring am Rand, keine Häuser
LotLayout layoutPlaza(const Polyline& outline) {
    LotLayout out;
    if (outline.size() < 3) {
        return out;
    }
    glm::vec2 c(0.0f);
    for (glm::vec2 p : outline) {
        c += p / static_cast<float>(outline.size());
    }
    const float r = std::sqrt(std::abs(signedArea(outline)) / 3.14159265f); // Radius eines gleich großen Kreises
    float slotHalf = 0.0f;
    if (r >= 6.5f && pointInPolygon(outline, c)) {
        for (float s = std::min(r * 0.42f, 9.0f); s >= 4.0f; s -= 0.25f) {
            bool fits = true;
            for (glm::vec2 o : {glm::vec2(-1, -1), glm::vec2(1, -1), glm::vec2(1, 1), glm::vec2(-1, 1)}) {
                fits = fits && pointInPolygon(outline, c + o * (s + 0.5f));
            }
            if (fits) {
                slotHalf = s;
                break;
            }
        }
    }
    if (slotHalf > 0.0f) {
        LotLayout::GardenSlot slot;
        slot.center = c;
        slot.halfSize = glm::vec2(slotHalf);
        out.gardenSlots.push_back(slot);
    }
    // Baumring: etwa alle 7 m, 2,5 m vom Rand, nicht auf dem Brunnenplatz
    const Polyline ring = insetPolygon(outline, 2.5f);
    float walked = 3.5f;
    for (size_t i = 0; i < ring.size(); ++i) {
        const glm::vec2 a = ring[i];
        const glm::vec2 b = ring[(i + 1) % ring.size()];
        const float len = glm::distance(a, b);
        while (walked < len) {
            const glm::vec2 p = glm::mix(a, b, walked / len);
            const glm::vec2 d = glm::abs(p - c);
            if (pointInPolygon(outline, p) && (slotHalf <= 0.0f || std::max(d.x, d.y) > slotHalf + 1.5f)) {
                out.streetTrees.push_back(p);
            }
            walked += 7.0f;
        }
        walked -= len;
    }
    return out;
}
} // namespace

uint32_t LotCollection::addPlaza(std::vector<glm::vec2> corners, const RoadNetwork& roads) {
    if (corners.size() < 3) {
        return 0;
    }
    const uint32_t id = m_nextId++;
    Lot& lot = m_lots[id];
    lot.curved.assign(corners.size(), true);
    lot.corners = std::move(corners);
    glm::vec2 mid(0.0f);
    for (glm::vec2 p : lot.corners) {
        mid += p / static_cast<float>(lot.corners.size());
    }
    lot.cityStyle = cityStyleFor(mid, id);
    lot.color = glm::vec3(0.70f, 0.66f, 0.60f); // Pflaster
    lot.plaza = true;
    updateLot(id, lot, roads);
    if (lot.outline.empty()) {
        m_lots.erase(id);
        return 0;
    }
    if (!lot.layout.gardenSlots.empty()) {
        lot.addons[0] = {AddonKind::TownSquare, 2}; // Brunnen und Laternen
    }
    m_fresh.push_back({id, kAllHouses});
    rebuildMesh();
    return id;
}

void LotCollection::remapAddons(Lot& lot, const std::vector<LotLayout::GardenSlot>& oldSlots) {
    const auto& slots = lot.layout.gardenSlots;
    if (lot.addons.empty() || oldSlots.empty()) {
        // Erstes Aufteilen (z.B. nach dem Laden): Platz-Nummern gelten unverändert
        for (auto a = lot.addons.begin(); a != lot.addons.end();) {
            a = a->first >= slots.size() ? lot.addons.erase(a) : std::next(a);
        }
        return;
    }
    // Anbauten nach Größe absteigend vergeben (große zuerst an den passendsten Platz)
    std::vector<std::pair<uint32_t, GardenAddon>> list(lot.addons.begin(), lot.addons.end());
    std::sort(list.begin(), list.end(), [&](const auto& a, const auto& b) {
        const auto area = [&](uint32_t s) {
            return s < oldSlots.size() ? oldSlots[s].halfSize.x * oldSlots[s].halfSize.y : 0.0f;
        };
        return area(a.first) > area(b.first);
    });
    std::map<uint32_t, GardenAddon> next;
    for (const auto& [oldSlot, addon] : list) {
        if (oldSlot >= oldSlots.size()) {
            continue;
        }
        const LotLayout::GardenSlot& o = oldSlots[oldSlot];
        const float reach = std::max(4.0f, std::max(o.halfSize.x, o.halfSize.y) * 1.5f);
        float best = reach * reach;
        int bestSlot = -1;
        for (size_t s = 0; s < slots.size(); ++s) {
            if (next.count(static_cast<uint32_t>(s)) != 0 || slots[s].courtyard != o.courtyard) {
                continue;
            }
            const glm::vec2 d = slots[s].center - o.center;
            const float dist = glm::dot(d, d);
            if (dist < best) {
                best = dist;
                bestSlot = static_cast<int>(s);
            }
        }
        if (bestSlot >= 0) {
            next[static_cast<uint32_t>(bestSlot)] = addon;
        }
    }
    lot.addons = std::move(next);
}

void LotCollection::updateLot(uint32_t id, Lot& lot, const RoadNetwork& roads) {
    // Garten-Bauplätze vor der Neuaufteilung merken: Anbauten wandern danach zum nächstgelegenen neuen Platz,
    // statt über die Platz-Nummer verloren zu gehen oder am falschen Ort zu landen
    const std::vector<LotLayout::GardenSlot> oldSlots = lot.layout.gardenSlots;
    lot.outline = clipOutline(computeOutline(lot.corners, roads, lot.curved), id, roads);
    lot.boundsMin = glm::vec2(1e30f);
    lot.boundsMax = glm::vec2(-1e30f);
    for (const glm::vec2 p : lot.outline) {
        lot.boundsMin = glm::min(lot.boundsMin, p);
        lot.boundsMax = glm::max(lot.boundsMax, p);
    }
    lot.layout = lot.plaza ? layoutPlaza(lot.outline) : layoutLot(lot.outline, roads, id, layoutModeFor(lot.cityStyle));
    if (lot.plaza) {
        lot.civic = CivicType::None;
        lot.upgrades.clear();
        lot.absorbed.clear();
        lot.shapes.clear();
        if (lot.layout.gardenSlots.empty()) {
            lot.addons.clear();
        }
    }
    if (lot.civic != CivicType::None) {
        // Öffentliches Gebäude: ein Hauptgebäude (wächst mit der Fläche), Rest wird Hof
        lot.layout = layoutCivic(lot.outline, lot.layout, lot.civic, lot.civicLevel, id * 2654435761u + 7u);
        lot.upgrades.clear();
        lot.absorbed.clear();
    }
    remapAddons(lot, oldSlots);
    // Ausbauten von Häusern, die es nach der Neuberechnung nicht mehr gibt, verwerfen
    // (Blöcke des Blockrands: nur solche, deren Blocknummer es nicht mehr gibt)
    const auto gone = [&lot](uint32_t key) {
        return isBlock(key) ? blockIndex(key) >= lot.layout.blocks.size() : key >= lot.layout.houses.size();
    };
    for (auto it = lot.upgrades.begin(); it != lot.upgrades.end();) {
        it = gone(it->first) ? lot.upgrades.erase(it) : std::next(it);
    }
    for (auto it = lot.unbuilt.begin(); it != lot.unbuilt.end();) {
        it = gone(*it) ? lot.unbuilt.erase(it) : std::next(it);
    }
    for (auto it = lot.facades.begin(); it != lot.facades.end();) {
        it = isBlock(it->first) && gone(it->first) ? lot.facades.erase(it) : std::next(it);
    }
    for (auto it = lot.ruins.begin(); it != lot.ruins.end();) {
        it = isBlock(*it) && gone(*it) ? lot.ruins.erase(it) : std::next(it);
    }
    for (auto it = lot.absorbed.begin(); it != lot.absorbed.end();) {
        const bool gone = it->first >= lot.layout.houses.size() || it->second >= lot.layout.houses.size();
        it = gone ? lot.absorbed.erase(it) : std::next(it);
    }
    // Geformte Häuser: Form verwerfen, wenn das Haus nach der Neuberechnung anders liegt
    for (auto it = lot.shapes.begin(); it != lot.shapes.end();) {
        const bool gone = lot.civic != CivicType::None || it->first >= lot.layout.houses.size() ||
                          !sameFrame(it->second, lot.layout.houses[it->first]);
        it = gone ? lot.shapes.erase(it) : std::next(it);
    }
    computeTerraces(lot);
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

LotLayout::House LotCollection::blockHouse(const Lot& lot, size_t index) {
    const LotLayout::Block& blk = lot.layout.blocks[index];
    LotLayout::House h;
    h.type = blk.type;
    h.floors = blk.floors;
    // Rahmen: x entlang der Straße, y von der Straße weg (wie beim Bauen)
    const glm::vec2 ay = -blk.street;
    const glm::vec2 ax(-ay.y, ay.x);
    glm::vec2 lo(1e9f);
    glm::vec2 hi(-1e9f);
    for (glm::vec2 q : blk.outline) {
        const glm::vec2 l(glm::dot(q, ax), glm::dot(q, ay));
        lo = glm::min(lo, l);
        hi = glm::max(hi, l);
    }
    h.center = ax * ((lo.x + hi.x) * 0.5f) + ay * ((lo.y + hi.y) * 0.5f);
    h.axisX = ax;
    h.axisY = ay;
    h.halfSize = glm::max((hi - lo) * 0.5f, glm::vec2(2.0f));
    h.shop = blk.shop ? LotLayout::Side::Front : LotLayout::Side::None;
    h.attached = {false, false, true, true};
    h.seed = blk.seed;
    const auto up = lot.upgrades.find(blockId(index));
    if (up != lot.upgrades.end()) {
        h.type = up->second.type;
        h.floors = up->second.floors;
        if (h.type == BuildingType::Commercial) {
            h.shop = LotLayout::Side::Front; // Geschäftshaus: Läden zur Straße
        }
    }
    h.height = 3.0f * static_cast<float>(h.floors);
    return h;
}

bool LotCollection::hasHouse(uint32_t lotId, uint32_t house) const {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end()) {
        return false;
    }
    return isBlock(house) ? blockIndex(house) < it->second.layout.blocks.size() : house < it->second.layout.houses.size();
}

bool LotCollection::isShop(uint32_t lotId, uint32_t house) const {
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    return h && h->shop != LotLayout::Side::None;
}

std::vector<BuildingType> LotCollection::nextStages(uint32_t lotId, uint32_t house) const {
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    if (!h) {
        return {};
    }
    std::vector<BuildingType> next = stageInfo(h->type).next;
    if (isBlock(house)) {
        // Blöcke stehen in der Häuserzeile: nur Typen, die als Blockrand-Haus gebaut werden können
        std::erase_if(next, [](BuildingType t) {
            return t != BuildingType::Apartment && t != BuildingType::Commercial;
        });
    }
    return next;
}

std::optional<LotLayout::House> LotCollection::houseAt(uint32_t lotId, uint32_t house) const {
    const auto it = m_lots.find(lotId);
    if (it != m_lots.end() && it->second.unbuilt.count(house) > 0) {
        return std::nullopt; // Zone: noch nicht gebaut
    }
    if (it != m_lots.end() && isBlock(house)) {
        if (blockIndex(house) >= it->second.layout.blocks.size() || it->second.civic != CivicType::None) {
            return std::nullopt;
        }
        return blockHouse(it->second, blockIndex(house));
    }
    if (it == m_lots.end() || house >= it->second.layout.houses.size() || it->second.absorbed.count(house) > 0) {
        return std::nullopt;
    }
    return applyUpgrade(it->second, house);
}

std::vector<LotCollection::Neighbor> LotCollection::neighbors(uint32_t lotId, uint32_t house) const {
    std::vector<Neighbor> result;
    const auto it = m_lots.find(lotId);
    const std::optional<LotLayout::House> self = houseAt(lotId, house);
    if (!self || isBlock(house)) {
        return result; // Blöcke des Blockrands wachsen nicht zusammen
    }
    const Lot& lot = it->second;
    if (validShape(lot, house)) {
        return result; // geformte Häuser wachsen nicht mit Nachbarn zusammen
    }
    for (size_t j = 0; j < lot.layout.houses.size(); ++j) {
        if (j == house || lot.absorbed.count(static_cast<uint32_t>(j)) > 0 || validShape(lot, j)) {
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
    lot.shapes.erase(house);
    lot.shapes.erase(other);
    // Typ des Haupthauses bleibt, Höhe: das höhere der beiden
    const int floors = std::max(before.floors, otherHouse.floors);
    lot.upgrades[house] = {before.type, std::min(floors, stageInfo(before.type).maxFloors)};
    m_fresh.push_back({lotId, house});
    rebuildMesh(lotId);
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
        rebuildMesh(lotId);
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
    if (delta > 0) {
        m_fresh.push_back({lotId, house}); // Aufstocken: Bauanimation
    }
    rebuildMesh(lotId);
    return true;
}

bool LotCollection::upgradeTo(uint32_t lotId, uint32_t house, BuildingType type) {
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    if (!h) {
        return false;
    }
    const std::vector<BuildingType> next = nextStages(lotId, house);
    if (std::find(next.begin(), next.end(), type) == next.end()) {
        return false;
    }
    const StageInfo& stage = stageInfo(type);
    m_lots[lotId].upgrades[house] = {type, std::clamp(h->floors + 1, stage.minFloors, stage.maxFloors)};
    m_fresh.push_back({lotId, house});
    rebuildMesh(lotId);
    return true;
}

void LotCollection::resetHouse(uint32_t lotId, uint32_t house) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end()) {
        return;
    }
    const bool upgraded = it->second.upgrades.erase(house) > 0;
    if (!splitHouse(lotId, house) && upgraded) {
        rebuildMesh(lotId);
    }
}

bool LotCollection::setRuin(uint32_t lotId, uint32_t house, bool ruin) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || it->second.civic != CivicType::None || !hasHouse(lotId, house)) {
        return false;
    }
    Lot& lot = it->second;
    if (ruin == (lot.ruins.count(house) > 0)) {
        return false;
    }
    if (ruin) {
        lot.ruins.insert(house);
    } else {
        lot.ruins.erase(house);
        m_fresh.push_back({lotId, house}); // Wiederaufbau mit Bauanimation
    }
    rebuildMesh(lotId);
    return true;
}

// ---------------------------------------------------------------------------
// Haus formen
// ---------------------------------------------------------------------------
namespace {
// Überlappen sich zwei gedrehte Rechtecke? (Trennachsen-Test)
bool boxesOverlap(glm::vec2 ca, glm::vec2 ax, glm::vec2 ay, glm::vec2 ha, glm::vec2 cb, glm::vec2 bx, glm::vec2 by,
                  glm::vec2 hb) {
    const glm::vec2 d = cb - ca;
    for (glm::vec2 axis : {ax, ay, bx, by}) {
        const float ra = ha.x * std::abs(glm::dot(ax, axis)) + ha.y * std::abs(glm::dot(ay, axis));
        const float rb = hb.x * std::abs(glm::dot(bx, axis)) + hb.y * std::abs(glm::dot(by, axis));
        if (std::abs(glm::dot(d, axis)) >= ra + rb) {
            return false;
        }
    }
    return true;
}

// Grundflächen eines geformten Hauses (Welt-Mitte, halbe Größe im Rahmen des Hauses):
// Flügel und Blöcke (Blöcke als umschließendes Rechteck)
std::vector<std::pair<glm::vec2, glm::vec2>> shapeFootprints(const HouseShape& s) {
    std::vector<std::pair<glm::vec2, glm::vec2>> out;
    for (const WingBox& w : shapeWings(s)) {
        out.emplace_back(shapeWorld(s, w.center()), w.half());
    }
    for (const HouseShape::FreeBlock& b : s.blocks) {
        if (b.poly.empty()) {
            continue;
        }
        glm::vec2 lo = b.poly[0];
        glm::vec2 hi = b.poly[0];
        for (glm::vec2 p : b.poly) {
            lo = glm::min(lo, p);
            hi = glm::max(hi, p);
        }
        out.emplace_back(shapeWorld(s, (lo + hi) * 0.5f), (hi - lo) * 0.5f);
    }
    return out;
}

std::vector<std::pair<glm::vec2, glm::vec2>> houseFootprints(const HouseShape* shape, const LotLayout::House& house) {
    if (shape != nullptr) {
        return shapeFootprints(*shape);
    }
    return {{house.center, house.halfSize}};
}

Polyline boxPolygon(glm::vec2 c, glm::vec2 ax, glm::vec2 ay, glm::vec2 h) {
    return {c - ax * h.x - ay * h.y, c + ax * h.x - ay * h.y, c + ax * h.x + ay * h.y, c - ax * h.x + ay * h.y};
}

Polyline boxLocal(const WingBox& w) {
    return {w.lo, {w.hi.x, w.lo.y}, w.hi, {w.lo.x, w.hi.y}};
}

Polyline localToWorld(const HouseShape& s, const Polyline& local) {
    Polyline out;
    for (glm::vec2 p : local) {
        out.push_back(shapeWorld(s, p));
    }
    return out;
}

// Kreuzen oder berühren sich Kanten der beiden Vielecke?
bool edgesCross(const Polyline& a, const Polyline& b) {
    for (size_t i = 0; i < a.size(); ++i) {
        for (size_t j = 0; j < b.size(); ++j) {
            if (segmentDistance(a[i], a[(i + 1) % a.size()], b[j], b[(j + 1) % b.size()]) < 1e-4f) {
                return true;
            }
        }
    }
    return false;
}

// inner liegt ganz in outer, ohne dessen Rand zu berühren
bool strictlyInside(const Polyline& inner, const Polyline& outer) {
    for (glm::vec2 p : inner) {
        if (!pointInPolygon(outer, p)) {
            return false;
        }
    }
    return !edgesCross(inner, outer);
}

// Reicht das Stück für einen Baukörper? (Fläche, nicht zu schmal)
bool usableBlock(const Polyline& p) {
    const float a = std::abs(signedArea(p));
    float perimeter = 0.0f;
    for (size_t i = 0; i < p.size(); ++i) {
        perimeter += glm::length(p[(i + 1) % p.size()] - p[i]);
    }
    return a >= 1.5f && perimeter > 0.0f && 2.0f * a / perimeter >= 0.4f;
}

// Blöcke an einem Schnitt (lokal) zuschneiden; zu kleine Reste fallen weg
std::vector<HouseShape::FreeBlock> clipBlocks(const std::vector<HouseShape::FreeBlock>& blocks, const Polyline& cut) {
    std::vector<HouseShape::FreeBlock> out;
    for (const HouseShape::FreeBlock& b : blocks) {
        if (!polygonsOverlap(b.poly, cut)) {
            out.push_back(b);
            continue;
        }
        for (const Polyline& raw : polygonDifference(b.poly, cut)) {
            Polyline piece = removeCollinearPoints(raw, 0.01f);
            if (piece.size() < 3) {
                continue;
            }
            if (signedArea(piece) < 0.0f) {
                std::reverse(piece.begin(), piece.end());
            }
            if (usableBlock(piece)) {
                out.push_back({piece, b.level});
            }
        }
    }
    return out;
}

constexpr size_t kMaxBlocks = 12;
} // namespace

const HouseShape* LotCollection::validShape(const Lot& lot, size_t index) {
    const auto it = lot.shapes.find(static_cast<uint32_t>(index));
    if (it == lot.shapes.end() || lot.civic != CivicType::None || index >= lot.layout.houses.size() ||
        lot.absorbed.count(static_cast<uint32_t>(index)) > 0) {
        return nullptr;
    }
    for (const auto& [member, owner] : lot.absorbed) {
        if (owner == index) {
            return nullptr; // zusammengewachsen: gemeinsamer Baukörper statt eigener Form
        }
    }
    return sameFrame(it->second, lot.layout.houses[index]) ? &it->second : nullptr;
}

std::vector<LotCollection::WorldBox> LotCollection::houseBoxes(const Lot& lot, size_t index) {
    std::vector<WorldBox> out;
    for (size_t j = 0; j < lot.layout.houses.size(); ++j) {
        if (j == index || lot.absorbed.count(static_cast<uint32_t>(j)) > 0) {
            continue;
        }
        if (const HouseShape* s = validShape(lot, j)) {
            for (const auto& [c, h] : shapeFootprints(*s)) {
                out.push_back({c, s->axisX, s->axisY, h});
            }
            continue;
        }
        const LotLayout::House h = applyUpgrade(lot, j);
        out.push_back({h.center, h.axisX, h.axisY, h.halfSize});
    }
    return out;
}

bool LotCollection::canReshape(uint32_t lotId, uint32_t house) const {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || it->second.civic != CivicType::None) {
        return false;
    }
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    return h && !isBlock(house) && h->type != BuildingType::Tower && h->type != BuildingType::Skyscraper &&
           mergedCount(lotId, house) == 1;
}

const HouseShape* LotCollection::shapeOf(uint32_t lotId, uint32_t house) const {
    const auto it = m_lots.find(lotId);
    return it == m_lots.end() ? nullptr : validShape(it->second, house);
}

std::optional<HouseShape> LotCollection::currentShape(uint32_t lotId, uint32_t house) const {
    if (const HouseShape* s = shapeOf(lotId, house)) {
        return *s;
    }
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    if (!h || isBlock(house)) {
        return std::nullopt; // Blöcke des Blockrands lassen sich nicht formen
    }
    return initialShape(*h);
}

ShapeEdit LotCollection::previewShape(uint32_t lotId, uint32_t house, glm::vec2 a, glm::vec2 b, bool cut) const {
    if (!canReshape(lotId, house)) {
        ShapeEdit none;
        none.problem = "Dieses Haus lässt sich nicht formen";
        return none;
    }
    const HouseShape shape = *currentShape(lotId, house);
    return gridEdit(lotId, house, shape, shapeLocal(shape, a), shapeLocal(shape, b), cut, std::nullopt);
}

ShapeEdit LotCollection::gridEdit(uint32_t lotId, uint32_t house, const HouseShape& shape, glm::vec2 aLocal,
                                  glm::vec2 bLocal, bool cut, std::optional<int> forceLevel) const {
    const Lot& lot = m_lots.at(lotId);
    const std::vector<WorldBox> others = houseBoxes(lot, house);
    // Darf auf dieser Zelle gebaut werden? Auf dem Grundstück, nicht in anderen Häusern oder Garten-Anbauten
    auto allowed = [&](glm::vec2 lo, glm::vec2 hi) {
        const glm::vec2 c = shapeWorld(shape, (lo + hi) * 0.5f);
        const glm::vec2 half = (hi - lo) * 0.5f;
        for (float sx : {-1.0f, 1.0f}) {
            for (float sy : {-1.0f, 1.0f}) {
                const glm::vec2 p = c + shape.axisX * (sx * (half.x - 0.08f)) + shape.axisY * (sy * (half.y - 0.08f));
                if (!pointInPolygon(lot.outline, p)) {
                    return false;
                }
            }
        }
        const glm::vec2 shrunk = half - 0.1f;
        for (const WorldBox& o : others) {
            if (boxesOverlap(c, shape.axisX, shape.axisY, shrunk, o.center, o.axisX, o.axisY, o.halfSize)) {
                return false;
            }
        }
        for (const auto& [slot, addon] : lot.addons) {
            if (slot < lot.layout.gardenSlots.size()) {
                const LotLayout::GardenSlot& g = lot.layout.gardenSlots[slot];
                if (boxesOverlap(c, shape.axisX, shape.axisY, shrunk, g.center, g.axisX, g.axisY, g.halfSize)) {
                    return false;
                }
            }
        }
        return true;
    };
    return editShape(shape, aLocal, bLocal, cut, allowed, forceLevel);
}

ShapeEdit LotCollection::applyShape(uint32_t lotId, uint32_t house, glm::vec2 a, glm::vec2 b, bool cut) {
    ShapeEdit result = previewShape(lotId, house, a, b, cut);
    if (result.ok) {
        m_lots[lotId].shapes[house] = result.shape;
        rebuildMesh(lotId);
    }
    return result;
}

int LotCollection::floorsOfWing(uint32_t lotId, uint32_t house, size_t wing) const {
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    if (!h) {
        return 0;
    }
    const HouseShape* s = shapeOf(lotId, house);
    if (s == nullptr || wing >= pieceCount(*s)) {
        return h->floors;
    }
    return wingFloors(*s, wing, h->floors, std::max(stageInfo(h->type).maxFloors, h->floors));
}

bool LotCollection::changeWingFloors(uint32_t lotId, uint32_t house, size_t wing, int delta) {
    const HouseShape* s = shapeOf(lotId, house);
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    if (s == nullptr || !h || wing >= pieceCount(*s) || delta == 0 || !canReshape(lotId, house)) {
        return false;
    }
    const int maxF = std::max(stageInfo(h->type).maxFloors, h->floors);
    const int next = wingFloors(*s, wing, h->floors, maxF) + delta;
    if (next < 1 || next > maxF) {
        return false;
    }
    HouseShape& shape = m_lots[lotId].shapes[house];
    if (wing < shape.wings.size()) {
        shape.levels.resize(shape.wings.size(), 0);
        shape.levels[wing] = next - h->floors; // relativ: wächst beim Aufstocken des Hauses mit
    } else {
        shape.blocks[wing - shape.wings.size()].level = next - h->floors;
    }
    rebuildMesh(lotId);
    return true;
}

int LotCollection::maxWingFloors(uint32_t lotId, uint32_t house) const {
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    return h ? std::max(stageInfo(h->type).maxFloors, h->floors) : 1;
}

// ---------------------------------------------------------------------------
// Block: vier frei verschiebbare Ecken, anbauen oder wegschneiden
// ---------------------------------------------------------------------------
ShapeEdit LotCollection::previewBlock(uint32_t lotId, uint32_t house, const std::array<glm::vec2, 4>& corners, int floors,
                                      bool cut) const {
    ShapeEdit result;
    if (!canReshape(lotId, house)) {
        result.problem = "Dieses Haus lässt sich nicht formen";
        return result;
    }
    const Lot& lot = m_lots.at(lotId);
    const LotLayout::House h = *houseAt(lotId, house);
    const HouseShape shape = *currentShape(lotId, house);

    // --- Form des Blocks (lokale Meter, gegen den Uhrzeigersinn) ---
    Polyline q;
    for (glm::vec2 c : corners) {
        q.push_back(shapeLocal(shape, c));
    }
    if (!isSimplePolygon(q)) {
        result.problem = "Die Seiten des Blocks überkreuzen sich";
        return result;
    }
    if (signedArea(q) < 0.0f) {
        std::reverse(q.begin(), q.end());
    }
    for (size_t i = 0; i < q.size(); ++i) {
        if (glm::length(q[(i + 1) % q.size()] - q[i]) < 1.0f) {
            result.problem = "Eine Seite ist zu kurz (mindestens 1 m)";
            return result;
        }
    }
    if (signedArea(q) < 3.0f) {
        result.problem = "Der Block ist zu klein";
        return result;
    }
    const int maxF = std::max(stageInfo(h.type).maxFloors, h.floors);
    const int level = std::clamp(floors, 1, maxF) - h.floors;

    // --- Achsparallel zum Haus: über das Raster, dann werden es richtige Flügel (Giebel, Erker ...) ---
    glm::vec2 lo = q[0];
    glm::vec2 hi = q[0];
    for (glm::vec2 p : q) {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    bool aligned = std::abs(signedArea(q) - (hi.x - lo.x) * (hi.y - lo.y)) < 0.1f;
    for (glm::vec2 p : q) {
        const bool onX = std::abs(p.x - lo.x) < 0.05f || std::abs(p.x - hi.x) < 0.05f;
        const bool onY = std::abs(p.y - lo.y) < 0.05f || std::abs(p.y - hi.y) < 0.05f;
        aligned = aligned && onX && onY;
    }
    if (aligned) {
        ShapeEdit grid = gridEdit(lotId, house, shape, lo, hi, cut, cut ? std::nullopt : std::optional<int>(level));
        if (grid.ok) {
            const Polyline rect = insetPolygon(boxLocal(cellBox(shape, grid.box)), -0.003f);
            if (!cut) {
                // Was vorher schräg weggeschnitten war, ist im Kasten wieder Haus
                std::vector<std::vector<glm::vec2>> cuts;
                for (const std::vector<glm::vec2>& c : grid.shape.cuts) {
                    if (!polygonsOverlap(c, rect)) {
                        cuts.push_back(c);
                        continue;
                    }
                    for (const Polyline& piece : polygonDifference(c, rect)) {
                        if (std::abs(signedArea(piece)) > 0.05f) {
                            cuts.push_back(piece);
                        }
                    }
                }
                grid.shape.cuts = std::move(cuts);
            } else {
                grid.shape.blocks = clipBlocks(grid.shape.blocks, rect);
            }
            const std::string problem = checkPieces(grid.shape);
            if (problem.empty()) {
                return grid;
            }
        }
        // sonst wie ein schiefer Block (z. B. schmaler als ein Flügel)
    }

    // --- Schiefer Block: eigener Baukörper bzw. schräger Schnitt ---
    HouseShape next = shape;
    if (!cut) {
        // Steht hier schon (mindestens so hohes) Haus?
        Polyline probe = insetPolygon(q, 0.1f);
        glm::vec2 mid(0.0f);
        for (glm::vec2 p : q) {
            mid += p * 0.25f;
        }
        probe.push_back(mid);
        bool covered = true;
        for (glm::vec2 p : probe) {
            bool in = false;
            for (size_t k = 0; k < pieceCount(shape) && !in; ++k) {
                if (wingLevel(shape, k) < level) {
                    continue;
                }
                for (const std::vector<glm::vec2>& poly : piecePolygons(shape, k)) {
                    in = in || pointInPolygon(poly, p);
                }
            }
            covered = covered && in;
        }
        if (covered) {
            result.problem = "Hier steht schon Haus";
            return result;
        }
        // Platz: auf dem Grundstück, nicht in anderen Häusern oder Garten-Anbauten
        const Polyline inner = localToWorld(shape, insetPolygon(q, 0.08f));
        bool onLot = !edgesCross(inner, lot.outline);
        for (glm::vec2 p : inner) {
            onLot = onLot && pointInPolygon(lot.outline, p);
        }
        if (!onLot) {
            result.problem = "Kein Platz: der Block ragt über das Grundstück";
            return result;
        }
        const Polyline shrunk = localToWorld(shape, insetPolygon(q, 0.1f));
        for (const WorldBox& o : houseBoxes(lot, house)) {
            if (polygonsOverlap(shrunk, boxPolygon(o.center, o.axisX, o.axisY, o.halfSize))) {
                result.problem = "Kein Platz: ein Nachbarhaus ist im Weg";
                return result;
            }
        }
        for (const auto& [slot, addon] : lot.addons) {
            if (slot < lot.layout.gardenSlots.size()) {
                const LotLayout::GardenSlot& g = lot.layout.gardenSlots[slot];
                if (polygonsOverlap(shrunk, boxPolygon(g.center, g.axisX, g.axisY, g.halfSize))) {
                    result.problem = "Kein Platz: ein Anbau im Garten ist im Weg";
                    return result;
                }
            }
        }
        if (next.blocks.size() >= kMaxBlocks) {
            result.problem = "Zu viele Blöcke (höchstens 12)";
            return result;
        }
        next.blocks.push_back({q, level});
    } else {
        // Ein Hauch größer, damit Schnittkanten nicht genau auf Hauskanten liegen
        const Polyline c = insetPolygon(q, -0.003f);
        bool hits = false;
        bool cutsWings = false;
        for (size_t k = 0; k < pieceCount(shape); ++k) {
            for (const std::vector<glm::vec2>& poly : piecePolygons(shape, k)) {
                if (strictlyInside(c, poly)) {
                    result.problem = "Mitten im Haus geht kein Loch – der Block muss über den Rand reichen";
                    return result;
                }
                if (polygonsOverlap(c, poly)) {
                    hits = true;
                    cutsWings = cutsWings || k < shape.wings.size();
                }
            }
        }
        if (!hits) {
            result.problem = "Der Block muss das Haus treffen";
            return result;
        }
        if (cutsWings) {
            if (next.cuts.size() >= kMaxBlocks) {
                result.problem = "Zu viele Schnitte (höchstens 12)";
                return result;
            }
            next.cuts.push_back(c);
        }
        next.blocks = clipBlocks(next.blocks, c);
    }
    const std::string problem = checkPieces(next);
    if (!problem.empty()) {
        result.problem = problem;
        return result;
    }
    result.ok = true;
    result.shape = std::move(next);
    return result;
}

ShapeEdit LotCollection::applyBlock(uint32_t lotId, uint32_t house, const std::array<glm::vec2, 4>& corners, int floors,
                                    bool cut) {
    ShapeEdit result = previewBlock(lotId, house, corners, floors, cut);
    if (result.ok) {
        m_lots[lotId].shapes[house] = result.shape;
        rebuildMesh(lotId);
    }
    return result;
}

std::optional<LotCollection::BlockMassing> LotCollection::blockMassing(uint32_t lotId, uint32_t house,
                                                                       const std::array<glm::vec2, 4>& corners,
                                                                       int floors) const {
    const auto it = m_lots.find(lotId);
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    const std::optional<HouseShape> shape = currentShape(lotId, house);
    if (it == m_lots.end() || !h || !shape) {
        return std::nullopt;
    }
    HouseSpec base;
    const HouseStyle* style = nullptr;
    int palette = 0;
    if (!baseSpecFor(lotId, it->second, house, base, style, palette)) {
        return std::nullopt;
    }
    std::vector<glm::vec2> poly;
    for (glm::vec2 c : corners) {
        poly.push_back(shapeLocal(*shape, c));
    }
    if (signedArea(poly) < 0.0f) {
        std::reverse(poly.begin(), poly.end());
    }
    const int extra = base.floors - h->floors; // manche Städte bauen höher
    const FreeSpec fs = freeSpecFor(*shape, poly, std::max(1, floors + extra), base, false);
    const FreeMassing m = planFree(*style, fs);
    BlockMassing out;
    out.baseY = base.baseY;
    out.wallTop = base.baseY + m.wallTop;
    if (!m.flat) {
        out.roof = m.roof;
    }
    return out;
}

namespace {

// Dach des Spielers für einen Teil (-1 = ungeformtes Haus)
RoofSettings roofOf(const HouseSpec& spec, int piece) {
    return spec.edits != nullptr ? spec.edits->roofFor(piece) : RoofSettings{};
}

// Dachform, First und Deckung des Spielers in die Angaben übernehmen
void applyRoof(HouseSpec& s, const RoofSettings& r) {
    if (r.kind == kRoofStepped) {
        s.roofOverride = -1;
        s.forceStepped = true;
        s.ridge = 1; // Treppengiebel zur Straße
    } else if (r.kind >= 0) {
        s.roofOverride = r.kind;
        s.forceStepped = false;
    }
    if (r.ridge >= 0 && r.kind != kRoofStepped) {
        s.ridge = r.ridge;
    }
    s.roofMaterial = r.material;
}

// Stil mit Neigung/Überstand des Spielers (Kopie nur, wenn nötig; store hält sie am Leben)
const HouseStyle* roofStyle(const HouseStyle& base, const RoofSettings& r, std::deque<HouseStyle>& store) {
    if (r.pitchDeg <= 0.0f && r.overhang < 0.0f) {
        return &base;
    }
    store.push_back(base);
    if (r.pitchDeg > 0.0f) {
        store.back().roofPitchDeg = std::clamp(r.pitchDeg, 10.0f, 65.0f);
    }
    if (r.overhang >= 0.0f) {
        store.back().roofOverhang = std::clamp(r.overhang, 0.05f, 1.5f);
    }
    return &store.back();
}

} // namespace

bool LotCollection::baseSpecFor(uint32_t id, const Lot& lot, size_t houseIndex, HouseSpec& spec, const HouseStyle*& style,
                                int& palette) const {
    if (m_kit == nullptr || m_kit->pieces().empty() || lot.civic != CivicType::None ||
        houseIndex >= lot.layout.houses.size() || lot.absorbed.count(static_cast<uint32_t>(houseIndex)) > 0) {
        return false;
    }
    const LotLayout::House house = applyUpgrade(lot, houseIndex);
    const HouseShape* shape = (house.type == BuildingType::Tower || house.type == BuildingType::Skyscraper)
                                  ? nullptr
                                  : validShape(lot, houseIndex);
    // Haus steht eben auf der höchsten Stufe unter sich (wie in rebuildMesh)
    float baseY = plateHeight(lot, house.center);
    for (const auto& [pc, ph] : houseFootprints(shape, house)) {
        for (float sx : {-1.0f, 1.0f}) {
            for (float sy : {-1.0f, 1.0f}) {
                baseY = std::max(baseY, plateHeight(lot, pc + house.axisX * (sx * ph.x) + house.axisY * (sy * ph.y)));
            }
        }
    }
    baseY = raisedToFront(baseY, house.center - house.axisY * (house.halfSize.y + 1.0f), -house.axisY);
    // Stil und Farbvariante je nach Gebäudetyp
    const TypeLook& look = lookFor(house.type, lot.cityStyle);
    const uint32_t colorSeed = look.colorPerUnit ? house.seed * 2654435761u : id * 2246822519u + 17u;
    palette = pickPalette(look.families, colorSeed >> 4);
    spec = HouseSpec{};
    spec.center = house.center;
    spec.axisX = house.axisX;
    spec.axisY = house.axisY;
    spec.halfSize = house.halfSize;
    spec.floors = std::max(1, house.floors + look.extraFloors); // manche Städte bauen höher
    spec.baseY = baseY;
    spec.seed = house.seed;
    spec.attached = house.attached;
    spec.attic = house.attic;
    spec.shopFacade = house.shop == LotLayout::Side::None ? -1 : static_cast<int>(house.shop);
    // Tür nur, wenn die Vorderseite frei ist und das Haus vorne an der Straße/am Weg liegt
    spec.door = !house.attached[0];
    style = findStyle(look.style);
    return style != nullptr;
}

bool LotCollection::blockSpecFor(uint32_t id, const Lot& lot, size_t index, FreeSpec& spec, const HouseStyle*& style,
                                 int& palette, float& footY) const {
    (void)id;
    if (m_kit == nullptr || m_kit->pieces().empty() || lot.civic != CivicType::None || index >= lot.layout.blocks.size()) {
        return false;
    }
    const LotLayout::Block& blk = lot.layout.blocks[index];
    if (blk.outline.size() < 3) {
        return false;
    }
    const LotLayout::House h = blockHouse(lot, index);
    const TypeLook& look = lookFor(h.type, lot.cityStyle);
    style = findStyle(look.style);
    if (style == nullptr) {
        return false;
    }
    // Farbe hängt am Block (nicht am Typ), damit Ausbauen die Fassade nicht umfärbt
    palette = pickPalette(look.families, (blk.seed * 2654435761u) >> 4);
    // eben auf der höchsten Stufe unter dem Block; tiefer liegende Ecken trägt ein Sockel
    float top = -1e9f;
    float low = 1e9f;
    for (size_t i = 0; i < blk.outline.size(); ++i) {
        const glm::vec2 q = blk.outline[i];
        const float y = plateHeight(lot, q);
        top = std::max(top, y);
        low = std::min(low, y);
        // auch Kantenmitten: eine höhere Stufe kann zwischen zwei Ecken liegen
        top = std::max(top, plateHeight(lot, (q + blk.outline[(i + 1) % blk.outline.size()]) * 0.5f));
    }
    // ... und knapp vor der Straßenseite, sonst steckt die Haustür in der Stufe davor
    if (glm::length(blk.street) > 0.1f) {
        const glm::vec2 st = glm::normalize(blk.street);
        // dieselbe Wand, an die der Hausbau die Tür setzt
        float bestFacing = 0.6f;
        std::optional<std::pair<glm::vec2, glm::vec2>> doorWall;
        for (size_t i = 0; i < blk.outline.size(); ++i) {
            const glm::vec2 a = blk.outline[i];
            const glm::vec2 e = blk.outline[(i + 1) % blk.outline.size()] - a;
            const float len = glm::length(e);
            if (len < 2.8f) {
                continue;
            }
            glm::vec2 out(e.y / len, -e.x / len);
            if (glm::dot(out, a + e * 0.5f - h.center) < 0.0f) {
                out = -out;
            }
            if (glm::dot(out, st) > bestFacing) {
                bestFacing = glm::dot(out, st);
                doorWall = {a + e * 0.5f, out};
            }
        }
        if (doorWall) {
            top = raisedToFront(top, doorWall->first + doorWall->second, doorWall->second);
        }
    }
    footY = low;
    HouseSpec r;
    r.center = h.center;
    r.axisX = h.axisX;
    r.axisY = h.axisY;
    r.halfSize = h.halfSize;
    r.floors = std::max(1, h.floors + look.extraFloors);
    r.baseY = top;
    r.seed = blk.seed;
    r.attached = h.attached;
    r.recipeHalf = r.halfSize;
    r.recipeAttached = r.attached;
    r.recipeFloors = r.floors;
    const bool shop = h.shop != LotLayout::Side::None;
    r.tallGround = shop;
    spec = FreeSpec{};
    spec.outline = blk.outline;
    spec.floors = r.floors;
    spec.baseY = top;
    spec.recipe = r;
    spec.street = blk.street;
    spec.door = true;
    spec.shop = shop;
    return true;
}

FreeSpec LotCollection::freeSpecFor(const HouseShape& shape, const std::vector<glm::vec2>& localPoly, int floors,
                                    const HouseSpec& base, bool door) {
    FreeSpec f;
    for (glm::vec2 p : localPoly) {
        f.outline.push_back(shapeWorld(shape, p));
    }
    f.floors = std::max(1, floors);
    f.baseY = base.baseY;
    f.recipe = base; // Rezept (Fachwerk, Fenster, Dachneigung ...) wie beim ursprünglichen Haus
    f.recipe.recipeHalf = base.halfSize;
    f.recipe.recipeAttached = base.attached;
    f.recipe.recipeFloors = base.floors;
    f.recipe.tallGround = base.shopFacade >= 0; // gleiche Erdgeschosshöhe wie die anderen Teile
    f.recipe.shopFacade = -1;
    f.recipe.attic = false;
    f.street = -base.axisY;
    f.door = door && base.door;
    f.shop = false;
    return f;
}

void LotCollection::resetShape(uint32_t lotId, uint32_t house) {
    const auto it = m_lots.find(lotId);
    if (it != m_lots.end() && it->second.shapes.erase(house) > 0) {
        rebuildMesh(lotId);
    }
}

void LotCollection::buildShaped(uint32_t id, const Lot& lot, size_t houseIndex, const LotLayout::House& house,
                                const HouseShape& shape, const HouseSpec& base, const HouseStyle& style, int palette) {
    (void)lot;
    const std::vector<WingBox> wings = shapeWings(shape);
    const size_t n = wings.size();
    constexpr float eps = 0.02f;
    // Schräg angeschnittene Flügel werden als freie Baukörper gebaut (unten), nicht als Rechteck
    std::vector<bool> cutWing(n, false);
    for (size_t k = 0; k < n; ++k) {
        cutWing[k] = wingIsCut(shape, k);
    }

    // Stöße zwischen Flügeln: je Flügel und Seite (vorne, hinten, links, rechts) der Nachbarflügel
    // und der gemeinsame Abschnitt (lokal entlang der Seite)
    struct Touch {
        size_t other;
        glm::vec2 span;
    };
    std::vector<std::array<std::vector<Touch>, 4>> touches(n);
    for (size_t a = 0; a < n; ++a) {
        for (size_t b = 0; b < n; ++b) {
            if (a == b || cutWing[a] || cutWing[b]) {
                continue;
            }
            const WingBox& A = wings[a];
            const WingBox& B = wings[b];
            const glm::vec2 ox(std::max(A.lo.x, B.lo.x), std::min(A.hi.x, B.hi.x));
            const glm::vec2 oy(std::max(A.lo.y, B.lo.y), std::min(A.hi.y, B.hi.y));
            if (ox.y - ox.x > 0.05f && std::abs(A.lo.y - B.hi.y) < eps) touches[a][0].push_back({b, ox});
            if (ox.y - ox.x > 0.05f && std::abs(A.hi.y - B.lo.y) < eps) touches[a][1].push_back({b, ox});
            if (oy.y - oy.x > 0.05f && std::abs(A.lo.x - B.hi.x) < eps) touches[a][2].push_back({b, oy});
            if (oy.y - oy.x > 0.05f && std::abs(A.hi.x - B.lo.x) < eps) touches[a][3].push_back({b, oy});
        }
    }

    // Haustür am vordersten Flügel (gleich weit vorne: am breitesten)
    size_t doorWing = 0;
    for (size_t k = 1; k < n; ++k) {
        const float dy = wings[k].lo.y - wings[doorWing].lo.y;
        if (dy < -eps || (std::abs(dy) <= eps && wings[k].hi.x - wings[k].lo.x > wings[doorWing].hi.x - wings[doorWing].lo.x)) {
            doorWing = k;
        }
    }

    // Geschosse je Flügel: eigene Höhe relativ zum Haus, höchstens bis zur Grenze der Stufe
    const int maxFloors = std::max(stageInfo(house.type).maxFloors, house.floors);
    const int extraFloors = base.floors - house.floors; // manche Städte bauen höher
    std::vector<int> wingF(n);
    for (size_t k = 0; k < n; ++k) {
        wingF[k] = std::max(1, wingFloors(shape, k, house.floors, maxFloors) + extraFloors);
    }
    // Ein Nachbarflügel, der gleich hoch oder höher ist, ist für diesen Flügel eine Wand.
    // Ein niedrigerer verdeckt die Fassade nur bis zu seinem Dach (darüber Fenster).
    auto blocks = [&](size_t k, size_t other) { return wingF[other] >= wingF[k]; };

    std::vector<HouseSpec> specs(n);
    std::vector<std::array<bool, 4>> full(n);
    std::deque<HouseStyle> styleStore;              // Stile mit Dachneigung/-überstand des Spielers
    std::vector<const HouseStyle*> wingStyle(n, &style);
    const float edge[4] = {-shape.halfSize.y, shape.halfSize.y, -shape.halfSize.x, shape.halfSize.x};
    for (size_t k = 0; k < n; ++k) {
        const WingBox& w = wings[k];
        const glm::vec2 c = w.center();
        HouseSpec s = base;
        s.center = shapeWorld(shape, c);
        s.halfSize = w.half();
        s.attic = false;
        s.extras = k == 0;
        s.door = base.door && k == doorWing;
        s.tallGround = base.shopFacade >= 0; // alle Flügel gleich hoch
        s.shopFacade = -1;
        s.recipeHalf = base.halfSize; // alle Flügel im Stil des ursprünglichen Hauses
        s.recipeAttached = base.attached;
        s.recipeFloors = base.floors;
        s.floors = wingF[k];
        const float side[4] = {w.lo.y, w.hi.y, w.lo.x, w.hi.x};
        for (int fi = 0; fi < 4; ++fi) {
            const auto f = static_cast<size_t>(fi);
            // Nachbarhaus und Laden gelten nur an Seiten, die auf der ursprünglichen Hauskante liegen
            const bool onEdge = std::abs(side[fi] - edge[fi]) < 0.05f;
            s.attached[f] = base.attached[f] && onEdge;
            if (base.shopFacade == fi && onEdge) {
                s.shopFacade = fi;
            }
            float sum = 0.0f;
            const float offset = fi < 2 ? c.x : c.y;
            for (const Touch& t : touches[k][f]) {
                if (!blocks(k, t.other)) {
                    continue; // niedrigerer Flügel: weiter unten (coveredBelow)
                }
                s.covered[f].push_back(t.span - offset);
                sum += t.span.y - t.span.x;
            }
            const float length = fi < 2 ? 2.0f * s.halfSize.x : 2.0f * s.halfSize.y;
            full[k][f] = sum >= length - 0.05f;
            if (full[k][f]) {
                s.attached[f] = true; // ganz zugebaut: geschlossene Wand
            }
        }
        // First zum ganz angeschlossenen Nachbarflügel hin (Seitenflügel laufen auf das Haupthaus zu)
        const bool fullX = full[k][2] || full[k][3];
        const bool fullZ = full[k][0] || full[k][1];
        s.ridge = (fullX && !fullZ) ? 0 : ((fullZ && !fullX) ? 1 : -1);
        // Schmale Flügel (unter 3,5 m): Flachdach statt eines winzigen Satteldachs
        if (std::min(s.halfSize.x, s.halfSize.y) < 1.75f) {
            s.roofOverride = static_cast<int>(RoofKind::Flat);
        }
        // Dach des Spielers (ganzes Haus, darüber dieser Flügel)
        const RoofSettings rr = roofOf(base, static_cast<int>(k));
        applyRoof(s, rr);
        wingStyle[k] = roofStyle(style, rr, styleStore);
        specs[k] = s;
    }

    // Dachanschlüsse: läuft der First eines Flügels auf einen quer liegenden Nachbarflügel zu,
    // geht sein Dach in dessen Dach hinein (Kehle). Ist der Flügel breiter (höherer First), quert er ihn ganz.
    std::vector<RoofPlan> plans(n);
    for (size_t k = 0; k < n; ++k) {
        plans[k] = planRoof(*wingStyle[k], specs[k]);
    }
    for (size_t k = 0; k < n; ++k) {
        if (plans[k].kind == RoofKind::Flat) {
            continue;
        }
        const int ends[2] = {plans[k].alongX ? 2 : 0, plans[k].alongX ? 3 : 1};
        for (int fi : ends) {
            const auto f = static_cast<size_t>(fi);
            if (touches[k][f].size() != 1 || !full[k][f]) {
                continue; // Ende frei oder an mehreren Flügeln: normaler Giebel
            }
            const size_t other = touches[k][f][0].other;
            if (plans[other].kind == RoofKind::Flat || plans[other].alongX == plans[k].alongX) {
                continue;
            }
            const WingBox& N = wings[other];
            const float depth = fi < 2 ? N.hi.y - N.lo.y : N.hi.x - N.lo.x;
            if (wingF[other] > wingF[k]) {
                // Nachbar ist höher: nur wenn unser Dach über seine Traufe reicht, läuft es in seine Dachfläche
                // (Kehle bis zu seinem First, nie hindurch); sonst endet es mit Giebel an seiner Wand
                if (plans[k].ridgeY > plans[other].wallTop && plans[k].ridgeY < plans[other].ridgeY - 0.1f) {
                    specs[k].roofReach[f] = depth * 0.5f;
                    specs[k].roofCross[f] = false;
                }
                continue;
            }
            if (plans[k].halfAcross <= plans[other].halfAcross + 0.05f) {
                specs[k].roofReach[f] = depth * 0.5f; // bis zum First des Nachbarn
                specs[k].roofCross[f] = false;
                continue;
            }
            // Breiter als der Nachbar tief ist: ganz hindurch, dahinter wieder Giebel. Nur, wenn dort frei ist.
            const int farSide = fi; // gegenüberliegende Seite des Nachbarn liegt in derselben Richtung
            bool farFree = true;
            const glm::vec2 mySpan = fi < 2 ? glm::vec2(wings[k].lo.x, wings[k].hi.x) : glm::vec2(wings[k].lo.y, wings[k].hi.y);
            for (const Touch& t : touches[other][static_cast<size_t>(farSide)]) {
                if (t.span.y > mySpan.x + 0.05f && t.span.x < mySpan.y - 0.05f) {
                    farFree = false;
                }
            }
            if (farFree) {
                specs[k].roofReach[f] = depth;
                specs[k].roofCross[f] = true;
            }
        }
    }

    // Niedrigere Nachbarflügel: ihr Dach-Umriss auf unserer Wand (in Stücken von höchstens 0,5 m).
    // Darunter keine Fenster, darüber eine normale Fassade.
    for (size_t k = 0; k < n; ++k) {
        const glm::vec2 c = wings[k].center();
        for (int fi = 0; fi < 4; ++fi) {
            const auto f = static_cast<size_t>(fi);
            const float offset = fi < 2 ? c.x : c.y;
            for (const Touch& t : touches[k][f]) {
                const size_t o = t.other;
                if (blocks(k, o)) {
                    continue;
                }
                const RoofPlan& p = plans[o];
                const HouseStyle& os = *wingStyle[o];
                const float pad = 0.3f; // Dachstärke über der Fläche
                // First des Nachbarn quer zu unserer Wand? Dann zeigt er uns sein Giebelprofil, sonst die Traufe.
                const bool ridgeTowardUs = fi < 2 ? !p.alongX : p.alongX;
                const float ridgePos = fi < 2 ? wings[o].center().x : wings[o].center().y;
                auto topOver = [&](float a, float b) {
                    if (p.kind == RoofKind::Flat || !ridgeTowardUs) {
                        return roofHeightAcross(os, p, p.kind == RoofKind::Flat ? 0.0f : p.halfAcross) + pad;
                    }
                    const float nearest = (ridgePos >= a && ridgePos <= b) ? 0.0f
                                                                          : std::min(std::abs(a - ridgePos), std::abs(b - ridgePos));
                    return roofHeightAcross(os, p, nearest) + pad;
                };
                const int pieces = std::max(1, static_cast<int>(std::ceil((t.span.y - t.span.x) / 0.5f)));
                const float step = (t.span.y - t.span.x) / static_cast<float>(pieces);
                for (int i = 0; i < pieces; ++i) {
                    const float a = t.span.x + step * static_cast<float>(i);
                    const float b = a + step;
                    specs[k].coveredBelow[f].push_back({a - offset, b - offset, topOver(a, b)});
                }
                // Dachüberstand des Nachbarn reicht etwas über seine Seitenwände hinaus
                const float eave = p.wallTop + pad;
                specs[k].coveredBelow[f].push_back({t.span.x - offset - os.roofOverhang, t.span.x - offset, eave});
                specs[k].coveredBelow[f].push_back({t.span.y - offset, t.span.y - offset + os.roofOverhang, eave});
            }
        }
    }

    // --- Freie Teile: schräg angeschnittene Flügel und Blöcke (Walmdach, schräge Wände) ---
    struct FreePart {
        FreeSpec spec;
        int piece;
        const HouseStyle* style = nullptr;
    };
    std::vector<FreePart> freeParts;
    // Dach des Spielers an einem freien Teil: Form (Flach/Walm), Deckung, Neigung/Überstand
    auto roofPart = [&](FreePart& p) {
        const RoofSettings rr = roofOf(base, p.piece);
        p.spec.roofKind = rr.kind == kRoofStepped ? static_cast<int>(RoofKind::GableFront) : rr.kind;
        p.spec.recipe.roofMaterial = rr.material;
        p.style = roofStyle(style, rr, styleStore);
    };
    for (size_t k = 0; k < n; ++k) {
        if (!cutWing[k]) {
            continue;
        }
        const std::vector<std::vector<glm::vec2>> polys = piecePolygons(shape, k);
        size_t biggest = 0; // die Tür kommt an das größte Stück
        for (size_t i = 1; i < polys.size(); ++i) {
            if (std::abs(signedArea(polys[i])) > std::abs(signedArea(polys[biggest]))) {
                biggest = i;
            }
        }
        for (size_t i = 0; i < polys.size(); ++i) {
            freeParts.push_back({freeSpecFor(shape, polys[i], wingF[k], base, k == doorWing && i == biggest),
                                 static_cast<int>(k)});
        }
    }
    for (size_t b = 0; b < shape.blocks.size(); ++b) {
        const int f = std::max(1, wingFloors(shape, n + b, house.floors, maxFloors) + extraFloors);
        freeParts.push_back({freeSpecFor(shape, shape.blocks[b].poly, f, base, false), static_cast<int>(n + b)});
    }
    for (FreePart& p : freeParts) {
        roofPart(p);
    }
    if (!freeParts.empty()) {
        // Wo ein anderer Teil steht, keine Fenster, Türen, Efeu ... (bis zu seiner Dachfläche)
        std::vector<Occluder> freeOcc;
        for (const FreePart& p : freeParts) {
            freeOcc.push_back(freeOccluder(*p.style, p.spec));
        }
        std::vector<Occluder> wingOcc;
        HouseShape frame; // nur Lage und Achsen (für die Höhenfunktion)
        frame.center = shape.center;
        frame.axisX = shape.axisX;
        frame.axisY = shape.axisY;
        const float baseY = base.baseY;
        for (size_t k = 0; k < n; ++k) {
            if (cutWing[k]) {
                continue;
            }
            const HouseStyle* stylePtr = wingStyle[k];
            const WingBox& w = wings[k];
            const float o = stylePtr->roofOverhang;
            Occluder oc;
            oc.outline = localToWorld(shape, boxLocal({w.lo - o, w.hi + o}));
            const RoofPlan plan = plans[k];
            const glm::vec2 wc = w.center();
            oc.top = [frame, wc, plan, stylePtr, baseY](glm::vec2 p) {
                if (plan.kind == RoofKind::Flat) {
                    return baseY + plan.ridgeY;
                }
                const glm::vec2 l = shapeLocal(frame, p) - wc;
                return baseY + roofHeightAcross(*stylePtr, plan, plan.alongX ? std::abs(l.y) : std::abs(l.x));
            };
            wingOcc.push_back(std::move(oc));
        }
        for (size_t i = 0; i < freeParts.size(); ++i) {
            FreeSpec& fs = freeParts[i].spec;
            fs.occluders = wingOcc;
            for (size_t j = 0; j < freeParts.size(); ++j) {
                if (j != i) {
                    fs.occluders.push_back(freeOcc[j]);
                }
            }
        }
        for (size_t k = 0; k < n; ++k) {
            if (!cutWing[k]) {
                specs[k].occluders = freeOcc;
            }
        }
    }

    // Hitbox (gedrehter Quader im Rahmen des Hauses) aus den gebauten Ecken messen
    auto pushHit = [&](size_t firstVertex, int piece, const std::vector<glm::vec2>& footprint) {
        glm::vec2 lo(1e9f);
        glm::vec2 hi(-1e9f);
        float top = base.baseY + 1.0f;
        auto grow = [&](glm::vec2 q) {
            const glm::vec2 d = q - house.center;
            const glm::vec2 l(glm::dot(d, house.axisX), glm::dot(d, house.axisY));
            lo = glm::min(lo, l);
            hi = glm::max(hi, l);
        };
        for (glm::vec2 q : footprint) {
            grow(q);
        }
        for (size_t v = firstVertex; v < m_mesh.vertices.size(); ++v) {
            const glm::vec3 p = m_mesh.vertices[v].position;
            grow(glm::vec2(p.x, p.z));
            top = std::max(top, p.y);
        }
        if (lo.x > hi.x) {
            return;
        }
        HouseHit hit;
        hit.lot = id;
        hit.house = static_cast<uint32_t>(houseIndex);
        hit.center = house.center + house.axisX * ((lo.x + hi.x) * 0.5f) + house.axisY * ((lo.y + hi.y) * 0.5f);
        hit.axisX = house.axisX;
        hit.axisY = house.axisY;
        hit.baseY = base.baseY;
        hit.halfSize = (hi - lo) * 0.5f;
        hit.topY = top;
        hit.type = house.type;
        hit.floors = house.floors; // Geschosse des Hauses (Teile: floorsOfWing)
        hit.palette = palette;
        hit.piece = piece;
        m_hits.push_back(hit);
    };
    for (size_t k = 0; k < n; ++k) {
        if (cutWing[k]) {
            continue;
        }
        const size_t firstVertex = m_mesh.vertices.size();
        buildHouse(m_mesh, m_pieces, *m_kit, *wingStyle[k], palette, specs[k]);
        pushHit(firstVertex, static_cast<int>(k), localToWorld(shape, boxLocal(wings[k])));
    }
    for (const FreePart& p : freeParts) {
        const size_t firstVertex = m_mesh.vertices.size();
        buildFreeHouse(m_mesh, m_pieces, *m_kit, *p.style, palette, p.spec);
        pushHit(firstVertex, p.piece, p.spec.outline);
    }
}

// ---------------------------------------------------------------------------
// Fassade: Fenster und Türen des Spielers
// ---------------------------------------------------------------------------
bool LotCollection::canEditFacade(uint32_t lotId, uint32_t house) const {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || it->second.civic != CivicType::None || m_kit == nullptr) {
        return false;
    }
    const std::optional<LotLayout::House> h = houseAt(lotId, house);
    return h && h->type != BuildingType::Tower && h->type != BuildingType::Skyscraper &&
           facadeOf(lotId, house) != nullptr;
}

const FacadeReport* LotCollection::facadeOf(uint32_t lotId, uint32_t house) const {
    const auto it = m_facadeReports.find((static_cast<uint64_t>(lotId) << 32) | house);
    return it == m_facadeReports.end() ? nullptr : &it->second;
}

const FacadeEdits* LotCollection::facadeEdits(uint32_t lotId, uint32_t house) const {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end()) {
        return nullptr;
    }
    const auto e = it->second.facades.find(house);
    return e == it->second.facades.end() ? nullptr : &e->second;
}

bool LotCollection::windowShown(uint32_t lotId, uint32_t house, int index) const {
    if (const FacadeReport* r = facadeOf(lotId, house)) {
        for (const FacadeOpening& o : r->openings) {
            if (o.edited == index) {
                return true;
            }
        }
    }
    return false;
}

// Ganz auf der Wand halten: nicht über die Ecken, nicht unters Dach, nicht unter den Boden
FacadeWindow LotCollection::fitOnWall(uint32_t lotId, uint32_t house, FacadeWindow w) const {
    const FacadeReport* r = facadeOf(lotId, house);
    if (r == nullptr) {
        return w;
    }
    const glm::vec3 base = openingSizeFor(lotId, house, w.kind);
    const glm::vec3 size(base.x * w.scale.x, base.y * w.scale.y, base.z * w.scale.y);
    for (const FacadeWall& wall : r->walls) {
        const glm::vec2 d = wall.b - wall.a;
        const float len = glm::length(d);
        if (len < 0.1f || !sameWall(wall.a, wall.normal, w.pos, w.normal)) {
            continue;
        }
        const glm::vec2 dir = d / len;
        float along = glm::dot(w.pos - wall.a, dir);
        if (along < -0.3f || along > len + 0.3f) {
            continue;
        }
        along = len < 2.0f * size.x + 0.1f ? len * 0.5f : std::clamp(along, size.x + 0.05f, len - size.x - 0.05f);
        w.pos = wall.a + dir * along;
        const float lo = w.kind == OpeningKind::Door ? 0.0f : 0.05f - size.y;
        w.y = std::clamp(w.y, lo, std::max(lo, wall.top - size.z - 0.1f));
        break;
    }
    return w;
}

int LotCollection::setWindow(uint32_t lotId, uint32_t house, const FacadeOpening& from, const FacadeWindow& toWanted) {
    if (!canEditFacade(lotId, house)) {
        return -1;
    }
    const FacadeWindow to = fitOnWall(lotId, house, toWanted);
    FacadeEdits& edits = m_lots[lotId].facades[house];
    const FacadeEdits before = edits;
    int index = from.edited;
    if (index >= 0 && static_cast<size_t>(index) < edits.windows.size()) {
        edits.windows[static_cast<size_t>(index)] = to;
    } else {
        edits.removed.push_back(from.window); // das automatische Fenster weicht dem eigenen
        edits.windows.push_back(to);
        index = static_cast<int>(edits.windows.size()) - 1;
    }
    rebuildMesh(lotId);
    if (!windowShown(lotId, house, index)) {
        m_lots[lotId].facades[house] = before; // geht so nicht: alles wie vorher
        rebuildMesh(lotId);
        return -1;
    }
    return index;
}

int LotCollection::addWindow(uint32_t lotId, uint32_t house, const FacadeWindow& w) {
    if (!canEditFacade(lotId, house)) {
        return -1;
    }
    FacadeEdits& edits = m_lots[lotId].facades[house];
    edits.windows.push_back(fitOnWall(lotId, house, w));
    const int index = static_cast<int>(edits.windows.size()) - 1;
    rebuildMesh(lotId);
    if (!windowShown(lotId, house, index)) {
        m_lots[lotId].facades[house].windows.pop_back();
        rebuildMesh(lotId);
        return -1;
    }
    return index;
}

bool LotCollection::removeWindow(uint32_t lotId, uint32_t house, const FacadeOpening& o) {
    if (!canEditFacade(lotId, house)) {
        return false;
    }
    FacadeEdits& edits = m_lots[lotId].facades[house];
    if (o.edited >= 0 && static_cast<size_t>(o.edited) < edits.windows.size()) {
        edits.windows.erase(edits.windows.begin() + o.edited);
    } else {
        edits.removed.push_back(o.window);
    }
    rebuildMesh(lotId);
    return true;
}

void LotCollection::resetFacade(uint32_t lotId, uint32_t house) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end()) {
        return;
    }
    const auto e = it->second.facades.find(house);
    if (e == it->second.facades.end() || (e->second.windows.empty() && e->second.removed.empty())) {
        return;
    }
    e->second.windows.clear();
    e->second.removed.clear();
    if (e->second.empty()) {
        it->second.facades.erase(e);
    }
    rebuildMesh(lotId);
}

bool LotCollection::addDeco(uint32_t lotId, uint32_t house, const std::vector<FacadeDeco>& items) {
    if (items.empty() || !canEditFacade(lotId, house)) {
        return false;
    }
    std::vector<FacadeDeco>& deco = m_lots[lotId].facades[house].deco;
    deco.insert(deco.end(), items.begin(), items.end());
    rebuildMesh(lotId);
    return true;
}

bool LotCollection::eraseDeco(uint32_t lotId, uint32_t house, const std::vector<FacadeErase>& spots) {
    if (spots.empty() || !canEditFacade(lotId, house)) {
        return false;
    }
    FacadeEdits& edits = m_lots[lotId].facades[house];
    for (const FacadeErase& s : spots) {
        // eigene Deko im Umkreis weg (wie decoErased, Eiszapfen hängen unter ihrer Oberkante)
        FacadeEdits one;
        one.erased.push_back(s);
        std::erase_if(edits.deco, [&](const FacadeDeco& d) {
            return decoErased(&one, d.pos, d.normal, d.kind == DecoKind::Icicles ? d.y - 0.25f : d.y);
        });
        // automatische: Stelle merken (nicht doppelt, wenn eine größere schon fast dort liegt)
        bool known = false;
        for (const FacadeErase& e : edits.erased) {
            known = known || (glm::dot(e.normal, s.normal) > 0.9f && glm::distance(e.pos, s.pos) < 0.3f * s.radius &&
                              std::abs(e.y - s.y) < 0.3f * s.radius && e.radius >= s.radius * 0.95f);
        }
        if (!known) {
            edits.erased.push_back(s);
        }
    }
    rebuildMesh(lotId);
    return true;
}

void LotCollection::resetDeco(uint32_t lotId, uint32_t house) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end()) {
        return;
    }
    const auto e = it->second.facades.find(house);
    if (e == it->second.facades.end() || (e->second.deco.empty() && e->second.erased.empty())) {
        return;
    }
    e->second.deco.clear();
    e->second.erased.clear();
    if (e->second.empty()) {
        it->second.facades.erase(e);
    }
    rebuildMesh(lotId);
}

// ---------------------------------------------------------------------------
// Dach des Spielers
// ---------------------------------------------------------------------------
RoofSettings LotCollection::roofSettings(uint32_t lotId, uint32_t house, int piece) const {
    const FacadeEdits* e = facadeEdits(lotId, house);
    if (e == nullptr) {
        return {};
    }
    if (piece < 0) {
        return e->roof;
    }
    const auto it = e->wingRoofs.find(piece);
    return it == e->wingRoofs.end() ? RoofSettings{} : it->second;
}

void LotCollection::setRoofSettings(uint32_t lotId, uint32_t house, int piece, const RoofSettings& r) {
    if (!canEditFacade(lotId, house)) {
        return;
    }
    FacadeEdits& edits = m_lots[lotId].facades[house];
    if (piece < 0) {
        edits.roof = r;
    } else if (r.isAuto()) {
        edits.wingRoofs.erase(piece);
    } else {
        edits.wingRoofs[piece] = r;
    }
    if (edits.empty()) {
        m_lots[lotId].facades.erase(house);
    }
    rebuildMesh(lotId);
}

namespace {
bool roofItemShown(const FacadeReport* r, int index) {
    if (r != nullptr) {
        for (const RoofItemInfo& i : r->roofItems) {
            if (i.edited == index) {
                return true;
            }
        }
    }
    return false;
}
} // namespace

int LotCollection::addRoofItem(uint32_t lotId, uint32_t house, const RoofItem& item) {
    if (!canEditFacade(lotId, house)) {
        return -1;
    }
    m_lots[lotId].facades[house].roofItems.push_back(item);
    const int index = static_cast<int>(m_lots[lotId].facades[house].roofItems.size()) - 1;
    rebuildMesh(lotId);
    if (!roofItemShown(facadeOf(lotId, house), index)) {
        FacadeEdits& edits = m_lots[lotId].facades[house];
        edits.roofItems.pop_back();
        if (edits.empty()) {
            m_lots[lotId].facades.erase(house);
        }
        rebuildMesh(lotId);
        return -1;
    }
    return index;
}

bool LotCollection::moveRoofItem(uint32_t lotId, uint32_t house, int index, glm::vec2 pos) {
    if (!canEditFacade(lotId, house)) {
        return false;
    }
    FacadeEdits& edits = m_lots[lotId].facades[house];
    if (index < 0 || static_cast<size_t>(index) >= edits.roofItems.size()) {
        return false;
    }
    const glm::vec2 before = edits.roofItems[static_cast<size_t>(index)].pos;
    edits.roofItems[static_cast<size_t>(index)].pos = pos;
    rebuildMesh(lotId);
    if (!roofItemShown(facadeOf(lotId, house), index)) {
        m_lots[lotId].facades[house].roofItems[static_cast<size_t>(index)].pos = before;
        rebuildMesh(lotId);
        return false;
    }
    return true;
}

bool LotCollection::removeRoofItem(uint32_t lotId, uint32_t house, const RoofItemInfo& item) {
    if (!canEditFacade(lotId, house)) {
        return false;
    }
    FacadeEdits& edits = m_lots[lotId].facades[house];
    if (item.edited >= 0 && static_cast<size_t>(item.edited) < edits.roofItems.size()) {
        edits.roofItems.erase(edits.roofItems.begin() + item.edited);
    } else {
        edits.roofRemoved.emplace_back(item.pos.x, item.pos.z);
    }
    if (edits.empty()) {
        m_lots[lotId].facades.erase(house);
    }
    rebuildMesh(lotId);
    return true;
}

void LotCollection::resetRoof(uint32_t lotId, uint32_t house) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end()) {
        return;
    }
    const auto e = it->second.facades.find(house);
    if (e == it->second.facades.end() || e->second.roofEmpty()) {
        return;
    }
    e->second.roof = RoofSettings{};
    e->second.wingRoofs.clear();
    e->second.roofItems.clear();
    e->second.roofRemoved.clear();
    if (e->second.empty()) {
        it->second.facades.erase(e);
    }
    rebuildMesh(lotId);
}

glm::vec3 LotCollection::openingSizeFor(uint32_t lotId, uint32_t house, OpeningKind kind) const {
    const auto it = m_lots.find(lotId);
    HouseSpec spec;
    const HouseStyle* style = nullptr;
    int palette = 0;
    if (isBlock(house) && m_kit != nullptr && it != m_lots.end()) {
        FreeSpec fs;
        float footY = 0.0f;
        if (blockSpecFor(lotId, it->second, blockIndex(house), fs, style, palette, footY) && style != nullptr) {
            return openingSize(*m_kit, *style, kind);
        }
    }
    if (m_kit == nullptr || it == m_lots.end() || !baseSpecFor(lotId, it->second, house, spec, style, palette) ||
        style == nullptr) {
        return kind == OpeningKind::Door ? glm::vec3(0.7f, 0.0f, 2.4f) : glm::vec3(0.6f, 0.0f, 1.8f);
    }
    return openingSize(*m_kit, *style, kind);
}

// ---------------------------------------------------------------------------
// Anbauten im Garten
// ---------------------------------------------------------------------------
std::optional<GardenAddon> LotCollection::addonAt(uint32_t lotId, uint32_t slot) const {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || slot >= it->second.layout.gardenSlots.size()) {
        return std::nullopt;
    }
    const auto a = it->second.addons.find(slot);
    if (a == it->second.addons.end()) {
        return std::nullopt;
    }
    return a->second;
}

std::vector<AddonKind> LotCollection::addonChoices(uint32_t lotId, uint32_t slot) const {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || slot >= it->second.layout.gardenSlots.size()) {
        return {};
    }
    const Lot& lot = it->second;
    const LotLayout::GardenSlot& shape = lot.layout.gardenSlots[slot];
    if (lot.civic != CivicType::None) {
        return civicAddonChoices(shape, lot.civic); // Hof eines öffentlichen Gebäudes: eigene Anbauten
    }
    // Das nächste Haus bestimmt, was passt (kleines Haus: Gemüsegarten; Wohnblock: Fußballplatz ...)
    uint8_t tier = TierSmall;
    float best = 1e30f;
    for (size_t i = 0; i < lot.layout.houses.size(); ++i) {
        if (lot.absorbed.count(static_cast<uint32_t>(i)) > 0) {
            continue;
        }
        const LotLayout::House h = applyUpgrade(lot, i);
        const float d = glm::distance(h.center, shape.center);
        if (d < best) {
            best = d;
            tier = addonTierFor(h.type);
        }
    }
    return tt::addonChoices(shape, tier, lotId * 7919u + slot * 104729u + 13u);
}

bool LotCollection::buildAddon(uint32_t lotId, uint32_t slot, AddonKind kind) {
    const std::vector<AddonKind> choices = addonChoices(lotId, slot);
    if (std::find(choices.begin(), choices.end(), kind) == choices.end() || addonAt(lotId, slot)) {
        return false;
    }
    m_lots[lotId].addons[slot] = {kind, 1};
    rebuildMesh(lotId);
    return true;
}

bool LotCollection::upgradeAddon(uint32_t lotId, uint32_t slot) {
    if (!addonAt(lotId, slot)) {
        return false;
    }
    GardenAddon& addon = m_lots[lotId].addons[slot];
    if (addon.level >= kAddonMaxLevel) {
        return false;
    }
    ++addon.level;
    rebuildMesh(lotId);
    return true;
}

bool LotCollection::removeAddon(uint32_t lotId, uint32_t slot) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || it->second.addons.erase(slot) == 0) {
        return false;
    }
    rebuildMesh(lotId);
    return true;
}

bool LotCollection::forceAddon(uint32_t lotId, uint32_t slot, AddonKind kind, int level) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || slot >= it->second.layout.gardenSlots.size()) {
        return false;
    }
    const LotLayout::GardenSlot& g = it->second.layout.gardenSlots[slot];
    const AddonInfo& info = addonInfo(kind);
    if (2.0f * std::max(g.halfSize.x, g.halfSize.y) < info.minLong || 2.0f * std::min(g.halfSize.x, g.halfSize.y) < info.minShort) {
        return false;
    }
    it->second.addons[slot] = {kind, std::clamp(level, 1, kAddonMaxLevel)};
    rebuildMesh(lotId);
    return true;
}

std::vector<LotCollection::SlotRef> LotCollection::allGardenSlots() const {
    std::vector<SlotRef> out;
    for (const auto& [id, lot] : m_lots) {
        const std::vector<WorldBox> houseAreas = lot.shapes.empty() ? std::vector<WorldBox>{} : houseBoxes(lot, SIZE_MAX);
        for (size_t i = 0; i < lot.layout.gardenSlots.size(); ++i) {
            const LotLayout::GardenSlot& g = lot.layout.gardenSlots[i];
            bool underHouse = false; // ein geformtes Haus ist hierher gewachsen
            for (const WorldBox& o : houseAreas) {
                underHouse = underHouse ||
                             boxesOverlap(g.center, g.axisX, g.axisY, g.halfSize - 0.1f, o.center, o.axisX, o.axisY, o.halfSize);
            }
            if (!underHouse) {
                out.push_back({id, static_cast<uint32_t>(i), g});
            }
        }
    }
    return out;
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
    podium.noRooftop = true; // darauf steht der Schaft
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
        s.noRooftop = sky && salt == 11u; // auf dem Schaft steht noch die Krone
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
        if (lot.civic != CivicType::None) {
            continue; // öffentliche Gebäude baut der Spieler selbst aus
        }
        for (size_t i = 0; i < lot.layout.houses.size(); ++i) {
            if (lot.absorbed.count(static_cast<uint32_t>(i)) > 0 || lot.unbuilt.count(static_cast<uint32_t>(i)) > 0) {
                continue;
            }
            if (m_growFilter && !m_growFilter(id, static_cast<uint32_t>(i))) {
                continue; // z. B. ohne Strom oder Wasser
            }
            const LotLayout::House h = applyUpgrade(lot, i);
            (h.floors < stageInfo(h.type).maxFloors ? candidates : grown).emplace_back(id, static_cast<uint32_t>(i));
        }
        // Blöcke des Blockrands wachsen nur in die Höhe (nicht zusammen)
        for (size_t b = 0; b < lot.layout.blocks.size(); ++b) {
            const uint32_t key = blockId(b);
            if (lot.ruins.count(key) > 0 || lot.unbuilt.count(key) > 0 || (m_growFilter && !m_growFilter(id, key))) {
                continue;
            }
            const LotLayout::House h = blockHouse(lot, b);
            if (h.floors < stageInfo(h.type).maxFloors) {
                candidates.emplace_back(id, key);
            }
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

Polyline LotCollection::computeOutline(const std::vector<glm::vec2>& corners, const RoadNetwork& roads,
                                       const std::vector<bool>& curved) {
    Polyline outline;
    const size_t n = corners.size();
    for (size_t i = 0; i < n; ++i) {
        const glm::vec2 c0 = corners[i];
        const glm::vec2 c1 = corners[(i + 1) % n];
        outline.push_back(c0);

        // Liegen beide Ecken auf demselben Straßenrand, folgt die Kante dem Rand
        bool followed = false;
        for (const RoadNetwork::Boundary& boundary : roads.boundaries()) {
            const ClosestPoint p0 = closestPointOnPolyline(boundary.line, c0);
            if (p0.distance > kOnBoundary) {
                continue;
            }
            const ClosestPoint p1 = closestPointOnPolyline(boundary.line, c1);
            if (p1.distance > kOnBoundary) {
                continue;
            }
            // Liegt eine andere Ecke dazwischen auf demselben Rand (Rand läuft um eine Kurve/Einmündung
            // und erste/letzte Ecke liegen beide daran), wäre das der Rückweg über die anderen Ecken:
            // dann gerade Kante, sonst hätte das Grundstück keine Fläche
            const float s0 = std::min(p0.arcLength, p1.arcLength);
            const float s1 = std::max(p0.arcLength, p1.arcLength);
            bool passesCorner = false;
            for (size_t k = 0; k < n && !passesCorner; ++k) {
                if (k == i || k == (i + 1) % n) {
                    continue;
                }
                const ClosestPoint pk = closestPointOnPolyline(boundary.line, corners[k]);
                passesCorner = pk.distance <= kOnBoundary && pk.arcLength > s0 + 1e-3f && pk.arcLength < s1 - 1e-3f;
            }
            if (passesCorner) {
                break;
            }
            const Polyline between = interiorPointsBetween(boundary.line, p0.arcLength, p1.arcLength);
            outline.insert(outline.end(), between.begin(), between.end());
            followed = true;
            break;
        }
        // Freier Rand: rund, wenn eine der beiden Ecken eine Kurven-Ecke ist (Catmull-Rom durch die Nachbarecken;
        // an einer eckigen Ecke läuft die Kurve gerade heraus)
        const auto isCurved = [&](size_t k) { return k < curved.size() && curved[k]; };
        const size_t i1 = (i + 1) % n;
        if (!followed && n >= 3 && (isCurved(i) || isCurved(i1))) {
            const glm::vec2 q0 = isCurved(i) ? corners[(i + n - 1) % n] : c0 * 2.0f - c1;
            const glm::vec2 q3 = isCurved(i1) ? corners[(i + 2) % n] : c1 * 2.0f - c0;
            const Polyline curve = curveInterior(q0, c0, c1, q3, 2.0f);
            outline.insert(outline.end(), curve.begin(), curve.end());
        }
    }
    return removeDuplicatePoints(outline);
}

namespace {

glm::vec2 cornerCenter(const std::vector<glm::vec2>& corners) {
    glm::vec2 c(0.0f);
    for (glm::vec2 p : corners) {
        c += p;
    }
    return corners.empty() ? c : c / static_cast<float>(corners.size());
}

uint32_t mixBits(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

} // namespace

int LotCollection::cityStyleFor(glm::vec2 center, uint32_t random) const {
    // So weit reicht eine Stadt: näher als kJoin -> gehört dazu, sonst entsteht eine neue Stadt
    constexpr float kJoin = 45.0f;
    constexpr float kReach = 70.0f;
    const int count = static_cast<int>(builtinCityStyles().size());
    std::vector<float> weight(static_cast<size_t>(count), 0.0f);
    std::vector<bool> used(static_cast<size_t>(count), false);
    float nearest = 1e30f;
    for (const auto& [id, lot] : m_lots) {
        const int s = std::clamp(lot.cityStyle, 0, count - 1);
        used[static_cast<size_t>(s)] = true;
        const float d = glm::distance(cornerCenter(lot.corners), center);
        nearest = std::min(nearest, d);
        if (d < kReach) {
            weight[static_cast<size_t>(s)] += std::exp(-d / 20.0f);
        }
    }
    const float r = static_cast<float>(mixBits(random * 2654435761u + 977u) & 0xFFFF) / 65535.0f;
    if (nearest > kJoin) {
        // Neue Stadt: möglichst einen Stil, den es noch nirgends gibt
        std::vector<int> fresh;
        for (int s = 0; s < count; ++s) {
            if (!used[static_cast<size_t>(s)]) {
                fresh.push_back(s);
            }
        }
        if (fresh.empty()) {
            return static_cast<int>(mixBits(random + 31u) % static_cast<uint32_t>(count));
        }
        return fresh[std::min(fresh.size() - 1, static_cast<size_t>(r * static_cast<float>(fresh.size())))];
    }
    // Nachbarschaft: meist der Stil, der in der Nähe vorherrscht; an der Grenze zweier
    // Städte mischt es sich (Wahrscheinlichkeit nach Gewicht zum Quadrat)
    float total = 0.0f;
    for (float& w : weight) {
        w *= w;
        total += w;
    }
    if (total <= 0.0f) {
        return 0;
    }
    float acc = 0.0f;
    for (int s = 0; s < count; ++s) {
        acc += weight[static_cast<size_t>(s)] / total;
        if (r <= acc) {
            return s;
        }
    }
    return count - 1;
}


bool LotCollection::setCivicLevel(uint32_t lotId, int level, const RoadNetwork& roads) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || it->second.civic == CivicType::None || level < 1 || level > kCivicMaxLevel ||
        level == it->second.civicLevel) {
        return false;
    }
    Lot& lot = it->second;
    if (level > lot.civicLevel) {
        m_fresh.push_back({lotId, kAllHouses}); // Ausbauen: Bauanimation
    }
    lot.civicLevel = level;
    updateLot(lotId, lot, roads); // größeres Gebäude -> Hof-Bauplätze neu aufteilen
    for (auto a = lot.addons.begin(); a != lot.addons.end();) {
        a = a->first >= lot.layout.gardenSlots.size() ? lot.addons.erase(a) : std::next(a);
    }
    rebuildMesh(lotId);
    return true;
}
const char* LotCollection::cityStyleName(uint32_t lotId) const {
    const auto it = m_lots.find(lotId);
    const auto& cities = builtinCityStyles();
    if (it == m_lots.end()) {
        return "";
    }
    return cities[static_cast<size_t>(std::clamp(it->second.cityStyle, 0, static_cast<int>(cities.size()) - 1))]
        .name.c_str();
}

uint32_t LotCollection::add(std::vector<glm::vec2> corners, const RoadNetwork& roads, int cityStyle, CivicType civic,
                            std::vector<bool> curved) {
    if (corners.size() < 3) {
        return 0;
    }
    const uint32_t id = m_nextId++;
    const int style = cityStyle >= 0 ? cityStyle : cityStyleFor(cornerCenter(corners), id);
    Lot& lot = m_lots[id];
    lot.corners = std::move(corners);
    lot.curved = std::move(curved);
    lot.cityStyle = style;
    lot.color = kPlateColors[id % std::size(kPlateColors)];
    lot.civic = civic;
    updateLot(id, lot, roads);
    if (lot.outline.empty()) {
        m_lots.erase(id); // liegt ganz auf Straßen oder anderen Grundstücken
        return 0;
    }
    m_fresh.push_back({id, kAllHouses}); // neues Grundstück: alle Häuser mit Bauanimation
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
        if (lot.mayContain(p) && pointInPolygon(lot.outline, p)) {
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

void LotCollection::toggleCurved(CornerRef ref, const RoadNetwork& roads) {
    auto it = m_lots.find(ref.lot);
    if (it == m_lots.end() || ref.index >= it->second.corners.size()) {
        return;
    }
    Lot& lot = it->second;
    lot.curved.resize(lot.corners.size(), false);
    lot.curved[ref.index] = !lot.curved[ref.index];
    for (auto later = it; later != m_lots.end(); ++later) {
        updateLot(later->first, later->second, roads);
    }
    rebuildMesh();
}

void LotCollection::setCornerQuiet(CornerRef ref, glm::vec2 position) {
    auto it = m_lots.find(ref.lot);
    if (it != m_lots.end() && ref.index < it->second.corners.size()) {
        it->second.corners[ref.index] = position;
    }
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
            lot.cityStyle = original.cityStyle;
            lot.plaza = original.plaza;
            updateLot(newId, lot, roads);
        }
    }
    if (cut > 0) {
        rebuildMesh();
    }
    return cut;
}

void LotCollection::restoreAll(std::map<uint32_t, Lot> lots, const RoadNetwork& roads) {
    m_lots = std::move(lots);
    m_nextId = 1;
    for (const auto& [id, lot] : m_lots) {
        m_nextId = std::max(m_nextId, id + 1);
    }
    m_fresh.clear();
    rebuildOutlines(roads); // in der Reihenfolge der Nummern: ältere Grundstücke haben Vorrang wie beim Bauen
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


// ---------------------------------------------------------------------------
// Terrassen am Hang
// ---------------------------------------------------------------------------
namespace {

// Teil des Polygons auf einer Seite der Linie dot(p, axis) = u (keepAbove: dot >= u)
Polyline clipHalf(const Polyline& poly, glm::vec2 axis, float u, bool keepAbove) {
    Polyline out;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const glm::vec2 a = poly[i];
        const glm::vec2 b = poly[(i + 1) % n];
        float da = glm::dot(a, axis) - u;
        float db = glm::dot(b, axis) - u;
        if (!keepAbove) {
            da = -da;
            db = -db;
        }
        if (da >= 0.0f) {
            out.push_back(a);
        }
        if ((da >= 0.0f) != (db >= 0.0f)) {
            out.push_back(glm::mix(a, b, da / (da - db)));
        }
    }
    return out;
}

// Streifen k eines Grundstücks (zwischen cuts[k-1] und cuts[k])
Polyline stripPolygon(const Polyline& poly, const Lot::Terraces& t, size_t k) {
    Polyline p = poly;
    if (k > 0) {
        p = clipHalf(p, t.axis, t.cuts[k - 1], true);
    }
    if (k < t.cuts.size() && p.size() >= 3) {
        p = clipHalf(p, t.axis, t.cuts[k], false);
    }
    return p.size() >= 3 ? removeDuplicatePoints(p, 0.01f) : Polyline{};
}

const glm::vec3 kWallStone(0.60f, 0.57f, 0.52f);
const glm::vec3 kCopingStone(0.74f, 0.71f, 0.66f);

} // namespace

int LotCollection::stripLevel(const Lot& lot, glm::vec2 p) {
    const Lot::Terraces& t = lot.terraces;
    if (t.levels.empty()) {
        return 0;
    }
    const float u = glm::dot(p, t.axis);
    size_t i = 0;
    while (i < t.cuts.size() && u > t.cuts[i]) {
        ++i;
    }
    return t.levels[i];
}

float LotCollection::plateHeight(const Lot& lot, glm::vec2 p) {
    return static_cast<float>(stripLevel(lot, p)) * Terrain::kStep + kLotHeight;
}

int LotCollection::minLevel(const Lot& lot) {
    return lot.terraces.levels.empty() ? 0 : *std::min_element(lot.terraces.levels.begin(), lot.terraces.levels.end());
}

std::optional<float> LotCollection::surfaceAt(glm::vec2 p) const {
    for (const auto& [id, lot] : m_lots) {
        if (lot.mayContain(p) && pointInPolygon(lot.outline, p)) {
            return plateHeight(lot, p);
        }
    }
    return std::nullopt;
}

void LotCollection::retrace() {
    for (auto& [id, lot] : m_lots) {
        computeTerraces(lot);
    }
    rebuildMesh();
}

void LotCollection::computeTerraces(Lot& lot) const {
    lot.terraces = {};
    lot.terraces.levels = {0};
    if (m_terrain == nullptr || lot.outline.size() < 3) {
        return;
    }
    // Stufen des Geländes an den Zellmitten im Grundstück
    glm::vec2 lo(1e9f);
    glm::vec2 hi(-1e9f);
    for (glm::vec2 p : lot.outline) {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    std::vector<glm::vec3> samples; // x, z, Stufe
    for (float z = (std::floor(lo.y / Terrain::kCell) + 0.5f) * Terrain::kCell; z < hi.y; z += Terrain::kCell) {
        for (float x = (std::floor(lo.x / Terrain::kCell) + 0.5f) * Terrain::kCell; x < hi.x; x += Terrain::kCell) {
            if (pointInPolygon(lot.outline, glm::vec2(x, z))) {
                samples.emplace_back(x, z, static_cast<float>(m_terrain->levelAt(glm::vec2(x, z))));
            }
        }
    }
    if (samples.empty()) {
        lot.terraces.levels = {m_terrain->levelAt(cornerCenter(lot.outline))};
        return;
    }
    float lMin = 1e9f;
    float lMax = -1e9f;
    glm::vec3 mean(0.0f);
    for (const glm::vec3& s : samples) {
        lMin = std::min(lMin, s.z);
        lMax = std::max(lMax, s.z);
        mean += s / static_cast<float>(samples.size());
    }
    if (lMax - lMin < 0.5f) {
        lot.terraces.levels = {static_cast<int>(lMin)};
        return;
    }
    // Ebene durch die Stufen (kleinste Quadrate): Richtung bergauf und Steigung
    float sxx = 0.0f, sxz = 0.0f, szz = 0.0f, sxl = 0.0f, szl = 0.0f;
    for (const glm::vec3& s : samples) {
        const float dx = s.x - mean.x;
        const float dz = s.y - mean.y;
        const float dl = s.z - mean.z;
        sxx += dx * dx;
        sxz += dx * dz;
        szz += dz * dz;
        sxl += dx * dl;
        szl += dz * dl;
    }
    const float det = sxx * szz - sxz * sxz;
    if (std::abs(det) < 1e-6f) {
        lot.terraces.levels = {static_cast<int>(std::round(mean.z))};
        return;
    }
    const glm::vec2 g((sxl * szz - szl * sxz) / det, (szl * sxx - sxl * sxz) / det);
    const float slope = glm::length(g);
    if (slope < 1e-3f) {
        lot.terraces.levels = {static_cast<int>(std::round(mean.z))};
        return;
    }
    const glm::vec2 axis = g / slope;
    const float uMean = glm::dot(glm::vec2(mean.x, mean.y), axis);
    float uMin = 1e9f;
    float uMax = -1e9f;
    for (glm::vec2 p : lot.outline) {
        uMin = std::min(uMin, glm::dot(p, axis));
        uMax = std::max(uMax, glm::dot(p, axis));
    }
    auto levelAtU = [&](float u) { return mean.z + slope * (u - uMean); };
    const int low = static_cast<int>(std::clamp(std::round(levelAtU(uMin)), lMin, lMax));
    const int high = static_cast<int>(std::clamp(std::round(levelAtU(uMax)), lMin, lMax));
    if (low >= high) {
        lot.terraces.levels = {static_cast<int>(std::round(mean.z))};
        return;
    }
    Lot::Terraces t;
    t.axis = axis;
    for (int k = low; k <= high; ++k) {
        t.levels.push_back(k);
    }
    for (int k = low; k < high; ++k) {
        t.cuts.push_back(std::clamp(uMean + (static_cast<float>(k) + 0.5f - mean.z) / slope, uMin + 1.0f, uMax - 1.0f));
    }
    // Grenzen nicht durch Häuser legen: an den nächsten Hausrand schieben (höchstens 2 m; sonst steht das Haus mit Sockel über der Kante)
    std::vector<glm::vec2> blocked;
    for (const LotLayout::House& h : lot.layout.houses) {
        const float uc = glm::dot(h.center, axis);
        const float ext = std::abs(glm::dot(h.axisX, axis)) * h.halfSize.x + std::abs(glm::dot(h.axisY, axis)) * h.halfSize.y + 0.4f;
        blocked.emplace_back(uc - ext, uc + ext);
    }
    for (float& cut : t.cuts) {
        for (int round = 0; round < 4; ++round) {
            bool moved = false;
            for (glm::vec2 b : blocked) {
                if (cut > b.x && cut < b.y) {
                    const float to = (cut - b.x < b.y - cut) ? b.x : b.y;
                    if (std::abs(to - cut) <= 2.0f) {
                        cut = to;
                        moved = true;
                    }
                }
            }
            if (!moved) {
                break;
            }
        }
    }
    std::sort(t.cuts.begin(), t.cuts.end());
    // Zu schmale Streifen zusammenlegen (die Mauer wird dann zwei Stufen hoch)
    for (size_t i = 0; i + 1 < t.cuts.size();) {
        if (t.cuts[i + 1] - t.cuts[i] < 2.5f) {
            t.cuts.erase(t.cuts.begin() + static_cast<std::ptrdiff_t>(i + 1));
            t.levels.erase(t.levels.begin() + static_cast<std::ptrdiff_t>(i + 1));
        } else {
            ++i;
        }
    }
    while (!t.cuts.empty() && t.cuts.front() - uMin < 2.0f) {
        t.cuts.erase(t.cuts.begin());
        t.levels.erase(t.levels.begin());
    }
    while (!t.cuts.empty() && uMax - t.cuts.back() < 2.0f) {
        t.cuts.pop_back();
        t.levels.pop_back();
    }
    lot.terraces = t;
}

void LotCollection::buildTerraces(const Lot& lot) {
    const Lot::Terraces& t = lot.terraces;
    const float stone = materialValue(Material::Stone);
    const glm::vec2 side(-t.axis.y, t.axis.x);
    for (size_t k = 0; k < t.cuts.size(); ++k) {
        const float cut = t.cuts[k];
        const float lowH = static_cast<float>(t.levels[k]) * Terrain::kStep + kLotHeight;
        const float upH = static_cast<float>(t.levels[k + 1]) * Terrain::kStep + kLotHeight;
        // Mauerstücke = Kanten des unteren Streifens, die auf der Grenze liegen
        const Polyline below = stripPolygon(lot.outline, t, k);
        for (size_t i = 0; i < below.size(); ++i) {
            glm::vec2 a = below[i];
            glm::vec2 b = below[(i + 1) % below.size()];
            if (std::abs(glm::dot(a, t.axis) - cut) > 0.02f || std::abs(glm::dot(b, t.axis) - cut) > 0.02f) {
                continue;
            }
            if (glm::dot(b - a, side) < 0.0f) {
                std::swap(a, b);
            }
            const float len = glm::distance(a, b);
            if (len < 0.5f) {
                continue;
            }
            const glm::vec2 dir = (b - a) / len;
            // Abstand von p bis zum nächsten Gebäude (negativ = darin): Häuser und Blöcke des Blockrands
            auto clearance = [&](glm::vec2 p) {
                float clear = 1e9f;
                for (const LotLayout::House& h : lot.layout.houses) {
                    const glm::vec2 d = p - h.center;
                    const glm::vec2 q(std::abs(glm::dot(d, h.axisX)) - h.halfSize.x, std::abs(glm::dot(d, h.axisY)) - h.halfSize.y);
                    clear = std::min(clear, glm::length(glm::max(q, glm::vec2(0.0f))) + std::min(std::max(q.x, q.y), 0.0f));
                }
                for (const LotLayout::Block& blk : lot.layout.blocks) {
                    const Polyline& P = blk.outline;
                    if (P.size() < 3) {
                        continue;
                    }
                    Polyline ring = P;
                    ring.push_back(P.front());
                    const float edge = closestPointOnPolyline(ring, p).distance;
                    clear = std::min(clear, pointInPolygon(P, p) ? -edge : edge);
                }
                return clear;
            };
            // Treppe: dort, wo sie am weitesten von Häusern weg ist
            float stairAt = -1.0f;
            if (len >= 3.0f) {
                float best = -1.0f;
                for (float s = 1.2f; s <= len - 1.2f; s += 0.5f) {
                    const float clear = clearance(a + dir * s - t.axis * 0.8f);
                    if (clear > best) {
                        best = clear;
                        stairAt = s;
                    }
                }
                if (best < 1.0f) {
                    stairAt = -1.0f; // kein Platz vor der Mauer
                }
            }
            // Brüstung auf der Mauerkrone (mit Lücke an der Treppe) und Abdeckplatte
            auto piece = [&](float s0, float s1) {
                if (s1 - s0 < 0.2f) {
                    return;
                }
                const glm::vec2 c = a + dir * (0.5f * (s0 + s1)) + t.axis * 0.18f;
                size_t mark = m_mesh.vertices.size();
                appendOrientedBox(m_mesh, c, dir, t.axis, glm::vec2(0.5f * (s1 - s0), 0.18f), upH - 0.05f, upH + 0.38f, kWallStone);
                appendOrientedBox(m_mesh, c, dir, t.axis, glm::vec2(0.5f * (s1 - s0) + 0.02f, 0.23f), upH + 0.38f, upH + 0.46f,
                                  kCopingStone);
                m_mesh.setMaterial(mark, stone);
            };
            // Wo ein Haus über der Kante steht (auf seinem Sockel), keine Brüstung
            auto inHouse = [&](float s) { return clearance(a + dir * s) < 0.35f; };
            auto parapet = [&](float s0, float s1) {
                float run = -1.0f;
                for (float s = s0; s <= s1 + 1e-4f; s += 0.25f) {
                    const float at = std::min(s, s1);
                    if (!inHouse(at)) {
                        if (run < 0.0f) {
                            run = at;
                        }
                    } else if (run >= 0.0f) {
                        piece(run, at);
                        run = -1.0f;
                    }
                }
                if (run >= 0.0f) {
                    piece(run, s1);
                }
            };
            if (stairAt < 0.0f) {
                parapet(0.0f, len);
                continue;
            }
            parapet(0.0f, stairAt - 0.75f);
            parapet(stairAt + 0.75f, len);
            // Treppe vor der Mauer auf dem unteren Streifen, hinauf bis zur Mauerkrone
            const float rise = upH - lowH;
            const int steps = std::max(2, static_cast<int>(std::ceil(rise / 0.19f)));
            constexpr float kRun = 0.28f;
            const glm::vec2 foot = a + dir * stairAt;
            const size_t mark = m_mesh.vertices.size();
            for (int st = 0; st < steps; ++st) {
                const float depth = static_cast<float>(steps - st) * kRun;
                const glm::vec2 c = foot - t.axis * (0.5f * depth);
                appendOrientedBox(m_mesh, c, dir, t.axis, glm::vec2(0.65f, 0.5f * depth), lowH - 0.02f,
                                  lowH + rise * static_cast<float>(st + 1) / static_cast<float>(steps), kCopingStone);
            }
            // Wangen links und rechts
            const float total = static_cast<float>(steps) * kRun;
            for (float sgn : {-1.0f, 1.0f}) {
                const glm::vec2 c = foot + dir * (sgn * 0.78f) - t.axis * (0.5f * total);
                appendOrientedBox(m_mesh, c, dir, t.axis, glm::vec2(0.13f, 0.5f * total), lowH - 0.02f, upH + 0.1f, kWallStone);
            }
            m_mesh.setMaterial(mark, stone);
        }
    }
}
void LotCollection::rebuildMesh() {
    hitch::Scope hs("Lots::rebuildMesh");
    ++m_version;
    m_mesh = {};
    m_pieces.clear();
    m_hits.clear();
    m_facadeReports.clear();
    m_addonLights.clear();
    m_ranges.clear();
    for (const auto& [id, lot] : m_lots) {
        LotRange r{m_mesh.vertices.size(), m_mesh.indices.size(), m_pieces.size(), m_hits.size(), m_addonLights.size()};
        buildLot(id, lot);
        r.vertices = m_mesh.vertices.size() - r.vertex;
        r.indices = m_mesh.indices.size() - r.index;
        r.pieces = m_pieces.size() - r.piece;
        r.hits = m_hits.size() - r.hit;
        r.lights = m_addonLights.size() - r.light;
        m_ranges[id] = r;
    }
    updateVersions();
}

namespace {
// Abschnitt [start, start + count) von all durch part ersetzen
template <typename T>
void spliceRange(std::vector<T>& all, size_t start, size_t count, const std::vector<T>& part) {
    const auto at = [&](size_t i) { return all.begin() + static_cast<std::ptrdiff_t>(i); };
    const size_t same = std::min(count, part.size());
    std::copy(part.begin(), part.begin() + static_cast<std::ptrdiff_t>(same), at(start));
    if (part.size() < count) {
        all.erase(at(start + same), at(start + count));
    } else {
        all.insert(at(start + same), part.begin() + static_cast<std::ptrdiff_t>(same), part.end());
    }
}
} // namespace

void LotCollection::rebuildMesh(uint32_t lotId) {
    const auto it = m_lots.find(lotId);
    const auto range = m_ranges.find(lotId);
    if (it == m_lots.end() || range == m_ranges.end() || m_ranges.size() != m_lots.size()) {
        rebuildMesh();
        return;
    }
    hitch::Scope hs("Lots::rebuildMesh");
    ++m_version;
    // Berichte dieses Grundstücks verwerfen (Schlüssel: Grundstück << 32 | Haus)
    m_facadeReports.erase(m_facadeReports.lower_bound(static_cast<uint64_t>(lotId) << 32),
                          m_facadeReports.lower_bound((static_cast<uint64_t>(lotId) + 1) << 32));
    // Nur dieses Grundstück in leere Listen bauen, dann in die gemeinsamen einsetzen
    MeshData mesh;
    std::vector<PiecePlacement> pieces;
    std::vector<HouseHit> hits;
    std::vector<AddonLight> lights;
    const auto swapLists = [&] {
        std::swap(mesh, m_mesh);
        pieces.swap(m_pieces);
        hits.swap(m_hits);
        lights.swap(m_addonLights);
    };
    swapLists();
    buildLot(lotId, it->second);
    swapLists();

    LotRange& r = range->second;
    const auto offset = static_cast<uint32_t>(r.vertex);
    for (uint32_t& i : mesh.indices) {
        i += offset;
    }
    const uint32_t shift = static_cast<uint32_t>(mesh.vertices.size()) - static_cast<uint32_t>(r.vertices); // Überlauf erlaubt
    for (size_t i = r.index + r.indices; i < m_mesh.indices.size(); ++i) {
        m_mesh.indices[i] += shift;
    }
    spliceRange(m_mesh.vertices, r.vertex, r.vertices, mesh.vertices);
    spliceRange(m_mesh.indices, r.index, r.indices, mesh.indices);
    spliceRange(m_pieces, r.piece, r.pieces, pieces);
    spliceRange(m_hits, r.hit, r.hits, hits);
    spliceRange(m_addonLights, r.light, r.lights, lights);
    for (auto later = std::next(range); later != m_ranges.end(); ++later) {
        LotRange& q = later->second;
        q.vertex += mesh.vertices.size() - r.vertices;
        q.index += mesh.indices.size() - r.indices;
        q.piece += pieces.size() - r.pieces;
        q.hit += hits.size() - r.hits;
        q.light += lights.size() - r.lights;
    }
    r.vertices = mesh.vertices.size();
    r.indices = mesh.indices.size();
    r.pieces = pieces.size();
    r.hits = hits.size();
    r.lights = lights.size();
    updateVersions();
}

void LotCollection::updateVersions() {
    uint64_t ground = 1469598103934665603ull;
    const auto mixBits = [](uint64_t& sig, uint32_t v) { sig = (sig ^ v) * 1099511628211ull; };
    const auto mix = [&](uint64_t& sig, float v) { mixBits(sig, std::bit_cast<uint32_t>(v)); };
    const auto mix2 = [&](uint64_t& sig, glm::vec2 v) {
        mix(sig, v.x);
        mix(sig, v.y);
    };
    for (const auto& [id, lot] : m_lots) {
        mixBits(ground, id);
        for (const glm::vec2 p : lot.outline) {
            mix2(ground, p);
        }
        mix2(ground, lot.terraces.axis);
        for (const float c : lot.terraces.cuts) {
            mix(ground, c);
        }
        for (const int l : lot.terraces.levels) {
            mixBits(ground, static_cast<uint32_t>(l));
        }
    }
    uint64_t foot = ground;
    for (const auto& [id, lot] : m_lots) {
        mixBits(foot, id);
        for (const LotLayout::House& h : lot.layout.houses) {
            mix2(foot, h.center);
            mix2(foot, h.axisX);
            mix2(foot, h.halfSize);
        }
        for (const LotLayout::Block& b : lot.layout.blocks) {
            mixBits(foot, static_cast<uint32_t>(b.outline.size()));
            for (const glm::vec2 p : b.outline) {
                mix2(foot, p);
            }
        }
    }
    m_groundVersion += ground != m_groundSig ? 1u : 0u;
    m_footprintVersion += foot != m_footprintSig ? 1u : 0u;
    m_groundSig = ground;
    m_footprintSig = foot;
}

float LotCollection::groundHeight(glm::vec2 p) const {
    const std::optional<float> plate = surfaceAt(p);
    return plate ? *plate : m_terrain != nullptr ? m_terrain->heightAt(p) : 0.0f;
}

float LotCollection::raisedToFront(float baseY, glm::vec2 front, glm::vec2 out) const {
    const glm::vec2 side(-out.y, out.x);
    float g = -1e9f;
    for (const float s : {-0.9f, 0.0f, 0.9f}) {
        g = std::max(g, groundHeight(front + side * s));
    }
    // Straße liegt höher als das Grundstück: Haus auf Straßenhöhe (Sockel darunter), sonst steckt die Tür in der Erde
    return g > baseY + 0.12f && g < baseY + 3.4f ? g : baseY;
}

int LotCollection::groundClass(glm::vec2 p, float y) const {
    const std::optional<float> plate = surfaceAt(p);
    if (!plate && m_terrain == nullptr) {
        return 0;
    }
    const float g = plate ? *plate : m_terrain->heightAt(p);
    return g > y + 0.12f ? 1 : g < y - 0.75f ? -1 : 0;
}

std::function<int(glm::vec2, float)> LotCollection::groundProbe(uint32_t id) {
    return [this, id](glm::vec2 p, float y) {
        const int r = groundClass(p, y);
        m_groundChecks[id].push_back({p, y, r});
        return r;
    };
}

void LotCollection::refitGround() {
    std::vector<uint32_t> stale;
    for (const auto& [id, checks] : m_groundChecks) {
        if (m_lots.count(id) != 0 && std::any_of(checks.begin(), checks.end(), [&](const GroundCheck& c) {
                return groundClass(c.p, c.y) != c.result;
            })) {
            stale.push_back(id);
        }
    }
    if (stale.size() > 8) {
        rebuildMesh();
        return;
    }
    for (const uint32_t id : stale) {
        rebuildMesh(id);
    }
}

void LotCollection::buildLot(uint32_t id, const Lot& lot) {
    m_groundChecks.erase(id);
    // Bodenplatte je Terrassenstufe: Gehwegplatten, Rand aus Stein bis tief ins Gelände
    // (am Hang sieht man so Sockel- und Stützmauern statt schwebender Platten)
    const Lot::Terraces& terr = lot.terraces;
    const size_t stripCount = std::max<size_t>(1, terr.levels.size());
    const bool terraced = stripCount > 1;
    // Park: verschneite Wiese, Stadtplatz: Kopfsteinpflaster, Brunnen/Denkmal: helle Platten
    const glm::vec3 plateColor = lot.civic == CivicType::Park     ? kGarden
                                 : lot.civic == CivicType::Square ? glm::vec3(0.60f, 0.56f, 0.52f)
                                 : isPark(lot.civic)              ? glm::vec3(0.78f, 0.75f, 0.70f)
                                                                  : lot.color;
    const Material plateMaterial = lot.civic == CivicType::Park     ? Material::Grass
                                   : lot.civic == CivicType::Square ? Material::Cobble
                                                                    : Material::Slabs;
    size_t mark = m_mesh.vertices.size();
    for (size_t k = 0; k < stripCount; ++k) {
        const Polyline strip = terraced ? stripPolygon(lot.outline, terr, k) : lot.outline;
        if (strip.size() < 3) {
            continue;
        }
        const float h = terr.levels.empty() ? kLotHeight : static_cast<float>(terr.levels[k]) * Terrain::kStep + kLotHeight;
        appendPolygon(m_mesh, strip, h, plateColor);
    }
    m_mesh.setMaterial(mark, materialValue(plateMaterial));
    mark = m_mesh.vertices.size();
    for (size_t k = 0; k < stripCount; ++k) {
        const Polyline strip = terraced ? stripPolygon(lot.outline, terr, k) : lot.outline;
        if (strip.size() < 3) {
            continue;
        }
        const float h = terr.levels.empty() ? kLotHeight : static_cast<float>(terr.levels[k]) * Terrain::kStep + kLotHeight;
        appendPolygonWalls(m_mesh, strip, h - 6.0f, h, (terraced || h > 0.5f) ? kWallStone : lot.color * 0.92f);
    }
    m_mesh.setMaterial(mark, materialValue(Material::Stone));
    if (terraced) {
        buildTerraces(lot);
    }

    // Gärten und Innenhöfe: Wiese, je Stufe auf deren Höhe
    mark = m_mesh.vertices.size();
    for (const LotLayout::Patch& patch : lot.layout.green) {
        const Polyline shape = patch.outline.size() >= 3
                                   ? patch.outline
                                   : Polyline{patch.corners[0], patch.corners[1], patch.corners[2], patch.corners[3]};
        const glm::vec3 color = patch.courtyard ? kCourtyard : kGarden;
        for (size_t k = 0; k < stripCount; ++k) {
            const Polyline part = terraced ? stripPolygon(shape, terr, k) : shape;
            if (part.size() < 3) {
                continue;
            }
            const float h = terr.levels.empty() ? kLotHeight : static_cast<float>(terr.levels[k]) * Terrain::kStep + kLotHeight;
            if (!terraced && patch.outline.size() < 3) {
                appendFlatQuad(m_mesh, patch.corners[0], patch.corners[1], patch.corners[2], patch.corners[3], h + 0.02f, color);
            } else {
                appendPolygon(m_mesh, part, h + 0.02f, color);
            }
        }
    }
    m_mesh.setMaterial(mark, materialValue(Material::Grass));

    // Hecken zwischen den Gärten (nicht dort, wo ein geformtes Haus hingewachsen ist)
    const std::vector<WorldBox> houseAreas = houseBoxes(lot, SIZE_MAX);
    mark = m_mesh.vertices.size();
    for (const LotLayout::Hedge& hedge : lot.layout.hedges) {
        bool underHouse = false;
        for (const WorldBox& o : houseAreas) {
            underHouse = underHouse || boxesOverlap(hedge.center, lot.layout.axisX, lot.layout.axisY, hedge.halfSize - 0.05f,
                                                    o.center, o.axisX, o.axisY, o.halfSize);
        }
        if (underHouse) {
            continue;
        }
        const float h = plateHeight(lot, hedge.center);
        appendOrientedBox(m_mesh, hedge.center, lot.layout.axisX, lot.layout.axisY, hedge.halfSize, h, h + 0.9f, kHedge);
    }
    m_mesh.setMaterial(mark, materialValue(Material::Hedge));

    // Zone: farbiger Rand (grün Wohnen, blau Gewerbe, gelb Industrie), solange dort noch Platz frei ist
    if (lot.zone != Zone::None && (lot.zone == Zone::Industrial ? lot.civic == CivicType::None : !lot.unbuilt.empty()) &&
        lot.outline.size() >= 2) {
        const glm::vec3 zc = lot.zone == Zone::Residential ? glm::vec3(0.30f, 0.66f, 0.32f)
                             : lot.zone == Zone::Commercial ? glm::vec3(0.27f, 0.50f, 0.86f)
                                                            : glm::vec3(0.88f, 0.66f, 0.16f);
        const size_t zmark = m_mesh.vertices.size();
        glm::vec2 mid(0.0f);
        for (const glm::vec2 p : lot.outline) {
            mid += p / static_cast<float>(lot.outline.size());
        }
        for (size_t i = 0; i < lot.outline.size(); ++i) {
            const glm::vec2 a = lot.outline[i];
            const glm::vec2 b = lot.outline[(i + 1) % lot.outline.size()];
            const float len = glm::distance(a, b);
            if (len < 0.2f) {
                continue;
            }
            const glm::vec2 dir = (b - a) / len;
            glm::vec2 inward(-dir.y, dir.x);
            if (glm::dot(inward, mid - (a + b) * 0.5f) < 0.0f) {
                inward = -inward;
            }
            const glm::vec2 c = (a + b) * 0.5f + inward * 0.9f;
            const float h = plateHeight(lot, c);
            appendOrientedBox(m_mesh, c, dir, inward, glm::vec2(len * 0.5f, 0.5f), h, h + 0.06f, zc);
        }
        m_mesh.setMaterial(zmark, materialValue(Material::CarPaint)); // ohne Schnee: bleibt sichtbar
    }

    for (size_t houseIndex = 0; houseIndex < lot.layout.houses.size(); ++houseIndex) {
        if (lot.absorbed.count(static_cast<uint32_t>(houseIndex)) > 0 || lot.unbuilt.count(static_cast<uint32_t>(houseIndex)) > 0) {
            continue; // steckt in einem zusammengewachsenen Haus
        }
        const LotLayout::House house = applyUpgrade(lot, houseIndex);
        // Vom Spieler geformt: mehrere Flügel statt eines Rechtecks (nicht bei Hochhäusern)
        const HouseShape* shape = (house.type == BuildingType::Tower || house.type == BuildingType::Skyscraper)
                                      ? nullptr
                                      : validShape(lot, houseIndex);
        // Grundflächen (Welt): Flügel und Blöcke oder das ganze Haus (Mitte, halbe Größe)
        const std::vector<std::pair<glm::vec2, glm::vec2>> parts = houseFootprints(shape, house);
        // Haus steht eben auf der höchsten Stufe unter sich; reicht es über eine Terrassenkante,
        // trägt es ein Natursteinsockel bis hinunter zur unteren Stufe
        float baseY = plateHeight(lot, house.center);
        float footY = baseY;
        for (const auto& [pc, ph] : parts) {
            for (float sx : {-1.0f, 1.0f}) {
                for (float sy : {-1.0f, 1.0f}) {
                    const float h = plateHeight(lot, pc + house.axisX * (sx * ph.x) + house.axisY * (sy * ph.y));
                    baseY = std::max(baseY, h);
                    footY = std::min(footY, h);
                }
            }
        }
        // Stufe knapp vor der Haustür: Haus steht auf ihr, sonst steckt die Tür in der Erde
        baseY = raisedToFront(baseY, house.center - house.axisY * (house.halfSize.y + 1.0f), -house.axisY);
        if (footY < baseY - 0.05f) {
            const size_t plinth = m_mesh.vertices.size();
            if (shape != nullptr && (!shape->blocks.empty() || !shape->cuts.empty())) {
                // schräge Teile: Sockel folgt ihrem Grundriss
                for (size_t k = 0; k < pieceCount(*shape); ++k) {
                    for (const std::vector<glm::vec2>& poly : piecePolygons(*shape, k)) {
                        const Polyline ring = localToWorld(*shape, insetPolygon(poly, -0.12f));
                        appendPolygonWalls(m_mesh, ring, footY - 0.1f, baseY + 0.05f, kWallStone * 0.95f);
                        appendPolygon(m_mesh, ring, baseY + 0.05f, kWallStone * 0.95f);
                    }
                }
            } else {
                for (const auto& [pc, ph] : parts) {
                    appendOrientedBox(m_mesh, pc, house.axisX, house.axisY, ph + 0.12f, footY - 0.1f, baseY + 0.05f,
                                      kWallStone * 0.95f);
                }
            }
            m_mesh.setMaterial(plinth, materialValue(Material::Stone));
        }
        if (m_kit == nullptr || m_kit->pieces().empty()) {
            for (const auto& [pc, ph] : parts) { // ohne Kit: Boxen in Typfarbe
                LotLayout::House box = house;
                box.center = pc;
                box.halfSize = ph;
                appendHouse(m_mesh, box, baseY);
            }
            continue;
        }
        if (lot.civic == CivicType::None && lot.ruins.count(static_cast<uint32_t>(houseIndex)) > 0) {
            // Abgebrannt: verkohlte Außenmauern mit gezackter Oberkante, Schutt und Balken im Inneren
            const float fullH = 3.0f * static_cast<float>(std::max(1, house.floors)) + 1.0f;
            uint32_t rs = id * 2654435761u + static_cast<uint32_t>(houseIndex) * 40503u + 7u;
            auto rf = [&rs] {
                rs = rs * 1664525u + 1013904223u;
                return static_cast<float>((rs >> 8) & 0xFFFF) / 65535.0f;
            };
            const glm::vec3 soot(0.17f, 0.15f, 0.14f);
            const glm::vec3 scorched(0.32f, 0.29f, 0.27f);
            const glm::vec3 charWood(0.12f, 0.09f, 0.07f);
            float top = baseY + 1.0f;
            const size_t stoneStart = m_mesh.vertices.size();
            for (const auto& [pc, ph] : parts) {
                // Schuttboden
                appendOrientedBox(m_mesh, pc, house.axisX, house.axisY, ph - 0.1f, baseY, baseY + 0.35f, soot);
                for (int side = 0; side < 4; ++side) {
                    const bool alongX = side < 2;
                    const float sgn = (side % 2 == 0) ? -1.0f : 1.0f;
                    const glm::vec2 dir = alongX ? house.axisX : house.axisY;
                    const glm::vec2 nrm = alongX ? house.axisY : house.axisX;
                    const float halfLen = alongX ? ph.x : ph.y;
                    const float offN = (alongX ? ph.y : ph.x) - 0.14f;
                    const int pieces = std::max(2, static_cast<int>(halfLen * 2.0f / 1.1f));
                    const float w = halfLen * 2.0f / static_cast<float>(pieces);
                    for (int k = 0; k < pieces; ++k) {
                        const float along = -halfLen + w * (static_cast<float>(k) + 0.5f);
                        float h = fullH * (0.25f + 0.55f * rf());
                        if (k == 0 || k == pieces - 1) {
                            h = std::max(h, fullH * 0.7f); // Ecken stehen länger
                        }
                        if (rf() < 0.12f) {
                            h = 0.6f; // eingestürzt
                        }
                        const glm::vec2 c = pc + dir * along + nrm * (sgn * offN);
                        appendOrientedBox(m_mesh, c, dir, nrm, glm::vec2(w * 0.5f + 0.01f, 0.14f), baseY,
                                          baseY + h, rf() < 0.5f ? soot : scorched);
                        top = std::max(top, baseY + h);
                    }
                }
            }
            m_mesh.setMaterial(stoneStart, materialValue(Material::Stone));
            // verkohlte Balken quer über dem Schutt
            const size_t woodStart = m_mesh.vertices.size();
            for (const auto& [pc, ph] : parts) {
                const int beams = 2 + static_cast<int>(rf() * 3.0f);
                for (int b = 0; b < beams; ++b) {
                    const float ang = rf() * 3.14159f;
                    const glm::vec2 d = house.axisX * std::cos(ang) + house.axisY * std::sin(ang);
                    const glm::vec2 n(-d.y, d.x);
                    const glm::vec2 c = pc + house.axisX * ((rf() - 0.5f) * ph.x) + house.axisY * ((rf() - 0.5f) * ph.y);
                    const float len = std::min(ph.x, ph.y) * (0.5f + 0.4f * rf());
                    const float y0 = baseY + 0.3f + 0.25f * static_cast<float>(b % 2);
                    appendOrientedBox(m_mesh, c, d, n, glm::vec2(len, 0.11f), y0, y0 + 0.2f, charWood);
                }
            }
            m_mesh.setMaterial(woodStart, materialValue(Material::Wood));
            HouseHit hit;
            hit.lot = id;
            hit.house = static_cast<uint32_t>(houseIndex);
            hit.center = house.center;
            hit.axisX = house.axisX;
            hit.axisY = house.axisY;
            hit.baseY = baseY;
            hit.halfSize = house.halfSize;
            hit.topY = top;
            hit.type = house.type;
            hit.floors = house.floors;
            hit.ruin = true;
            m_hits.push_back(hit);
            continue;
        }
        if (lot.civic != CivicType::None) {
            // Öffentliches Gebäude: eigener Aufbau je Typ und Stufe, Fassaden im Stil der Stadt
            const size_t firstVertex = m_mesh.vertices.size();
            buildCivic(m_mesh, m_pieces, *m_kit, house, lot.civic, lot.civicLevel, lot.cityStyle, baseY,
                       id * 2246822519u + 17u, m_addonLights);
            HouseHit hit;
            hit.lot = id;
            hit.house = static_cast<uint32_t>(houseIndex);
            hit.center = house.center;
            hit.axisX = house.axisX;
            hit.axisY = house.axisY;
            hit.baseY = baseY;
            glm::vec2 ext = house.halfSize;
            float top = baseY + 1.0f;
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
            hit.palette = 0;
            m_hits.push_back(hit);
            continue;
        }
        // Echtes Haus aus dem Bauteil-Kit: Stil und Farbvariante je nach Gebäudetyp
        HouseSpec spec;
        const HouseStyle* stylePtr = nullptr;
        int palette = 0;
        if (!baseSpecFor(id, lot, houseIndex, spec, stylePtr, palette)) {
            continue;
        }
        const size_t firstVertex = m_mesh.vertices.size();
        const HouseStyle& style = *stylePtr;
        // Fenster des Spielers mitgeben und festhalten, was gebaut wird (nicht bei Hochhäusern)
        if (house.type != BuildingType::Tower && house.type != BuildingType::Skyscraper) {
            FacadeReport& report = m_facadeReports[(static_cast<uint64_t>(id) << 32) | houseIndex];
            report.baseY = spec.baseY;
            spec.report = &report;
            const auto edits = lot.facades.find(static_cast<uint32_t>(houseIndex));
            spec.ground = groundProbe(id);
            spec.groundY = [this](glm::vec2 p) { return groundHeight(p); };
            spec.edits = edits != lot.facades.end() && !edits->second.empty() ? &edits->second : nullptr;
        }
        if (shape) {
            buildShaped(id, lot, houseIndex, house, *shape, spec, style, palette);
            continue;
        }
        if (house.type == BuildingType::Tower || house.type == BuildingType::Skyscraper) {
            buildHighRise(house, spec, style, palette);
        } else {
            // Dach des Spielers
            const RoofSettings rr = roofOf(spec, -1);
            applyRoof(spec, rr);
            std::deque<HouseStyle> styleStore;
            buildHouse(m_mesh, m_pieces, *m_kit, *roofStyle(style, rr, styleStore), palette, spec);
        }

        // Hitbox aus der tatsächlich gebauten Form messen (mit Dach, Erker, Turm)
        HouseHit hit;
        hit.lot = id;
        hit.house = static_cast<uint32_t>(houseIndex);
        hit.center = house.center;
        hit.axisX = house.axisX;
        hit.axisY = house.axisY;
        hit.baseY = baseY;
        glm::vec2 ext = house.halfSize;
        float top = baseY + 1.0f;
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
    // Blockrand: Häuser folgen dem Straßenrand (runde Kanten, spitze Ecken), innen ein Hof.
    // Jeder Block ist ein eigenes Haus (Hausnummer blockId(b)): Ausbau, Fenster, Deko, Dach, Ruine.
    if (!lot.layout.blocks.empty() && m_kit != nullptr && !m_kit->pieces().empty() && lot.civic == CivicType::None) {
        struct BlockPart {
            size_t index = 0;
            FreeSpec spec;
            const HouseStyle* style = nullptr;
            int palette = 0;
            float footY = 0.0f;
            bool ruin = false;
        };
        std::deque<HouseStyle> blockStyles; // Stil-Kopien mit Neigung/Überstand des Spielers
        std::vector<BlockPart> parts;
        for (size_t b = 0; b < lot.layout.blocks.size(); ++b) {
            BlockPart p;
            if (lot.unbuilt.count(blockId(b)) > 0) {
                continue; // Zone: noch nicht gebaut
            }
            p.index = b;
            if (!blockSpecFor(id, lot, b, p.spec, p.style, p.palette, p.footY)) {
                continue;
            }
            const uint32_t key = blockId(b);
            p.ruin = lot.ruins.count(key) > 0;
            if (!p.ruin) {
                // Fenster, Deko und Dach des Spielers; festhalten, was gebaut wird
                FacadeReport& report = m_facadeReports[(static_cast<uint64_t>(id) << 32) | key];
                report = FacadeReport{};
                report.baseY = p.spec.baseY;
                p.spec.recipe.report = &report;
                const auto edits = lot.facades.find(key);
                p.spec.recipe.ground = groundProbe(id);
                p.spec.recipe.groundY = [this](glm::vec2 q) { return groundHeight(q); };
                p.spec.recipe.edits = edits != lot.facades.end() && !edits->second.empty() ? &edits->second : nullptr;
                const RoofSettings rr = roofOf(p.spec.recipe, -1);
                p.spec.roofKind = rr.kind == kRoofStepped ? static_cast<int>(RoofKind::Mansard) : rr.kind;
                p.spec.recipe.roofMaterial = rr.material;
                p.style = roofStyle(*p.style, rr, blockStyles);
            }
            parts.push_back(std::move(p));
        }
        // Nachbarblöcke verdecken einander: an den Brandwänden keine Fenster (Ruinen nur bis zur Mauerkrone)
        std::vector<Occluder> occ;
        occ.reserve(parts.size());
        for (const BlockPart& p : parts) {
            Occluder o = freeOccluder(*p.style, p.spec);
            if (p.ruin) {
                const float y = p.spec.baseY + 2.0f;
                o.top = [y](glm::vec2) { return y; };
            }
            occ.push_back(std::move(o));
        }
        for (size_t i = 0; i < parts.size(); ++i) {
            for (size_t j = 0; j < parts.size(); ++j) {
                if (j != i) {
                    parts[i].spec.occluders.push_back(occ[j]);
                }
            }
        }
        for (BlockPart& p : parts) {
            const LotLayout::House h = blockHouse(lot, p.index);
            const size_t firstVertex = m_mesh.vertices.size();
            if (p.footY < p.spec.baseY - 0.05f) {
                const size_t plinth = m_mesh.vertices.size();
                const Polyline ring = insetPolygon(p.spec.outline, -0.12f);
                appendPolygonWalls(m_mesh, ring, p.footY - 0.1f, p.spec.baseY + 0.05f, kWallStone * 0.95f);
                appendPolygon(m_mesh, ring, p.spec.baseY + 0.05f, kWallStone * 0.95f);
                m_mesh.setMaterial(plinth, materialValue(Material::Stone));
            }
            const float baseY = p.spec.baseY;
            float top = baseY + 1.0f;
            if (p.ruin) {
                // Abgebrannt: Schutt auf dem Grundriss, verkohlte Mauerreste entlang des Umrisses, Balken
                const float fullH = 3.0f * static_cast<float>(std::max(1, p.spec.floors)) + 1.0f;
                uint32_t rs = id * 2654435761u + static_cast<uint32_t>(p.index) * 40503u + 911u;
                auto rf = [&rs] {
                    rs = rs * 1664525u + 1013904223u;
                    return static_cast<float>((rs >> 8) & 0xFFFF) / 65535.0f;
                };
                const glm::vec3 soot(0.17f, 0.15f, 0.14f);
                const glm::vec3 scorched(0.32f, 0.29f, 0.27f);
                const glm::vec3 charWood(0.12f, 0.09f, 0.07f);
                const Polyline& P = p.spec.outline;
                const bool ccw = signedArea(P) > 0.0f;
                const size_t stoneStart = m_mesh.vertices.size();
                appendPolygon(m_mesh, insetPolygon(P, 0.1f), baseY + 0.35f, soot);
                // Mauerstücke an der Innenseite des Umrisses (Richtung aus dem Umlaufsinn)
                for (size_t e = 0; e < P.size(); ++e) {
                    const glm::vec2 a = P[e];
                    const glm::vec2 c = P[(e + 1) % P.size()];
                    const float len = glm::length(c - a);
                    if (len < 0.3f) {
                        continue;
                    }
                    const glm::vec2 dir = (c - a) / len;
                    glm::vec2 nrm(-dir.y, dir.x);
                    if (!ccw) { // links der Kante liegt bei positivem Umlaufsinn das Innere
                        nrm = -nrm;
                    }
                    const int pieces = std::max(1, static_cast<int>(len / 1.1f));
                    const float w = len / static_cast<float>(pieces);
                    for (int k = 0; k < pieces; ++k) {
                        float ht = fullH * (0.25f + 0.55f * rf());
                        if (k == 0 || k == pieces - 1) {
                            ht = std::max(ht, fullH * 0.7f); // Ecken stehen länger
                        }
                        if (rf() < 0.12f) {
                            ht = 0.6f; // eingestürzt
                        }
                        const glm::vec2 mid = a + dir * (w * (static_cast<float>(k) + 0.5f)) + nrm * 0.14f;
                        appendOrientedBox(m_mesh, mid, dir, nrm, glm::vec2(w * 0.5f + 0.01f, 0.14f), baseY, baseY + ht,
                                          rf() < 0.5f ? soot : scorched);
                        top = std::max(top, baseY + ht);
                    }
                }
                m_mesh.setMaterial(stoneStart, materialValue(Material::Stone));
                const size_t woodStart = m_mesh.vertices.size();
                const int beams = 3 + static_cast<int>(rf() * 3.0f);
                for (int k = 0; k < beams; ++k) {
                    const float ang = rf() * 3.14159f;
                    const glm::vec2 d = h.axisX * std::cos(ang) + h.axisY * std::sin(ang);
                    const glm::vec2 n(-d.y, d.x);
                    const glm::vec2 c = h.center + h.axisX * ((rf() - 0.5f) * h.halfSize.x) +
                                        h.axisY * ((rf() - 0.5f) * h.halfSize.y * 0.6f);
                    if (!pointInPolygon(P, c)) {
                        continue;
                    }
                    const float len = std::min(2.2f, std::min(h.halfSize.x, h.halfSize.y) * (0.4f + 0.3f * rf()));
                    const float y0 = baseY + 0.35f + 0.25f * static_cast<float>(k % 2);
                    appendOrientedBox(m_mesh, c, d, n, glm::vec2(len, 0.11f), y0, y0 + 0.2f, charWood);
                }
                m_mesh.setMaterial(woodStart, materialValue(Material::Wood));
            } else {
                buildFreeHouse(m_mesh, m_pieces, *m_kit, *p.style, p.palette, p.spec);
            }
            // Hitbox im Rahmen des Blocks (x entlang der Straße) aus Grundriss und gebauten Ecken
            glm::vec2 lo(1e9f);
            glm::vec2 hi(-1e9f);
            auto grow = [&](glm::vec2 q) {
                const glm::vec2 d = q - h.center;
                const glm::vec2 l(glm::dot(d, h.axisX), glm::dot(d, h.axisY));
                lo = glm::min(lo, l);
                hi = glm::max(hi, l);
            };
            for (glm::vec2 q : p.spec.outline) {
                grow(q);
            }
            for (size_t v = firstVertex; v < m_mesh.vertices.size(); ++v) {
                const glm::vec3 q = m_mesh.vertices[v].position;
                grow(glm::vec2(q.x, q.z));
                top = std::max(top, q.y);
            }
            HouseHit hit;
            hit.lot = id;
            hit.house = blockId(p.index);
            hit.center = h.center + h.axisX * ((lo.x + hi.x) * 0.5f) + h.axisY * ((lo.y + hi.y) * 0.5f);
            hit.axisX = h.axisX;
            hit.axisY = h.axisY;
            hit.baseY = baseY;
            hit.halfSize = glm::max((hi - lo) * 0.5f, glm::vec2(0.5f));
            hit.topY = top;
            hit.type = h.type;
            hit.floors = h.floors;
            hit.palette = p.palette;
            hit.ruin = p.ruin;
            m_hits.push_back(hit);
        }
    }
    // Anbauten des Spielers im Garten
    for (const auto& [slot, addon] : lot.addons) {
        if (slot >= lot.layout.gardenSlots.size()) {
            continue; // Grundstück wurde neu aufgeteilt, Platz gibt es nicht mehr
        }
        tt::buildAddon(m_mesh, m_pieces, m_kit, lot.layout.gardenSlots[slot], addon.kind, addon.level,
                       plateHeight(lot, lot.layout.gardenSlots[slot].center) + 0.02f, id * 31u + slot, m_addonLights);
    }
    if (m_kit != nullptr && !m_kit->pieces().empty()) {
        addNature(id, lot);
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
        float t = rayVsHouse(h, origin, dir);
        if (t >= 0.0f && t < bestT && isBlock(h.house)) {
            // Blöcke des Blockrands: der Kasten um Eck- und Kurvenblöcke ragt über die Nachbarn,
            // deshalb erst treffen, wo der Strahl im Grundriss (mit Dachüberstand) steckt
            const auto lt = m_lots.find(h.lot);
            const size_t b = blockIndex(h.house);
            if (lt != m_lots.end() && b < lt->second.layout.blocks.size()) {
                const Polyline grown = insetPolygon(lt->second.layout.blocks[b].outline, -0.4f);
                const float reach = 2.0f * glm::length(glm::vec3(h.halfSize.x, h.topY - h.baseY, h.halfSize.y)) + 1.0f;
                float found = -1.0f;
                for (float s = 0.0f; s <= reach; s += 0.2f) {
                    const glm::vec3 q = origin + dir * (t + s);
                    if (q.y >= h.baseY - 0.1f && q.y <= h.topY + 0.1f && pointInPolygon(grown, glm::vec2(q.x, q.z))) {
                        found = t + s;
                        break;
                    }
                }
                t = found;
            }
        }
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

bool LotCollection::occluded(glm::vec3 from, glm::vec3 to) const {
    const float d = glm::distance(from, to);
    if (d < 1e-3f) {
        return false;
    }
    const glm::vec3 dir = (to - from) / d;
    for (const HouseHit& h : m_hits) {
        const glm::vec2 local = glm::vec2(to.x, to.z) - h.center;
        if (std::abs(glm::dot(local, h.axisX)) <= h.halfSize.x && std::abs(glm::dot(local, h.axisY)) <= h.halfSize.y) {
            continue; // Punkt liegt in der (groben) Hitbox, z. B. Garten im Winkel einer Villa
        }
        const float t = rayVsHouse(h, from, dir);
        if (t > 0.0f && t < d - 0.5f) {
            return true;
        }
    }
    return false;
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
    const std::vector<WorldBox> houseAreas = houseBoxes(lot, SIZE_MAX); // auch Flügel geformter Häuser
    auto houseDistance = [&](glm::vec2 p) {
        float best = 1e30f;
        for (const WorldBox& h : houseAreas) {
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
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(p.x, plateHeight(lot, p) + 0.02f, p.y));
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

    // Auf bebauten Garten-Plätzen keine Bäume
    auto onAddon = [&](glm::vec2 p) {
        for (const auto& [slot, addon] : lot.addons) {
            if (slot >= lot.layout.gardenSlots.size()) {
                continue;
            }
            const LotLayout::GardenSlot& g = lot.layout.gardenSlots[slot];
            const glm::vec2 d = p - g.center;
            if (std::abs(glm::dot(d, g.axisX)) < g.halfSize.x + 1.0f && std::abs(glm::dot(d, g.axisY)) < g.halfSize.y + 1.0f) {
                return true;
            }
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
            if (houseDistance(p) < kind.clearance * scale || tooClose(p, 2.2f * scale) || onAddon(p)) {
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

// ---------------------------------------------------------------------------
// Zonen: Wohnen / Gewerbe / Industrie. Häuser entstehen von selbst, je nach Nachfrage
// ---------------------------------------------------------------------------
const char* zoneName(Zone z) {
    switch (z) {
    case Zone::Residential: return "Wohngebiet";
    case Zone::Commercial: return "Gewerbegebiet";
    case Zone::Industrial: return "Industriegebiet";
    default: return "Grundstück";
    }
}

void LotCollection::setZone(uint32_t lotId, Zone zone, const RoadNetwork& roads) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || it->second.plaza || (it->second.civic != CivicType::None && !isIndustry(it->second.civic) && !isCommerce(it->second.civic))) {
        return;
    }
    Lot& lot = it->second;
    lot.zone = zone;
    lot.unbuilt.clear();
    if (lot.civic != CivicType::None) { // war Industrie: wieder freie Fläche
        lot.civic = CivicType::None;
        lot.civicLevel = 1;
        updateLot(lotId, lot, roads);
    }
    if (zone != Zone::None) {
        for (uint32_t i = 0; i < lot.layout.houses.size(); ++i) {
            lot.unbuilt.insert(i);
        }
        for (size_t b = 0; b < lot.layout.blocks.size(); ++b) {
            lot.unbuilt.insert(blockId(b));
        }
        lot.upgrades.clear();
        lot.absorbed.clear();
        lot.ruins.clear();
    }
    rebuildMesh(lotId);
}

void LotCollection::setCivicType(uint32_t lotId, CivicType type, int level, const RoadNetwork& roads) {
    const auto it = m_lots.find(lotId);
    if (it == m_lots.end() || it->second.plaza) {
        return;
    }
    Lot& lot = it->second;
    lot.zone = Zone::None;
    lot.unbuilt.clear();
    lot.upgrades.clear();
    lot.civic = type;
    lot.civicLevel = std::clamp(level, 1, kCivicMaxLevel);
    updateLot(lotId, lot, roads);
    rebuildMesh(lotId);
}

std::array<int, 3> LotCollection::unbuiltByZone() const {
    std::array<int, 3> n{};
    for (const auto& [id, lot] : m_lots) {
        if (lot.zone == Zone::Industrial) {
            n[2] += lot.civic == CivicType::None ? 1 : 0;
        } else if (lot.zone != Zone::None) {
            n[lot.zone == Zone::Residential ? 0 : 1] += static_cast<int>(lot.unbuilt.size());
        }
    }
    return n;
}

namespace {
glm::vec2 cornerMid(const std::vector<glm::vec2>& c) {
    glm::vec2 m(0.0f);
    for (const glm::vec2 p : c) {
        m += p / static_cast<float>(std::max<size_t>(1, c.size()));
    }
    return m;
}
} // namespace

bool LotCollection::developZone(uint32_t random, const std::array<float, 3>& demand, const RoadNetwork& roads,
                                const std::function<bool(uint32_t lot)>& filter) {
    // Kandidaten: Grundstücke mit freien Plätzen in einer Zone mit Nachfrage; je höher die Nachfrage, desto eher
    std::vector<std::pair<uint32_t, float>> candidates;
    float total = 0.0f;
    for (const auto& [id, lot] : m_lots) {
        if (lot.zone == Zone::None) {
            continue;
        }
        // Industrie und Gewerbe: ein Gebäude auf der ganzen Fläche, das in 3 Stufen wächst
        const bool whole = lot.zone == Zone::Industrial || lot.zone == Zone::Commercial;
        const bool open = whole ? lot.civic == CivicType::None : !lot.unbuilt.empty();
        const bool grow = whole && lot.civic != CivicType::None && lot.civicLevel < kCivicMaxLevel;
        const float d = demand[static_cast<size_t>(lot.zone) - 1];
        if ((!open && !grow) || d <= 0.05f || (filter && !filter(id))) {
            continue;
        }
        const float w = open ? d : d * 0.35f; // Neubau vor Ausbau
        candidates.emplace_back(id, w);
        total += w;
    }
    if (candidates.empty()) {
        return false;
    }
    float pick = static_cast<float>(random % 10000u) / 10000.0f * total;
    uint32_t lotId = candidates.back().first;
    for (const auto& [id, w] : candidates) {
        if ((pick -= w) <= 0.0f) {
            lotId = id;
            break;
        }
    }
    Lot& lot = m_lots.at(lotId);
    if ((lot.zone == Zone::Industrial || lot.zone == Zone::Commercial) && lot.civic != CivicType::None) {
        // Ausbau: nächste Stufe (größer, mehr Arbeitsplätze)
        if ((random >> 20) % 100u >= 8u) { // Ausbau dauert: im Schnitt einige Spielminuten je Stufe
            return false;
        }
        lot.civicLevel = std::min(kCivicMaxLevel, lot.civicLevel + 1);
        m_zoneChange = {lotId, lot.civic, lot.civicLevel, cornerMid(lot.corners)};
        updateLot(lotId, lot, roads);
        m_fresh.push_back({lotId, kAllHouses});
        rebuildMesh(lotId);
        return true;
    }
    if (lot.zone == Zone::Industrial || lot.zone == Zone::Commercial) {
        // Fläche des Grundstücks: kleine Flächen bekommen kleine Gebäude
        float area = 0.0f;
        for (size_t i = 0; i < lot.outline.size(); ++i) {
            const glm::vec2 a = lot.outline[i];
            const glm::vec2 b = lot.outline[(i + 1) % lot.outline.size()];
            area += a.x * b.y - b.x * a.y;
        }
        area = std::abs(area) * 0.5f;
        const uint32_t r = (random >> 12) % 100u;
        if (lot.zone == Zone::Industrial) {
            static const CivicType kInd[] = {CivicType::Factory, CivicType::Warehouse, CivicType::TankFarm, CivicType::Sawmill,
                                             CivicType::Brickworks};
            lot.civic = kInd[r % 5u];
        } else if (area < 700.0f) {
            lot.civic = r < 45u ? CivicType::ShopRow : (r < 75u ? CivicType::Office : CivicType::Hotel);
        } else {
            static const CivicType kCom[] = {CivicType::ShopRow, CivicType::Supermarket, CivicType::Office, CivicType::Hotel,
                                             CivicType::Mall, CivicType::Supermarket};
            lot.civic = kCom[r % 6u];
        }
        lot.civicLevel = 1;
        lot.unbuilt.clear();
        lot.upgrades.clear();
        m_zoneChange = {lotId, lot.civic, 1, cornerMid(lot.corners)};
        updateLot(lotId, lot, roads);
        m_fresh.push_back({lotId, kAllHouses});
        rebuildMesh(lotId);
        return true;
    }
    // Wohnen/Gewerbe: ein Haus (oder Block) nach dem anderen, von vorne nach hinten in Reihenfolge
    const uint32_t key = *std::next(lot.unbuilt.begin(), static_cast<std::ptrdiff_t>((random >> 8) % lot.unbuilt.size()));
    lot.unbuilt.erase(key);
    if (lot.zone == Zone::Commercial && !isBlock(key) && key < lot.layout.houses.size()) {
        const LotLayout::House& h = lot.layout.houses[key];
        if (h.type != BuildingType::Hut) {
            lot.upgrades[key] = {BuildingType::Commercial, std::max(2, h.floors)};
        }
    }
    m_fresh.push_back({lotId, key});
    rebuildMesh(lotId);
    return true;
}

} // namespace tt
