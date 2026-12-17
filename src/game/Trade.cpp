#include "game/Trade.h"

#include "city/RoadNetwork.h"
#include "game/Railway.h"

#include <algorithm>

namespace tt {

namespace {
// Erfundene Nachbarorte
const char* const kTowns[] = {"Tannenfeld", "Eschbach",  "Kaltenmoor", "Weißenried", "Lindenhall", "Birkenhain",
                              "Rabenau",    "Schneewald", "Mühlbach",   "Fichtenrode", "Eisental",   "Hollerbrunn"};
constexpr int kTownCount = static_cast<int>(sizeof(kTowns) / sizeof(kTowns[0]));
} // namespace

std::string Trade::nextTown() {
    for (int i = 0; i < kTownCount; ++i) {
        const std::string name = kTowns[(m_nextId + static_cast<uint32_t>(i) * 5u) % kTownCount];
        if (std::none_of(m_conns.begin(), m_conns.end(), [&](const Connection& c) { return c.town == name; })) {
            return name;
        }
    }
    return kTowns[m_nextId % kTownCount];
}

std::string Trade::add(glm::vec2 p, float radius, const RoadNetwork& roads, const Railway* railway) {
    for (const Connection& c : m_conns) {
        if (glm::distance(c.pos, p) < std::max(radius, 6.0f)) {
            return "Hier ist schon ein Anschluss";
        }
    }
    Connection best;
    float bestD = radius;
    bool found = false;
    // Straßenende: Knoten mit nur einer Straße
    for (const auto& [id, node] : roads.nodes()) {
        if (node.edges.size() != 1) {
            continue;
        }
        const float d = glm::distance(node.position, p);
        if (d >= bestD) {
            continue;
        }
        const auto it = roads.edges().find(node.edges.front());
        if (it == roads.edges().end() || it->second.path.size() < 2) {
            continue;
        }
        const auto& path = it->second.path;
        const glm::vec2 inner = it->second.a == id ? path[1] : path[path.size() - 2];
        const glm::vec2 out = node.position - inner;
        best.pos = node.position;
        best.dir = glm::length(out) > 1e-3f ? glm::normalize(out) : glm::vec2(1.0f, 0.0f);
        best.rail = false;
        bestD = d;
        found = true;
    }
    // Gleisende
    if (railway != nullptr) {
        for (const auto& [id, t] : railway->tracks()) {
            if (t.path.size() < 2) {
                continue;
            }
            for (int end = 0; end < 2; ++end) {
                const glm::vec2 e = end == 0 ? t.path.front() : t.path.back();
                const glm::vec2 inner = end == 0 ? t.path[1] : t.path[t.path.size() - 2];
                const float d = glm::distance(e, p);
                if (d >= bestD) {
                    continue;
                }
                const glm::vec2 out = e - inner;
                best.pos = e;
                best.dir = glm::length(out) > 1e-3f ? glm::normalize(out) : glm::vec2(1.0f, 0.0f);
                best.rail = true;
                bestD = d;
                found = true;
            }
        }
    }
    if (!found) {
        return "Anschluss nur an ein Straßenende (Sackgasse) oder Gleisende";
    }
    best.id = m_nextId;
    best.town = nextTown();
    ++m_nextId;
    m_conns.push_back(best);
    ++m_version;
    return {};
}

bool Trade::removeNear(glm::vec2 p, float radius) {
    const auto it = std::find_if(m_conns.begin(), m_conns.end(),
                                 [&](const Connection& c) { return glm::distance(c.pos, p) < std::max(radius, 6.0f); });
    if (it == m_conns.end()) {
        return false;
    }
    m_conns.erase(it);
    ++m_version;
    return true;
}

void Trade::validate(const RoadNetwork& roads, const Railway* railway) {
    const size_t before = m_conns.size();
    std::erase_if(m_conns, [&](const Connection& c) {
        if (c.rail) {
            if (railway == nullptr) {
                return false;
            }
            for (const auto& [id, t] : railway->tracks()) {
                if (!t.path.empty() && (glm::distance(t.path.front(), c.pos) < 1.0f || glm::distance(t.path.back(), c.pos) < 1.0f)) {
                    return false;
                }
            }
            return true;
        }
        for (const auto& [id, node] : roads.nodes()) {
            if (node.edges.size() == 1 && glm::distance(node.position, c.pos) < 1.0f) {
                return false;
            }
        }
        return true;
    });
    if (m_conns.size() != before) {
        ++m_version;
    }
}

int Trade::roadCount() const {
    return static_cast<int>(std::count_if(m_conns.begin(), m_conns.end(), [](const Connection& c) { return !c.rail; }));
}

int Trade::railCount() const {
    return static_cast<int>(std::count_if(m_conns.begin(), m_conns.end(), [](const Connection& c) { return c.rail; }));
}

void Trade::set(std::vector<Connection> conns) {
    m_conns = std::move(conns);
    m_nextId = 1;
    for (const Connection& c : m_conns) {
        m_nextId = std::max(m_nextId, c.id + 1);
    }
    stats = {};
    ++m_version;
}

} // namespace tt
