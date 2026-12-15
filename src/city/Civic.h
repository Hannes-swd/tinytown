#pragma once

#include "assets/Kit.h"
#include "city/GardenAddons.h"
#include "city/HouseBuilder.h"
#include "city/HouseLayout.h"
#include "geometry/Mesh.h"

#include <cstdint>
#include <vector>

namespace tt {

// Öffentliche Gebäude (Spezialgebäude): der Spieler zeichnet eine Fläche, das Hauptgebäude wächst mit
// ihr. Was übrig bleibt, wird zu Hof-Bauplätzen mit eigenen Anbauten (Übungsplatz, Landeplatz ...).
// Jedes Gebäude hat drei Ausbaustufen und richtet sich nach dem Stadt-Stil (Fassaden, Farben, Dächer).
enum class CivicType : uint8_t {
    None,
    FireStation, // Feuerwehr: Fahrzeughalle mit Toren, Wache, Schlauchturm
    Hospital,    // Krankenhaus: Bettenhaus, Flügel, Vordach, rotes Kreuz, Landeplatz auf dem Dach
    School,      // Schule: lange Klassentrakte, Uhrtürmchen
    Police,      // Polizei: Revier mit blauem Band und Blaulicht, Garagen
    TownHall,    // Rathaus: symmetrisch, Uhrturm, Säulenvorbau, Fahnen
    Church,      // Kirche: Schiff, Turm mit Spitze, Querschiff, Apsis
    Library,     // Bibliothek: klassischer Bau mit Säulen
    Museum,      // Museum: hohe Säle, Säulenfront, Kuppel
    // Versorgung (Strom, Wasser, Müll): Gebäude füllt die ganze Fläche, keine Hof-Plätze
    PowerCoal,   // Heizkraftwerk: Kesselhaus, Schornsteine, Kohlenhalde, Kühlturm, Umspannwerk
    PowerWind,   // Windpark: Windräder im Raster (mehr Fläche = mehr Windräder)
    PowerSolar,  // Solarpark: Reihen von Solarmodulen (mehr Fläche = mehr Module)
    WaterWorks,  // Wasserwerk: Pumpenhaus, Filterbecken, Wasserturm
    WasteDepot,  // Müllhof: Halle, Container, Müllwagen; Verbrennung mit Schornstein
    // Parks und Plätze: füllen die ganze Fläche, kein Gebäude (brennen nicht, brauchen keine Versorgung)
    Park,        // Park: verschneite Wiese, Wege, Bäume, Bänke, zugefrorener Teich
    Square,      // Stadtplatz: Pflaster, Laternen, Bänke, Marktstände
    Fountain,    // Brunnenplatz: großer (zugefrorener) Zierbrunnen
    Monument,    // Denkmal: Statue auf Sockel, Beete
    // Nahverkehr: füllt die ganze Fläche (Halle + Abstellplatz); größere Fläche = mehr Busse
    BusDepot,    // Busbahnhof: Wagenhalle, Bussteige mit Dach, abgestellte Linienbusse
    // Industrie (entsteht von selbst in Industriegebieten): füllt die ganze Fläche
    Factory,     // Fabrik: Halle mit Sheddach, Schornstein, Laderampen
    Warehouse,   // Lager: große flache Halle, Rolltore, Lkw an der Rampe
    // Alter (Pflege und Friedhof)
    NursingHome, // Pflegeheim: Wohnflügel mit Balkonen, Garten mit Bänken
    Cemetery,    // Friedhof: Mauer, Kapelle, Gräberreihen, Bäume
    // Nahverkehr (Schiene)
    TramDepot,   // Straßenbahn-Betriebshof: Wagenhalle mit Gleisen, abgestellte Bahnen
    TrainStation, // Bahnhof: Empfangsgebäude, Bahnsteig mit Dach am Gleis
    // Weitere Industrie (Industriegebiete, wächst in 3 Stufen)
    TankFarm,    // Silos und Tanks, ab Stufe 3 Kühlhaus
    Sawmill,     // Sägewerk: Holzstapel, Sägehalle, Kran
    Brickworks,  // Ziegelei: Ringofen, hoher Schornstein, Ziegelstapel
    // Gewerbe (Gewerbegebiete, wächst in 3 Stufen)
    ShopRow,     // Ladenzeile mit Markisen und Café
    Supermarket, // Supermarkt mit Parkplatz, ab Stufe 2 Tankstelle
    Office,      // Bürohaus mit Glasfront
    Hotel,       // Hotel mit Vordach und Leuchtschrift
    Mall,        // Autohaus (1), Autohaus + Läden (2), Einkaufszentrum (3)
    Count
};
constexpr int kCivicTypes = static_cast<int>(CivicType::Count) - 1; // ohne None
constexpr int kCivicMaxLevel = 3;

// Was ein Versorgungsgebäude liefert
enum class UtilityService : uint8_t { None, Power, Water, Waste };
UtilityService utilityOf(CivicType type);
// Park, Stadtplatz, Brunnen, Denkmal
inline bool isPark(CivicType type) { return type >= CivicType::Park && type <= CivicType::Monument; }
// Busbahnhof (Depot der Linienbusse)
inline bool isTransitDepot(CivicType type) { return type == CivicType::BusDepot || type == CivicType::TramDepot; }
inline bool isTrainStation(CivicType type) { return type == CivicType::TrainStation; }
// Industrie: entsteht nur in Industriegebieten (nicht im Werkzeug "Öffentlich")
inline bool isIndustry(CivicType type) {
    return type == CivicType::Factory || type == CivicType::Warehouse || (type >= CivicType::TankFarm && type <= CivicType::Brickworks);
}
// Gewerbe: entsteht nur in Gewerbegebieten
inline bool isCommerce(CivicType type) { return type >= CivicType::ShopRow && type <= CivicType::Mall; }
// Füllt die ganze Fläche (kein Hof): Werke, Parks, Depots, Industrie, Friedhof
inline bool fillsLot(CivicType type) {
    return isPark(type) || isTransitDepot(type) || isIndustry(type) || isCommerce(type) || type == CivicType::Cemetery || isTrainStation(type);
}
// Leistung eines Versorgungsgebäudes: Strom/Wasser = Haushalte (Bedarfseinheiten), Müll = Müllwagen.
// layout = Aufteilung der Fläche (Windräder und Solarmodule richten sich nach der Fläche)
int civicCapacity(CivicType type, int level, const LotLayout& layout);

struct CivicInfo {
    const char* name;
    const char* levels[kCivicMaxLevel]; // was jede Stufe ausmacht
    glm::vec3 color;                    // Knopf/Markierung
};
const CivicInfo& civicInfo(CivicType type);
inline uint32_t civicBit(CivicType type) { return static_cast<uint32_t>(1u << static_cast<unsigned>(type)); }

// Aufteilung einer Fläche: layout.houses[0] = Grundriss des Hauptgebäudes (Vorderseite zur Straße),
// layout.gardenSlots = Hof-Bauplätze. base liefert die Ausrichtung (Straßenseite).
LotLayout layoutCivic(const Polyline& outline, const LotLayout& base, CivicType type, int level, uint32_t seed);

// Baut das Gebäude auf den Grundriss main (Körper in body, Kit-Teile in pieces, Lampen in lights)
void buildCivic(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, const LotLayout::House& main,
                CivicType type, int level, int cityStyle, float baseY, uint32_t seed, std::vector<AddonLight>& lights);

} // namespace tt
