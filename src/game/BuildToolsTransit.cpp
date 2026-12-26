// Nahverkehr-Werkzeug (Teil von BuildTools): Haltestellen setzen/entfernen, Linien anlegen.
#include "game/BuildTools.h"

#include "city/Civic.h"
#include "city/Lots.h"
#include "game/Budget.h"
#include "game/Transit.h"
#include "game/Railway.h"
#include "geometry/Polyline.h"

namespace tt {

namespace {
constexpr double kStopPrice = 600.0;
constexpr double kLinePrice = 1500.0;
constexpr double kRailPricePerMeter = 60.0;
constexpr double kTrainLinePrice = 5000.0;

glm::vec3 at(glm::vec2 p, float y) { return {p.x, y, p.y}; }
} // namespace

void BuildTools::transitClick(glm::vec2 p, bool doubleClick) {
    if (!m_transit) {
        return;
    }
    if (m_railway && (m_transitMode == TransitMode::Rail || m_transitMode == TransitMode::RailErase)) {
        railClick(p, doubleClick);
        return;
    }
    switch (m_transitMode) {
    case TransitMode::Stop:
        if (!m_transit->stopSpot(m_roads, p)) {
            m_moneyProblem = "Hier keine Haltestelle möglich (Straße, Abstand zur Kreuzung oder zur nächsten Haltestelle)";
            return;
        }
        if (!afford(kStopPrice)) {
            return;
        }
        if (m_transit->addStop(m_roads, p) != 0) {
            m_extraCost += kStopPrice;
        }
        break;
    case TransitMode::Erase:
        if (const uint32_t s = m_transit->stopNear(p, 6.0f)) {
            m_transit->removeStop(s);
        }
        break;
    case TransitMode::Line: {
        if (m_lineDepot == 0) {
            m_lineDepot = Transit::depotAt(m_lots, p);
            m_lineTrain = false;
            if (m_lineDepot == 0 && m_railway) {
                m_lineDepot = Railway::stationAt(m_lots, p);
                m_lineTrain = m_lineDepot != 0;
            }
            if (m_lineDepot == 0) {
                m_moneyProblem = "Zuerst einen Busbahnhof, Betriebshof oder Bahnhof anklicken";
                return;
            }
            if (m_lineTrain && !m_railway->stationStop(m_lots, m_lineDepot)) {
                m_moneyProblem = "Dieser Bahnhof liegt an keinem Gleis";
                m_lineDepot = 0;
                return;
            }
            m_moneyProblem.clear();
            m_points.clear();
            m_points.push_back(p); // erster Punkt = Busbahnhof (für Esc/Rücktaste wie beim Zeichnen)
            m_sharp.push_back(true);
            return;
        }
        if (m_lineTrain) { // Zuglinie: weitere Bahnhöfe anklicken (der Zug pendelt)
            const uint32_t st = Railway::stationAt(m_lots, p);
            if (st != 0 && st != Railway::stationAt(m_lots, m_points.back())) {
                if (!m_railway->stationStop(m_lots, st)) {
                    m_moneyProblem = "Dieser Bahnhof liegt an keinem Gleis";
                } else {
                    m_points.push_back(p);
                    m_sharp.push_back(true);
                }
            }
            if (doubleClick) {
                finishTransit();
            }
            return;
        }
        const uint32_t s = m_transit->stopNear(p, 8.0f);
        if (s == 0) {
            if (doubleClick) {
                finishTransit();
            }
            return;
        }
        const TransitStop* st = m_transit->stop(s);
        // erste Haltestelle nochmal anklicken = Ring schließen (fertig)
        if (m_points.size() >= 3 && glm::distance(m_points[1], st->pos) < 0.5f) {
            finishTransit();
            return;
        }
        if (glm::distance(m_points.back(), st->pos) > 0.5f) {
            m_points.push_back(st->pos);
            m_sharp.push_back(true);
        }
        if (doubleClick) {
            finishTransit();
        }
        break;
    }
    }
}

bool BuildTools::finishTransit() {
    if (m_railway && m_transitMode == TransitMode::Rail) { // Gleis bauen
        if (m_points.size() < 2) {
            return false;
        }
        const std::vector<bool> sharp(m_points.size(), !m_curveMode);
        const Railway::Check c = m_railway->checkTrack(m_points, sharp, m_roads);
        if (!c.ok) {
            m_moneyProblem = c.reason;
            return false;
        }
        if (!afford(c.length * kRailPricePerMeter)) {
            return false;
        }
        const bool ok = m_railway->addTrack(m_points, sharp) != 0;
        if (ok) {
            m_extraCost += c.length * kRailPricePerMeter;
        }
        m_points.clear();
        m_sharp.clear();
        return ok;
    }
    if (m_railway && m_transitMode == TransitMode::Line && m_lineTrain) { // Zuglinie
        if (m_points.size() < 2 || !afford(kTrainLinePrice)) {
            return false;
        }
        std::vector<uint32_t> st;
        for (glm::vec2 q : m_points) {
            if (const uint32_t s = Railway::stationAt(m_lots, q)) {
                st.push_back(s);
            }
        }
        const uint32_t line = m_railway->addLine(st);
        if (line != 0) {
            m_extraCost += kTrainLinePrice;
        }
        m_points.clear();
        m_sharp.clear();
        m_lineDepot = 0;
        m_lineTrain = false;
        return line != 0;
    }
    if (!m_transit || m_transitMode != TransitMode::Line || m_lineDepot == 0 || m_points.size() < 3) {
        return false;
    }
    if (!afford(kLinePrice)) {
        return false;
    }
    std::vector<uint32_t> ids;
    for (size_t i = 1; i < m_points.size(); ++i) {
        if (const uint32_t s = m_transit->stopNear(m_points[i], 0.5f)) {
            ids.push_back(s);
        }
    }
    const uint32_t line = m_transit->addLine(m_lineDepot, ids);
    if (line != 0) {
        m_extraCost += kLinePrice;
    }
    m_points.clear();
    m_sharp.clear();
    m_lineDepot = 0;
    return line != 0;
}

std::string BuildTools::transitStatus() const {
    switch (m_transitMode) {
    case TransitMode::Stop: return "Bushaltestelle: an den Straßenrand klicken (Seite = Fahrtrichtung)  |  " + euro(kStopPrice * buildPriceFactor());
    case TransitMode::Erase: return "Haltestelle anklicken = entfernen";
    case TransitMode::RailErase: return "Bahngleis anklicken = entfernen";
    case TransitMode::Rail: {
        if (m_points.empty()) {
            return "Bahngleis: Punkte setzen (fängt an Gleisenden), Doppelklick/Enter = bauen  |  " +
                   euro(kRailPricePerMeter * buildPriceFactor()) + "/m  |  quer über Straßen = Bahnübergang mit Schranke";
        }
        std::vector<glm::vec2> pts = m_points;
        if (m_cursor) {
            pts.push_back(*m_cursor);
        }
        const Railway::Check c = m_railway ? m_railway->checkTrack(pts, std::vector<bool>(pts.size(), !m_curveMode), m_roads)
                                           : Railway::Check{};
        return std::string(c.ok ? "Gleis " : "Geht nicht: ") + (c.ok ? euro(c.length * kRailPricePerMeter * buildPriceFactor()) : c.reason) +
               "  |  Doppelklick/Enter = bauen  |  Rücktaste = zurück  |  Esc = abbrechen";
    }
    case TransitMode::Line:
        if (m_lineDepot == 0) {
            return "Neue Linie: zuerst Busbahnhof, Straßenbahn-Betriebshof oder Bahnhof anklicken";
        }
        if (m_lineTrain) {
            return "Zuglinie: weitere Bahnhöfe der Reihe nach anklicken, Enter = fertig (" + euro(kTrainLinePrice * buildPriceFactor()) +
                   ")  |  Der Zug pendelt hin und zurück";
        }
        return "Haltestellen der Reihe nach anklicken  |  erste nochmal / Enter = Ring schließen (" + euro(kLinePrice * buildPriceFactor()) +
               ")  |  Rücktaste = zurück  |  Esc = abbrechen";
    }
    return {};
}

void BuildTools::transitPreview(MeshData& mesh) const {
    if (m_railway && m_cursor && m_transitMode == TransitMode::RailErase) {
        if (const uint32_t t = m_railway->trackNear(*m_cursor, 4.0f)) {
            appendRibbon(mesh, m_railway->tracks().at(t).path, 3.6f, 0.6f, glm::vec3(0.9f, 0.2f, 0.15f));
        }
        return;
    }
    if (m_railway && m_cursor && m_transitMode == TransitMode::Rail) {
        const glm::vec2 c = m_railway->snap(*m_cursor, 6.0f).value_or(*m_cursor);
        appendBox(mesh, glm::vec3(c.x, 0.8f, c.y), glm::vec3(1.2f), glm::vec3(0.95f, 0.75f, 0.15f));
        if (!m_points.empty()) {
            std::vector<glm::vec2> pts = m_points;
            pts.push_back(c);
            const std::vector<bool> sharp(pts.size(), !m_curveMode);
            const bool ok = m_railway->checkTrack(pts, sharp, m_roads).ok;
            appendRibbon(mesh, samplePath(pts, sharp, 1.0f), 3.2f, 0.5f,
                         ok ? glm::vec3(0.55f, 0.5f, 0.45f) : glm::vec3(0.9f, 0.2f, 0.15f));
        }
        return;
    }
    if (!m_transit || !m_cursor) {
        return;
    }
    const glm::vec3 ok(0.95f, 0.75f, 0.15f);
    if (m_transitMode == TransitMode::Stop) {
        if (const auto spot = m_transit->stopSpot(m_roads, *m_cursor)) {
            const glm::vec2 r(-spot->second.y, spot->second.x);
            appendOrientedBox(mesh, spot->first + r * 1.2f, spot->second, r, glm::vec2(2.1f, 1.0f), 0.1f, 2.6f, ok);
        }
        return;
    }
    if (m_transitMode == TransitMode::Erase) {
        if (const uint32_t s = m_transit->stopNear(*m_cursor, 6.0f)) {
            const glm::vec2 p = m_transit->stop(s)->pos;
            appendBox(mesh, at(p, 1.5f), glm::vec3(4.6f, 3.0f, 4.6f), glm::vec3(0.9f, 0.2f, 0.15f));
        }
        return;
    }
    // Linie: gewählte Haltestellen als Kette, Haltestelle unter der Maus hervorheben
    const glm::vec3 col = lineColor(static_cast<int>(m_transit->lines().size()));
    for (size_t i = 1; i < m_points.size(); ++i) {
        appendBox(mesh, at(m_points[i], 3.4f), glm::vec3(1.2f), col);
        if (i + 1 < m_points.size()) {
            appendRibbon(mesh, Polyline{m_points[i], m_points[i + 1]}, 0.6f, 0.35f, col);
        }
    }
    if (m_points.size() >= 3) { // Ring zurück zum Anfang (gestrichelt wirkt nicht: dünner)
        appendRibbon(mesh, Polyline{m_points.back(), m_points[1]}, 0.3f, 0.35f, col);
    }
    if (m_lineDepot == 0) {
        if (Transit::depotAt(m_lots, *m_cursor) != 0) {
            appendBox(mesh, at(*m_cursor, 2.0f), glm::vec3(2.0f), ok);
        }
    } else if (const uint32_t s = m_transit->stopNear(*m_cursor, 8.0f)) {
        appendBox(mesh, at(m_transit->stop(s)->pos, 3.4f), glm::vec3(1.8f), ok);
    }
}

} // namespace tt

namespace tt {
void BuildTools::railClick(glm::vec2 p, bool doubleClick) {
    if (m_transitMode == TransitMode::RailErase) {
        if (const uint32_t t = m_railway->trackNear(p, 4.0f)) {
            m_railway->removeTrack(t);
        }
        return;
    }
    const glm::vec2 q = m_railway->snap(p, 6.0f).value_or(p);
    if (m_points.empty() || glm::distance(m_points.back(), q) > 1.0f) {
        m_points.push_back(q);
        m_sharp.push_back(!m_curveMode);
    }
    if (doubleClick) {
        finishTransit();
    }
}
} // namespace tt
