#pragma once

#include "city/GardenAddons.h"
#include "city/HouseBuilder.h"
#include "city/Civic.h"
#include "city/HouseLayout.h"
#include "city/HouseShape.h"
#include "geometry/Mesh.h"
#include "geometry/Polyline.h"

#include <cstdint>
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace tt {

class RoadNetwork;
class Terrain;

// Ein Grundstück. Gespeichert werden nur die Eckpunkte (beliebig viele, frei gesetzt).
// Der Umriss wird daraus berechnet: Liegen zwei benachbarte Ecken auf demselben
// Straßenrand, folgt die Kante dem Rand (z. B. Rundung in einer Kurve).
// Ausbau eines Hauses durch den Spieler oder durch Wachsen (überschreibt Typ und Geschosse
// aus dem Haus-Algorithmus; bleibt erhalten, wenn das Grundstück neu berechnet wird).
struct HouseUpgrade {
    BuildingType type = BuildingType::House;
    int floors = 1;
};

// Anbau auf einem Garten-Bauplatz (Spielplatz, Wintergarten ...), Stufe 1..3
struct GardenAddon {
    AddonKind kind = AddonKind::Playground;
    int level = 1;
};

// Zone eines Grundstücks: None = wie bisher (Häuser gleich da); sonst entstehen die Häuser von selbst nach Nachfrage
enum class Zone : uint8_t { None, Residential, Commercial, Industrial };
const char* zoneName(Zone z);

struct Lot {
    std::vector<glm::vec2> corners;
    // curved[i] = true: an Ecke i ist der freie Rand rund (Kurve) statt eckig; leer = alle eckig
    std::vector<bool> curved;
    glm::vec3 color{1.0f};
    Polyline outline;  // berechnet
    glm::vec2 boundsMin{-1e30f}, boundsMax{1e30f}; // Rahmen um outline (schnelle Vorprüfung), mit outline berechnet
    bool mayContain(glm::vec2 p) const { return p.x >= boundsMin.x && p.y >= boundsMin.y && p.x <= boundsMax.x && p.y <= boundsMax.y; }
    LotLayout layout;  // berechnet: Häuser, Gärten, Innenhöfe
    std::map<uint32_t, HouseUpgrade> upgrades; // Index in layout.houses -> Ausbau
    // Zusammengewachsene Häuser: aufgenommenes Haus -> Haupthaus (wird nicht mehr einzeln gebaut)
    std::map<uint32_t, uint32_t> absorbed;
    // Stadt-Stil (Index in builtinCityStyles): beim Anlegen aus der Nachbarschaft übernommen
    int cityStyle = 0;
    // Index in layout.gardenSlots -> Anbau des Spielers
    std::map<uint32_t, GardenAddon> addons;
    // Terrassen am Hang: quer zum Hang in Streifen geteilt, jeder Streifen eben auf einer Höhenstufe.
    // Wird beim Anlegen aus dem Gelände bestimmt und bleibt dann fest (Weltkoordinaten).
    struct Terraces {
        glm::vec2 axis{1.0f, 0.0f}; // bergauf
        std::vector<float> cuts;    // Streifengrenzen entlang axis (aufsteigend)
        std::vector<int> levels;    // Stufe je Streifen (cuts.size() + 1)
    };
    Terraces terraces;
    // Öffentliches Gebäude (Feuerwehr, Schule ...) statt Wohnhäusern; Ausbaustufe 1..3
    CivicType civic = CivicType::None;
    int civicLevel = 1;
    // Index in layout.houses -> vom Spieler geformter Grundriss (Formen-Werkzeug)
    std::map<uint32_t, HouseShape> shapes;
    // Index in layout.houses -> Fenster und Türen des Spielers (Fenster-Werkzeug)
    std::map<uint32_t, FacadeEdits> facades;
    // Runder Platz (Kreis-Werkzeug): gepflastert, Brunnen in der Mitte, Bäume rundum, keine Häuser
    bool plaza = false;
    // Abgebrannte Häuser (Index in layout.houses): stehen als verkohlte Ruine, bis sie neu gebaut werden
    std::set<uint32_t> ruins;
    // Zone (Wohnen / Gewerbe / Industrie) und Häuser bzw. Blöcke, die dort noch nicht gebaut sind
    Zone zone = Zone::None;
    std::set<uint32_t> unbuilt;
};

class LotCollection {
public:
    static constexpr float kLotHeight = 0.16f; // Kartonplatte, etwas höher als die Fahrbahn

    // Gelände: neue Grundstücke legen ihre Terrassen nach den Höhenstufen an
    void setTerrain(const Terrain* terrain) { m_terrain = terrain; }
    // Nach Änderungen an Gelände oder Straßenhöhen: Häuser neu bauen, vor deren Erdgeschoss der Boden jetzt anders liegt
    void refitGround();
    // Terrassen aller Grundstücke neu aus dem Gelände bestimmen (z. B. nach dem Start)
    void retrace();
    // Stufe des Terrassenstreifens bei p und Höhe der Oberfläche (Platte) dort
    static int stripLevel(const Lot& lot, glm::vec2 p);
    static float plateHeight(const Lot& lot, glm::vec2 p);
    static int minLevel(const Lot& lot);
    // Oberfläche bei p: Grundstücksplatte, falls p auf einem Grundstück liegt (sonst nullopt)
    std::optional<float> surfaceAt(glm::vec2 p) const;

    // cityStyle < 0: aus der Nachbarschaft übernehmen (weit weg: neue Stadt mit eigenem Stil)
    uint32_t add(std::vector<glm::vec2> corners, const RoadNetwork& roads, int cityStyle = -1,
                 CivicType civic = CivicType::None, std::vector<bool> curved = {});
    // Runder Platz (lauter runde Ecken): gepflastert, Brunnen, Baumring. 0 = passt nicht hin
    uint32_t addPlaza(std::vector<glm::vec2> corners, const RoadNetwork& roads);
    // Ausbaustufe eines öffentlichen Gebäudes ändern (1..3); false = geht nicht
    bool setCivicLevel(uint32_t lot, int level, const RoadNetwork& roads);
    // Stadt-Stil, den ein neues Grundstück an dieser Stelle bekommen würde
    int cityStyleFor(glm::vec2 center, uint32_t random) const;
    const char* cityStyleName(uint32_t lot) const;
    void remove(uint32_t id);
    uint32_t lotAt(glm::vec2 p) const;
    const Lot* lot(uint32_t id) const;

    struct CornerRef {
        uint32_t lot = 0;
        size_t index = 0;
    };
    std::optional<CornerRef> cornerNear(glm::vec2 p, float radius) const;
    void moveCorner(CornerRef ref, glm::vec2 position, const RoadNetwork& roads);
    // Ecke rund <-> eckig umschalten (Strg+Klick)
    void toggleCurved(CornerRef ref, const RoadNetwork& roads);
    // Ecken setzen ohne Neuberechnung (danach rebuildOutlines), z. B. wenn eine Straße verschoben wurde
    void setCornerQuiet(CornerRef ref, glm::vec2 position);

    // Einrasten an bestehenden Grundstücken (eine Ecke kann ausgenommen werden).
    std::optional<glm::vec2> snapToCorner(glm::vec2 p, float radius, std::optional<CornerRef> exclude) const;
    std::optional<glm::vec2> snapToEdge(glm::vec2 p, float radius, std::optional<uint32_t> excludeLot) const;

    // Für das Straßenwerkzeug: Punkt für die Straßenmitte, sodass der Straßenrand
    // bündig an einer Grundstückskante liegt (auch um Außenecken herum).
    struct RoadAlign {
        glm::vec2 point{0.0f};
        bool corner = false; // true = Eckpunkt (Straße biegt hier scharf ab)
    };
    std::optional<RoadAlign> snapRoadAlong(glm::vec2 p, float radius, float halfWidth) const;

    // Neue Straße (Mittellinie, halbe Breite): Grundstücke, die sie durchquert,
    // werden entlang der Straßenränder in Teile geschnitten. Liefert die Anzahl geschnittener Grundstücke.
    int cutByRoad(const Polyline& centerline, float halfWidth, const RoadNetwork& roads);

    // Nach Straßenänderungen aufrufen: Umrisse neu an die Ränder anpassen.
    void rebuildOutlines(const RoadNetwork& roads);
    // Spielstand: alle Grundstücke ersetzen (Umrisse, Häuser, Terrassen werden neu berechnet)
    void restoreAll(std::map<uint32_t, Lot> lots, const RoadNetwork& roads);

    // Neu Gebautes seit dem letzten Abholen (für die Bauanimation): neue Grundstücke, Ausbau, Aufstocken,
    // Zusammenwachsen, öffentliche Gebäude. house = kAllHouses: alle Häuser des Grundstücks.
    // Bearbeiten (Form, Fenster, Deko, Dach) zählt nicht.
    static constexpr uint32_t kAllHouses = 0xFFFFFFFFu;
    struct FreshBuild {
        uint32_t lot = 0;
        uint32_t house = kAllHouses;
    };
    std::vector<FreshBuild> takeFresh() { return std::exchange(m_fresh, {}); }

    // Blockrand (Pariser Boulevard, runde/spitze Kanten): Blöcke aus layout.blocks tragen als Hausnummer
    // kBlockFlag | Blocknummer. Code, der nur "Nummer < layout.houses.size()" prüft, sieht darin kein Haus.
    // Ausbau, Fenster, Deko, Dach und Ruine liegen in denselben Tabellen (upgrades, facades, ruins) unter dieser Nummer.
    static constexpr uint32_t kBlockFlag = 0x40000000u;
    static bool isBlock(uint32_t house) { return (house & 0xC0000000u) == kBlockFlag; }
    static uint32_t blockId(size_t index) { return kBlockFlag | static_cast<uint32_t>(index); }
    static uint32_t blockIndex(uint32_t house) { return house & ~kBlockFlag; }
    // Gibt es dieses Haus bzw. diesen Block (noch)?
    bool hasHouse(uint32_t lot, uint32_t house) const;
    // Laden im Erdgeschoss?
    bool isShop(uint32_t lot, uint32_t house) const;
    // Stufen, zu denen der Spieler ausbauen kann (Blöcke: keine Hochhäuser)
    std::vector<BuildingType> nextStages(uint32_t lot, uint32_t house) const;

    const MeshData& mesh() const { return m_mesh; }
    // Bauteile (Fenster, Türen ...) aller Häuser, für Instancing
    const std::vector<PiecePlacement>& pieces() const { return m_pieces; }

    // Mit Kit werden echte Häuser gebaut, ohne Kit farbige Boxen
    void setKit(const Kit* kit);

    // --- Ausbauen ---------------------------------------------------------------
    // Haus mit angewendetem Ausbau (Typ, Geschosse); nullopt wenn es das Haus nicht gibt
    std::optional<LotLayout::House> houseAt(uint32_t lot, uint32_t house) const;
    bool isUpgraded(uint32_t lot, uint32_t house) const;
    // Geschosse ändern (+1 aufstocken, -1 abtragen), innerhalb der Grenzen der Stufe
    bool changeFloors(uint32_t lot, uint32_t house, int delta);
    // Zur nächsten Stufe ausbauen (muss in stageInfo(typ).next stehen)
    bool upgradeTo(uint32_t lot, uint32_t house, BuildingType type);
    // Ausbau zurücknehmen: wieder wie vom Haus-Algorithmus gebaut
    // Haus abbrennen lassen (Ruine) bzw. wieder aufbauen (mit Bauanimation); false = gibt es nicht
    bool setRuin(uint32_t lot, uint32_t house, bool ruin);
    void resetHouse(uint32_t lot, uint32_t house);
    // Wachsen von selbst: ein zufälliges Haus, das noch nicht ganz hoch ist, bekommt ein Geschoss;
    // ist es schon ganz hoch, wächst es manchmal mit einem Nachbarn zusammen
    bool growRandom(uint32_t random);
    // Zone setzen: alle Häuser des Grundstücks sind dann erst einmal unbebaut
    void setZone(uint32_t lot, Zone zone, const RoadNetwork& roads);
    // Grundstück wird ein öffentliches Gebäude (z. B. für Tests): Häuser weichen, Zone fällt weg
    void setCivicType(uint32_t lot, CivicType type, int level, const RoadNetwork& roads);
    // Ein unbebautes Haus in einer Zone mit Nachfrage bauen (demand: Wohnen, Gewerbe, Industrie -1..1).
    // filter: darf an diesem Grundstück gebaut werden (z. B. Strom und Wasser). false = nichts gebaut
    bool developZone(uint32_t random, const std::array<float, 3>& demand, const RoadNetwork& roads,
                     const std::function<bool(uint32_t lot)>& filter);
    // Was developZone zuletzt mit einem Industrie-/Gewerbebau gemacht hat (für Bürger-Meldungen); lot 0 = nichts
    struct ZoneChange {
        uint32_t lot = 0;
        CivicType civic = CivicType::None;
        int level = 0;
        glm::vec2 center{0.0f};
    };
    ZoneChange takeZoneChange() { ZoneChange c = m_zoneChange; m_zoneChange = {}; return c; }
    // Freie Bauplätze je Zone (Wohnen, Gewerbe, Industrie)
    std::array<int, 3> unbuiltByZone() const;
    // Welche Häuser wachsen dürfen (z. B. nur mit Strom und Wasser); leer = alle
    void setGrowFilter(std::function<bool(uint32_t lot, uint32_t house)> filter) { m_growFilter = std::move(filter); }

    // --- Haus formen (Kasten aufziehen: anbauen / wegschneiden) -------------------
    // Lässt sich dieses Haus formen? (nicht bei Hochhäusern, öffentlichen Gebäuden, zusammengewachsenen Häusern)
    bool canReshape(uint32_t lot, uint32_t house) const;
    // Was ein Kasten von a nach b (Weltkoordinaten) ergeben würde; ändert nichts (für die Vorschau)
    ShapeEdit previewShape(uint32_t lot, uint32_t house, glm::vec2 a, glm::vec2 b, bool cut) const;
    // Kasten anwenden; Rückgabe wie previewShape (ok = geändert)
    ShapeEdit applyShape(uint32_t lot, uint32_t house, glm::vec2 a, glm::vec2 b, bool cut);
    // Form verwerfen: wieder das ursprüngliche Rechteck
    void resetShape(uint32_t lot, uint32_t house);
    // Gültige eigene Form des Hauses (nullptr = keine, Haus ist ein Rechteck)
    const HouseShape* shapeOf(uint32_t lot, uint32_t house) const;
    // Aktuelle Form (auch für Häuser ohne eigene Form: ein Flügel); nullopt wenn es das Haus nicht gibt
    std::optional<HouseShape> currentShape(uint32_t lot, uint32_t house) const;
    // Höhe einzelner Flügel eines geformten Hauses: Geschosse des Flügels (ohne eigene Form: die des Hauses)
    int floorsOfWing(uint32_t lot, uint32_t house, size_t wing) const;
    // Flügel um delta Geschosse höher/niedriger (1 bis zur Grenze der Stufe); false = geht nicht
    bool changeWingFloors(uint32_t lot, uint32_t house, size_t wing, int delta);
    // Höchste Geschosszahl für Flügel und Blöcke dieses Hauses (Grenze der Stufe, mindestens die jetzige Höhe)
    int maxWingFloors(uint32_t lot, uint32_t house) const;

    // --- Block (vier frei verschiebbare Ecken, eigene Höhe) ----------------------------
    // Was der Block (Ecken in Welt x/z) ergeben würde: anbauen oder wegschneiden. Ändert nichts.
    // Ein achsparalleler Block geht über das Raster (normale Flügel), ein schiefer wird ein freier Baukörper.
    ShapeEdit previewBlock(uint32_t lot, uint32_t house, const std::array<glm::vec2, 4>& corners, int floors, bool cut) const;
    ShapeEdit applyBlock(uint32_t lot, uint32_t house, const std::array<glm::vec2, 4>& corners, int floors, bool cut);
    // Höhen des Blocks für die durchsichtige Vorschau
    struct BlockMassing {
        float baseY = 0.0f;
        float wallTop = 0.0f;                     // Welt y
        std::vector<std::vector<glm::vec3>> roof; // Dachflächen (Welt), leer = Flachdach
    };
    std::optional<BlockMassing> blockMassing(uint32_t lot, uint32_t house, const std::array<glm::vec2, 4>& corners,
                                             int floors) const;

    // --- Fassade: Fenster und Türen des Spielers ----------------------------------------
    // Lassen sich die Fenster dieses Hauses bearbeiten? (nicht bei Hochhäusern und öffentlichen Gebäuden)
    bool canEditFacade(uint32_t lot, uint32_t house) const;
    // Was zuletzt gebaut wurde: Fenster/Türen und Wände (nullptr = nichts zum Bearbeiten)
    const FacadeReport* facadeOf(uint32_t lot, uint32_t house) const;
    const FacadeEdits* facadeEdits(uint32_t lot, uint32_t house) const;
    // Fenster ändern (from: wie gebaut, to: neu). Ein automatisches wird dabei zu einem eigenen.
    // Rückgabe: Index des eigenen Fensters; -1 = so nicht möglich (z. B. ein anderer Teil steht davor), nichts geändert
    int setWindow(uint32_t lot, uint32_t house, const FacadeOpening& from, const FacadeWindow& to);
    int addWindow(uint32_t lot, uint32_t house, const FacadeWindow& w);
    bool removeWindow(uint32_t lot, uint32_t house, const FacadeOpening& o);
    // Alle Fenster wieder automatisch
    void resetFacade(uint32_t lot, uint32_t house);
    // Deko an den Wänden: eigene dazu; radieren nimmt eigene im Umkreis weg und lässt dort keine automatische mehr wachsen
    bool addDeco(uint32_t lot, uint32_t house, const std::vector<FacadeDeco>& items);
    bool eraseDeco(uint32_t lot, uint32_t house, const std::vector<FacadeErase>& spots);
    // Alle Deko wieder automatisch
    void resetDeco(uint32_t lot, uint32_t house);
    // Maße einer Fensterart bei normaler Größe im Stil des Hauses (halbe Breite, Unterkante, Oberkante)
    glm::vec3 openingSizeFor(uint32_t lot, uint32_t house, OpeningKind kind) const;

    // --- Dach des Spielers ---------------------------------------------------------------
    // Gespeicherte Angaben: piece -1 = ganzes Haus, sonst nur dieser Teil (Felder auf "auto" = wie das Haus)
    RoofSettings roofSettings(uint32_t lot, uint32_t house, int piece) const;
    void setRoofSettings(uint32_t lot, uint32_t house, int piece, const RoofSettings& r);
    // Gaube/Schornstein/Dachfenster setzen bzw. verschieben; -1/false = passt dort nicht, nichts geändert
    int addRoofItem(uint32_t lot, uint32_t house, const RoofItem& item);
    bool moveRoofItem(uint32_t lot, uint32_t house, int index, glm::vec2 pos);
    // Aufbau entfernen (eigener: weg; automatischer: dort keiner mehr)
    bool removeRoofItem(uint32_t lot, uint32_t house, const RoofItemInfo& item);
    // Ganzes Dach wieder automatisch (Form, Deckung, Aufbauten)
    void resetRoof(uint32_t lot, uint32_t house);

    // --- Anbauten im Garten ------------------------------------------------------
    std::optional<GardenAddon> addonAt(uint32_t lot, uint32_t slot) const;
    // Bis zu drei Anbauten, die auf den Platz und zum nächsten Haus passen (fest je Platz)
    std::vector<AddonKind> addonChoices(uint32_t lot, uint32_t slot) const;
    bool buildAddon(uint32_t lot, uint32_t slot, AddonKind kind);
    bool upgradeAddon(uint32_t lot, uint32_t slot);
    bool removeAddon(uint32_t lot, uint32_t slot);
    // Nur für Tests: Anbau ohne Vorschlags-Prüfung setzen (Größe muss trotzdem passen)
    bool forceAddon(uint32_t lot, uint32_t slot, AddonKind kind, int level);
    // Lichter aller Anbauten (Flutlicht, Lichterketten, Lampen)
    const std::vector<AddonLight>& addonLights() const { return m_addonLights; }
    // Alle Garten-Bauplätze, für die Symbole im Garten
    struct SlotRef {
        uint32_t lot = 0;
        uint32_t slot = 0;
        LotLayout::GardenSlot shape;
    };
    std::vector<SlotRef> allGardenSlots() const;

    // --- Zusammenwachsen ---------------------------------------------------------
    struct Neighbor {
        uint32_t house = 0;
        LotLayout::Side side = LotLayout::Side::None; // von diesem Haus aus gesehen
        BuildingType type = BuildingType::House;
    };
    // Häuser auf demselben Grundstück, die direkt an dieses Haus (samt Aufgenommenen) anstoßen
    std::vector<Neighbor> neighbors(uint32_t lot, uint32_t house) const;
    // Nachbarhaus in dieses Haus aufnehmen: ein gemeinsamer Baukörper über beide Grundflächen
    bool mergeWith(uint32_t lot, uint32_t house, uint32_t other);
    // Zusammengewachsene Häuser wieder trennen
    bool splitHouse(uint32_t lot, uint32_t house);
    // Wie viele Häuser in diesem stecken (1 = keins aufgenommen)
    int mergedCount(uint32_t lot, uint32_t house) const;

    // Hitbox eines Hauses (gedrehter Quader vom Boden bis zur Dachspitze), für Kamera und Auswahl
    struct HouseHit {
        uint32_t lot = 0;
        uint32_t house = 0; // Index in lot.layout.houses
        glm::vec2 center{0.0f};
        glm::vec2 axisX{1.0f, 0.0f};
        glm::vec2 axisY{0.0f, 1.0f};
        glm::vec2 halfSize{1.0f};
        float baseY = 0.0f;
        float topY = 1.0f;
        BuildingType type = BuildingType::House;
        int floors = 1;
        int palette = 0;
        int piece = -1; // geformte Häuser: Teil (Flügel bzw. Block, siehe pieceCount), sonst -1
        bool ruin = false; // abgebrannt
    };
    const std::vector<HouseHit>& houseHits() const { return m_hits; }

    // Erstes Haus entlang eines Strahls (Weltkoordinaten). t = Abstand entlang dir.
    std::optional<HouseHit> pickHouse(glm::vec3 origin, glm::vec3 dir, float* tOut = nullptr) const;
    // Abstand bis zum ersten Haus entlang des Strahls (oder maxT, wenn keins im Weg ist)
    float firstHit(glm::vec3 origin, glm::vec3 dir, float maxT) const;
    // Verdeckt ein Haus den Punkt "to" von "from" aus? (Häuser, deren grobe Hitbox den Punkt selbst enthält, zählen nicht)
    bool occluded(glm::vec3 from, glm::vec3 to) const;
    // Mindesthöhe für die Kamera an dieser Bodenstelle: über dem höchsten Haus im Umkreis margin (sonst 0)
    float clearHeightAt(glm::vec2 p, float margin) const;
    uint32_t version() const { return m_version; }
    // Ändert sich nur, wenn sich Umriss oder Terrassen eines Grundstücks ändern (nicht beim Wachsen der Häuser):
    // für alles, was nur vom Boden abhängt (Gelände, Bodenhöhen, Masten)
    uint32_t groundVersion() const { return m_groundVersion; }
    // Dazu Grundrisse der Häuser und Blöcke (Hindernisse für das Gehwegnetz)
    uint32_t footprintVersion() const { return m_footprintVersion; }
    const std::map<uint32_t, Lot>& lots() const { return m_lots; }

    // Umriss aus Ecken berechnen (folgt Straßenrändern, noch ohne Beschneiden).
    static Polyline computeOutline(const std::vector<glm::vec2>& corners, const RoadNetwork& roads,
                                   const std::vector<bool>& curved = {});

    // Umriss für die Vorschau beim Zeichnen: wie ein neues Grundstück beschnitten.
    // Was beim Beschneiden passiert ist (für die Prüfung beim Zeichnen)
    struct ClipReport {
        bool simple = true;    // Umriss schneidet sich nicht selbst
        bool clipOk = true;    // Beschneiden lief sauber durch (sonst entartete Eingabe)
        int roadPieces = 1;    // so viele nennenswerte Teile bleiben nach dem Abziehen der Straßen
    };
    Polyline previewOutline(const std::vector<glm::vec2>& corners, const RoadNetwork& roads,
                            const std::vector<bool>& curved = {}, ClipReport* report = nullptr) const;

private:
    ZoneChange m_zoneChange;
    // Schneidet Straßen-/Kreuzungsflächen und alle Grundstücke mit kleinerer ID heraus.
    // Ergebnis: größtes übrig bleibendes Stück (leer, wenn nichts bleibt).
    Polyline clipOutline(const Polyline& outline, uint32_t olderThan, const RoadNetwork& roads,
                         ClipReport* report = nullptr) const;
    void updateLot(uint32_t id, Lot& lot, const RoadNetwork& roads);
    static void remapAddons(Lot& lot, const std::vector<LotLayout::GardenSlot>& oldSlots);
    void addNature(uint32_t id, const Lot& lot);
    // Haus mit Zusammenwachsen (gemeinsame Grundfläche) und Ausbau (Typ, Geschosse)
    static LotLayout::House applyUpgrade(const Lot& lot, size_t index);
    static LotLayout::House mergedBase(const Lot& lot, size_t index);
    // Eigene Form des Hauses, falls sie noch zum Haus passt
    static const HouseShape* validShape(const Lot& lot, size_t index);
    // Block des Blockrands als Haus (Rahmen um den Grundriss, mit Ausbau); Index muss gültig sein
    static LotLayout::House blockHouse(const Lot& lot, size_t index);
    // Bauangaben eines Blocks wie in rebuildMesh (ohne Dach des Spielers); footY = tiefste Plattenhöhe darunter
    bool blockSpecFor(uint32_t id, const Lot& lot, size_t index, FreeSpec& spec, const HouseStyle*& style, int& palette,
                      float& footY) const;
    // Flügel (Welt) aller anderen Häuser des Grundstücks, für "ist hier Platz?"
    struct WorldBox {
        glm::vec2 center;
        glm::vec2 axisX;
        glm::vec2 axisY;
        glm::vec2 halfSize;
    };
    static std::vector<WorldBox> houseBoxes(const Lot& lot, size_t index);
    // Kasten (lokale Meter) über das Raster anbauen/wegschneiden, mit Platzprüfung (Grundstück, Nachbarn, Anbauten)
    ShapeEdit gridEdit(uint32_t lotId, uint32_t house, const HouseShape& shape, glm::vec2 aLocal, glm::vec2 bLocal,
                       bool cut, std::optional<int> forceLevel) const;
    // Bauangaben eines Hauses wie in rebuildMesh (Stil, Farbe, Grundangaben); false = kein Kit-Haus
    bool baseSpecFor(uint32_t id, const Lot& lot, size_t houseIndex, HouseSpec& spec, const HouseStyle*& style,
                     int& palette) const;
    // Bauangaben eines freien Teils (Block) eines geformten Hauses
    static FreeSpec freeSpecFor(const HouseShape& shape, const std::vector<glm::vec2>& localPoly, int floors,
                                const HouseSpec& base, bool door);
    // Zusammengesetztes Haus aus mehreren Flügeln bauen; liefert die Hitboxen
    void buildShaped(uint32_t id, const Lot& lot, size_t houseIndex, const LotLayout::House& house,
                     const HouseShape& shape, const HouseSpec& base, const HouseStyle& style, int palette);
    // Hochhaus/Wolkenkratzer: Sockelbau, schmalerer Schaft, beim Wolkenkratzer noch eine Krone
    void buildHighRise(const LotLayout::House& house, const HouseSpec& base, const HouseStyle& style, int palette);
    void rebuildMesh();             // alle Grundstücke
    void rebuildMesh(uint32_t lot); // nur dieses hat sich geändert: ersetzt seinen Abschnitt, Rest bleibt
    float groundHeight(glm::vec2 p) const; // Bodenplatte oder Gelände
    float raisedToFront(float baseY, glm::vec2 front, glm::vec2 out) const; // Haus auf Straßenhöhe, wenn die Straße höher liegt
    int groundClass(glm::vec2 p, float y) const; // Boden bei p gegen y: -1 tiefer, 0 passt, 1 höher
    std::function<int(glm::vec2, float)> groundProbe(uint32_t id);
    struct GroundCheck {
        glm::vec2 p;
        float y;
        int result;
    };
    std::map<uint32_t, std::vector<GroundCheck>> m_groundChecks; // je Grundstück: was beim Bauen gemessen wurde
    void buildLot(uint32_t id, const Lot& lot); // hängt ein Grundstück an m_mesh, m_pieces, m_hits ... an
    void updateVersions();
    // Abschnitt eines Grundstücks in den gemeinsamen Listen (Reihenfolge wie m_lots)
    struct LotRange {
        size_t vertex = 0, index = 0, piece = 0, hit = 0, light = 0; // Anfang
        size_t vertices = 0, indices = 0, pieces = 0, hits = 0, lights = 0; // Anzahl
    };
    std::map<uint32_t, LotRange> m_ranges;
    uint32_t m_groundVersion = 0;
    uint32_t m_footprintVersion = 0;
    uint64_t m_groundSig = 0;
    uint64_t m_footprintSig = 0;

    std::map<uint32_t, Lot> m_lots;
    uint32_t m_nextId = 1;
    uint32_t m_version = 0;
    MeshData m_mesh;
    std::vector<PiecePlacement> m_pieces;
    std::vector<HouseHit> m_hits;
    // Gebaute Fenster und Wände je Haus (Schlüssel: Grundstück << 32 | Haus)
    std::map<uint64_t, FacadeReport> m_facadeReports;
    std::vector<FreshBuild> m_fresh; // für die Bauanimation (takeFresh)
    // Neu bauen und prüfen, ob das eigene Fenster Nummer index jetzt zu sehen ist
    bool windowShown(uint32_t lot, uint32_t house, int index) const;
    FacadeWindow fitOnWall(uint32_t lot, uint32_t house, FacadeWindow w) const;
    std::vector<AddonLight> m_addonLights;
    std::function<bool(uint32_t, uint32_t)> m_growFilter;
    const Kit* m_kit = nullptr;
    const Terrain* m_terrain = nullptr;
    void computeTerraces(Lot& lot) const;
    // Stützmauern, Treppen, Sockel eines Grundstücks
    void buildTerraces(const Lot& lot);
};

} // namespace tt
