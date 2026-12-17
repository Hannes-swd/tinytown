#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace tt {

class RoadNetwork;
class Railway;

// ===========================================================================
// Nachbarstädte und Handel.
//  - Anschluss: der Spieler setzt ihn an ein Straßenende (Sackgasse) oder Gleisende.
//    Dahinter liegt eine Nachbarstadt (Name), dorthin fahren Lkw, Pendler und Touristen.
//  - Mit Anschluss: überschüssige Waren werden verkauft, fehlende eingekauft (teurer),
//    Arbeitslose pendeln hinaus, freie Stellen holen Pendler herein, Hotels bekommen Gäste.
//    Die Rechnung macht CityStats (setTrade), hier stehen Anschlüsse und Zahlen für die Anzeige.
// ===========================================================================

struct Connection {
    uint32_t id = 0;
    glm::vec2 pos{0.0f};
    glm::vec2 dir{1.0f, 0.0f}; // aus der Stadt hinaus
    bool rail = false;         // Bahn (mehr Pendler und Waren) statt Straße
    std::string town;
};

struct TradeStats {
    double exportPerMin = 0.0;   // Einnahmen aus verkauften Waren
    double importPerMin = 0.0;   // Ausgaben für eingekaufte Waren
    double exportUnits = 0.0;    // Waren je Minute
    double importUnits = 0.0;
    int commutersOut = 0;        // Einwohner, die draußen arbeiten
    int commutersIn = 0;         // Leute von außen, die hier arbeiten
    int tourists = 0;            // Hotelgäste
    double touristPerMin = 0.0;  // Einnahmen durch Gäste
};

class Trade {
public:
    // Anschluss an einem Straßen-/Gleisende in der Nähe von p setzen. Leer = gesetzt, sonst der Grund.
    std::string add(glm::vec2 p, float radius, const RoadNetwork& roads, const Railway* railway);
    // Anschluss in der Nähe entfernen
    bool removeNear(glm::vec2 p, float radius);
    // Anschlüsse, deren Straßen- bzw. Gleisende verschwunden ist, fallen weg
    void validate(const RoadNetwork& roads, const Railway* railway);

    const std::vector<Connection>& connections() const { return m_conns; }
    int roadCount() const;
    int railCount() const;
    bool connected() const { return !m_conns.empty(); }
    // Kapazität (Leute bzw. Wareneinheiten je Minute): Straße 1, Bahn 2
    float capacity() const { return static_cast<float>(roadCount()) + 2.0f * static_cast<float>(railCount()); }

    // Laden / neue Stadt
    void set(std::vector<Connection> conns);
    void clear() { set({}); }
    uint32_t version() const { return m_version; }

    TradeStats stats; // schreibt CityStats

private:
    std::string nextTown();
    std::vector<Connection> m_conns;
    uint32_t m_nextId = 1;
    uint32_t m_version = 1;
};

} // namespace tt
