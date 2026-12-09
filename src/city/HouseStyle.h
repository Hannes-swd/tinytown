#pragma once

#include "city/HouseLayout.h"
#include "render/Materials.h"

#include <glm/glm.hpp>

#include <array>
#include <string>
#include <vector>

namespace tt {

// ---------------------------------------------------------------------------
// Rollen: jede Fläche eines Hauses hat eine Rolle, die Farbe kommt aus der Palette.
// Die Namen entsprechen den Materialnamen im Blender-Kit.
// ---------------------------------------------------------------------------
enum class Role : uint8_t {
    Wall, Plinth, Frame, Glass, Shutter, Door, Accent, Metal, Roof, Chimney,
    Box, Plant, Blossom, Awning, Awning2, Sign, Timber, Quoin,
    Trunk, Leaf, Leaf2, Ivy, Ivy2, Lamp,
    Snow, Ice,
    Paint, Tyre, TailLight, // Fahrzeuge: Lack, Reifen, Rücklicht
    Count
};
constexpr int kRoleCount = static_cast<int>(Role::Count);
// Farbtabelle auf der Grafikkarte: 128 Paletten mit je 32 Plätzen (muss zu scene.vert passen)
constexpr int kRoleStride = 32;
// Rollen mit Laub-/Nadel-Oberfläche (weiches, durchscheinendes Licht im Shader)
bool isFoliageRole(Role role);
constexpr int kMaxPalettes = 128;
static_assert(kRoleCount <= kRoleStride, "zu viele Rollen für die Farbtabelle");

const char* roleName(Role role);
Role roleFromName(const std::string& name); // unbekannt -> Wall

// Farbvariante: eine Farbe und ein Oberflächen-Material pro Rolle (Farben linear, für den Shader)
struct Palette {
    std::string name;
    std::string family; // z. B. "Backstein", "Putz", "Alpen"
    std::array<glm::vec3, kRoleCount> colors{};
    std::array<Material, kRoleCount> materials{};
    // Rollen, die nur drinnen vorkommen (Pflanzen im Wintergarten ...): kein Schnee im Shader
    std::array<bool, kRoleCount> indoor{};

    glm::vec3 color(Role role) const { return colors[static_cast<size_t>(role)]; }
    Material material(Role role) const { return materials[static_cast<size_t>(role)]; }
    // Farbe als "#rrggbb" (sRGB, wie in Bildprogrammen) setzen
    Palette& set(Role role, const char* hex);
    // Oberfläche einer Rolle setzen (z. B. Wand = Ziegel oder Putz)
    Palette& inside(Role role) {
        indoor[static_cast<size_t>(role)] = true;
        return *this;
    }
    Palette& surface(Role role, Material m) {
        materials[static_cast<size_t>(role)] = m;
        return *this;
    }
};

enum class RoofKind {
    GableEaves, // Satteldach, First entlang der längeren Seite (Traufe vorne)
    GableFront, // Satteldach, Giebel zur Straße (Reihenhäuser)
    Hip,        // Walmdach: vier Dachflächen
    Mansard,    // Mansarddach: steiler unterer Teil, flacher oberer Teil
    Flat,       // Flachdach mit Attika (Wohnblöcke)
};

// ---------------------------------------------------------------------------
// Stil-Satz: WELCHE Bauteile und Regeln ein Haus benutzt (nicht die Farben).
// Alles hier ist bewusst einfach änderbar: für Upgrades und später den Haus-Editor.
// ---------------------------------------------------------------------------
struct HouseStyle {
    std::string name;

    // Geschosse
    float floorHeight = 3.0f;
    float shopFloorHeight = 3.6f; // Erdgeschoss mit Laden
    float plinthHeight = 0.55f;   // Sockel
    bool cornices = true;         // Gesims zwischen den Geschossen

    // Fenster
    std::string windowPiece = "window_tall";
    float windowSpacing = 2.6f;   // Ziel-Abstand zwischen Fenstern
    float windowMargin = 1.4f;    // Abstand zur Hausecke (Fenstermitte)
    float sillHeight = 0.9f;      // Brüstungshöhe über Geschossboden
    std::string shutterPiece = "shutters_tall"; // leer = keine Läden
    float shutterChance = 1.0f;   // Anteil Fenster mit Läden
    std::string flowerBoxPiece = "flowerbox";   // leer = keine Blumenkästen
    float flowerBoxChance = 0.5f;

    // Eingang und Läden
    std::string doorPiece = "door_main";
    std::string shopfrontPiece = "shopfront";
    std::string awningPiece = "awning";
    float shopfrontSpacing = 3.4f;

    // Dach: jedes Haus wählt zufällig eine der erlaubten Formen
    std::vector<RoofKind> roofs = {RoofKind::GableEaves};
    float roofPitchDeg = 42.0f;
    float roofOverhang = 0.35f;
    float roofThickness = 0.18f;
    std::string chimneyPiece = "chimney"; // leer = kein Schornstein

    // --- Fassaden-Baukasten: Wahrscheinlichkeiten je Haus (0 = nie, 1 = immer) ---
    float floorHeightJitter = 0.08f;   // Geschosshöhen schwanken um bis zu ±8 %
    std::string archWindowPiece = "window_arch";
    float archedGroundChance = 0.3f;   // Rundbogenfenster im Erdgeschoss
    float smallTopFloorChance = 0.4f;  // oberstes Geschoss mit kleinen Fenstern (ab 3 Geschossen)
    float pairedWindowsChance = 0.25f; // Fenster in Zweiergruppen
    std::string balconyPiece = "balcony";
    float balconyChance = 0.3f;        // Balkone vorne in den Obergeschossen
    float bayChance = 0.2f;            // Erker über mehrere Geschosse (ab 3 Geschossen)
    float dormerChance = 0.5f;         // Gauben auf geneigten Dächern
    float towerChance = 0.0f;          // Eckturm an einer freien vorderen Ecke
    float timberChance = 0.0f;         // Fachwerk in den Obergeschossen
    float quoinChance = 0.3f;          // Eckquader an den Hausecken
    float steppedGableChance = 0.0f;   // Treppengiebel (nur bei Giebel zur Straße)
    float ivyChance = 0.2f;            // Efeu wächst an einer freien Fassade hoch

    // --- Flachdach-Ausstattung (verschneit) ---
    float rooftopChance = 0.0f;        // Lüftungskästen, Treppenhaus-Aufbau, Oberlichter, Rohre
    float waterTowerChance = 0.0f;     // Holz-Wassertank auf Stelzen (New York)
    float waterTankChance = 0.0f;      // kleine runde Wassertanks (dichte Altstadt)
};

// Natur-Farbvarianten (Familie "Natur") für Bäume und Büsche
int pickNaturePalette(uint32_t random);
// Garten-Farbvarianten für Anbauten: 0 rot, 1 blau, 2 grün, 3 gelb, 4 Kupferdach, 5 weiß
int gardenPalette(int variant);

// Wie ein Gebäudetyp in der Stadt aussieht: Stil-Satz und erlaubte Farbfamilien
struct TypeLook {
    BuildingType type;
    std::string style;
    std::vector<std::string> families;
    bool colorPerUnit = false; // true: jedes Haus eigene Farbe (Reihenhäuser), sonst eine pro Grundstück
    int extraFloors = 0;       // diese Stadt baut höher (oder niedriger) als der Haus-Algorithmus
};

// Stadt-Stil: wie eine ganze Stadt aussieht (für jeden Gebäudetyp Stil-Satz und Farbfamilien).
// Das erste Grundstück einer Gegend sucht sich einen aus, neue Grundstücke in der Nähe
// übernehmen ihn; wo Städte zusammenwachsen, mischen sich die Stile.
struct CityStyle {
    std::string name;
    std::vector<TypeLook> looks;
    bool dense = false; // dichte Altstadt: viele kleine Häuser mit Gassen (LayoutMode::Dense)
    bool perimeter = false; // Blockrand: Häuser umlaufend entlang der Straßen (LayoutMode::Perimeter)
};
// Haus-Algorithmus passend zum Stadt-Stil
LayoutMode layoutModeFor(int cityStyle);

const std::vector<HouseStyle>& builtinStyles();
const std::vector<Palette>& builtinPalettes();
const std::vector<TypeLook>& builtinTypeLooks();
const std::vector<CityStyle>& builtinCityStyles();
const HouseStyle* findStyle(const std::string& name);
int findPaletteIndex(const std::string& name); // -1 wenn unbekannt
const TypeLook& lookFor(BuildingType type);
const TypeLook& lookFor(BuildingType type, int cityStyle);
// Palette aus einer Familie per Zufallszahl wählen (Index in builtinPalettes)
int pickPalette(const std::vector<std::string>& families, uint32_t random);

} // namespace tt
