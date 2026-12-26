#pragma once

#include "city/Civic.h"
#include "city/HouseLayout.h"
#include "city/RoadNetwork.h"

#include <glm/glm.hpp>

#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace tt {

class LotCollection;
class NatureCollection;

// ===========================================================================
// Baukosten. Alles, was der Spieler baut, hat einen Wert (Preisliste unten). Nach jeder Eingabe des Spielers
// wird der Wert der ganzen Stadt neu bestimmt und der Unterschied bezahlt:
//   - mehr wert  -> der Unterschied wird abgebucht
//   - weniger    -> Abriss: die Hälfte kommt zurück, abzüglich einer kleinen Abrissgebühr
// Was die Stadt selbst tut (Häuser wachsen, Brände), kostet nichts (wird zwischen den Eingaben übernommen).
// Gelände und Flüsse haben keinen bleibenden Wert: sie kosten je Aktion (extra).
// Dazu laufender Unterhalt (CityStats: Haushalt), Anteile unten.
// ===========================================================================

constexpr double kStartBudget = 50000.0;
constexpr double kDemolishFee = 100.0;   // Bagger je Abriss
constexpr double kRefundShare = 0.5;     // so viel vom Wert gibt es beim Abriss zurück
// Starthilfe: kleine Städte bauen günstiger (Faktor auf alle Baupreise, main setzt ihn je Bild aus CityStats).
// Die Preisfunktionen unten liefern immer den vollen Preis; bezahlt und angezeigt wird Preis * buildPriceFactor().
double buildPriceFactor();
void setBuildPriceFactor(double factor);
// Laufender Unterhalt pro Spielminute (Anteil am Baupreis)
constexpr double kCivicUpkeep = 0.0035; // öffentliche Gebäude und Werke
constexpr double kRoadUpkeep = 0.0015;  // Straßen
constexpr double kLineUpkeep = 0.003;   // Strom- und Wasserleitungen

// Preise
// lanes = Fahrstreifen je Fahrbahnhälfte (Einbahnstraße: alle Spuren / 2)
double roadPricePerMeter(RoadType type, double lanes, bool sidewalk);
double roadPricePerMeter(const RoadNetwork::Edge& e); // ohne Leitungen
double utilityPricePerMeter(uint8_t bits);           // RoadNetwork::kUtilityPower / kUtilityWater
double housePricePerSquareMeter(BuildingType type);  // je m² Geschossfläche
double civicPrice(CivicType type, int level, float area); // Gebäude bis zu dieser Stufe zusammen
double lotPrice(float area, bool plaza);             // Grundstück (ohne Häuser)
double naturePrice(const std::string& piece);
double addonPrice(int level);
constexpr double kWindowPrice = 40.0;
constexpr double kDecoPrice = 8.0;
constexpr double kRoofItemPrice = 150.0;
constexpr double kRoofStylePrice = 300.0;
double terrainPrice(float brushRadius);              // Heben/Senken: ein Klick
double fillPrice(float brushRadius);                 // Fluss auffüllen: ein Pinselstrich
double riverPrice(float length, float halfWidth);

// Wert je Teil der Stadt: Straßenstück, Grundstück (Fläche, Anbauten, Fenster/Deko/Dach, öffentliches Gebäude),
// Haus, alle Bäume zusammen
enum class PartKind : uint64_t { Nature = 0, Road = 1, Lot = 2, House = 3 };
inline uint64_t partKey(PartKind kind, uint32_t id, uint32_t sub = 0) {
    return (static_cast<uint64_t>(kind) << 60) | (static_cast<uint64_t>(id) << 24) | (sub & 0xFFFFFFu);
}
using PartValues = std::unordered_map<uint64_t, double>;
void cityValues(const RoadNetwork& roads, const LotCollection& lots, const NatureCollection& nature, PartValues& out);
// Wert der ganzen Stadt (alles Gebaute)
double cityValue(const RoadNetwork& roads, const LotCollection& lots, const NatureCollection& nature);

// Was der Spieler je Teil wirklich bezahlt hat. Abriss gibt nur die Hälfte vom Bezahlten zurück:
// von selbst Gewachsenes (Geschosse, Ausbau, Wiederaufbau nach Brand) fällt zuerst weg und bringt nichts.
class BuildLedger {
public:
    // Neu anfangen: assumePaid = alles Vorhandene gilt als bezahlt (Start, alte Spielstände)
    void reset(const PartValues& values, bool assumePaid);
    // Änderungen der Stadt von selbst (Wachsen, Brand): nichts bezahlen, Bezahltes höchstens so viel wie der Wert
    void absorb(const PartValues& values);
    // Änderungen durch den Spieler: Rückgabe = Kosten (> 0 bezahlen, < 0 Geld zurück; Abriss inkl. Bagger)
    // factor = Preisnachlass (buildPriceFactor); bezahlt gilt nur, was wirklich gezahlt wurde
    double settle(const PartValues& values, double& refund, double factor = 1.0);
    const std::map<uint64_t, double>& paid() const { return m_paid; }
    void setPaid(std::map<uint64_t, double> paid) { m_paid = std::move(paid); }
    double paidTotal() const;

private:
    PartValues m_values;
    std::map<uint64_t, double> m_paid;
};

// Grobe Schätzung für ein neues Grundstück (vor dem Bauen): Fläche + die Häuser, die darauf entstehen
double estimateLot(const std::vector<glm::vec2>& corners, CivicType civic);
// Zone (Wohnen/Gewerbe/Industrie): nur die Fläche, die Häuser kommen später von selbst
double estimateZonedLot(const std::vector<glm::vec2>& corners);

// "12.340 €"
std::string euro(double v);

} // namespace tt
