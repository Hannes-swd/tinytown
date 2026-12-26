#pragma once

#include "city/Lots.h"
#include "city/Nature.h"
#include "city/RoadNetwork.h"
#include "city/Terrain.h"
#include "geometry/Mesh.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <vector>

union SDL_Event;

namespace tt {

class Traffic;
class Districts;
class Transit;
class Railway;

// Kreis-Werkzeug: was entsteht
enum class CircleKind {
    Roundabout, // Ringstraße, in der Mitte ein runder Platz
    Star,       // wie Kreisverkehr, dazu sechs Straßen strahlenförmig nach außen
    Plaza,      // runder Platz ohne Straße (Pflaster, Brunnen, Baumring)
};

enum class Tool {
    None,     // Auswählen: Klick auf ein Haus wählt es aus
    Road,     // [1] Straße ziehen
    Lot,      // [2] Grundstück zeichnen / Ecken verschieben
    Demolish, // [3] Abreißen
    Nature,   // Bäume/Büsche setzen (Klick) oder verteilen (ziehen)
    Terrain,  // Gelände um eine Stufe heben/senken (Klick)
    River,    // Fluss zeichnen (Punkte wie bei Straßen)
    RiverFill, // Fluss auffüllen (Pinsel: Klicken oder Ziehen)
    Circle,    // Kreisverkehr, Sternplatz oder runder Platz (Mitte klicken, Radius ziehen, klicken)
    Utility,   // Leitung (Strom/Wasser) auf Straßen legen oder entfernen (Klicken oder Ziehen)
    District,  // Stadtteil umranden (Ecken klicken, Enter = fertig; Ecken ziehen = verschieben)
    Transit,   // Nahverkehr: Haltestelle setzen/entfernen, Linie anlegen (Busbahnhof + Haltestellen anklicken)
    Connect,   // Anschluss an eine Nachbarstadt: Straßen- oder Gleisende anklicken (nochmal = entfernen)
};

// Bau-Werkzeuge: Eingaben -> Änderungen an Straßen und Grundstücken.
//
//   1 / 2 / 3     Werkzeug wählen (1 nochmal: Straßentyp wechseln)
//   Linksklick    Punkt setzen (bzw. Ecke ziehen, abreißen)
//   Shift+Klick   Straße: scharfe Ecke statt Kurve
//   Enter, Doppelklick oder kurzer Rechtsklick   fertig
//   Rücktaste     letzten Punkt entfernen
//   Esc           abbrechen, nochmal Esc = kein Werkzeug
class BuildTools {
public:
    BuildTools(RoadNetwork& roads, LotCollection& lots, NatureCollection& nature);
    const RoadNetwork& roads() const { return m_roads; }

    void handleEvent(const SDL_Event& event);

    // Jeden Frame: Bodenpunkt unter der Maus und Einrastradius (wächst mit dem Zoom).
    void setCursor(std::optional<glm::vec2> ground, float snapRadius);
    // Jeden Frame: Sichtstrahl unter der Maus (für die Auswahl von Häusern)
    void setRay(std::optional<glm::vec3> origin, glm::vec3 dir);

    // Ausgewähltes Haus (Grundstück + Index im Grundstück)
    struct HouseRef {
        uint32_t lot = 0;
        uint32_t house = 0;
        bool operator==(const HouseRef&) const = default;
    };
    const std::optional<HouseRef>& selected() const { return m_selected; }
    void clearSelection() { setSelected(std::nullopt); }
    void select(HouseRef ref) { setSelected(ref); }
    // Ausgewählter Teil (Flügel oder Block) des ausgewählten geformten Hauses: Klick auf das Haus wählt ihn
    std::optional<size_t> selectedWing() const;
    void clearWing() { m_wing.reset(); }
    // Teil an dieser Stelle (Welt) auswählen (für Tests)
    void selectWingAt(glm::vec2 world);

    Tool tool() const { return m_tool; }
    void setTool(Tool tool);
    // Öffentliches Gebäude zeichnen (Grundstücks-Werkzeug mit festem Gebäudetyp)
    void setCivic(CivicType type) {
        setTool(Tool::Lot);
        m_civic = type;
    }
    CivicType civic() const { return m_tool == Tool::Lot ? m_civic : CivicType::None; }
    // Zone für neue Grundstücke (Wohnen / Gewerbe / Industrie): Häuser entstehen dann von selbst
    void setZone(Zone zone) {
        setTool(Tool::Lot);
        m_civic = CivicType::None;
        m_zone = zone;
    }
    Zone zone() const { return m_tool == Tool::Lot && m_civic == CivicType::None ? m_zone : Zone::None; }
    RoadType roadType() const { return m_roadType; }
    void setRoadType(RoadType type) { m_roadType = type; }
    // Gehweg an beiden Seiten (gilt für alle Straßenarten, Einstellung bleibt beim Wechseln)
    bool roadSidewalk() const { return m_roadSidewalk && isCarRoad(m_roadType); }
    void setRoadSidewalk(bool on) { m_roadSidewalk = on; }
    // Tempo für neue Straßen in km/h, 0 = automatisch nach Art der Straße
    int roadSpeed() const { return m_roadSpeed; }
    void setRoadSpeed(int kmh) { m_roadSpeed = kmh; }
    // Preis der geplanten Straße je Meter
    double roadPlanPrice() const;
    // Ganze Breite der geplanten Straße (Fahrbahn + Gehwege)
    float roadBuildWidth() const {
        return (roadOneWay() ? oneWayWidth(m_roadType, roadLanes()) : roadWidth(m_roadType, roadLanes())) +
               (roadSidewalk() ? 2.0f * kSidewalkWidth : 0.0f);
    }
    // Name des gewählten Typs (mit Gehweg)
    std::string roadKindName() const;
    // Fahrstreifen je Richtung für neue Straßen (Gasse immer 1), bei Einbahnstraßen alle zusammen
    int roadLanes() const { return std::min(m_roadLanes, maxLanes(m_roadType)); }
    void setRoadLanes(int lanes) { m_roadLanes = std::clamp(lanes, 1, 3); }
    // Einbahnstraße für neue Straßen (Fahrtrichtung = Zeichenrichtung); Fußwege nie
    bool roadOneWay() const { return m_roadOneWay && isCarRoad(m_roadType) && m_tool != Tool::Circle; }
    void setRoadOneWay(bool oneWay) { m_roadOneWay = oneWay; }
    const std::string& naturePiece() const { return m_naturePiece; }
    void setNaturePiece(const std::string& piece) { m_naturePiece = piece; }
    // Gelände-Werkzeug: +1 heben, -1 senken; Pinselradius in Metern
    void setTerrain(Terrain* terrain) { m_terrain = terrain; }
    int terrainDelta() const { return m_terrainDelta; }
    void setTerrainDelta(int delta) { m_terrainDelta = delta; }
    float brushRadius() const { return m_brush; }
    void setBrushRadius(float r) { m_brush = r; }
    // Fluss-Werkzeug: halbe Breite des gezeichneten Flusses in Metern
    float riverHalfWidth() const { return m_riverHalfWidth; }
    void setRiverHalfWidth(float w) { m_riverHalfWidth = w; }
    // Zeichnen: Kurven-Modus (K schaltet um). Strg gedrückt dreht ihn für den nächsten Punkt um.
    bool curveMode() const { return m_curveMode; }
    void setCurveMode(bool on) { m_curveMode = on; }
    // Kreis-Werkzeug
    CircleKind circleKind() const { return m_circleKind; }
    void setCircleKind(CircleKind kind) {
        setTool(Tool::Circle);
        m_circleKind = kind;
    }
    // Kreis bauen (auch für Tests): false = geht dort nicht
    bool buildCircle(CircleKind kind, glm::vec2 center, float radius);
    // Wird der nächste Punkt rund (Kurve) statt eckig?
    bool nextCurved() const;
    std::string statusText() const;
    std::string baseStatusText() const;
    // Warum die geplante Straße nicht gebaut werden kann (leer = alles in Ordnung)
    std::string problemText() const;

    // --- Geld (siehe game/Budget.h) ---
    // Reicht das Geld für cost? (nicht gesetzt: immer)
    void setBudget(std::function<bool(double)> canAfford) { m_canAfford = std::move(canAfford); }
    bool canAfford(double cost) const { return !m_canAfford || m_canAfford(cost); }
    // Kosten der laufenden Planung (Straße, Grundstück, Fluss, Kreis; 0 = nichts geplant), ungefähr
    double planCost() const { return m_planCost; }
    bool planTooExpensive() const { return m_planCost > 0.0 && !canAfford(m_planCost); }
    // Gelände und Flüsse haben keinen bleibenden Wert: Kosten der Aktionen seit dem letzten Aufruf
    double takeExtraCost() {
        const double c = m_extraCost;
        m_extraCost = 0.0;
        return c;
    }

    // --- Haus formen: Block am ausgewählten Haus ------------------------------------------
    // Ein Block hat vier Ecken. Klick auf eine Ecke (oder die Mitte = ganzer Block) wählt sie aus; daran
    // erscheinen Pfeile: zwei entlang der Kanten, einer nach oben (Geschosse), um den Block Bögen zum Drehen.
    // Pfeil anklicken (oder ziehen) = nur in diese Richtung, nochmal klicken (loslassen) = ablegen.
    // Ausgewählte Ecke/Mitte nochmal anklicken = frei verschieben. Dann anbauen oder wegschneiden.
    static constexpr int kArrowA = 10;  // Griffe außer Ecken (0..3) und Mitte (4): Pfeil entlang Kante A,
    static constexpr int kArrowB = 11;  // entlang Kante B,
    static constexpr int kArrowUp = 12; // nach oben (Geschosse),
    static constexpr int kRotate = 13;  // Drehen
    bool hasBlock() const { return m_block.has_value(); }
    // Neuer Block (etwa 4 x 4 m) an der Seite des Hauses, die zur Kamera zeigt
    void spawnBlock();
    void discardBlock();
    int blockFloors() const { return m_block ? m_block->floors : 0; }
    void setBlockFloors(int floors);
    // Block anwenden: true = Haus geändert (Block ist dann weg), sonst steht der Grund in shapeProblem()
    bool applyBlock(bool cut);
    // Was Anbauen (cut = false) bzw. Wegschneiden mit dem Block gerade ergeben würde: leer = geht
    const std::string& blockProblem(bool cut) const { return cut ? m_blockCut.problem : m_blockAdd.problem; }
    bool blockGrabbed() const { return m_block && m_block->grab >= 0; }
    // Warum die letzte Formänderung nicht ging; leer = in Ordnung
    const std::string& shapeProblem() const { return m_shapeProblem; }
    void clearShapeProblem() { m_shapeProblem.clear(); }
    // Nur für Screenshots: Block mit diesen Ecken (Welt); sel = ausgewählt (0..3 Ecke, 4 ganzer Block),
    // hover = hervorgehobener Griff (-1 keiner, sonst wie oben)
    void debugBlock(const std::array<glm::vec2, 4>& corners, int floors, int sel, int hover);

    // --- Haus bearbeiten: welches Werkzeug das Hausfenster gerade zeigt ---------------------
    enum class HouseMode { Form, Windows, Deco, Roof };
    HouseMode houseMode() const { return m_houseMode; }
    void setHouseMode(HouseMode mode);

    // --- Fenster (Modus Windows): Fenster anklicken = auswählen, daran Pfeile und ein Größen-Griff ---
    static constexpr int kWinSide = 20; // Griffe am ausgewählten Fenster: zur Seite,
    static constexpr int kWinUp = 21;   // hoch/runter,
    static constexpr int kWinSize = 22; // Größe (Würfel an der Ecke oben),
    static constexpr int kWinBody = 23; // frei verschieben (ausgewähltes Fenster nochmal anklicken)
    // Ausgewähltes Fenster, wie zuletzt gebaut (nullopt = keins)
    std::optional<FacadeOpening> selectedWindow() const;
    void clearWindow();
    // Ausgewähltes Fenster ändern (Art, Läden, Blumenkasten, Balkon, Größe); false = geht so nicht
    bool changeWindow(const FacadeWindow& w);
    bool removeSelectedWindow();
    // Neues Fenster: Art wählen, dann auf die Wand klicken (nullopt = aus)
    void setAddKind(std::optional<OpeningKind> kind);
    std::optional<OpeningKind> addKind() const { return m_addKind; }
    const std::string& windowProblem() const { return m_windowProblem; }
    void resetFacade();
    // Nur für Screenshots: Fenster Nummer opening (im Bericht) auswählen, Griff hover hervorheben;
    // addAt: stattdessen ein neues Fenster dieser Art dort zeigen (Welt x/z, Höhe über dem Boden)
    void debugWindow(int opening, int hover);
    void debugAddGhost(OpeningKind kind, int wall, float along, float height);

    // --- Deko (Modus Deco) an den Wänden des ausgewählten Hauses --------------------------
    // Efeu malen (Taste gedrückt halten), Efeu wachsen lassen (Klick: wächst von dort nach oben),
    // Eiszapfen / Blumenkasten setzen (rasten an Fenstern und an der Wandoberkante ein), Radierer
    enum class DecoTool { IvyBrush, IvyGrow, Icicles, Flowerbox, Eraser };
    DecoTool decoTool() const { return m_decoTool; }
    void setDecoTool(DecoTool tool);
    float decoBrush() const { return m_decoBrush; } // Pinsel/Radierer: Radius in Metern
    void setDecoBrush(float radius) { m_decoBrush = radius; }
    void resetDeco();
    // Nur für Screenshots: Werkzeug an Wand wall (Bericht), entlang along, Höhe height zeigen;
    // apply = dort einmal klicken (Malen: ein Strich nach oben bis height2)
    void debugDeco(DecoTool tool, int wall, float along, float height, bool apply, float height2);

    // --- Dach (Modus Roof): Form/Deckung im Hausfenster; Aufbauten anklicken = auswählen,
    // nochmal anklicken = verschieben, Entf = entfernen; neue per Klick aufs Dach
    // Für wen die Dach-Einstellungen gelten: -1 = ganzes Haus, sonst der ausgewählte Teil
    int roofTarget() const;
    std::optional<RoofItemInfo> selectedRoofItem() const;
    bool removeSelectedRoofItem();
    void setRoofAdd(std::optional<RoofItemKind> kind);
    std::optional<RoofItemKind> roofAdd() const { return m_roofAdd; }
    const std::string& roofProblem() const { return m_roofProblem; }
    void resetRoof();
    // Nur für Screenshots: Aufbau Nummer item (Bericht) auswählen; add: stattdessen neuen dort zeigen
    // (Welt x/z), apply = dort setzen
    void debugRoof(int item, std::optional<RoofItemKind> add, glm::vec2 at, bool apply);

    // --- Verkehr: Kreuzung oder Straße anklicken (Auswählen) ----------------------------
    // Kreuzung: farbige Pfeile je Fahrweg. Pfeil anklicken = sperren/freigeben (Ampelphase: grün/rot);
    // vom Spurende (Punkt vor der Kreuzung) zu einem Spuranfang ziehen = neuer Fahrweg.
    void setTraffic(Traffic* traffic) { m_traffic = traffic; }
    // Stadtteile (Werkzeug District): ausgewählter Stadtteil für das Stadtteil-Fenster (0 = keiner)
    void setDistricts(Districts* districts) { m_districts = districts; }
    uint32_t selectedDistrict() const { return m_districtSel; }
    void selectDistrict(uint32_t id) { m_districtSel = id; }
    bool drawingNow() const { return !m_points.empty(); }
    const std::vector<glm::vec2>& drawnPoints() const { return m_points; }
    // Test: Stadtteil mit diesen Ecken anlegen (wie gezeichnet)
    uint32_t debugDistrict(const std::vector<glm::vec2>& corners);
    Traffic* traffic() const { return m_traffic; }
    uint32_t selectedJunction() const { return m_junction; }
    void selectJunction(uint32_t node);
    uint32_t selectedRoad() const { return m_roadSel; }
    void selectRoad(uint32_t edge);
    void clearTrafficSelection();
    // Gezeigte Ampelphase (-1 = Fahrwege bearbeiten)
    int junctionPhase() const { return m_phase; }
    void setJunctionPhase(int phase) { m_phase = phase; m_arrowHover = -1; }
    // Spuren der ausgewählten Straße ändern (schneidet Grundstücke zurück); false = geht nicht
    bool setSelectedRoadLanes(int lanes);
    bool setSelectedRoadSidewalk(bool on);
    bool setSelectedRoadSpeed(int kmh);
    // Ausgewählte Straße: Einbahnstraße an/aus bzw. Fahrtrichtung umdrehen; false = geht nicht
    bool setSelectedRoadOneWay(bool oneWay);
    bool reverseSelectedRoad();
    // Ausgewählte Straße: Leitung (RoadNetwork::kUtilityPower/-Water) an/aus; false = keine Änderung
    bool setSelectedRoadUtility(uint8_t bit, bool on);

    // --- Leitungs-Werkzeug: über Straßen klicken/ziehen = Leitung verlegen (bzw. entfernen) ---------
    // Nahverkehr
    enum class TransitMode { Stop, Line, Erase, Rail, RailErase };
    void setTransit(Transit* transit) { m_transit = transit; }
    void setRailway(Railway* railway) { m_railway = railway; }
    // Anschluss-Werkzeug: Klicks (Bodenpunkt) für main.cpp abholen
    bool takeConnectClick(glm::vec2& p) {
        if (!m_connectClick) {
            return false;
        }
        p = *m_connectClick;
        m_connectClick.reset();
        return true;
    }
    void setTransitTool(TransitMode mode) {
        setTool(Tool::Transit);
        m_transitMode = mode;
    }
    TransitMode transitMode() const { return m_transitMode; }
    void setUtilityTool(uint8_t bit, bool erase) {
        setTool(Tool::Utility);
        m_utilityBit = bit;
        m_utilityErase = erase;
    }
    uint8_t utilityBit() const { return m_utilityBit; }
    bool utilityErase() const { return m_utilityErase; }
    // Leitung auf die Straße bei p legen (bzw. entfernen); false = keine Straße dort / keine Änderung
    bool paintUtility(glm::vec2 p);
    // Nur für Screenshots: Fahrweg Nummer arrow (Reihenfolge von Traffic::arrows) hervorheben,
    // drag >= 0: Ziehen von Anfasser Nummer drag zum Anfasser Nummer dragTo zeigen
    void debugJunction(int hoverArrow, int drag, int dragTo);

    // Vorschau (Linien, Markierungen) für den aktuellen Zustand.
    MeshData buildPreview() const;
    // Durchsichtige Vorschau (Kasten beim Formen), wird halbtransparent gezeichnet
    MeshData buildGhost() const;
    // Garten-Bauplätze der Grundstücks-Vorschau (nach buildPreview gültig), für die Symbole der Oberfläche
    const std::vector<LotLayout::GardenSlot>& previewSlots() const { return m_previewSlots; }
    float previewLift() const { return m_previewLift; } // Höhe des Geländes unter der Grundstücks-Vorschau
    // Nur für Screenshots: Grundstück "wird gerade gezeichnet" mit diesen Ecken (letzte = Mauszeiger)
    void debugLotPreview(const std::vector<glm::vec2>& corners, bool curved = false);
    // Nur für Tests: Mauszeiger rasterweise um die Vorschau bewegen, Rechenzeit der Vorschau je Stelle (stderr)
    void debugLotSweep(float radius, float step);
    // Nur für Tests: Straße bei from anfassen und nach to ziehen (wie mit der Maus)
    bool debugRoadDrag(glm::vec2 from, glm::vec2 to);

private:
    std::optional<glm::vec2> m_connectClick;
    std::function<bool(double)> m_canAfford;
    double m_planCost = 0.0;
    double m_extraCost = 0.0;
    std::string m_moneyProblem; // zuletzt zu teuer (bis zur nächsten bezahlbaren Aktion)
    // Geld prüfen und ggf. als Grund merken: false = zu teuer
    bool afford(double cost, std::string* problem = nullptr);
    enum class SnapKind {
        None,
        Road,       // auf Straßenmitte (Einmündung)
        Node,       // auf Straßenende / Kreuzung
        Start,      // Startpunkt (Grundstück schließen)
        LotCorner,  // Ecke eines Grundstücks
        RoadCorner, // Ecke der Fahrbahn an Kreuzung/Ende
        RoadEdge,   // Straßenrand
        LotEdge,    // Kante eines Grundstücks
        AlignEdge,  // Straße bündig an Grundstückskante
        AlignCorner // Straße biegt um Grundstücksecke
    };
    struct SnapResult {
        glm::vec2 point{0.0f};
        SnapKind kind = SnapKind::None;
    };

    SnapResult snap(glm::vec2 p) const;
    void onLeftDown(bool doubleClick, bool shift);
    bool finish(); // false = ungültig, nichts gebaut
    void cancel();
    bool drawing() const { return !m_points.empty(); }

    void plantAt(glm::vec2 p);

    RoadNetwork& m_roads;
    LotCollection& m_lots;
    NatureCollection& m_nature;
    std::string m_naturePiece = "tree_round";
    Terrain* m_terrain = nullptr;
    int m_terrainDelta = 1;
    float m_brush = 7.0f;
    float m_riverHalfWidth = 5.0f;
    std::optional<glm::vec2> m_riverProblem; // Stelle, an der der geplante Fluss ein Grundstück trifft
    std::optional<glm::vec2> riverProblem(const Polyline& path) const;
    mutable float m_previewLift = 0.0f;
    CivicType m_civic = CivicType::None;
    Zone m_zone = Zone::None;
    bool m_curveMode = false; // false = eckig zeichnen, true = Kurven
    CircleKind m_circleKind = CircleKind::Roundabout;
    struct CirclePlan {
        std::vector<std::vector<glm::vec2>> roads; // Bögen des Rings und Arme
        size_t ringParts = 0;                     // die ersten so viele Teile sind der Ring (Kreisverkehr)
        glm::vec2 center{0.0f};
        std::vector<glm::vec2> plaza;              // Ecken des Platzes (leer = keiner)
        float radius = 0.0f;
        bool ok = true;
        glm::vec2 problem{0.0f};
    };
    CirclePlan planCircle(CircleKind kind, glm::vec2 center, float radius) const;
    std::optional<glm::vec2> m_lotProblem; // Stelle, an der das geplante Grundstück im Wasser läge
    std::optional<glm::vec2> lotProblem(const std::vector<glm::vec2>& corners, const std::vector<bool>& curved = {}) const;
    // Grundstück läge über einer Straße (Ecke auf der Fahrbahn, Straße teilt es) oder der Umriss
    // überschneidet sich selbst: Vorschau rot, Setzen gesperrt
    struct LotBlock {
        glm::vec2 at{0.0f};
        const char* reason = "";
    };
    std::optional<LotBlock> m_lotBlock;
    std::optional<LotBlock> lotRoadProblem(const std::vector<glm::vec2>& corners, const std::vector<bool>& curved) const;
    bool m_painting = false;          // linke Maustaste gehalten (Natur verteilen)
    glm::vec2 m_lastPaint{1e9f, 1e9f};
    uint32_t m_plantCounter = 0;

    Tool m_tool = Tool::None;
    std::optional<glm::vec3> m_rayOrigin;
    glm::vec3 m_rayDir{0.0f, -1.0f, 0.0f};
    std::optional<HouseRef> m_selected;
    std::optional<HouseRef> m_hovered;
    std::vector<glm::vec2> m_points;
    std::vector<bool> m_sharp; // pro Punkt: scharfe Ecke statt Kurve
    RoadType m_roadType = RoadType::Street;
    bool m_roadSidewalk = true;
    int m_roadSpeed = 0;
    void fitLotsToRoad(uint32_t edge); // Grundstücke an eine breiter gewordene Straße anpassen
    int m_roadLanes = 1;
    bool m_roadOneWay = false;
    RoadNetwork::RoadCheck m_roadCheck; // Prüfung der geplanten Straße
    std::optional<glm::vec2> m_cursor;
    SnapResult m_snap;
    float m_snapRadius = 1.5f;

    void setSelected(std::optional<HouseRef> ref);

    // Formen: Block mit vier Ecken (Welt x/z)
    struct BlockEdit {
        std::array<glm::vec2, 4> corners{};
        int floors = 1;
        int sel = 4;                         // ausgewählt (daran hängen die Pfeile): 0..3 Ecke, 4 ganzer Block
        int grab = -1;                       // aufgenommener Griff: -1 nichts, 0..4 frei, kArrowA ... kRotate
        std::array<glm::vec2, 4> before{};   // Ecken beim Aufnehmen (Esc = zurück)
        int beforeFloors = 1;
        glm::vec2 grabStart{0.0f};           // Mauspunkt beim Aufnehmen (auf der Ebene grabY)
        float grabY = 0.0f;                  // Höhe der Ebene, auf der die Maus gemessen wird
        glm::vec2 grabDir{0.0f};             // Pfeil entlang: Richtung (Welt x/z)
        float grabValue = 0.0f;              // Pfeil nach oben: Mausehöhe beim Aufnehmen; Drehen: Winkel
        float grabStep = 3.0f;               // Pfeil nach oben: Höhe eines Geschosses
        glm::vec2 grabPixel{0.0f};           // Mausposition beim Aufnehmen (Ziehen + Loslassen legt auch ab)
        bool debug = false;                  // fest für Screenshots
    };
    std::optional<BlockEdit> m_block;
    int m_blockHover = -1;                   // Griff unter der Maus (wie grab)
    ShapeEdit m_blockAdd;                    // Prüfung: anbauen
    ShapeEdit m_blockCut;                    // Prüfung: wegschneiden
    std::optional<LotCollection::BlockMassing> m_blockMass; // Höhen für die Vorschau
    // Pfeile/Bögen an der Auswahl: Weg (Welt, Pfeile von hinten nach Spitze), Richtung, Farbe
    struct Gizmo {
        int id = kArrowA;
        std::vector<glm::vec3> path;
        glm::vec2 dir{0.0f};
        glm::vec3 color{1.0f};
    };
    std::vector<Gizmo> blockGizmos() const;
    void refreshBlock();                     // Prüfungen und Vorschau nach jeder Änderung
    void startGrab(int handle);              // Griff aufnehmen
    void moveGrabbed();                      // aufgenommenen Griff zur Maus
    void dropBlock();
    void restoreGrab();                      // Esc / Rechtsklick: zurück, wie vor dem Aufnehmen
    int blockHandleAt() const;               // Griff unter der Maus (-1 keiner)
    glm::vec2 blockHeights() const;          // Boden und Oberkante (Welt y) des Blocks
    float gizmoScale() const;                // Pfeile wachsen mit dem Zoom
    std::optional<glm::vec2> cursorAt(float y) const; // Mausstrahl auf der waagerechten Ebene in Höhe y
    std::vector<glm::vec2> houseVertices() const; // Ecken des Grundrisses (lokal), zum Einrasten

    // Fenster-Werkzeug
    HouseMode m_houseMode = HouseMode::Form;
    struct WindowSel {
        int edited = -1;  // eigenes Fenster (Index in FacadeEdits::windows) ...
        FacadeWindow at;  // ... oder automatisches an dieser Stelle
    };
    std::optional<WindowSel> m_windowSel;
    int m_windowHover = -1;                  // Fenster unter der Maus (Index im Bericht)
    int m_windowHandle = -1;                 // Griff des ausgewählten Fensters unter der Maus
    std::optional<OpeningKind> m_addKind;    // Hinzufügen: gewählte Art
    glm::vec3 m_addSize{0.6f, 0.0f, 1.8f};  // ihre Maße (halbe Breite, Unterkante, Oberkante)
    std::optional<FacadeWindow> m_addGhost;  // neues Fenster an der Maus
    struct WindowDrag {
        int handle = kWinBody;
        FacadeOpening start;                 // wie beim Aufnehmen
        FacadeWindow now;                    // wie jetzt (Vorschau)
        float value0 = 0.0f;                 // Pfeile: Stelle auf der Achse beim Aufnehmen
        glm::vec2 plane0{0.0f};              // Größe/frei: Mauspunkt auf der Wand (entlang, Höhe) beim Aufnehmen
        glm::vec2 pixel{0.0f};
        glm::vec2 wallA{0.0f};               // Wand, auf der das Fenster sitzt (zum Begrenzen)
        glm::vec2 wallDir{1.0f, 0.0f};
        float wallLen = 1e9f;
        float wallTop = 1e9f;
    };
    std::optional<WindowDrag> m_windowDrag;
    bool m_windowDebug = false;
    std::string m_windowProblem;
    const FacadeReport* facadeReport() const;
    std::optional<size_t> resolveWindow() const; // ausgewähltes Fenster: Index im Bericht
    void updateWindowHover();
    std::vector<Gizmo> windowGizmos() const;
    int windowHandleAt() const;
    void startWindowGrab(int handle);
    void moveWindowGrab();
    void dropWindowGrab();
    bool commitWindow(const FacadeOpening& from, const FacadeWindow& to);
    void onWindowsLeftDown();
    // Fenster an der Wand einrasten lassen (leicht): Höhe wie andere Fenster, senkrecht über anderen
    void snapWindow(FacadeWindow& w, const FacadeOpening* skip, bool along, bool height) const;

    // Deko-Werkzeug
    struct WallHit {
        size_t wall = 0;        // im Bericht
        glm::vec2 pos{0.0f};    // Punkt auf der Wandlinie (Welt x/z)
        glm::vec2 normal{0.0f}; // aus der Wand heraus
        float y = 0.0f;         // über dem Hausboden
        float along = 0.0f;     // ab Wandanfang a
    };
    std::optional<WallHit> wallUnderMouse() const; // nächste Wand des ausgewählten Hauses unter der Maus (von außen)
    DecoTool m_decoTool = DecoTool::IvyBrush;
    float m_decoBrush = 0.7f;
    std::optional<WallHit> m_decoHit;              // Mauspunkt auf der Wand
    std::optional<FacadeDeco> m_decoGhost;         // Eiszapfen/Blumenkasten an der Maus (eingerastet)
    bool m_decoStroke = false;                     // Taste gehalten: Pinsel/Radierer malt
    std::optional<WallHit> m_lastDab;              // letzter Tupfer des Strichs
    std::vector<FacadeDeco> m_decoPending;         // gemalt, aber noch nicht ins Haus gebaut
    std::vector<FacadeErase> m_erasePending;
    std::vector<FacadeDeco> m_growQueue;           // wachsender Efeu: kommt nach und nach dazu
    uint64_t m_decoFlushMs = 0;                    // letzter Neubau (Malen baut höchstens alle 90 ms neu)
    uint32_t m_decoSeed = 0x2545F491u;
    bool m_decoDebug = false;
    float decoRandom();                            // 0..1
    void updateDecoHover();
    void decoDab(const WallHit& h);                // ein Tupfer Pinsel bzw. Radierer
    void growIvy(const WallHit& h);                // Efeu ab hier nach oben wachsen lassen (in m_growQueue)
    void flushDeco(bool force);                    // Gemaltes/Gewachsenes ins Haus bauen
    void onDecoLeftDown();
    void endDecoStroke();

    // Dach-Werkzeug
    struct RoofHit {
        glm::vec3 pos{0.0f};
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
    };
    struct RoofSel {
        int edited = -1;        // eigener Aufbau (Index in FacadeEdits::roofItems) ...
        glm::vec3 at{0.0f};     // ... oder automatischer an dieser Stelle
    };
    std::optional<RoofHit> roofUnderMouse() const; // Dachfläche des ausgewählten Hauses unter der Maus
    int roofItemUnderMouse() const;                 // Aufbau unter der Maus (Index im Bericht, -1 keiner)
    std::optional<size_t> resolveRoofItem() const;  // ausgewählter Aufbau: Index im Bericht
    void updateRoofHover();
    bool onRoofLeftDown();                          // false = Klick nicht verbraucht (Teil/Haus auswählen)
    std::optional<RoofSel> m_roofSel;
    int m_roofHover = -1;
    bool m_roofMoving = false;                      // ausgewählter Aufbau hängt an der Maus
    std::optional<RoofItemKind> m_roofAdd;
    std::optional<RoofHit> m_roofGhost;             // Stelle auf dem Dach für neuen/verschobenen Aufbau
    std::string m_roofProblem;
    bool m_roofDebug = false;

    int m_hoveredPiece = -1;                // Teil des geformten Hauses unter der Maus
    std::optional<size_t> m_wing;           // ausgewählter Teil (nach jeder Formänderung abgewählt)
    std::optional<glm::vec2> m_shapeCursor; // Mauszeiger auf der Bodenebene des ausgewählten Hauses
    std::string m_shapeProblem;
    // Bodenhöhe und Dachhöhe des ausgewählten Hauses (für Block und Mauspunkt)
    std::optional<glm::vec2> selectedHeights() const;

    std::optional<LotCollection::CornerRef> m_drag; // Ecke wird gerade verschoben
    // Punkte verschieben im Zeichen-Werkzeug: Anfassen merkt den Punkt, erst Ziehen (> 6 Pixel) verschiebt ihn,
    // Loslassen ohne Ziehen ist ein normaler Klick.
    struct RoadGrab {
        bool node = false; // true = Knoten (Ende/Kreuzung), false = Straße an Stelle arc biegen
        uint32_t id = 0;
        float arc = 0.0f;
        glm::vec2 start{0.0f}; // Bodenpunkt beim Anfassen
    };
    std::optional<RoadGrab> m_roadGrab;
    RoadNetwork::EditPlan m_roadPlan;         // Vorschau der verschobenen Straße
    std::optional<size_t> m_pointGrab;        // Punkt der laufenden Zeichnung
    bool m_grabDragging = false;              // wird gerade gezogen (nicht nur angefasst)
    bool m_grabShift = false;                 // Shift beim Anfassen (für den nachgeholten Klick)
    bool m_replayClick = false;               // nachgeholter Klick: nichts anfassen
    void commitRoadEdit();
    mutable std::vector<LotLayout::GardenSlot> m_previewSlots;
    glm::vec2 m_rightDownPos{0.0f};
    glm::vec2 m_leftDownPos{0.0f};

    // Verkehr
    Traffic* m_traffic = nullptr;
    Districts* m_districts = nullptr;
    uint32_t m_districtSel = 0;
    std::optional<std::array<size_t, 3>> m_districtDrag; // Stadtteil, Fläche, Ecke
    uint32_t m_junction = 0;   // ausgewählte Kreuzung (Knoten), 0 = keine
    uint32_t m_roadSel = 0;    // ausgewählte Straße, 0 = keine
    uint8_t m_utilityBit = 1;  // Leitungs-Werkzeug: welche Leitung (RoadNetwork::kUtilityPower/-Water)
    bool m_utilityErase = false;
    Transit* m_transit = nullptr;
    Railway* m_railway = nullptr;
    bool m_lineTrain = false; // Linien-Werkzeug: erster Klick war ein Bahnhof (Zuglinie)
    TransitMode m_transitMode = TransitMode::Stop;
    uint32_t m_lineDepot = 0; // Linie anlegen: gewählter Busbahnhof (Grundstück)
    void transitClick(glm::vec2 p, bool doubleClick);
    void railClick(glm::vec2 p, bool doubleClick);
    bool finishTransit();
    void transitPreview(MeshData& mesh) const;
    std::string transitStatus() const;
    int m_phase = -1;          // gezeigte Ampelphase, -1 = Fahrwege
    int m_arrowHover = -1;     // Fahrweg unter der Maus (Index in Traffic::arrows)
    int m_handleHover = -1;    // Anfasser unter der Maus (Index in Traffic::handles)
    int m_laneDrag = -1;       // Ziehen ab diesem Anfasser (ankommende Spur)
    glm::vec2 m_laneDragPixel{0.0f};
    bool m_junctionDebug = false;
    void updateJunctionHover();
    bool onJunctionLeftDown(); // false = Klick nicht verbraucht
    void finishLaneDrag();
};

} // namespace tt
