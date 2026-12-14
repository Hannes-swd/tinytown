#include "game/Districts.h"

#include "geometry/Clipping.h"
#include "geometry/Polygon.h"

#include <algorithm>
#include <cmath>

namespace tt {

namespace {

uint32_t hashD(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

const glm::vec3 kDistrictColors[] = {
    {0.86f, 0.30f, 0.26f}, {0.22f, 0.50f, 0.86f}, {0.95f, 0.66f, 0.16f}, {0.36f, 0.66f, 0.32f},
    {0.62f, 0.38f, 0.78f}, {0.12f, 0.68f, 0.70f}, {0.88f, 0.44f, 0.64f}, {0.55f, 0.46f, 0.32f},
};

bool segmentsCross(const Polyline& a, const Polyline& b) {
    for (size_t i = 0; i < a.size(); ++i) {
        for (size_t j = 0; j < b.size(); ++j) {
            float t = 0.0f, u = 0.0f;
            if (segmentIntersection(a[i], a[(i + 1) % a.size()], b[j], b[(j + 1) % b.size()], t, u) && t > 0.0f &&
                t < 1.0f && u > 0.0f && u < 1.0f) {
                return true;
            }
        }
    }
    return false;
}

bool ringsOverlap(const Polyline& a, const Polyline& b) {
    if (a.size() < 3 || b.size() < 3) {
        return false;
    }
    return segmentsCross(a, b) || pointInPolygon(a, b[0]) || pointInPolygon(b, a[0]);
}

} // namespace

const char* districtRuleName(int bit) {
    static const char* kNames[kDistrictRules] = {"Tempo 30", "Durchfahrt verboten", "Rauchverbot", "Nachtruhe"};
    return kNames[std::clamp(bit, 0, kDistrictRules - 1)];
}

const char* districtRuleDetail(int bit) {
    static const char* kDetails[kDistrictRules] = {
        "Autos fahren hier höchstens 30 km/h\nRuhe + und Sicherheit + (weniger Unfälle)",
        "Nur Anlieger fahren hinein, Durchgangsverkehr fährt außen herum\nRuhe ++",
        "Gesundheit + und Sauberkeit +\naber etwas weniger Freizeit",
        "Nachts weniger Lieferwagen und Lärm: Ruhe +\nLäden verdienen etwas weniger",
    };
    return kDetails[std::clamp(bit, 0, kDistrictRules - 1)];
}

uint32_t Districts::add(const std::vector<glm::vec2>& corners) {
    if (corners.size() < 3) {
        return 0;
    }
    Polyline poly(corners.begin(), corners.end());
    if (std::abs(signedArea(poly)) < 100.0f) {
        return 0; // kleiner als 10 x 10 m
    }
    if (signedArea(poly) < 0.0f) {
        std::reverse(poly.begin(), poly.end());
    }
    const uint32_t id = m_nextId++;
    District d;
    d.parts.push_back(std::move(poly));
    d.color = kDistrictColors[(id - 1) % std::size(kDistrictColors)];
    d.name = suggestName(id * 2654435761u + static_cast<uint32_t>(corners[0].x * 7.0f));
    m_districts[id] = std::move(d);
    ++m_version;
    return id;
}

void Districts::remove(uint32_t id) {
    if (m_districts.erase(id) > 0) {
        ++m_version;
    }
}

void Districts::clear() {
    m_districts.clear();
    m_nextId = 1;
    ++m_version;
}

const District* Districts::get(uint32_t id) const {
    const auto it = m_districts.find(id);
    return it != m_districts.end() ? &it->second : nullptr;
}

void Districts::rename(uint32_t id, const std::string& name) {
    const auto it = m_districts.find(id);
    if (it != m_districts.end() && it->second.name != name) {
        it->second.name = name;
        ++m_version;
    }
}

void Districts::setRules(uint32_t id, uint8_t rules) {
    const auto it = m_districts.find(id);
    if (it != m_districts.end() && it->second.rules != rules) {
        it->second.rules = rules;
        ++m_version;
    }
}

bool Districts::contains(uint32_t id, glm::vec2 p) const {
    const District* d = get(id);
    if (d == nullptr) {
        return false;
    }
    for (const Polyline& h : d->holes) {
        if (pointInPolygon(h, p)) {
            return false;
        }
    }
    for (const Polyline& part : d->parts) {
        if (pointInPolygon(part, p)) {
            return true;
        }
    }
    return false;
}

uint32_t Districts::at(glm::vec2 p) const {
    for (auto it = m_districts.rbegin(); it != m_districts.rend(); ++it) {
        if (contains(it->first, p)) {
            return it->first;
        }
    }
    return 0;
}

uint8_t Districts::rulesAt(glm::vec2 p) const {
    uint8_t r = 0;
    for (const auto& [id, d] : m_districts) {
        if (d.rules != 0 && (r | d.rules) != r && contains(id, p)) {
            r |= d.rules;
        }
    }
    return r;
}

std::vector<uint32_t> Districts::overlaps(uint32_t id) const {
    std::vector<uint32_t> out;
    const District* me = get(id);
    if (me == nullptr) {
        return out;
    }
    for (const auto& [other, d] : m_districts) {
        if (other == id) {
            continue;
        }
        bool hit = false;
        for (const Polyline& a : me->parts) {
            for (const Polyline& b : d.parts) {
                if (!ringsOverlap(a, b)) {
                    continue;
                }
                // ganz in einem Loch des anderen (schon zugeordnet)? Dann keine Überlappung
                bool inHole = false;
                for (const Polyline& h : d.holes) {
                    inHole = inHole || (!segmentsCross(a, h) && pointInPolygon(h, a[0]) && !segmentsCross(h, a));
                }
                hit = hit || !inHole;
            }
        }
        if (hit) {
            out.push_back(other);
        }
    }
    return out;
}

bool Districts::claimOverlaps(uint32_t id) {
    const District* me = get(id);
    if (me == nullptr) {
        return false;
    }
    const std::vector<uint32_t> others = overlaps(id);
    if (others.empty()) {
        return false;
    }
    for (uint32_t other : others) {
        District& d = m_districts[other];
        for (const Polyline& clip : me->parts) {
            std::vector<Polyline> next;
            for (const Polyline& subject : d.parts) {
                if (!ringsOverlap(subject, clip)) {
                    next.push_back(subject);
                    continue;
                }
                if (!segmentsCross(subject, clip) && pointInPolygon(subject, clip[0])) {
                    next.push_back(subject); // ganz innen: als Loch
                    d.holes.push_back(clip);
                    continue;
                }
                bool ok = true;
                for (Polyline& piece : polygonDifference(subject, clip, &ok)) {
                    if (piece.size() >= 3 && std::abs(signedArea(piece)) > 4.0f) {
                        if (signedArea(piece) < 0.0f) {
                            std::reverse(piece.begin(), piece.end());
                        }
                        next.push_back(std::move(piece));
                    }
                }
            }
            d.parts = std::move(next);
        }
        if (d.parts.empty()) {
            m_districts.erase(other); // ganz übernommen
        }
    }
    ++m_version;
    return true;
}

std::optional<Districts::CornerRef> Districts::cornerNear(glm::vec2 p, float radius) const {
    std::optional<CornerRef> best;
    float bestD = radius;
    for (const auto& [id, d] : m_districts) {
        for (size_t k = 0; k < d.parts.size(); ++k) {
            for (size_t i = 0; i < d.parts[k].size(); ++i) {
                const float dist = glm::distance(d.parts[k][i], p);
                if (dist <= bestD) {
                    bestD = dist;
                    best = CornerRef{id, k, i};
                }
            }
        }
    }
    return best;
}

void Districts::moveCorner(const CornerRef& ref, glm::vec2 p) {
    const auto it = m_districts.find(ref.id);
    if (it == m_districts.end() || ref.part >= it->second.parts.size() || ref.index >= it->second.parts[ref.part].size()) {
        return;
    }
    it->second.parts[ref.part][ref.index] = p;
    ++m_version;
}

glm::vec2 Districts::labelPos(uint32_t id) const {
    const District* d = get(id);
    if (d == nullptr || d->parts.empty()) {
        return glm::vec2(0.0f);
    }
    const Polyline* best = &d->parts[0];
    for (const Polyline& part : d->parts) {
        if (std::abs(signedArea(part)) > std::abs(signedArea(*best))) {
            best = &part;
        }
    }
    // Schwerpunkt der Fläche; liegt er außerhalb (L-Form), den nächsten Eckpunkt-Mittelwert nehmen
    glm::vec2 c(0.0f);
    float a = 0.0f;
    for (size_t i = 0; i < best->size(); ++i) {
        const glm::vec2 p = (*best)[i];
        const glm::vec2 q = (*best)[(i + 1) % best->size()];
        const float cr = p.x * q.y - q.x * p.y;
        a += cr;
        c += (p + q) * cr;
    }
    if (std::abs(a) > 1e-3f) {
        c /= 3.0f * a;
    }
    if (!pointInPolygon(*best, c)) {
        const Polyline inner = insetPolygon(*best, 5.0f);
        const Polyline& use = inner.size() >= 3 ? inner : *best;
        c = use[0];
    }
    return c;
}

float Districts::area(uint32_t id) const {
    const District* d = get(id);
    float a = 0.0f;
    if (d != nullptr) {
        for (const Polyline& part : d->parts) {
            a += std::abs(signedArea(part));
        }
        for (const Polyline& h : d->holes) {
            a -= std::abs(signedArea(h));
        }
    }
    return std::max(0.0f, a);
}

void Districts::restore(std::map<uint32_t, District> d) {
    m_districts = std::move(d);
    m_nextId = 1;
    for (const auto& [id, dist] : m_districts) {
        m_nextId = std::max(m_nextId, id + 1);
    }
    ++m_version;
}

std::string Districts::suggestName(uint32_t seed) const {
    static const char* kFirst[] = {"Linden", "Birken", "Eichen", "Tannen", "Schnee", "Nord", "Süd", "Ost", "West",
                                   "Alt",    "Neu",    "Mühlen", "Brunnen", "Schloss", "Kirch", "Markt", "Winter",
                                   "Eis",    "Rosen",  "Sonnen", "Fichten", "Hasel",   "Kastanien", "Glocken"};
    static const char* kSecond[] = {"viertel", "heim", "au", "dorf", "berg", "feld", "hof", "tal", "stadt", "winkel"};
    for (uint32_t attempt = 0; attempt < 64; ++attempt) {
        const uint32_t h = hashD(seed + attempt * 977u);
        std::string name = std::string(kFirst[h % std::size(kFirst)]) + kSecond[(h >> 8) % std::size(kSecond)];
        bool used = false;
        for (const auto& [id, d] : m_districts) {
            used = used || d.name == name;
        }
        if (!used) {
            return name;
        }
    }
    return "Stadtteil " + std::to_string(m_nextId);
}

} // namespace tt
