#include "game/BuildTools.h"

#include "city/RoadNetwork.h"

#include <SDL3/SDL.h>

#include <algorithm>

namespace tt {

namespace {

const glm::vec3 kPreviewRoad(1.00f, 0.84f, 0.45f);
const glm::vec3 kPreviewLot(1.00f, 0.90f, 0.62f);
const glm::vec3 kPreviewLine(0.98f, 0.62f, 0.35f);
const glm::vec3 kMarkerFree(1.00f, 0.98f, 0.92f);
const glm::vec3 kMarkerSnapped(0.45f, 0.90f, 0.55f);
const glm::vec3 kMarkerAligned(0.40f, 0.80f, 1.00f);
const glm::vec3 kMarkerPoint(1.00f, 0.78f, 0.40f);
const glm::vec3 kDemolish(0.95f, 0.32f, 0.30f);

Polyline closed(Polyline line) {
    if (!line.empty()) {
        line.push_back(line.front());
    }
    return line;
}

} // namespace

BuildTools::BuildTools(RoadNetwork& roads, LotCollection& lots, NatureCollection& nature)
    : m_roads(roads), m_lots(lots), m_nature(nature) {}

void BuildTools::plantAt(glm::vec2 p) {
    auto rnd = [&](uint32_t k) {
        uint32_t x = (m_plantCounter * 2654435761u) ^ (k * 2246822519u);
        x ^= x >> 15;
        x *= 0x2c1b3c6dU;
        x ^= x >> 12;
        return static_cast<float>(x & 0xFFFF) / 65535.0f;
    };
    ++m_plantCounter;
    NatureItem item;
    item.piece = m_naturePiece;
    item.position = p;
    item.height = m_lots.lotAt(p) != 0 ? LotCollection::kLotHeight + 0.02f : 0.0f;
    item.yaw = rnd(1) * 6.2831853f;
    item.scale = 0.8f + 0.45f * rnd(2);
    item.palette = pickNaturePalette(static_cast<uint32_t>(rnd(3) * 1000.0f));
    if (item.piece == "street_lamp") { // Laternen: immer gleich groß, aufrecht
        item.scale = 1.0f;
        item.palette = 0;
    }
    m_nature.add(item);
    m_lastPaint = p;
}

void BuildTools::setTool(Tool tool) {
    cancel();
    m_tool = tool;
}

void BuildTools::cancel() {
    m_points.clear();
    m_sharp.clear();
    m_drag.reset();
}

// ===========================================================================
// Einrasten
// ===========================================================================

BuildTools::SnapResult BuildTools::snap(glm::vec2 p) const {
    const float r = m_snapRadius;

    if (m_tool == Tool::Road) {
        const RoadNetwork::Snap s = m_roads.snapToRoad(p, r);
        if (s.valid) {
            return {s.point, s.isNode ? SnapKind::Node : SnapKind::Road};
        }
        // Bündig an Grundstücken entlang (Straßenrand = Grundstückskante)
        if (auto align = m_lots.snapRoadAlong(p, r, roadWidth(m_roadType) * 0.5f)) {
            return {align->point, align->corner ? SnapKind::AlignCorner : SnapKind::AlignEdge};
        }
        return {p, SnapKind::None};
    }

    if (m_tool == Tool::Lot) {
        if (m_points.size() >= 3 && glm::distance(p, m_points.front()) <= r) {
            return {m_points.front(), SnapKind::Start};
        }
        if (auto c = m_lots.snapToCorner(p, r, m_drag)) {
            return {*c, SnapKind::LotCorner};
        }
        // Ecken der Fahrbahn (Kreuzungsecken, Straßenenden)
        float best = r;
        std::optional<glm::vec2> corner;
        for (glm::vec2 c : m_roads.corners()) {
            const float d = glm::distance(c, p);
            if (d <= best) {
                best = d;
                corner = c;
            }
        }
        if (corner) {
            return {*corner, SnapKind::RoadCorner};
        }
        // Straßenränder (auch in Kurven)
        best = r;
        std::optional<glm::vec2> edgePoint;
        for (const RoadNetwork::Boundary& boundary : m_roads.boundaries()) {
            const ClosestPoint cp = closestPointOnPolyline(boundary.line, p);
            if (cp.distance <= best) {
                best = cp.distance;
                edgePoint = cp.point;
            }
        }
        if (edgePoint) {
            return {*edgePoint, SnapKind::RoadEdge};
        }
        const std::optional<uint32_t> excludeLot = m_drag ? std::optional<uint32_t>(m_drag->lot) : std::nullopt;
        if (auto e = m_lots.snapToEdge(p, r, excludeLot)) {
            return {*e, SnapKind::LotEdge};
        }
    }
    return {p, SnapKind::None};
}

void BuildTools::setRay(std::optional<glm::vec3> origin, glm::vec3 dir) {
    m_rayOrigin = origin;
    m_rayDir = dir;
    m_hovered.reset();
    if (m_tool == Tool::None && origin) {
        if (auto hit = m_lots.pickHouse(*origin, dir)) {
            m_hovered = HouseRef{hit->lot, hit->house};
        }
    }
}

void BuildTools::setCursor(std::optional<glm::vec2> ground, float snapRadius) {
    m_cursor = ground;
    m_snapRadius = snapRadius;
    if (!ground) {
        return;
    }
    m_snap = snap(*ground);

    // Geplante Straße (bisherige Punkte + Maus) laufend prüfen
    m_roadCheck = {};
    if (m_tool == Tool::Road && drawing()) {
        std::vector<glm::vec2> pts = m_points;
        std::vector<bool> sharp = m_sharp;
        pts.push_back(m_snap.point);
        sharp.push_back(false);
        m_roadCheck = m_roads.checkRoad(pts, m_roadType, sharp);
    }

    if (m_drag) {
        m_lots.moveCorner(*m_drag, m_snap.point, m_roads);
    }

    // Natur verteilen: beim Ziehen alle paar Meter ein Baum, leicht gestreut
    if (m_tool == Tool::Nature && m_painting && glm::distance(*ground, m_lastPaint) > (m_naturePiece == "street_lamp" ? 10.0f : 3.0f)) {
        const float a = static_cast<float>(m_plantCounter) * 2.39996f;
        plantAt(*ground + glm::vec2(std::cos(a), std::sin(a)) * 1.2f);
        m_lastPaint = *ground;
    }
}

// ===========================================================================
// Eingaben
// ===========================================================================

void BuildTools::handleEvent(const SDL_Event& event) {
    switch (event.type) {
    case SDL_EVENT_KEY_DOWN:
        if (event.key.repeat) {
            break;
        }
        switch (event.key.key) {
        case SDLK_1:
            if (m_tool == Tool::Road) {
                // nochmal 1: Straßentyp wechseln (Straße -> Hauptstraße -> Gasse)
                m_roadType = static_cast<RoadType>((static_cast<int>(m_roadType) + 1) % 3);
            } else {
                setTool(Tool::Road);
            }
            break;
        case SDLK_2: setTool(Tool::Lot); break;
        case SDLK_3: setTool(Tool::Demolish); break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER: finish(); break;
        case SDLK_BACKSPACE:
            if (!m_points.empty()) {
                m_points.pop_back();
                m_sharp.pop_back();
            }
            break;
        case SDLK_ESCAPE:
            if (drawing() || m_drag) {
                cancel();
            } else if (m_tool == Tool::None) {
                m_selected.reset(); // im Auswahl-Modus: Auswahl aufheben
            } else {
                setTool(Tool::None);
            }
            break;
        default: break;
        }
        break;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        if (event.button.button == SDL_BUTTON_LEFT) {
            onLeftDown(event.button.clicks >= 2, (SDL_GetModState() & SDL_KMOD_SHIFT) != 0);
        } else if (event.button.button == SDL_BUTTON_RIGHT) {
            m_rightDownPos = glm::vec2(event.button.x, event.button.y);
        }
        break;

    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (event.button.button == SDL_BUTTON_LEFT) {
            m_drag.reset();
            m_painting = false;
        } else if (event.button.button == SDL_BUTTON_RIGHT) {
            // Kurzer Rechtsklick (ohne Ziehen) beendet; Ziehen dreht die Kamera
            const glm::vec2 upPos(event.button.x, event.button.y);
            if (glm::distance(upPos, m_rightDownPos) < 5.0f && drawing()) {
                finish();
            }
        }
        break;

    default:
        break;
    }
}

void BuildTools::onLeftDown(bool doubleClick, bool shift) {
    if (m_tool == Tool::None) {
        // Auswählen: Haus unter der Maus (oder nichts -> Auswahl aufheben)
        m_selected = m_hovered;
        return;
    }
    if (!m_cursor) {
        return;
    }
    const glm::vec2 point = m_snap.point;

    switch (m_tool) {
    case Tool::Road:
        if (doubleClick && m_points.size() >= 2) {
            finish();
            return;
        }
        if (m_points.empty() || glm::distance(m_points.back(), point) > 0.5f) {
            m_points.push_back(point);
            // Scharfe Ecke: mit Shift, oder an einer Grundstücksecke bzw. -kante entlang
            m_sharp.push_back(shift || m_snap.kind == SnapKind::AlignCorner || m_snap.kind == SnapKind::AlignEdge);
        }
        // Auf eine bestehende Straße geklickt: Straße endet dort
        if (m_points.size() >= 2 && (m_snap.kind == SnapKind::Road || m_snap.kind == SnapKind::Node)) {
            if (!finish()) {
                // Ungültig: den Punkt wieder wegnehmen, damit man weiterzeichnen kann
                m_points.pop_back();
                m_sharp.pop_back();
            }
        }
        break;

    case Tool::Lot:
        if (!drawing()) {
            if (auto corner = m_lots.cornerNear(*m_cursor, m_snapRadius)) {
                m_drag = corner; // bestehende Ecke verschieben
                return;
            }
        }
        if (m_snap.kind == SnapKind::Start || (doubleClick && m_points.size() >= 3)) {
            finish();
            return;
        }
        if (m_points.empty() || glm::distance(m_points.back(), point) > 0.3f) {
            m_points.push_back(point);
            m_sharp.push_back(true);
        }
        break;

    case Tool::Nature:
        plantAt(*m_cursor);
        m_painting = true;
        break;

    case Tool::Demolish:
        if (m_nature.removeNear(*m_cursor, std::max(1.5f, m_snapRadius))) {
            break; // von Hand gesetzte Bäume zuerst
        }
        if (const uint32_t lot = m_lots.lotAt(*m_cursor)) {
            m_lots.remove(lot);
        } else if (m_roads.removeRoadAt(*m_cursor)) {
            m_lots.rebuildOutlines(m_roads);
        }
        break;

    case Tool::None:
        break;
    }
}

bool BuildTools::finish() {
    if (m_tool == Tool::Road && m_points.size() >= 2) {
        // Nur gültige Straßen bauen (keine Überlagerung ohne Kreuzung)
        const RoadNetwork::RoadCheck check = m_roads.checkRoad(m_points, m_roadType, m_sharp);
        if (!check.ok) {
            m_roadCheck = check;
            return false;
        }
        m_roads.addRoad(m_points, m_roadType, m_sharp);
        // Grundstücke, durch die die Straße läuft, in Teile schneiden
        m_lots.cutByRoad(samplePath(m_points, m_sharp, 2.0f), roadWidth(m_roadType) * 0.5f, m_roads);
        m_lots.rebuildOutlines(m_roads);
    } else if (m_tool == Tool::Lot && m_points.size() >= 3) {
        m_lots.add(m_points, m_roads);
    }
    m_points.clear();
    m_sharp.clear();
    m_roadCheck = {};
    return true;
}

std::string BuildTools::problemText() const {
    if (m_tool == Tool::Road && drawing() && !m_roadCheck.ok) {
        return m_roadCheck.reason;
    }
    return {};
}

// ===========================================================================
// Anzeige
// ===========================================================================

std::string BuildTools::statusText() const {
    switch (m_tool) {
    case Tool::Road: {
        const std::string type = std::string(roadTypeName(m_roadType)) + " (1 = Typ wechseln)";
        return drawing() ? type + ": weiter klicken, Shift = Ecke  |  Enter / Rechtsklick = fertig  |  Rücktaste = zurück"
                         : type + ": Linksklick setzt Punkte, rastet an Straßen und Grundstücken ein";
    }
    case Tool::Lot:
        return drawing() ? "Grundstück: weitere Ecken  |  Klick auf Startpunkt / Enter = fertig  |  Rücktaste = Ecke zurück"
                         : "Grundstück: Linksklick setzt Ecken  |  bestehende Ecke ziehen = verschieben";
    case Tool::Demolish:
        return "Abreißen: Baum, Grundstück oder Straße anklicken";
    case Tool::Nature:
        return "Natur: Klick setzt einen Baum, Ziehen verteilt viele";
    case Tool::None:
        break;
    }
    return "Auswählen: Haus anklicken";
}

MeshData BuildTools::buildPreview() const {
    MeshData mesh;

    // Rahmen um ausgewähltes (gold) und überfahrenes (hell) Haus
    auto outlineHouse = [&](const HouseRef& ref, float width, glm::vec3 color, float margin) {
        for (const LotCollection::HouseHit& h : m_lots.houseHits()) {
            if (h.lot != ref.lot || h.house != ref.house) {
                continue;
            }
            const glm::vec2 ex = h.axisX * (h.halfSize.x + margin);
            const glm::vec2 ey = h.axisY * (h.halfSize.y + margin);
            const Polyline ring{h.center - ex - ey, h.center + ex - ey, h.center + ex + ey, h.center - ex + ey,
                                h.center - ex - ey};
            appendRibbon(mesh, ring, width, h.baseY + 0.06f, color);
            // kleine Pfosten an den Ecken, damit man die Auswahl auch von weitem sieht
            for (size_t i = 0; i < 4; ++i) {
                appendBox(mesh, toWorld(ring[i], h.baseY + 0.6f), glm::vec3(width, 1.2f, width), color);
            }
        }
    };
    if (m_hovered && m_hovered != m_selected) {
        outlineHouse(*m_hovered, 0.25f, glm::vec3(1.0f, 0.95f, 0.8f), 0.5f);
    }
    if (m_selected) {
        outlineHouse(*m_selected, 0.45f, glm::vec3(1.0f, 0.78f, 0.25f), 0.6f);
    }

    if (!m_cursor) {
        return mesh;
    }

    const float markerScale = std::clamp(m_snapRadius / 1.5f, 1.0f, 6.0f);
    auto marker = [&](glm::vec2 p, glm::vec3 color, float size) {
        const float s = size * markerScale;
        appendBox(mesh, toWorld(p, s * 0.5f + 0.2f), glm::vec3(s), color);
    };
    const bool aligned = m_snap.kind == SnapKind::AlignEdge || m_snap.kind == SnapKind::AlignCorner;
    const glm::vec3 cursorColor = m_snap.kind == SnapKind::None ? kMarkerFree
                                  : aligned                      ? kMarkerAligned
                                                                 : kMarkerSnapped;

    switch (m_tool) {
    case Tool::Road: {
        std::vector<glm::vec2> pts = m_points;
        std::vector<bool> sharp = m_sharp;
        pts.push_back(m_snap.point);
        sharp.push_back(false);
        if (pts.size() >= 2) {
            // Rot, wenn die Straße so nicht gebaut werden kann
            appendRibbon(mesh, samplePath(pts, sharp, 2.0f), roadWidth(m_roadType), 0.09f,
                         m_roadCheck.ok ? kPreviewRoad : kDemolish);
        }
        if (!m_roadCheck.ok) {
            marker(m_roadCheck.problem, kDemolish, 1.4f); // Stelle des Problems
        }
        for (glm::vec2 p : m_points) {
            marker(p, kMarkerPoint, 0.6f);
        }
        marker(m_snap.point, cursorColor, 0.9f);
        break;
    }

    case Tool::Lot: {
        if (m_drag) {
            marker(m_snap.point, cursorColor, 0.9f);
            break;
        }
        std::vector<glm::vec2> pts = m_points;
        if (drawing() && m_snap.kind != SnapKind::Start) {
            pts.push_back(m_snap.point);
        }
        if (pts.size() >= 3) {
            const Polyline outline = m_lots.previewOutline(pts, m_roads);
            appendPolygon(mesh, outline, LotCollection::kLotHeight + 0.06f, kPreviewLot);
            // Vorschau der Flächenaufteilung als Bodenmarkierung: Häuser, Gärten, Höfe, Hecken
            if (outline.size() >= 3) {
                const LotLayout layout = layoutLot(outline, m_roads, 1u);
                const float y = LotCollection::kLotHeight + 0.075f;
                for (const LotLayout::Patch& p : layout.green) {
                    if (p.outline.size() >= 3) {
                        appendPolygon(mesh, p.outline, y, p.courtyard ? glm::vec3(0.55f, 0.75f, 0.45f)
                                                                       : glm::vec3(0.45f, 0.70f, 0.35f));
                    }
                }
                for (const LotLayout::Hedge& h : layout.hedges) {
                    appendBox(mesh, toWorld(h.center, y + 0.01f), glm::vec3(h.halfSize.x * 2.0f, 0.02f, h.halfSize.y * 2.0f),
                              glm::vec3(0.25f, 0.45f, 0.20f));
                }
                for (const LotLayout::House& h : layout.houses) {
                    const glm::vec2 ex = h.axisX * h.halfSize.x;
                    const glm::vec2 ey = h.axisY * h.halfSize.y;
                    const Polyline rect{h.center - ex - ey, h.center + ex - ey, h.center + ex + ey, h.center - ex + ey};
                    appendPolygon(mesh, rect, y + 0.02f, buildingTypeColor(h.type));
                    appendRibbon(mesh, closed(rect), 0.15f, y + 0.03f, glm::vec3(0.95f, 0.92f, 0.85f));
                }
            }
            appendRibbon(mesh, closed(outline), 0.35f * markerScale, LotCollection::kLotHeight + 0.09f, kPreviewLine);
        } else if (pts.size() == 2) {
            appendRibbon(mesh, pts, 0.35f * markerScale, LotCollection::kLotHeight + 0.09f, kPreviewLine);
        }
        for (glm::vec2 p : m_points) {
            marker(p, kMarkerPoint, 0.6f);
        }
        if (!drawing()) {
            // Ziehbare Ecke unter der Maus hervorheben
            if (auto corner = m_lots.cornerNear(*m_cursor, m_snapRadius)) {
                const Lot* lot = m_lots.lot(corner->lot);
                marker(lot->corners[corner->index], kMarkerPoint, 1.1f);
                break;
            }
        }
        marker(m_snap.point, cursorColor, 0.9f);
        break;
    }

    case Tool::Demolish: {
        if (const uint32_t lotId = m_lots.lotAt(*m_cursor)) {
            const Lot* lot = m_lots.lot(lotId);
            appendRibbon(mesh, closed(lot->outline), 0.5f * markerScale, LotCollection::kLotHeight + 0.09f, kDemolish);
        } else if (const uint32_t edgeId = m_roads.edgeAt(*m_cursor)) {
            const RoadNetwork::Edge* e = m_roads.edge(edgeId);
            appendRibbon(mesh, e->path, e->width + 0.4f, RoadNetwork::kRoadHeight + 0.05f, kDemolish);
        }
        marker(*m_cursor, kDemolish, 0.7f);
        break;
    }

    case Tool::Nature:
        marker(*m_cursor, glm::vec3(0.45f, 0.75f, 0.35f), 0.8f);
        break;

    case Tool::None:
        break;
    }
    return mesh;
}

} // namespace tt
