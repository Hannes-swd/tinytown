#pragma once

#include "assets/Kit.h"
#include "city/HouseBuilder.h"
#include "city/HouseLayout.h"
#include "geometry/Mesh.h"
#include "render/RenderTypes.h"

#include <cstdint>
#include <vector>

namespace tt {

// Anbauten im Garten: Ist der Garten groß genug, kann der Spieler dort etwas hinzubauen.
// Jeder Anbau hat drei Ausbaustufen.
enum class AddonKind : uint8_t {
    Playground,   // Spielplatz
    Football,     // Bolzplatz / Fußballplatz
    WinterGarden, // Wintergarten (Glashaus)
    IceRink,      // Eisbahn
    SnowFun,      // Schneemann, Rodelhügel, Iglu
    Vegetable,    // Gemüsegarten mit Gewächshaus
    Pavilion,     // Pavillon mit Brunnen
    Market,       // Tannenbaum und Weihnachtsbuden
    // Höfe öffentlicher Gebäude (nur dort wählbar)
    FireTraining,  // Feuerwehr: Übungsplatz mit Übungsturm
    FireYard,      // Feuerwehr: Fahrzeughof mit Löschfahrzeugen
    Helipad,       // Krankenhaus: Hubschrauberlandeplatz
    ClinicPark,    // Krankenhaus: Klinikpark mit Krankenwagen-Vorfahrt
    Schoolyard,    // Schule: Pausenhof
    SportsTrack,   // Schule: Sportplatz mit Laufbahn
    PoliceParking, // Polizei: Parkplatz mit Streifenwagen
    Kennel,        // Polizei: Hundestaffel
    TownSquare,    // Rathaus: Rathausplatz
    Cemetery,      // Kirche: Friedhof
    ReadingGarden, // Bibliothek: Lesegarten
    Sculptures,    // Museum: Skulpturengarten
    Count
};
constexpr int kAddonKinds = static_cast<int>(AddonKind::Count);
constexpr int kAddonMaxLevel = 3;

// Zu welchen Häusern ein Anbau passt ("ins Level passen")
enum AddonTier : uint8_t { TierSmall = 1, TierFine = 2, TierBig = 4 };
uint8_t addonTierFor(BuildingType type);

struct AddonInfo {
    const char* name;
    const char* levels[kAddonMaxLevel]; // was jede Stufe dazubringt
    float minLong;  // Mindestmaße des Bauplatzes (Meter)
    float minShort;
    uint8_t tiers;  // passt zu diesen Häusern
    uint16_t civic = 0; // passt zu diesen öffentlichen Gebäuden (Bit = CivicType)
};
const AddonInfo& addonInfo(AddonKind kind);

// Bis zu drei zufällige Anbauten, die auf den Platz passen und zum Haus passen (fest je seed)
std::vector<AddonKind> addonChoices(const LotLayout::GardenSlot& slot, uint8_t tier, uint32_t seed);
// Hof eines öffentlichen Gebäudes: alle Anbauten dieses Gebäudetyps, die auf den Platz passen
enum class CivicType : uint8_t;
std::vector<AddonKind> civicAddonChoices(const LotLayout::GardenSlot& slot, CivicType civic);

// Licht eines Anbaus (Flutlicht, Lichterkette, Lampe) – leuchtet nachts
struct AddonLight {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};
    float radius = 8.0f;
    float intensity = 10.0f;
    float glowSize = 1.5f; // Größe des Leuchtsterns
};

// Baut den Anbau in Stufe level (1..3) auf den Bauplatz
void buildAddon(MeshData& mesh, std::vector<PiecePlacement>& pieces, const Kit* kit,
                const LotLayout::GardenSlot& slot, AddonKind kind, int level, float baseY, uint32_t seed,
                std::vector<AddonLight>& lights);

} // namespace tt
