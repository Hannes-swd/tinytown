#pragma once

#include "geometry/Polyline.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace tt {

// ===========================================================================
// Stadtteile: vom Spieler umrandete und benannte Bereiche mit eigenen Regeln.
//  - Umriss frei klicken (über Straßen hinweg), Ecken später verschiebbar.
//  - Stadtteile dürfen sich überlappen: dort gelten die Regeln beider. Im Stadtteil-Fenster lässt sich eine
//    Überlappung einem Stadtteil zuordnen (wird aus den anderen herausgeschnitten).
//  - Regeln wirken auf die Stadtwerte (CityStats) und – über rulesAt – auf den Verkehr (Traffic, andere Session):
//      Tempo 30          Autos höchstens 30 km/h (Traffic), Ruhe +, Sicherheit +
//      Durchfahrt verboten  nur Anlieger (Traffic: Routen meiden den Stadtteil, außer Start/Ziel liegt darin), Ruhe ++
//      Rauchverbot       Gesundheit +, Sauberkeit +, Freizeit −
//      Nachtruhe         nachts weniger Lieferverkehr (Traffic), Ruhe +, Läden verdienen etwas weniger
// ===========================================================================

enum DistrictRule : uint8_t {
    kRuleSpeed30 = 1,
    kRuleNoThrough = 2,
    kRuleNoSmoking = 4,
    kRuleNightQuiet = 8,
};
constexpr int kDistrictRules = 4;
const char* districtRuleName(int bit);   // bit = 0..3
const char* districtRuleDetail(int bit); // Wirkung (Tooltip)

struct District {
    std::string name;
    std::vector<Polyline> parts; // Flächen (nach dem Zuordnen evtl. mehrere)
    std::vector<Polyline> holes; // herausgeschnitten (ganz innen liegende Zuordnungen anderer Stadtteile)
    uint8_t rules = 0;
    glm::vec3 color{1.0f};
};

class Districts {
public:
    // Neuer Stadtteil (Umriss, mind. 3 Ecken). 0 = zu klein / ungültig
    uint32_t add(const std::vector<glm::vec2>& corners);
    void remove(uint32_t id);
    void clear();
    const District* get(uint32_t id) const;
    const std::map<uint32_t, District>& all() const { return m_districts; }
    void rename(uint32_t id, const std::string& name);
    void setRules(uint32_t id, uint8_t rules);

    // Stadtteil an p (der zuletzt angelegte, wenn mehrere); 0 = keiner
    uint32_t at(glm::vec2 p) const;
    bool contains(uint32_t id, glm::vec2 p) const;
    // Regeln an p (aller Stadtteile, die p enthalten, zusammen)
    uint8_t rulesAt(glm::vec2 p) const;
    // Andere Stadtteile, die sich mit id überlappen
    std::vector<uint32_t> overlaps(uint32_t id) const;
    // Überlappungen diesem Stadtteil zuordnen: aus allen anderen herausschneiden. false = keine
    bool claimOverlaps(uint32_t id);

    // Ecken
    struct CornerRef {
        uint32_t id = 0;
        size_t part = 0;
        size_t index = 0;
    };
    std::optional<CornerRef> cornerNear(glm::vec2 p, float radius) const;
    void moveCorner(const CornerRef& ref, glm::vec2 p);

    // Wo der Name steht (Mitte der größten Fläche) und wie groß die Fläche ist (m²)
    glm::vec2 labelPos(uint32_t id) const;
    float area(uint32_t id) const;

    // Spielstand
    std::map<uint32_t, District> save() const { return m_districts; }
    void restore(std::map<uint32_t, District> d);
    uint32_t version() const { return m_version; }

private:
    std::string suggestName(uint32_t seed) const;
    std::map<uint32_t, District> m_districts;
    uint32_t m_nextId = 1;
    uint32_t m_version = 1;
};

} // namespace tt
