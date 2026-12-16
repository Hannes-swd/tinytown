#pragma once

#include "city/Civic.h"
#include "render/RenderTypes.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace tt {

class LotCollection;
class Traffic;

// ===========================================================================
// Einsätze: Häuser fangen Feuer, Menschen werden krank, es wird eingebrochen, Autos stoßen zusammen.
// Feuerwehr, Krankenhaus und Polizei schicken dann Fahrzeuge über das Straßennetz (mit Blaulicht).
//  - Jede Wache erreicht nur Orte in ihrem Umkreis (Ausbaustufe vergrößert ihn).
//  - Sie hat so viele Fahrzeuge wie Ausbaustufe + Fläche hergeben; sind alle unterwegs, hilft die nächste.
//  - Kommt niemand, brennt ein Haus ab (Ruine, wird nach einer Weile wieder aufgebaut).
// Je mehr Häuser, desto häufiger passiert etwas (jedes Haus hat dieselbe kleine Wahrscheinlichkeit).
// ===========================================================================

enum class EventKind : uint8_t {
    HouseFire,   // Hausbrand: Flammen aus Fenstern und Dach, dichter Rauch
    ChimneyFire, // Schornsteinbrand: klein, greift ohne Hilfe auf das Haus über
    Medical,     // Notfall im Haus: Rettungswagen bringt den Patienten ins Krankenhaus
    IceFall,     // Sturz auf Glatteis vor dem Haus
    Burglary,    // Einbruch
    Shoplifting, // Ladendiebstahl
    CarCrash,    // Unfall: Feuerwehr löscht, Rettungswagen bringt den Verletzten weg, Polizei nimmt auf
    Count
};
const char* eventName(EventKind kind);

enum class Service : uint8_t { Fire, Medic, Police, Count };
constexpr int kServices = static_cast<int>(Service::Count);
const char* serviceName(Service s);

// Für die Anzeige: ein Ereignis mit Symbol über dem Ort
struct EventMarker {
    uint32_t id = 0;
    EventKind kind = EventKind::HouseFire;
    glm::vec3 position{0.0f}; // über dem Ort (Symbol)
    std::string status;        // z. B. "Feuerwehr unterwegs"
    bool unreachable = false;  // keine Wache in Reichweite
    float fire = 0.0f;         // 0..1
    // Für die Leute (src/game/People): Ort am Boden (vor der Haustür bzw. Unfall-/Sturzstelle),
    // Richtung von der Haustür nach draußen, und wer schon vor Ort ist
    glm::vec3 ground{0.0f};
    glm::vec2 outward{0.0f, 1.0f};
    bool medicHere = false;
    bool policeHere = false;
};

// Wache (Feuerwehr, Krankenhaus, Polizei) für Anzeige und Infofeld
struct StationInfo {
    uint32_t lot = 0;
    Service service = Service::Fire;
    glm::vec2 position{0.0f};
    float baseY = 0.0f;
    float radius = 0.0f;
    int vehicles = 0;
    int busy = 0; // gerade im Einsatz
};

class Emergency {
public:
    // dt = Spielzeit seit dem letzten Bild, now = laufende Zeit (Effekte)
    void update(float dt, float now, LotCollection& lots, Traffic& traffic);
    // Neue Stadt geladen: alle Einsätze weg (Fahrzeuge räumt der Verkehr selbst ab)
    void clear();

    // Test: Ereignis sofort auslösen (nächstes passendes Haus bzw. Straße bei p); false = ging nicht
    bool trigger(EventKind kind, glm::vec2 p, LotCollection& lots, Traffic& traffic);
    // Test: Häufigkeit vervielfachen (1 = normal, 0 = nie)
    void setRateFactor(float f) { m_rateFactor = f; }
    // Wetter: Faktor auf Verkehrsunfälle und Stürze auf Eis
    void setWeatherRisk(float f) { m_weatherRisk = f; }

    std::vector<EventMarker> markers() const;
    const std::vector<StationInfo>& stations() const { return m_stations; }
    const StationInfo* station(uint32_t lot) const;
    // Ruine: Sekunden bis zum automatischen Wiederaufbau (< 0 = unbekannt)
    float rebuildIn(uint32_t lot, uint32_t house) const;

    // Effekte für den Renderer: Partikel im Format des Baustaubs (model[3] = Lage,
    // color = Deckkraft, Zufall, Größe, Art: 0..1 Rauch (dunkel), 2..3 Flamme, -1 Wasser)
    std::vector<InstanceData> particles(float now) const;
    // Flackerndes Feuerlicht
    std::vector<PointLight> lights(float now) const;

    // Ausbaustufe -> Reichweite und Fahrzeuge (auch fürs Infofeld)
    static float radiusFor(int level);

private:
    struct Unit {
        uint32_t vehicle = 0;
        Service service = Service::Fire;
        uint32_t station = 0;     // Grundstück der Wache
        glm::vec2 home{0.0f};     // Rückweg (auch wenn die Wache inzwischen abgerissen ist)
        int state = 0;            // 0 Anfahrt, 1 vor Ort, 2 fährt weg
        float onScene = 0.0f;     // Zeit vor Ort
        glm::vec3 pose{0.0f};     // Lage (vor Ort, für den Wasserstrahl)
        glm::vec3 forward{0.0f, 0.0f, 1.0f};
    };
    struct Event {
        uint32_t id = 0;
        EventKind kind = EventKind::HouseFire;
        glm::vec2 pos{0.0f};   // Ort am Boden (Haus-Mitte bzw. Unfallstelle)
        glm::vec3 focus{0.0f}; // wo es brennt / wohin gelöscht wird
        glm::vec2 front{0.0f}; // vor der Haustür (Hausereignisse)
        uint32_t lot = 0;
        uint32_t house = 0;
        // Hausbox (für Flammen und Rauch)
        glm::vec2 axisX{1.0f, 0.0f};
        glm::vec2 axisY{0.0f, 1.0f};
        glm::vec2 half{3.0f};
        float baseY = 0.0f;
        float topY = 8.0f;
        float age = 0.0f;
        float fire = 0.0f;     // Brand: 0 aus .. 1 voll
        float fullFor = 0.0f;  // wie lange schon in vollem Brand ohne Löschen
        int need[kServices] = {0, 0, 0};
        bool done[kServices] = {false, false, false}; // Dienst hat seine Arbeit erledigt
        bool unreachable[kServices] = {false, false, false};
        float retry = 0.0f;
        float workLeft = 0.0f; // Behandlung / Aufnahme
        float policeAfter = -1.0f; // Unfall: Polizei bleibt noch so lange
        float afterFire = 0.0f;    // Zeit seit dem Löschen (Dampf, Feuerwehr packt ein)
        std::vector<Unit> units;
        std::vector<uint32_t> wrecks;
        bool over = false;
    };

    std::vector<Event> m_events;
    std::vector<StationInfo> m_stations;
    std::vector<Unit> m_returning; // fahren heim bzw. ins Krankenhaus (zählen noch als unterwegs)
    std::map<std::pair<uint32_t, uint32_t>, float> m_ruins; // (Grundstück, Haus) -> Zeit bis Wiederaufbau
    uint32_t m_nextId = 1;
    uint32_t m_random = 0x51ED270Bu;
    uint32_t m_lotsVersion = 0xFFFFFFFFu;
    float m_rateFactor = 1.0f;
    float m_weatherRisk = 1.0f;
    int m_houses = 0;

    uint32_t rnd();
    float rndf() { return static_cast<float>(rnd() & 0xFFFFFF) / 16777216.0f; }
    void refreshStations(const LotCollection& lots);
    bool startEvent(EventKind kind, int hitIndex, glm::vec2 roadSpot, LotCollection& lots, Traffic& traffic);
    void dispatchMissing(Event& e, Traffic& traffic);
    void sendHome(Unit& u, Traffic& traffic, bool siren, glm::vec2 to);
    void updateEvent(Event& e, float dt, LotCollection& lots, Traffic& traffic);
    void finish(Event& e, Traffic& traffic);
    int onScene(const Event& e, Service s) const;
};

} // namespace tt
