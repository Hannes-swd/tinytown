#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace tt {

// Von Hand gesetzte Natur (Bäume, Büsche). Die automatisch erzeugten Bäume in Gärten
// und Alleen gehören zu den Grundstücken; diese hier bleiben, bis man sie abreißt.
struct NatureItem {
    std::string piece; // Bauteil im Kit, z. B. "tree_round"
    glm::vec2 position{0.0f};
    float height = 0.0f; // Bodenhöhe (auf Grundstück höher)
    float yaw = 0.0f;
    float scale = 1.0f;
    int palette = 0;
};

class NatureCollection {
public:
    void add(NatureItem item) {
        m_items.push_back(std::move(item));
        ++m_version;
    }

    // Entfernt das nächste Element im Umkreis. true, wenn etwas entfernt wurde.
    bool removeNear(glm::vec2 p, float radius) {
        size_t best = m_items.size();
        float bestDist = radius;
        for (size_t i = 0; i < m_items.size(); ++i) {
            const float d = glm::distance(m_items[i].position, p);
            if (d <= bestDist) {
                bestDist = d;
                best = i;
            }
        }
        if (best == m_items.size()) {
            return false;
        }
        m_items.erase(m_items.begin() + static_cast<std::ptrdiff_t>(best));
        ++m_version;
        return true;
    }

    const std::vector<NatureItem>& items() const { return m_items; }
    void setItems(std::vector<NatureItem> items) {
        m_items = std::move(items);
        ++m_version;
    }
    uint32_t version() const { return m_version; }

private:
    std::vector<NatureItem> m_items;
    uint32_t m_version = 0;
};

} // namespace tt
