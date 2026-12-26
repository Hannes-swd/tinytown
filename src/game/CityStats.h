#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace tt {

class RoadNetwork;
double buildPriceFactor(); // Budget.h
class LotCollection;
class NatureCollection;
class Utilities;
class Emergency;
class Traffic;
class Districts;
class Trade;

// ===========================================================================
// Stadtwerte: Einwohner, Geld (Steuern), Arbeitsplätze und Zufriedenheit.
//  - Jedes Wohnhaus hat Platz für eine Anzahl Einwohner (Grundfläche x Geschosse, je nach Haustyp; Läden im
//    Erdgeschoss zählen nicht). Wie viele wirklich dort wohnen, entscheidet der Zuzug: Familien ziehen von
//    außerhalb in die Stadt, je beliebter sie ist (Zufriedenheit, freie Wohnungen, Arbeit), und suchen sich die
//    besten freien Wohnungen. Unglückliche oder arbeitslose Familien ziehen wieder weg. Neue Häuser sind leer.
//  - Ein- und Auszug: in der Nähe der Kamera kommt ein Umzugswagen (Lieferwagen/Koffer-Lkw) vor das Haus;
//    gezählt wird, wenn er dort steht. Weiter weg geht es sofort. Meldung "+4" / "-3" über dem Haus.
//  - Licht: nur in bewohnten Zimmern (Anteil = Belegung), siehe lightLevel.
//  - Arbeitsplätze: Läden, Geschäftshäuser, öffentliche Gebäude und Werke (später: Industrie, siehe
//    rebuildSources/recompute "Arbeitsplätze"). Etwa 55 % der Einwohner arbeiten.
//  - Zufriedenheit je Haus aus elf Werten (0 schlecht .. 1 gut), siehe Factor. Zusammen = gewichteter Schnitt.
//  - Geld: Einwohner und Läden zahlen laufend Steuern, zufriedene mehr. Es kostet (noch) nichts.
//  - Karten: Raster um den Blickpunkt mit dem Wert einer Karte, der Shader färbt Boden und Häuser ein.
// ===========================================================================

enum class Factor : uint8_t {
    Safety,    // Sicherheit: Polizei in Reichweite, Einbrüche/Diebstähle/Unfälle in der Nähe
    Fire,      // Feuerschutz: Feuerwehr in Reichweite, Brände in der Nähe
    Health,    // Gesundheit: Krankenhaus in Reichweite, Notfälle in der Nähe
    Clean,     // Sauberkeit: Müllabfuhr, Müllberge, Kraftwerk/Müllhof in der Nähe
    Supply,    // Versorgung: Strom und Wasser
    Education, // Bildung: Schule, Bibliothek
    Culture,   // Kultur: Kirche, Museum, Rathaus
    Nature,    // Natur: Bäume, Gärten, Höfe, Plätze
    Leisure,   // Freizeit: Garten-Anbauten (Spielplatz, Eisbahn ...), Plätze
    Quiet,     // Ruhe: Hauptstraßen, Straßen, Kraftwerk machen Lärm
    Jobs,      // Arbeit: genug Arbeitsplätze in der Stadt und in der Nähe
    Transit,   // Nahverkehr: Haltestelle oder Bahnhof mit Linie in Gehweite
    Count
};
constexpr int kFactors = static_cast<int>(Factor::Count);
const char* factorName(Factor f);

// Karten (Übersicht): Glück + je Wert eine
enum class StatMap : uint8_t {
    None, Happiness, Safety, Fire, Health, Clean, Supply, Education, Culture, Nature, Leisure, Noise, Jobs, LandValue,
    Transit, Jam, Count
};
constexpr int kStatMaps = static_cast<int>(StatMap::Count);
const char* statMapName(StatMap m);
// Erklärung für den Tooltip (was grün / rot bedeutet)
const char* statMapHint(StatMap m);
// Wert einer Karte -> Faktor (Happiness/None: Count)
Factor statMapFactor(StatMap m);
// Bodenwert aus den Lage-Werten (0..1)
float landValueOf(const std::array<float, kFactors>& f);

struct HouseStats {
    uint32_t lot = 0;
    uint32_t house = 0;
    glm::vec2 center{0.0f};
    glm::vec2 front{0.0f}; // vor der Haustür an der Straße (Umzugswagen)
    float topY = 0.0f;
    int capacity = 0;        // Platz für so viele Einwohner
    int residents = 0;       // wohnen wirklich hier
    int incoming = 0;        // Umzugswagen mit so vielen Leuten unterwegs hierher
    int outgoing = 0;        // ziehen gerade aus (Wagen unterwegs)
    int jobs = 0;            // Arbeitsplätze im Haus (Laden, Büros)
    bool shop = false;       // Laden im Erdgeschoss
    bool supplied = false;   // Strom und Wasser
    uint8_t family = 0;      // Familiengröße beim Einzug: 0 klein (1-3), 1 Familien (2-5), 2 gemischt (1-4)
    std::array<float, kFactors> factors{};
    float happiness = 0.5f;
    float landValue = 0.5f; // Bodenwert 0..1 (Lage: Grün, Ruhe, Kultur, Anbindung)
    // Gründe (Text) je Wert, für den Tooltip im Hausfenster
    std::array<std::string, kFactors> reasons;
    float occupancy() const { return capacity > 0 ? static_cast<float>(residents) / static_cast<float>(capacity) : 0.0f; }
    int kids = 0;            // davon Kinder (brauchen Schulplätze)
    int seniors = 0;         // davon Senioren (brauchen Pflege)
};

// Meldung über einem Haus: "+4" eingezogen / "-3" ausgezogen
struct MoveEvent {
    glm::vec3 pos{0.0f};
    int delta = 0;
    float age = 0.0f;
};

// Bürger-Meldung als Sprechblase über einem Haus: Beschwerde, Ereignis oder Warnung der Stadt
enum class NoteKind : uint8_t { Complaint, Event, Warning };
enum class NoteTopic : uint8_t {
    Noise, Dirt, Power, Water, Jobs, School, Taxes, Garbage, Safety, Health, Transit, Nature, // Beschwerden
    Fire, Crime, Baby, MoveIn, Level, NewBuilding, Record,                                  // Ereignisse
    Money, Graves, Goods, Care, Seats                                                       // Warnungen
};
struct CitizenNote {
    glm::vec3 pos{0.0f};  // über dem Haus
    std::string text;
    NoteKind kind = NoteKind::Complaint;
    NoteTopic topic = NoteTopic::Noise;
    float age = 0.0f;     // Sekunden seit dem Entstehen
    float stamp = 0.0f;   // Spielzeit beim Entstehen (Verlauf)
};
constexpr float kNoteLife = 9.0f; // so lange steht eine Sprechblase (echte Sekunden)

class CityStats {
public:
    // dt = Spielzeit (Sekunden). Rechnet die Werte je Haus alle ~2 s neu; Zuzug, Wegzug, Geld jedes Bild.
    void update(float dt, const RoadNetwork& roads, const LotCollection& lots, const NatureCollection& nature,
                const Utilities& utilities, const Emergency& emergency, Traffic& traffic);
    // Kamera: Umzugswagen nur in der Nähe (sonst sofort)
    void setViewer(glm::vec3 eye) { m_eye = eye; }
    // Stadtteile: Regeln (Tempo 30, Rauchverbot ...) wirken auf die Werte
    void setDistricts(const Districts* districts) { m_districts = districts; }
    // Nachbarstädte und Handel (Trade.h): Waren, Pendler, Touristen
    void setTrade(Trade* trade) { m_trade = trade; }
    // Nahverkehr (Haltestellen/Bahnhöfe mit Linie): Punkt + Gehweite
    void setTransitSources(std::vector<std::pair<glm::vec2, float>> s) { m_transitSources = std::move(s); }
    // Stau-Karte: Punkte auf den Straßen mit Stau 0 (fließt) .. 1 (steht)
    void setJamPoints(const std::vector<std::pair<glm::vec2, float>>& p) {
        m_jamGrid.clear();
        for (const auto& [q, j] : p) {
            const int64_t k = (static_cast<int64_t>(std::floor(q.x / 6.0f)) << 32) ^ static_cast<uint32_t>(static_cast<int32_t>(std::floor(q.y / 6.0f)));
            auto it = m_jamGrid.find(k);
            m_jamGrid[k] = it == m_jamGrid.end() ? j : std::max(it->second, j);
        }
    }
    // Anteil der Leute, die Bus/Bahn statt Auto nehmen (aus dem Durchschnitt des Werts Nahverkehr)
    float transitShare() const;
    // Neue Stadt / geladen: Einwohner und Geld vergessen (danach evtl. restore)
    void clear();

    // Spielstand
    struct Saved {
        double money = 0.0;
        double earned = 0.0;
        std::map<uint64_t, float> residents; // (Grundstück << 32 | Haus) -> Einwohner
        bool fractions = false;              // alter Stand (Version 8): Werte sind Belegung 0..1
        bool sandbox = false;                // Sandkasten: unbegrenztes Geld, alles gratis
        bool hasBudget = false;              // Steuersätze und Kredite gespeichert
        std::array<float, 3> taxes{9.0f, 9.0f, 9.0f};
        std::vector<float> loans;            // je Kredit: Betrag, Rest, Rate pro Minute
        std::map<uint64_t, uint32_t> ages;   // Haus -> Kinder | Senioren << 16
        int graves = 0;                      // belegte Gräber
    };
    Saved save() const;
    void restore(const Saved& s);

    int population() const { return m_population; }
    int capacity() const { return m_capacity; }
    int freePlaces() const { return m_free; }
    int jobs() const { return m_jobs; }
    int workers() const { return m_workers; }      // Einwohner im Arbeitsalter, die arbeiten wollen
    int unemployed() const { return std::max(0, m_workers - m_jobs); }
    int movedIn() const { return m_movedInRecent; }   // in den letzten 5 Minuten
    int movedOut() const { return m_movedOutRecent; }
    float appeal() const { return m_appeal; }        // 0..1: wie gern Leute herziehen
    double money() const { return m_money; }
    double earned() const { return m_earned; }
    float incomePerMinute() const { return m_incomePerMin; }
    float happiness() const { return m_happiness; } // Durchschnitt je Einwohner
    // Durchschnitt eines Werts über alle Einwohner
    float average(Factor f) const { return m_average[static_cast<size_t>(f)]; }
    int shops() const { return m_shops; }

    const HouseStats* house(uint32_t lot, uint32_t house) const;
    const std::vector<HouseStats>& houses() const { return m_houses; }
    const std::vector<MoveEvent>& moveEvents() const { return m_events; }
    // Bürger-Meldungen: sichtbare Sprechblasen und Verlauf (neueste zuerst, höchstens 40)
    const std::vector<CitizenNote>& notes() const { return m_notes; }
    const std::vector<CitizenNote>& noteLog() const { return m_noteLog; }
    void pushNote(glm::vec3 pos, NoteKind kind, NoteTopic topic, std::string text);
    // Meldung über dem Haus, das am nächsten an p liegt (z. B. für Gebäude-Ereignisse)
    void pushNoteNear(glm::vec2 p, NoteKind kind, NoteTopic topic, std::string text);
    // Sprechblasen altern in echter Zeit (bleiben auch bei 3x lesbar)
    void ageNotes(float realDt);

    // Wahrscheinlichkeit (0..1), dass ein Haus beim automatischen Wachsen dran ist
    float growChance(uint32_t lot, uint32_t house) const;
    int maxFloors(uint32_t lot, uint32_t house) const; // Höhengrenze nach Bodenwert
    // Licht im Haus: Anteil bewohnter Zimmer in Zehnteln (0..10); -1 = kein Wohnhaus (Licht wie immer)
    int lightLevel(uint32_t lot, uint32_t house) const;
    // Ändert sich, wenn sich ein lightLevel ändert (Lichter neu hochladen)
    uint32_t lightVersion() const { return m_lightVersion; }
    // Wie lebhaft es vor einer Tür ist (0..1): Belegung und Laune des nächsten Hauses
    float activityAt(glm::vec2 p) const;

    // Karte um center berechnen (side x side Zellen à cell Meter; Wert 0..1, < 0 = keine Angabe)
    // Nur die Zeilen rowBegin..rowEnd (-1 = bis zum Ende), damit sich die Arbeit auf mehrere Bilder verteilen lässt
    void buildMap(StatMap map, glm::vec2 center, int side, float cell, std::vector<float>& out, glm::vec2& origin,
                  int rowBegin = 0, int rowEnd = -1) const;
    // Wert einer Karte an einer Stelle (für Tests/Tooltip)
    float mapValueAt(StatMap map, glm::vec2 p) const;
    uint32_t version() const { return m_version; } // ändert sich bei jeder Neuberechnung

    std::string report() const;
    // Test: Geld sofort gutschreiben
    void addMoney(double m) { m_money += m; }
    void setMoney(double m) { m_money = m; }

    // --- Haushalt: Steuersätze, laufender Unterhalt, Kredite ---
    enum class Tax : uint8_t { Residential, Commercial, Industrial };
    static constexpr float kDefaultTax = 9.0f; // Prozent
    float taxRate(Tax t) const { return m_taxes[static_cast<size_t>(t)]; }
    void setTaxRate(Tax t, float percent) { m_taxes[static_cast<size_t>(t)] = std::clamp(percent, 0.0f, 20.0f); }
    struct Loan {
        double amount = 0.0;    // aufgenommen
        double remaining = 0.0; // noch zurückzuzahlen (mit Zinsen)
        double perMinute = 0.0; // Rate
    };
    const std::vector<Loan>& loans() const { return m_loans; }
    // Kredit aufnehmen: zurück mit 10 % Zinsen in 60 Spielminuten; alle Raten zusammen nie mehr als ein Viertel der
    // Einnahmen (dann dauert es länger); höchstens 3 Kredite
    bool takeLoan(double amount);
    // Rest sofort zurückzahlen (wenn das Geld reicht)
    bool repayLoan(size_t index);
    static constexpr int kMaxLoans = 3;
    static constexpr double kLoanShare = 0.25;
    double loanScale() const { return m_loanScale; } // so viel der vollen Rate wird gerade gezahlt
    // Einnahmen und Ausgaben pro Spielminute
    struct BudgetLines {
        double residential = 0.0; // Steuern Einwohner
        double commercial = 0.0;  // Steuern Läden und Büros
        double industrial = 0.0;  // Steuern Industrie
        double services = 0.0;    // Unterhalt: Feuerwehr, Polizei, Krankenhaus, Schulen, Kultur ...
        double utilities = 0.0;   // Unterhalt: Kraftwerke, Wasser, Müll, Leitungen
        double roads = 0.0;       // Unterhalt: Straßen
        double loans = 0.0;       // Kreditraten
        double trade = 0.0;       // Handel: verkaufte Waren und Touristen
        double aid = 0.0;         // Starthilfe: Zuschuss zum Unterhalt
        double imports = 0.0;     // eingekaufte Waren (Nachbarstädte)
        double income() const { return residential + commercial + industrial + trade + aid; }
        double expenses() const { return services + utilities + roads + loans + imports; }
    };
    const BudgetLines& budget() const { return m_budget; }
    float expensePerMinute() const { return m_expensePerMin; }

    // --- Baukosten (siehe Budget.h) ---
    bool sandbox() const { return m_sandbox; }
    void setSandbox(bool on) { m_sandbox = on; }
    // Reicht das Geld für etwas mit dem Listenpreis cost? (Starthilfe eingerechnet; Sandkasten: immer)
    bool canAfford(double cost) const { return m_sandbox || cost <= 0.0 || m_money >= cost * buildPriceFactor() - 0.5; }
    // Starthilfe 0..1: volle Hilfe bis kHelpFull Einwohner, ab kHelpEnd keine mehr
    static constexpr float kHelpFull = 150.0f;
    static constexpr float kHelpEnd = 600.0f;
    float startHelp() const {
        return m_sandbox || !g_startHelp ? 0.0f
                                         : std::clamp((kHelpEnd - static_cast<float>(m_population)) / (kHelpEnd - kHelpFull), 0.0f, 1.0f);
    }
    double priceFactor() const { return 1.0 - 0.5 * startHelp(); } // Bauen bis zu 50 % günstiger
    static inline bool g_startHelp = true;                         // --nohelp: Test ohne Starthilfe
    // Bezahlen (cost > 0) bzw. Geld zurück (cost < 0); im Sandkasten nichts
    void spend(double cost);
    double spent() const { return m_spent; } // insgesamt fürs Bauen ausgegeben
    // Letzte Buchungen für die Anzeige unter der Stadtkasse ("−1.240 €"), verblassen nach ein paar Sekunden
    struct Charge {
        double amount = 0.0; // > 0 bezahlt, < 0 zurück
        float age = 0.0f;
    };
    const std::vector<Charge>& charges() const { return m_charges; }
    void ageCharges(float realDt); // jedes Bild mit echter Zeit (auch bei Pause)

    // --- Verlauf für das Statistik-Fenster: alle paar Spielsekunden ein Punkt; wird es zu viel, halbiert sich die
    // Auflösung (immer die ganze Spielzeit sichtbar) ---
    struct HistoryPoint {
        float time = 0.0f;  // Spielzeit in Sekunden
        float population = 0.0f;
        float money = 0.0f;
        float happiness = 0.0f; // 0..1
        float jobs = 0.0f;
        float workers = 0.0f;
        float income = 0.0f;    // € pro Minute (Steuern)
        float expenses = 0.0f;  // € pro Minute (Unterhalt, Zinsen)
    };
    const std::vector<HistoryPoint>& history() const { return m_history; }
    float clock() const { return m_clock; }
    // Nachfrage nach Zonen (W/G/I), -1..1: wo als Nächstes von selbst gebaut wird
    const std::array<float, 3>& zoneDemand() const { return m_demand; }
    float goodsSupply() const { return m_goods; }
    int industryJobs() const { return m_industryJobs; }
    int deliveriesDone() const { return m_deliveriesDone; }
    // Alter: Kinder / Senioren in der Stadt, Plätze in Schulen, Pflege (Pflegeheim, Krankenhaus) und auf Friedhöfen
    struct AgeInfo {
        int kids = 0, adults = 0, seniors = 0;
        int schoolSeats = 0, careSeats = 0, graves = 0, gravesUsed = 0;
        int births = 0, deaths = 0; // seit Spielbeginn bzw. Laden
    };
    const AgeInfo& ages() const { return m_ageInfo; }
    // Test: Zuzug f-mal so schnell
    void setMoveRate(float f) { m_moveRate = f; }
    // Wetter: Zuschlag auf die Zufriedenheit (schön = etwas besser, Sturm = schlechter)
    void setWeatherMood(float m) { m_weatherMood = m; }

private:
    struct Source {
        glm::vec2 p{0.0f};
        float radius = 0.0f;
        float weight = 1.0f;
    };
    // Punkte mit Gewicht, nach 16-m-Zellen sortiert (schnelle Umkreis-Suche)
    struct PointGrid {
        static constexpr float kCell = 16.0f;
        std::unordered_map<int64_t, std::vector<Source>> cells;
        void clear() { cells.clear(); }
        void add(const Source& s);
        // Summe weight * (1 - d / radius) über alle Punkte im Umkreis maxR
        float sum(glm::vec2 p, float maxR) const;
        // Anzahl Punkte bis r
        int count(glm::vec2 p, float r) const;
    };
    struct Incident {
        glm::vec2 p{0.0f};
        int factor = 0; // Factor
        float age = 0.0f;
    };
    // Umzug mit Wagen
    struct Move {
        uint64_t house = 0;
        int delta = 0;          // + Einzug, - Auszug
        uint32_t vehicle = 0;
        int state = 0;          // 0 fährt hin, 1 lädt, 2 fährt weg, 3 fertig
        float timer = 0.0f;
        glm::vec2 stop{0.0f};
    };

    // Werte an einer Stelle (ohne Versorgung/Müll des Hauses: die setzt recompute)
    void spatial(glm::vec2 p, std::array<float, kFactors>& f, std::array<std::string, kFactors>* why) const;
    void rebuildSources(const RoadNetwork& roads, const LotCollection& lots, const NatureCollection& nature,
                        const Utilities& utilities);
    void recompute(const LotCollection& lots, const Utilities& utilities);
    void migrate(float dt, Traffic& traffic);
    void startMove(HouseStats& h, int delta, Traffic& traffic);
    void applyMove(uint64_t house, int delta);
    static float combine(const std::array<float, kFactors>& f);
    static uint64_t key(uint32_t lot, uint32_t house) { return (static_cast<uint64_t>(lot) << 32) | house; }
    const HouseStats* nearestHouse(glm::vec2 p, float maxDist) const;
    float rndf();

    // Quellen
    std::vector<Source> m_civic[9]; // je Art: 0 Polizei, 1 Feuerwehr, 2 Krankenhaus, 3 Schule, 4 Bibliothek, 5 Kirche, 6 Museum, 7 Rathaus, 8 Denkmal/Brunnen/Stadtplatz (Gewicht)
    std::vector<Source> m_wasteDepots;
    PointGrid m_green;   // Bäume, Gärten, Höfe
    PointGrid m_leisure; // Anbauten, Plätze
    PointGrid m_noise;   // Straßen (Punkte entlang), Kraftwerke
    PointGrid m_dirt;    // Müllberge, Kraftwerk, Müllhof
    PointGrid m_work;    // Arbeitsplätze (Gewicht = Anzahl)
    int m_civicJobs = 0; // Arbeitsplätze in öffentlichen Gebäuden und Werken
    // Industrie (Fabriken, Lager aus Industriegebieten) und Waren für die Läden
    struct IndustryLot {
        uint32_t lot = 0;
        glm::vec2 center{0.0f};
        int level = 1;
        bool factory = true;
    };
    std::vector<IndustryLot> m_industryLots;
    std::map<uint32_t, uint8_t> m_commerceTypes; // Gewerbe-Grundstück -> CivicType (Hotels für Touristen)
    int m_commuteIn = 0;
    std::vector<IndustryLot> m_commerceLots; // Gewerbebauten (factory = Büro/Hotel: ohne Waren)
    int m_industryJobs = 0;
    struct Delivery {
        uint32_t vehicle = 0;
        int state = 0; // 0 fährt zum Laden, 1 lädt ab, 2 fährt weg, 3 fertig
        float timer = 0.0f;
    };
    std::vector<Delivery> m_deliveries;
    float m_deliveryTimer = 0.0f;
    float m_goods = 0.35f;        // Läden mit Waren versorgt 0..1 (ohne Industrie: teure Einfuhr)
    int m_deliveriesDone = 0;
    uint32_t m_deliverySeed = 0x9E3779B9u;
    std::array<float, 3> m_demand{}; // Nachfrage Wohnen / Gewerbe / Industrie (-1..1)
    void deliverGoods(float dt, Traffic& traffic);
    // Alter: Altersgruppen je Haus (Kinder | Senioren << 16), Älterwerden, Geburten, Sterbefälle
    std::map<uint64_t, uint32_t> m_ages;
    AgeInfo m_ageInfo;
    float m_ageTimer = 0.0f;
    uint32_t m_ageSeed = 0x2545F491u;
    float ageRandom();
    void ageMove(HouseStats& h, int delta); // Einzug (+) / Auszug (-): Altersgruppen anpassen
    void ageTick(float dt);
    std::vector<Incident> m_incidents;
    std::map<uint32_t, bool> m_seenEvents;

    std::vector<HouseStats> m_houses;
    std::map<uint64_t, size_t> m_index;
    std::unordered_map<int64_t, std::vector<uint32_t>> m_houseGrid; // 24-m-Zellen -> Index in m_houses
    std::map<uint64_t, int> m_residents; // bleibt über Neuberechnungen
    std::map<uint64_t, float> m_restoreFraction; // alter Spielstand: Belegung, wird beim ersten Rechnen umgesetzt
    bool m_haveResidents = false;        // false: erste Berechnung füllt Häuser passend zur Zufriedenheit
    std::map<uint64_t, int> m_lightLevels;
    std::vector<Move> m_moves;
    std::vector<MoveEvent> m_events;
    std::vector<CitizenNote> m_notes;
    std::vector<CitizenNote> m_noteLog;
    float m_noteTimer = 8.0f;
    float m_warnTimer = 20.0f;
    uint32_t m_noteSeed = 0x51ed27u;
    std::array<float, 32> m_topicLast{};   // wann zuletzt je Thema (nicht zu oft dasselbe)
    int m_recordPop = -1; // -1: beim ersten Zählen setzen (geladene Stadt meldet keinen alten Rekord)
    glm::vec2 m_cemeteryPos{0.0f};
    bool m_hasCemetery = false;
    void updateNotes(float dt);
    std::vector<std::pair<float, int>> m_recent; // (Zeitpunkt, +/-Einwohner) der letzten 5 Minuten

    double m_money = 0.0;
    double m_spent = 0.0;
    bool m_sandbox = false;
    std::vector<Charge> m_charges;
    std::vector<HistoryPoint> m_history;
    float m_historyStep = 10.0f; // Spielsekunden zwischen zwei Punkten
    float m_historyNext = 0.0f;
    double m_earned = 0.0;
    float m_incomePerMin = 0.0f;
    float m_expensePerMin = 0.0f;
    std::array<float, 3> m_taxes{kDefaultTax, kDefaultTax, kDefaultTax};
    std::vector<Loan> m_loans;
    double m_loanScale = 1.0;
    BudgetLines m_budget;
    double m_upkeepServices = 0.0; // pro Minute, aus rebuildSources
    double m_upkeepUtilities = 0.0;
    double m_upkeepRoads = 0.0;
    int m_population = 0;
    int m_capacity = 0;
    int m_free = 0;
    int m_jobs = 0;
    int m_workers = 0;
    int m_shops = 0;
    int m_movedInRecent = 0;
    int m_movedOutRecent = 0;
    float m_appeal = 0.0f;
    float m_happiness = 0.5f;
    float m_employment = 1.0f;   // Anteil der Arbeitswilligen mit Arbeit
    std::array<float, kFactors> m_average{};
    std::vector<std::pair<glm::vec2, float>> m_transitSources;
    std::unordered_map<int64_t, float> m_jamGrid; // Stau je 6-m-Zelle
    float m_timer = 1e9f;
    float m_clock = 0.0f;
    float m_arrivals = 0.0f;     // angesammelter Zuzug (Familien)
    float m_moveRate = 1.0f;
    float m_weatherMood = 0.0f;
    glm::vec3 m_eye{0.0f, 1e6f, 0.0f};
    const Districts* m_districts = nullptr;
    Trade* m_trade = nullptr;
    std::vector<Delivery> m_tradeTrips; // Pendlerautos und Handels-Lkw
    float m_tradeTimer = 5.0f;
    void tradeTraffic(float dt, Traffic& traffic);
    uint32_t m_random = 0x1234567u;
    uint32_t m_sourceSig = 0xFFFFFFFFu;
    uint32_t m_version = 1;
    uint32_t m_lightVersion = 1;
};

} // namespace tt
