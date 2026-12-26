#pragma once

#include "game/Hitch.h"
#include "game/VehicleCatalog.h"
#include "geometry/Mesh.h"
#include "geometry/Polyline.h"

#include <glm/glm.hpp>

#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <optional>
#include <vector>

namespace tt {

// Test-Wachhund: wo die Simulation gerade steckt (nur zur Fehlersuche bei Hängern)
inline WatchStage g_watchStage;
inline std::atomic<int> g_watchVehicle{-1};
inline bool g_steerLog = false; // --steerlog: misslungene Ein-/Ausparkzüge melden (Test)

class RoadNetwork;
class LotCollection;

// ===========================================================================
// Straßenverkehr: Fahrzeuge fahren von Haus zu Haus über ein Spurnetz.
//
// Aufbau (aus dem Straßennetz berechnet, nach jeder Änderung neu):
//  - Spur:      ein Fahrstreifen einer Straße in einer Richtung (Rechtsverkehr: rechts der
//               Mittellinie). Reicht von Kreuzung zu Kreuzung (ohne die Kreuzungsfläche).
//               Mehrspurige Straßen haben je Richtung mehrere nebeneinander liegende Spuren
//               ("Geschwister"); dazwischen wird die Spur gewechselt (Einordnen, Überholen).
//  - Verbinder: Weg durch eine Kreuzung von einer ankommenden zu einer abgehenden Spur
//               (geradeaus, rechts, links; an Sackgassen wenden).
// Kreuzende Verbinder sind "Konflikte": dort darf immer nur ein Fahrzeug gleichzeitig sein.
// Wer zuerst darf, entscheidet die Regel der Kreuzung (JunctionRule).
// ===========================================================================

enum class TurnKind : uint8_t { Straight, Right, Left, UTurn };

// Vorfahrtsregel an einer Kreuzung
enum class JunctionRule : uint8_t {
    RightBeforeLeft = 0, // rechts vor links; Linksabbieger lassen den Gegenverkehr durch
    PriorityRoad = 1,    // Vorfahrtstraße: gewählte Straßen haben Vorfahrt, die anderen "Vorfahrt achten"/"Stop"
    TrafficLight = 2,    // Ampel mit Phasen
    AllWayStop = 3,      // Stop an jeder Zufahrt, wer zuerst hält, fährt zuerst
};
const char* junctionRuleName(JunctionRule rule);

// Fahrbeziehung: von Fahrstreifen (Straße, Index; 0 = innen an der Mittellinie) zu Fahrstreifen
struct Movement {
    uint32_t fromEdge = 0;
    int fromLane = 0;
    uint32_t toEdge = 0;
    int toLane = 0;
    bool operator==(const Movement&) const = default;
};

// Ampelphase: diese Fahrwege haben gleichzeitig Grün
struct SignalPhase {
    float duration = 12.0f; // Grünzeit (s)
    std::vector<Movement> green;
};

// Einstellungen einer Kreuzung (Knoten des Straßennetzes)
struct JunctionSettings {
    JunctionRule rule = JunctionRule::RightBeforeLeft;
    std::vector<uint32_t> priority;  // Vorfahrtstraße: Straßen mit Vorfahrt (leer = automatisch)
    bool stopSigns = false;          // Vorfahrtstraße: Nebenstraßen haben "Stop" statt "Vorfahrt achten"
    std::vector<Movement> forbidden; // gesperrte Standard-Fahrwege
    std::vector<Movement> added;     // zusätzlich (von Hand) angelegte Fahrwege
    std::vector<SignalPhase> phases; // Ampel: eigene Phasen (leer = automatisch)
};

// Ein Fahrzeug, wie es gezeichnet wird
struct VehicleView {
    VehicleKind kind = VehicleKind::Car;
    int model = 0;   // Modell (Index in vehicleModels())
    int palette = 0; // Farbvariante (Index in builtinPalettes)
    bool parked = false; // steht am Bordstein (Motor aus, keine Lichter)
    glm::mat4 transform{1.0f}; // Ursprung Mitte unten, vorne = +Z, oben = +Y
    glm::vec3 forward{0.0f, 0.0f, 1.0f};
    glm::vec3 right{1.0f, 0.0f, 0.0f}; // rechts aus Sicht des Fahrers
    float length = 4.2f;
    float width = 1.8f;
    bool braking = false;
    float speed = 0.0f; // m/s
    float steer = 0.0f; // Einschlag der Vorderräder (rad, + = rechts)
    int indicator = 0; // -1 Blinker links, +1 rechts, 0 aus
    bool siren = false; // Blaulicht blinkt
    float doorsOpen = 0.0f; // Bus/Bahn an der Haltestelle: 0 zu .. 1 ganz offen
    float doorSide = -1.0f; // Türseite: Vorzeichen der Modell-X-Achse (-1 = rechts in Fahrtrichtung)
    uint32_t id = 0;
};

// Verkehrsschilder und Ampeln, die an den Kreuzungen stehen
enum class PropKind : uint8_t {
    LightPole,     // Ampelmast (Ursprung am Boden)
    LightArm,      // Ausleger über der Fahrbahn (Länge über Skalierung in x)
    LightHead,     // Signalgeber (3 Lampen), schaut zum ankommenden Fahrer
    SignYield,     // Vorfahrt achten
    SignStop,      // Stop
    SignPriority,  // Vorfahrtstraße
    SignNoLeft,    // Linksabbiegen verboten
    SignNoRight,   // Rechtsabbiegen verboten
    SignNoStraight, // Geradeaus verboten
    Count
};
struct TrafficProp {
    PropKind kind = PropKind::SignYield;
    glm::mat4 transform{1.0f}; // vorne = +Z (Schildseite zum Fahrer)
    uint32_t node = 0;
    int lane = -1; // Signalgeber: Spur, deren Ampel er zeigt
};
// Lampe eines Signalgebers, die gerade leuchtet
struct SignalLamp {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};
};

// Fahrweg einer Kreuzung für den Editor (farbige Pfeile)
struct JunctionArrow {
    Polyline path;    // vom Ende der ankommenden Spur bis in die abgehende Spur
    float height = 0.0f;
    Movement movement;
    TurnKind turn = TurnKind::Straight;
    int approach = 0; // laufende Nummer der ankommenden Spur (Farbe)
    bool enabled = true;
    bool custom = false; // von Hand angelegt
    bool green = false;  // in der gezeigten Ampelphase grün
    float tail = 0.0f;   // Länge des Stücks auf der ankommenden Spur (am Anfang von path)
    float head = 0.0f;   // Länge des Stücks auf der abgehenden Spur (am Ende)
};
// Anfasser am Spurende (Ziehen von hier) bzw. Spuranfang (Loslassen dort)
struct LaneHandle {
    glm::vec2 position{0.0f};
    float height = 0.0f;
    uint32_t edge = 0;
    int lane = 0;
    bool incoming = true;
    int approach = 0;
};

class Districts;

class Traffic {
public:
    // Spurnetz aus dem Straßennetz neu aufbauen. Fahrzeuge auf unveränderten Straßen bleiben.
    void rebuild(const RoadNetwork& roads);
    // Ziele (Häuser, Läden, öffentliche Gebäude) neu bestimmen, nachdem sich Grundstücke geändert haben.
    void updatePlaces(const LotCollection& lots, const RoadNetwork& roads);
    // Nur die Höhen neu (Gelände geändert, Rampen/Brücken), Fahrzeuge bleiben
    void refreshHeights(const RoadNetwork& roads);
    // Simulation; hour = Tageszeit (Berufsverkehr morgens/abends, nachts wenig)
    void update(float dt, float hour);

    // Zebrastreifen (Index wie RoadNetwork::zebras()): busy = jemand geht darüber oder wartet am Rand.
    // Autos halten dann vor dem Streifen, wenn sie noch bequem bremsen können.
    void setZebraBusy(std::vector<uint8_t> busy) { m_zebraBusy = std::move(busy); }
    // Bahnübergänge (Railway): Haltelinie vor dem Gleis; closed (Index wie setBarriers) = Schranke zu
    struct Barrier {
        uint32_t edge = 0;
        glm::vec2 pos{0.0f};
        float half = 3.5f; // halbe Breite des Gleisbereichs entlang der Straße
    };
    void setBarriers(std::vector<Barrier> barriers) { m_barriers = std::move(barriers); m_barrierSegsFor = ~size_t(0); }
    void setBarrierClosed(std::vector<uint8_t> closed) { m_barrierClosed = std::move(closed); }
    // Spieler zu Fuß (Ego-Modus): Autos halten vor ihm an, wenn er auf ihrer Spur steht (nullopt = keiner)
    void setWalker(std::optional<glm::vec2> p);
    // Wetter: Faktor aufs Tempo (Schnee, Nebel, Sturm = langsamer)
    void setWeatherSpeed(float f) { m_weatherSpeed = f < 0.3f ? 0.3f : (f > 1.0f ? 1.0f : f); }
    // Ein-/Aussteigen (für People): ein abgestelltes Auto lässt jemanden aussteigen (arrive), ein Auto,
    // das losfahren will und gesehen wird, wartet auf seinen Fahrer (arrive = false) bis driverBoarded().
    // door = Tür auf der Bordsteinseite (Boden), forward = Fahrtrichtung.
    struct DoorEvent {
        uint32_t car = 0;
        bool arrive = true;
        glm::vec3 door{0.0f};
        glm::vec3 forward{0.0f, 0.0f, 1.0f};
    };
    std::vector<DoorEvent> takeDoorEvents() {
        std::vector<DoorEvent> out;
        out.swap(m_doorEvents);
        return out;
    }
    void driverBoarded(uint32_t car);

    // Test: feste Anzahl Fahrzeuge (statt automatisch nach Größe der Stadt), -1 = automatisch
    void setFixedCount(int count) { m_fixedCount = count; }
    // Anteil, der Bus/Bahn nimmt (0..1): so viel weniger Autos unterwegs
    void setTransitShare(float share) { m_transitShare = share < 0.0f ? 0.0f : (share > 0.9f ? 0.9f : share); }
    // Stau je Straßenstück (Mittel der letzten Minuten): Punkte auf den Spuren, 0 fließt .. 1 steht
    std::vector<std::pair<glm::vec2, float>> jamSamples() const;
    // dasselbe als Spuren (mit Höhe) für die Stau-Karte; Kreuzungsbögen mit dem Stau der ankommenden Spur
    struct JamLane {
        std::vector<glm::vec3> pts;
        float jam = 0.0f;
    };
    std::vector<JamLane> jamLanes() const;
    // Stadtteil-Regeln (Tempo 30, Durchfahrt verboten, Nachtruhe); nullptr = keine
    void setDistricts(const Districts* districts) { m_districts = districts; m_districtsFor = ~0u; }
    // Test: Fahrzeuge sofort verteilen (ohne langsames Einsetzen)
    void prefill(int steps);
    // Kamera (jedes Bild): Fahrzeuge erscheinen und verschwinden nur, wo man gerade nicht hinschaut.
    // Ohne Kamera (Tests vor dem ersten Bild) gilt alles als unsichtbar.
    void setViewer(const glm::mat4& viewProj, glm::vec3 eye);
    bool isVisible(glm::vec3 p, float radius) const;

    // --- Einsätze (Feuerwehr, Rettung, Polizei) ------------------------
    // Einsatzfahrzeug fährt vom Bordstein nahe `from` (Wache) zum Bordstein nahe `to` und bleibt dort
    // stehen, bis sendTo oder release. 0 = geht nicht (kein Weg, kein Platz).
    uint32_t dispatch(int model, int palette, glm::vec2 from, glm::vec2 to, bool siren);
    // Stehendes Einsatzfahrzeug fährt nach `to` und verschwindet dort (fährt in die Halle)
    bool sendTo(uint32_t id, glm::vec2 to, bool siren);
    enum class MissionState { Driving, Arrived, Gone };
    MissionState missionState(uint32_t id) const;
    // Lage eines Fahrzeugs (fahrend oder stehend); false = gibt es nicht mehr
    bool vehiclePose(uint32_t id, glm::vec3& pos, glm::vec3& forward) const;
    // Blaulicht eines stehenden Einsatzfahrzeugs an/aus
    void setSiren(uint32_t id, bool on);
    // Unfallwagen: steht schräg am Bordstein nahe `near`, bis release. 0 = kein Platz
    uint32_t placeWreck(int model, int palette, glm::vec2 near, float yaw);
    // Freigeben: das Fahrzeug verschwindet, sobald es länger niemand sieht
    void release(uint32_t id);
    // Zufälliger Punkt am Bordstein (Unfallort), möglichst außer Sicht; false = keiner
    bool randomRoadSpot(glm::vec2& pos, bool unseenOnly);
    // Nächster Punkt am Bordstein, den man von p aus erreicht (Haltepunkt der Einsatzfahrzeuge)
    bool curbPoint(glm::vec2 p, glm::vec3& out) const;
    // --- Linienbusse ------------------------------------------------------
    // Bus fährt vom Bordstein nahe depot los und dann die Haltestellen (Punkte am Bordstein) im Kreis ab.
    // 0 = geht gerade nicht (kein Weg, Platz belegt)
    uint32_t startLineBus(int model, int palette, glm::vec2 depot, std::vector<glm::vec2> stops, uint32_t line, bool tram = false);
    // Haltestellen einer Linie geändert; leer = Bus fährt nicht mehr (verschwindet außer Sicht)
    void setLineStops(uint32_t bus, std::vector<glm::vec2> stops);
    bool lineBusAlive(uint32_t bus) const;
    struct StopEvent {
        uint32_t bus = 0;
        uint32_t line = 0;
        int stop = 0; // Index in den Haltestellen der Linie
    };
    std::vector<StopEvent> takeStopEvents() {
        std::vector<StopEvent> out;
        out.swap(m_stopEvents);
        return out;
    }
    // Test: Zähler der Fahrmanöver
    struct SteerStats {
        int forwardIn = 0;  // vorwärts eingeparkt
        int reverseIn = 0;  // rückwärts eingeparkt
        int flatIn = 0;     // ohne geplanten Zug an den Rand gerollt
        int laneStop = 0;   // auf der Fahrbahn abgestellt (zweite Reihe)
        int out = 0;        // ausgeparkt
        int outBack = 0;    // davon erst zurückgesetzt
        int outFree = 0;    // ohne geplanten Zug losgefahren
        int turns = 0;      // in der Sackgasse gewendet
        int moved = 0;      // woanders geparkt, weil der Platz nicht ging
        int aborted = 0;    // Zug abgebrochen (verstellt)
        int backOff = 0;    // festgefahren, zurückgesetzt
    };
    const SteerStats& steerStats() const { return m_steer; }
    // Test: ein Fahrzeug, das gerade beginnt (1 vorwärts einparken, 2 rückwärts, 3 ausparken, 4 wenden, 5 abbiegen); 0 = keins
    uint32_t findManoeuvre(int kind, glm::vec3& pos) const;
    std::string debugDescribe(uint32_t id) const; // Test: Zustand eines Fahrzeugs als Text
    std::string debugStuck(float minStuck) const; // Test: alle, die länger stehen

    std::vector<VehicleView> views() const;
    // Kurzer Zustandsbericht (Test): Anzahl, wartend, feststeckend
    std::string stats() const;
    size_t vehicleCount() const { return m_vehicles.size(); }
    size_t laneCount() const;
    size_t connectorCount() const;

    // --- Kreuzungen ------------------------------------------------------
    // Kreuzung (mindestens 3 Straßen) nahe p, 0 = keine
    uint32_t junctionAt(glm::vec2 p, float radius) const;
    bool isJunction(uint32_t node) const;
    // Einstellungen lesen / ändern (Änderung danach mit applyJunction übernehmen)
    const JunctionSettings& junction(uint32_t node) const;
    std::vector<uint32_t> ringEdges(uint32_t node) const; // Kreisverkehr-Straßen an diesem Knoten
    JunctionSettings& editJunction(uint32_t node) { return m_junctions[node]; }
    // Spielstand: alle Kreuzungs-Einstellungen; setzen entfernt auch alle Fahrzeuge (neue Stadt)
    const std::map<uint32_t, JunctionSettings>& junctions() const { return m_junctions; }
    void resetCity(std::map<uint32_t, JunctionSettings> junctions) {
        m_vehicles.clear();
        m_parked.clear();
        m_signals.clear();
        for (auto& e : m_entries) {
            e.clear();
        }
        m_junctions = std::move(junctions);
    }
    // Spurnetz der Kreuzung neu (nach Änderung der Einstellungen); Fahrzeuge bleiben
    void applyJunction(uint32_t node);
    // Ampel: Phasen, wie sie gerade gelten (eigene oder automatische)
    const std::vector<SignalPhase>& phases(uint32_t node) const;
    // Eigene Phasen anlegen (Kopie der automatischen), damit sie bearbeitet werden können
    std::vector<SignalPhase>& editPhases(uint32_t node);
    int currentPhase(uint32_t node) const;
    // Vorfahrtstraße: Straßen mit Vorfahrt (eigene oder automatische)
    std::vector<uint32_t> priorityEdges(uint32_t node) const;
    // Arme der Kreuzung: Straße und Richtung vom Knoten weg
    std::vector<std::pair<uint32_t, glm::vec2>> arms(uint32_t node) const;
    // Fahrwege und Anfasser einer Kreuzung (Editor). phase >= 0: grün/rot dieser Ampelphase
    std::vector<JunctionArrow> arrows(uint32_t node, int phase) const;
    std::vector<LaneHandle> handles(uint32_t node) const;
    // Fahrweg sperren/freigeben (Standard) bzw. löschen (eigener); true = geändert
    bool toggleMovement(uint32_t node, const Movement& m);
    // Neuen Fahrweg von Spur zu Spur anlegen; true = angelegt
    bool addMovement(uint32_t node, const Movement& m);
    // In einer Ampelphase grün schalten / rot; true = geändert
    bool togglePhaseMovement(uint32_t node, int phase, const Movement& m);
    // Alle Fahrwege der Kreuzung zurück auf Standard
    void resetMovements(uint32_t node);

    // --- Schilder, Ampeln, Markierungen ----------------------------------
    const std::vector<TrafficProp>& props() const { return m_props; }
    uint32_t propsVersion() const { return m_propsVersion; }
    // Leuchtende Lampen der Ampeln (jedes Bild)
    std::vector<SignalLamp> signalLamps() const;
    // Fahrbahnpfeile vor den Kreuzungen
    const MeshData& markings() const { return m_markings; }

    // Debug-Linien (Spuren und Verbinder) für Tests
    std::vector<Polyline> debugLines() const;

private:
public:
    struct Box { // Grundriss eines Fahrzeugs am Boden
        glm::vec2 c{0.0f};
        glm::vec2 f{0.0f, 1.0f};
        float hl = 2.0f;
        float hw = 0.9f;
    };
    // Auto des Spielers: ein Hindernis, hinter dem man herfährt bzw. anhält
    void setPlayerCar(std::optional<Box> box, float speed);
    static bool overlap(const Box& a, const Box& b);

private:
    // Lage eines lenkenden Fahrzeugs: ändert sich nur durch Fahren (siehe TrafficSteering.cpp)
    struct Pose {
        glm::vec2 p{0.0f};  // Mitte der Hinterachse
        float psi = 0.0f;   // Richtung (rad, x nach z)
        float steer = 0.0f; // Lenkeinschlag (rad, + = rechts)
    };
    struct ManPoint { // Punkt eines geplanten Zuges (Ein-/Ausparken, Wenden)
        Pose q;
        float arc = 0.0f;  // Weg seit dem Beginn
        float vmax = 1.0f;
        bool reverse = false;
    };
    enum class ManKind : uint8_t { None, PullIn, PullOut, Turn };
    struct Seg {
        bool connector = false;
        Polyline pts;
        std::vector<float> arcs;
        std::vector<float> heights;
        std::vector<float> edgeArcs; // Spur: Lage entlang der Straße je Punkt (für die Höhe)
        float length = 0.0f;
        float limit = 7.0f; // erlaubte Geschwindigkeit (m/s)
        float baseLimit = 7.0f; // ohne Stadtteil-Regeln
        bool noThrough = false;  // Spur in einem Stadtteil mit "Durchfahrt verboten"
        bool tram = false;       // Straßenbahngleise auf dieser Spur (bzw. beiden Enden des Verbinders)
        uint32_t district = 0;   // Stadtteil der Spur (0 = keiner)
        // Spur
        uint32_t edge = 0;
        bool forward = true;
        int laneIndex = 0;   // 0 = innen an der Mittellinie
        int group = -1;      // Spuren derselben Straße und Richtung
        float offset = 0.0f; // Abstand zur Mittellinie
        uint32_t startNode = 0;
        uint32_t endNode = 0;
        float curbRoom = 0.0f; // Platz zwischen Spur und Bordstein (Ein-/Ausparken)
        bool alley = false;
        std::vector<int> out; // Spur: abgehende Verbinder; Verbinder: {Zielspur}
        // Verbinder
        uint32_t node = 0;
        int from = -1;
        int to = -1;
        TurnKind turn = TurnKind::Straight;
        float turnAngle = 0.0f;      // Richtungsänderung vom Anfang bis zum Ende (+ = rechts)
        std::vector<float> curveCap; // je Punkt: Tempo für die Kurven ab hier (m/s)
        bool deadStart = false;      // Spur beginnt / endet in einer Sackgasse (dort wird gewendet)
        bool deadEnd = false;
        glm::vec2 inDir{1.0f, 0.0f}; // Richtung, in der man in die Kreuzung einfährt
        Movement movement;
        bool enabled = true; // gesperrte Standard-Wege gibt es nur für den Editor
        bool custom = false;
        std::vector<int> conflicts;
        std::vector<uint32_t> claims; // Fahrzeuge, die den Verbinder gerade benutzen dürfen
    };
    struct Entry {
        int vehicle = 0;
        float front = 0.0f; // Lage der Fahrzeugfront, bezogen auf dieses Stück
    };
    struct Vehicle {
        uint32_t id = 0;
        VehicleKind kind = VehicleKind::Car;
        int model = 0;
        int palette = 0;
        float length = 4.2f;
        float width = 1.8f;
        float speedFactor = 1.0f;
        float accel = 2.0f;
        float decel = 3.0f;
        std::vector<int> route; // Stücke, die befahren werden (Spurwechsel ersetzen route[ri])
        size_t ri = 0;          // aktuelles Stück in route
        float s = 0.0f;         // Front auf dem aktuellen Stück
        float v = 0.0f;
        float acc = 0.0f;
        int destLane = -1;  // Parkspur am Ziel
        float destS = 0.0f; // Halteplatz auf destLane
        int startLane = -1; // Spur beim Ausparken (Bordstein-Abstand)
        float traveled = 0.0f;
        float wait = 0.0f;   // wie lange schon an der Haltelinie
        float parked = 0.0f; // Zeit seit Ankunft
        float stuck = 0.0f;  // Zeit im Stillstand
        float unseen = 0.0f; // wie lange schon außerhalb des Blickfelds
        bool heavy = false;  // groß (Bus, Lkw): meidet Gassen
        bool vanish = false; // soll verschwinden, sobald es länger niemand sieht (feststeckend, kein Weg mehr)
        int blockedBy = 0;   // warum zuletzt nicht in die Kreuzung: 1 besetzt, 2 kein Platz, 3 Vorfahrt, 4 Rücksicht, 5 Rot, 6 Stop
        std::vector<int> granted; // Verbinder, die befahren werden dürfen
        // Spurwechsel
        float shift = 0.0f;     // seitlicher Versatz zur Spur (m, + = rechts), läuft gegen 0
        float shift0 = 0.0f;
        int ghostLane = -1;     // alte Spur, solange das Fahrzeug noch hineinragt
        float changeWait = 0.0f; // wartet am Spurende auf eine Lücke
        float overtakeCool = 0.0f;
        int changeDir = 0;      // Blinker beim Einordnen
        // Stop / Ampel
        float lineStop = 0.0f;  // wie lange schon an der Haltelinie gestanden
        float arrival = -1.0f;  // wann an der Haltelinie angekommen (Stop an allen Zufahrten)
        bool done = false;
        // Einsatz: 1 = fährt zum Einsatzort (bleibt dort stehen), 2 = fährt heim (verschwindet in der Halle)
        int mission = 0;
        bool inLane = false;  // Einsatz ohne freien Bordstein: hält auf der Fahrbahn (zweite Reihe)
        bool startInLane = false; // fährt aus der zweiten Reihe los (nicht vom Bordstein)
        bool waitPass = false;    // wartet vor einem Abgestellten, bis der Gegenverkehr vorbei ist
        float passLat = 0.0f;     // Blaulicht: seitliches Ausscheren an Rand-Autos vorbei (negativ = links)
        float guardWait = 0.0f;   // wie lange die Kollisions-Sicherung schon bremst
        uint32_t holdFor = 0;     // wartet (ggf. nach Zurücksetzen) auf diesen Entgegenkommenden
        float holdTime = 0.0f;
        float reverseLeft = 0.0f; // noch so viele Meter zurücksetzen
        // Linienbus: fährt die Haltestellen der Reihe nach im Kreis ab
        bool tram = false;      // Straßenbahn: fährt nur auf Gleisen, kann nicht wenden
        uint32_t line = 0;
        std::vector<glm::vec2> lineStops;
        int nextStop = 0;
        float dwell = 0.0f; // steht so lange schon an der Haltestelle
        float avoidK = 0.0f;      // wie weit das Ausweichen um Abgestellte schon eingeblendet ist (sanft beim Losfahren)
        bool siren = false; // Blaulicht: Vorrang an Kreuzungen
        // Lenkung (nicht Straßenbahn)
        bool posed = false;          // pose gilt (sonst noch nie gefahren: Bordstein bzw. Leitlinie)
        Pose pose;
        std::vector<ManPoint> man;   // laufender geplanter Zug (leer = normale Fahrt)
        float manU = 0.0f;           // Weg im Zug
        float manWait = 0.0f;        // steht noch: Blinker, Gangwechsel, Räder einschlagen
        ManKind manKind = ManKind::None;
        uint8_t parkPlan = 0;        // Einparken: 0 offen, 1 vorwärts, 2 vorbeifahren und rückwärts, 3 flach heranfahren
        float planDist = 0.0f;       // vorwärts: Beginn so weit vor dem Platz; rückwärts: so weit daran vorbei
        float parkTry = 0.0f;
        uint32_t waitFor = 0;        // steht wegen diesem Fahrzeug (nur Testausgabe)
        uint8_t replans = 0;         // so oft schon ein anderes Ziel gesucht
        bool settled = false;        // steht fertig eingeparkt
        float outWait = 0.0f;        // wartet mit dem Ausparken
        bool outDone = false;        // Ausparken erledigt (oder aufgegeben: fährt ohne Zug los)
        float shiftGone = 0.0f;      // Spurwechsel: gefahrener Weg seit Beginn
        float shiftLen = 0.0f;       // Weg, über den hinübergezogen wird
        float backOff = 0.0f;        // festgefahren: noch so viele Meter zurücksetzen
        float passAsk = 0.0f;        // frühestens dann wieder jemanden bitten zurückzusetzen (m_time)
        float holdMax = 25.0f;        // so lange höchstens für den Entgegenkommenden zurückstehen
        float forceUntil = 0.0f;     // Notausgang: bis dahin an einem Verkeilten vorbeischieben (m_time)
        int backOffs = 0;            // so oft hintereinander festgefahren
        float backOffTime = 0.0f;
        float backOffCool = 0.0f;
        float pull = 0.0f;    // fährt für ein Blaulicht-Fahrzeug an den Rand (0..1)
        bool yielding = false; // hinter mir kommt ein Blaulicht
    };
    // Am Bordstein abgestelltes Fahrzeug (nimmt nicht am Verkehr teil, andere fahren außen herum)
    struct Parked {
        uint32_t id = 0;
        VehicleKind kind = VehicleKind::Car;
        int model = 0;
        int palette = 0;
        float length = 4.2f;
        float width = 1.8f;
        bool heavy = false;
        int lane = -1;
        float s = 0.0f;       // Front auf der Spur
        float age = 0.0f;     // wie lange es schon steht
        float departAt = 60.0f; // ab dann darf es wieder losfahren
        float unseen = 0.0f;  // wie lange schon außerhalb des Blickfelds
        bool mission = false; // Einsatzfahrzeug oder Unfallwagen: bleibt, bis der Einsatz es freigibt
        bool siren = false;   // Blaulicht an (am Einsatzort)
        float yaw = 0.0f;     // Unfallwagen: schräg gedreht (rad)
        bool inLane = false;  // steht auf der Fahrbahn statt am Bordstein
        bool ownLat = false;  // steht seitlich genau dort, wo er angehalten hat (lat)
        float lat = 0.0f;     // seitlich vorn (ownLat)
        float latRear = 0.0f; // seitlich hinten (ownLat)
        bool homePending = false; // soll losfahren, sobald der Platz daneben frei ist
        bool homeSiren = false;
        bool moveAway = false;    // steht einer Buslinie im Weg: soll bald wegfahren
        glm::vec2 homeTo{0.0f};
        bool posed = false;   // steht genau so (Lage beim Einparken)
        Pose pose;
        uint8_t driver = 0;   // 0 = ohne Fahrer-Figur, 1 = wartet auf den Fahrer, 2 = Fahrer ist eingestiegen
        float driverWait = 0.0f;
    };
    struct Place {
        glm::vec2 pos{0.0f};
        int kind = 0; // 0 Haus, 1 Laden, 2 öffentlich
        int lane = -1;
        float s = 0.0f;
    };
    struct SignalState {
        int phase = 0;
        float t = 0.0f;
        int stage = 0; // 0 Grün, 1 Gelb, 2 Alles rot
    };
    // Schlüssel, mit denen Fahrzeuge einen Umbau überleben
    struct LaneKey {
        uint32_t edge = 0;
        bool forward = true;
        int lane = 0;
    };

    void buildLanes(const RoadNetwork& roads);
    void buildConnectors(const RoadNetwork& roads);
    void buildConflicts();
    void buildAutoPhases();
    void buildProps();
    void buildMarkings();
    void rebuildKeepVehicles();

    glm::vec3 pointOn(const Seg& seg, float s, glm::vec2* tangent = nullptr) const;
    glm::vec3 vehiclePoint(const Vehicle& v, float back, glm::vec2* tangent) const;
    float lateralOffset(const Vehicle& v, float back) const; // Straßenbahn
    // --- Lenkung (TrafficSteering.cpp) ---
    void routeAt(const Vehicle& v, float back, size_t& k, float& s) const;
    glm::vec2 segPoint(const Seg& seg, float s, glm::vec2& tangent) const;
    float guideLat(const Vehicle& v, size_t k, float s, float back) const; // gewünschter seitlicher Versatz
    glm::vec2 guidePoint(const Vehicle& v, float back, glm::vec2* tangent = nullptr) const;
    Pose guidePose(const Vehicle& v, float back) const;
    Pose curbPose(int lane, float s, float lat, float length, int model) const;
    Pose poseOf(const Vehicle& v) const;
    static Box poseBox(const Pose& q, int model, float length, float width);
    static Pose poseFromBox(const Box& b, int model);
    float actualLat(const Vehicle& v, float back) const; // wirklicher seitlicher Versatz
    Pose nextPose(const Vehicle& v, float ds, float dt) const;
    Pose manPose(const Vehicle& v, float u) const;
    float manSpeed(const Vehicle& v, bool& reverse, float& toStop) const;
    float curveLimit(const Vehicle& v) const;
    void buildCurveCaps();
    bool addLeg(std::vector<ManPoint>& out, const Pose& a, const Pose& b, bool reverse, int model) const;
    void addArc(std::vector<ManPoint>& out, Pose from, float dist, bool reverse, int model) const;
    void finishMan(std::vector<ManPoint>& man, int model, float endSpeed) const;
    std::vector<Box> obstaclesNear(glm::vec2 p, float radius, uint32_t selfId) const;
    bool manFree(const std::vector<ManPoint>& man, const std::vector<Box>& obstacles, const Vehicle& v, float margin) const;
    bool planPullIn(const Vehicle& v, const Pose& from, bool reverse, std::vector<ManPoint>& man) const;
    bool planPullOut(const Vehicle& v, std::vector<ManPoint>& man) const;
    bool planTurnAround(const Vehicle& v, std::vector<ManPoint>& man) const;
    bool askBack(uint32_t id);
    float yieldDistance(const Vehicle& v, const Vehicle& w) const;
    void startMan(Vehicle& v, std::vector<ManPoint>&& man, ManKind kind, float pause);
    void syncToPose(Vehicle& v);
    void advanceMan(Vehicle& v, float ds);
    bool newDestination(Vehicle& v);
    float toDestination(const Vehicle& v) const;
    void updateParking(Vehicle& v, float dt);
    void steerNote(const Vehicle& v, const char* what) const; // Testausgabe (--steerlog)
    mutable uint32_t m_passWho = 0; // wer das Vorbeifahren an einem Abgestellten verhindert
    SteerStats m_steer;
    float m_dt = 0.02f; // Zeitschritt der laufenden Simulation
    void buildEntries();
    bool mayEnter(const Vehicle& v, int connector, int* reason = nullptr, uint32_t* blocker = nullptr) const;
    bool yieldsTo(const Seg& mine, const Seg& other) const;
    bool firstInLane(int vehicle) const; // vorderstes Fahrzeug seiner Spur (Front noch auf der Spur)
    bool findRoute(int fromLane, float fromS, int toLane, float toS, bool bus, std::vector<int>& route) const;
    // wie findRoute, Straßenbahnen nur über Spuren mit Gleisen
    bool findRouteV(const Vehicle& v, int fromLane, float fromS, int toLane, float toS, bool bus, std::vector<int>& route) const {
        m_routeTram = v.tram;
        const bool ok = findRoute(fromLane, fromS, toLane, toS, bus, route);
        m_routeTram = false;
        return ok;
    }
    mutable bool m_routeTram = false;
    uint32_t m_tramFor = ~0u;
    size_t m_tramSegs = 0;
    void refreshTramTracks();
    bool tramNoPark(int lane) const; // Gleise in der Spur und am Bordstein kein Platz: Parkende stünden der Bahn im Weg
    float tramBlock(const Vehicle& v) const; // Straßenbahn: Weg bis zum nächsten Abgestellten auf den Schienen
    bool replan(Vehicle& v);
    bool access(glm::vec2 p, int& lane, float& s) const;
    bool trySpawn();                        // neues Fahrzeug außer Sicht am Bordstein
    bool tryDepart(bool boardedOnly = false);
    bool parkedDoor(const Parked& q, glm::vec3& door, glm::vec3& forward) const; // Bordstein-Tür
    std::vector<DoorEvent> m_doorEvents;                       // ein lange stehendes Fahrzeug fährt wieder los
    std::vector<StopEvent> m_stopEvents;
    struct NoPark { int lane; float a, b; };
    std::vector<NoPark> m_noPark; // Haltverbot an Bushaltestellen (auch gegenüber, wo es eng ist)
    float m_noParkT = 0.0f;       // bis zur nächsten Auffrischung
    void updateNoPark();
    bool routeToStop(Vehicle& v, int fromLane, float fromS); // Linienbus: Weg zur nächsten Haltestelle
    void setupVehicle(Vehicle& v, int model); // Maße, Fahrverhalten, Farbe nach Katalog
    int pickModel(bool shopDest, bool alleyOk);
    // freier Platz am Bordstein nahe s (Fahrzeuglänge len), -1 = keiner
    float freeCurbSpot(int lane, float s, float len, uint32_t ignoreId, bool brief = false) const; // brief = fährt gleich wieder ab
    float curbOffset(int lane, float width) const; // seitlicher Abstand zur Spurmitte beim Parken
    float avoidParked(int lane, float s, float width, uint32_t selfId) const; // Ausweichen um Parker (negativ = links)
    static void parkedExtent(const Parked& q, float& rear, float& front); // Länge am Bordstein (auch schräg)
    float parkedLat(const Parked& q) const;                                // seitlicher Abstand von der Spurmitte
    float clearAhead(int lane, float s, uint32_t selfId) const;  // freier Bordstein vor s
    float clearBehind(int lane, float s, uint32_t selfId) const; // freier Bordstein hinter s
    bool curbFree(int lane, float from, float to, uint32_t selfId) const;
    float passBlock(const Vehicle& v) const; // Abstand bis zum Halt vor einem Abgestellten (Gegenverkehr) oder 1e9
    bool oncomingBlocks(const Vehicle& v, int lane, float zoneA, float zoneB, float need) const;
    float sirenPassTarget(const Vehicle& v) const; // gewünschtes Ausscheren des Blaulichts
    Box vehicleBox(const Vehicle& v) const;  // Grundriss wie gezeichnet
    Box parkedBox(const Parked& q) const;
    bool boxBlocked(const Box& box, float margin, uint32_t ignore, bool parkedToo = true) const; // ragt in ein Fahrzeug (außer ignore)
    int departMission(size_t parkedIndex, glm::vec2 to, bool siren); // 0 kein Weg, 1 losgefahren, 2 Platz belegt
    bool wouldHit(int index, float ds, float passLat, float pull, float avoidK = -1.0f, uint32_t* hitId = nullptr) const;     // würde nach ds Metern in ein anderes Fahrzeug ragen
    float curbLimit(int lane, float s, float width, uint32_t selfId, float ignoreFrom) const;
    float freeCurbAnywhere(int lane, float target, float len, uint32_t selfId) const; // nächste echte Lücke
    void park(const Vehicle& v);
    // Einsätze: Spur am Punkt und Gegenspur derselben Straße (Spur, Lage)
    std::vector<std::pair<int, float>> bothSides(glm::vec2 p) const;
    // kürzeste Fahrt von einem der Starts zu einem der Ziele; füllt route, s, startLane, destLane, destS
    bool shortestMission(const std::vector<std::pair<int, float>>& starts, const std::vector<std::pair<int, float>>& dests,
                         Vehicle& v, bool startOnCurb);
    void updateVisibility(float dt);
    void step(float dt);
    void updateSignals(float dt);
    int targetCount(float hour) const;
    // Spurwechsel
    bool siblings(int a, int b) const;
    int sibling(int lane, int dir) const; // Nachbarspur (dir -1 innen, +1 außen), -1 = keine
    float mapS(int from, float s, int to) const;
    bool gapOk(const Vehicle& v, int target, float sT, bool urgent) const;
    void changeLane(Vehicle& v, int target);
    int requiredLane(const Vehicle& v) const;
    // Kreuzungsregeln
    int signalState(const Seg& connector) const; // 0 grün, 1 gelb, 2 rot
    bool isPriority(uint32_t node, uint32_t edge) const;
    int laneSignal(int lane) const; // Ampel einer ankommenden Spur: -1 keine, 0 grün, 1 gelb, 2 rot

    std::vector<Seg> m_segs;
    struct ZebraStop {
        int zebra = 0;
        float s = 0.0f;    // Mitte des Streifens auf der Spur
        float half = 1.5f; // halbe Breite des Streifens
    };
    std::vector<std::vector<ZebraStop>> m_segZebras; // je Spur
    std::vector<uint8_t> m_zebraBusy;
    std::vector<Barrier> m_barriers;
    std::vector<uint8_t> m_barrierClosed;
    std::vector<std::vector<ZebraStop>> m_segBarriers; // je Spur (zebra = Index der Schranke)
    size_t m_barrierSegsFor = ~size_t(0);
    void buildBarrierStops();
    std::optional<glm::vec2> m_walker;
    float m_weatherSpeed = 1.0f;
    struct PlayerOn {      // Spieler auf einer Spur
        int seg = -1;
        float s = 0.0f;    // Lage entlang
        float room = 0.0f; // Abstand Leitlinie - Hindernis (0 = zu Fuß: betrifft jeden)
        float v = 0.0f;    // Tempo in Fahrtrichtung der Spur
    };
    std::vector<PlayerOn> m_walkerOn;
    std::optional<Box> m_playerBox;
    void buildZebraStops(const RoadNetwork& roads);
    std::vector<std::vector<int>> m_groups;           // Gruppe -> Spuren (nach laneIndex)
    std::map<std::pair<uint32_t, bool>, int> m_groupOf; // (Straße, vorwärts) -> Gruppe
    std::map<uint32_t, std::pair<int, int>> m_edgeLanes; // Straße -> (äußere Spur a->b, äußere Spur b->a; -1 = Einbahn)
    std::map<uint32_t, std::pair<uint32_t, bool>> m_edgeSig; // Straße -> (Anfang a, Einbahn): geändert = Fahrzeuge darauf weg
    std::map<uint32_t, std::vector<int>> m_nodeConnectors;
    std::vector<std::vector<Entry>> m_entries; // je Stück: Fahrzeuge darauf (auch Hecks)
    std::vector<Vehicle> m_vehicles;
    std::vector<Parked> m_parked;
    std::vector<Place> m_places;
    // Kamera: Ebenen des Sichtkegels (nach innen zeigend), Augpunkt
    glm::vec4 m_frustum[6]{};
    glm::vec3 m_eye{0.0f};
    bool m_hasViewer = false;
    std::map<uint32_t, JunctionSettings> m_junctions;
    std::map<uint32_t, std::vector<SignalPhase>> m_autoPhases;
    std::map<uint32_t, SignalState> m_signals;
    std::vector<TrafficProp> m_props;
    uint32_t m_propsVersion = 0;
    MeshData m_markings;
    const RoadNetwork* m_roads = nullptr;
    const LotCollection* m_lots = nullptr;
    uint32_t m_nextId = 1;
    uint32_t m_random = 0x9E3779B9u;
    float m_spawnTimer = 0.0f;
    float m_hour = 12.0f;
    float m_time = 0.0f;
    int m_fixedCount = -1;
    float m_transitShare = 0.0f;
    std::vector<float> m_jam;   // je Spur: geglätteter Stau 0..1
    void updateJam(float dt);
    const Districts* m_districts = nullptr;
    uint32_t m_districtsFor = ~0u; // Version der Stadtteile, für die die Regeln gelten
    size_t m_districtSegs = 0;
    void applyDistrictRules();

    uint32_t rnd();
    float rndf() { return static_cast<float>(rnd() & 0xFFFFFF) / 16777216.0f; }
};

} // namespace tt
