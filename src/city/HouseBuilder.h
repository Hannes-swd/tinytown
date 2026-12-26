#pragma once

#include "assets/Kit.h"
#include "city/HouseStyle.h"
#include "geometry/Mesh.h"

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <vector>

namespace tt {

// Fassaden eines Hauses im lokalen Rahmen
enum class Facade : int { Front = 0, Back = 1, Left = 2, Right = 3 };

// Anderer Teil desselben Hauses, der sich mit diesem überschneidet (freier Block): wo er steht,
// keine Fenster, Türen, Efeu, Eiszapfen – bis zu seiner Oberkante.
struct Occluder {
    std::vector<glm::vec2> outline;      // Grundriss (Welt x/z) samt Dachüberstand
    std::function<float(glm::vec2)> top; // Oberkante (Welt y) über diesem Punkt
};

// --- Fassade bearbeiten: Fenster und Türen des Spielers ----------------------------------
enum class OpeningKind : uint8_t { Tall = 0, Small = 1, Arch = 2, Door = 3 };
// Fenster oder Tür an einer Hauswand. Lage in Weltkoordinaten (Häuser bewegen sich nicht),
// Höhe über dem Hausboden.
struct FacadeWindow {
    glm::vec2 pos{0.0f};           // Mitte der Unterkante, auf der Wandlinie (Welt x/z)
    glm::vec2 normal{0.0f, -1.0f}; // aus der Wand heraus (Welt x/z, Einheitsvektor)
    float y = 0.0f;                // Unterkante über dem Hausboden
    OpeningKind kind = OpeningKind::Tall;
    glm::vec2 scale{1.0f};         // Breite, Höhe (1 = normale Größe)
    bool shutters = false;
    bool flowerbox = false;
    bool balcony = false;
};
// Deko des Spielers an einer Hauswand
enum class DecoKind : uint8_t { Ivy = 0, Icicles = 1, Flowerbox = 2 };
struct FacadeDeco {
    glm::vec2 pos{0.0f};           // auf der Wandlinie (Welt x/z)
    glm::vec2 normal{0.0f, -1.0f}; // aus der Wand heraus
    float y = 0.0f;                // über dem Hausboden (Eiszapfen: Oberkante, an der sie hängen)
    DecoKind kind = DecoKind::Ivy;
    float roll = 0.0f;             // Efeu: Drehung in der Wand; Eiszapfen: > 0 = andere Form
    float scale = 1.0f;
};
// Radiert: hier kein automatischer Efeu und keine automatischen Eiszapfen mehr
struct FacadeErase {
    glm::vec2 pos{0.0f};
    glm::vec2 normal{0.0f, -1.0f};
    float y = 0.0f;
    float radius = 0.5f;
};
// --- Dach bearbeiten ------------------------------------------------------------------------
// Dachdeckung (Farbe + Oberfläche); Auto = aus der Farbvariante des Hauses
enum class RoofMaterial : uint8_t { Auto = 0, RedTiles, BrownTiles, Slate, Copper, Shingles, Metal, Count };
constexpr int kRoofStepped = 5; // Dachform "Treppengiebel" (sonst RoofKind 0..4)
struct RoofSettings {
    int kind = -1;          // -1 = wie der Stil will, sonst RoofKind (0..4) oder kRoofStepped
    float pitchDeg = 0.0f;  // Neigung, 0 = wie der Stil
    float overhang = -1.0f; // Überstand in Metern, < 0 = wie der Stil
    int ridge = -1;         // First: -1 automatisch, 0 entlang der Vorderseite, 1 quer dazu
    RoofMaterial material = RoofMaterial::Auto;
    bool isAuto() const { return kind < 0 && pitchDeg <= 0.0f && overhang < 0.0f && ridge < 0 && material == RoofMaterial::Auto; }
    // Felder von o, die nicht automatisch sind, übernehmen
    void overlay(const RoofSettings& o) {
        kind = o.kind >= 0 ? o.kind : kind;
        pitchDeg = o.pitchDeg > 0.0f ? o.pitchDeg : pitchDeg;
        overhang = o.overhang >= 0.0f ? o.overhang : overhang;
        ridge = o.ridge >= 0 ? o.ridge : ridge;
        material = o.material != RoofMaterial::Auto ? o.material : material;
    }
};
enum class RoofItemKind : uint8_t { Dormer = 0, Chimney = 1, Skylight = 2 };
// Dachaufbau des Spielers: Lage auf dem Dach (Welt x/z), die Höhe ergibt die Dachfläche darunter
struct RoofItem {
    glm::vec2 pos{0.0f};
    RoofItemKind kind = RoofItemKind::Chimney;
};

// Änderungen des Spielers an den Fassaden eines Hauses
struct FacadeEdits {
    std::vector<FacadeWindow> windows; // eigene Fenster (verdrängen automatische, die sie überdecken)
    std::vector<FacadeWindow> removed; // hier kein automatisches Fenster mehr (zählt nur die Lage)
    std::vector<FacadeDeco> deco;      // Efeu, Eiszapfen, Blumenkästen des Spielers
    std::vector<FacadeErase> erased;   // radierte Stellen (nur automatische Deko)
    RoofSettings roof;                 // Dach des ganzen Hauses
    std::map<int, RoofSettings> wingRoofs; // je Teil (Flügel/Block) eines geformten Hauses, geht vor
    std::vector<RoofItem> roofItems;   // Gauben, Schornsteine, Dachfenster des Spielers
    std::vector<glm::vec2> roofRemoved; // hier kein automatischer Aufbau mehr (Welt x/z)
    bool roofEmpty() const {
        bool wings = true;
        for (const auto& [k, r] : wingRoofs) {
            wings = wings && r.isAuto();
        }
        return roof.isAuto() && wings && roofItems.empty() && roofRemoved.empty();
    }
    bool empty() const { return windows.empty() && removed.empty() && deco.empty() && erased.empty() && roofEmpty(); }
    // Dach für diesen Teil (-1 = ungeformtes Haus): ganzes Haus, darüber die Angaben des Teils
    RoofSettings roofFor(int piece) const {
        RoofSettings r = roof;
        if (const auto it = wingRoofs.find(piece); piece >= 0 && it != wingRoofs.end()) {
            r.overlay(it->second);
        }
        return r;
    }
};
// Automatische Deko bei pos/y (Welt x/z, über dem Hausboden) wegradiert? normal: Wand, an der sie sitzt
bool decoErased(const FacadeEdits* edits, glm::vec2 pos, glm::vec2 normal, float y);
// Was beim Bauen an Fenstern und Wänden entstanden ist (zum Anklicken im Fenster-Werkzeug)
struct FacadeOpening {
    FacadeWindow window;    // wie gebaut
    float halfWidth = 0.6f; // halbe Breite (mit Größe)
    float bottom = 0.0f;    // Unterkante des Rahmens, relativ zu window.y
    float top = 1.8f;       // Oberkante des Rahmens, relativ zu window.y
    int edited = -1;        // Index in FacadeEdits::windows, -1 = automatisch gesetzt
};
struct FacadeWall {
    glm::vec2 a{0.0f};      // Wand von a nach b (Welt x/z)
    glm::vec2 b{0.0f};
    glm::vec2 normal{0.0f}; // nach außen
    float top = 3.0f;       // Wandoberkante über dem Hausboden
};
// Dachfläche, wie gebaut (Oberseite der Deckung, Welt)
struct RoofFaceInfo {
    std::vector<glm::vec3> pts;
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
};
// Dachaufbau, wie gebaut (zum Anklicken)
struct RoofItemInfo {
    glm::vec3 pos{0.0f};                // Mitte (Welt)
    glm::vec3 normal{0.0f, 1.0f, 0.0f}; // Dachfläche darunter
    RoofItemKind kind = RoofItemKind::Chimney;
    float radius = 0.8f;                // ungefähre Größe (Kugel zum Anklicken)
    int edited = -1;                    // Index in FacadeEdits::roofItems, -1 = automatisch
};
struct FacadeReport {
    float baseY = 0.0f; // Hausboden (Welt y)
    std::vector<FacadeOpening> openings;
    std::vector<FacadeWall> walls;
    std::vector<RoofFaceInfo> roofFaces;
    std::vector<RoofItemInfo> roofItems;
};
// Gleiche Wand? (Richtung gleich, Punkt b liegt in der Ebene durch a)
bool sameWall(glm::vec2 posA, glm::vec2 normalA, glm::vec2 posB, glm::vec2 normalB);

// Was gebaut werden soll: Grundriss (Mitte, Ausrichtung, halbe Maße), Geschosse, Besonderheiten.
// axisY zeigt von der Straße weg, die Vorderseite (mit Tür) liegt also bei -axisY.
struct HouseSpec {
    glm::vec2 center{0.0f};
    glm::vec2 axisX{1.0f, 0.0f};
    glm::vec2 axisY{0.0f, 1.0f};
    glm::vec2 halfSize{5.0f, 4.0f};
    int floors = 2;
    float baseY = 0.0f;
    uint32_t seed = 1;
    std::array<bool, 4> attached{};  // an dieser Fassade steht ein Nachbarhaus (keine Fenster)
    int shopFacade = -1;             // Laden im Erdgeschoss an dieser Fassade (-1 = keiner)
    bool door = true;                // Haustür vorne
    bool attic = false;              // zurückgesetztes Dachgeschoss (nur Flachdach)
    bool noRooftop = false;          // keine Dachaufbauten (darauf steht noch ein Baukörper)

    // --- Zusammengesetzte Häuser (Formen-Werkzeug): ein Flügel von mehreren ---
    // Abschnitte je Fassade, an denen ein anderer Flügel anstößt (keine Fenster, kein Efeu ...).
    // Lokal: vorne/hinten entlang x, links/rechts entlang z (wie im Builder: z von der Straße weg).
    std::array<std::vector<glm::vec2>, 4> covered;
    int ridge = -1;                    // First: -1 = wie der Stil will, 0 = entlang x, 1 = entlang z
    int roofOverride = -1;             // Dachform erzwingen (RoofKind), -1 = aus dem Stil
    // Dach läuft an dieser Fassade so weit in den Nachbarflügel hinein (offenes Ende, keine Giebelwand) ...
    std::array<float, 4> roofReach{};
    // ... oder quert ihn ganz und endet dahinter wieder mit Giebel/Walm
    std::array<bool, 4> roofCross{};
    bool extras = true;                // Eckturm und Erker erlaubt (nur am Hauptflügel)
    bool tallGround = false;           // Erdgeschoss in Ladenhöhe, auch ohne Laden (gleiche Höhe aller Flügel)
    // Flügel eines geformten Hauses: Rezept (Fachwerk, Fenster, Dachform ...) wie beim ursprünglichen Haus
    // mit dieser Größe und diesen Nachbarn würfeln, damit alle Flügel gleich aussehen (0 = eigene Größe)
    glm::vec2 recipeHalf{0.0f};
    std::array<bool, 4> recipeAttached{};
    int recipeFloors = 0;              // Geschosse des ursprünglichen Hauses (Flügel dürfen anders hoch sein)
    // Abschnitte je Fassade, vor denen ein NIEDRIGERER Flügel steht: (von, bis, Oberkante über baseY).
    // Darunter keine Fenster/Tür/Efeu, darüber normale Fassade.
    std::array<std::vector<glm::vec3>, 4> coveredBelow;
    // Freie Blöcke desselben Hauses, die diesen Flügel überschneiden
    std::vector<Occluder> occluders;
    // Boden an einem Punkt vor der Wand (Welt x/z) gegen die Höhe y: -1 = deutlich tiefer, 0 = passt, 1 = Erde darüber
    std::function<int(glm::vec2, float)> ground;
    std::function<float(glm::vec2)> groundY; // Höhe des Bodens dort (für Treppen vor hoch liegenden Haustüren)
    // Fassade: Fenster des Spielers (nullptr = nur automatische) und Bericht, was gebaut wurde
    const FacadeEdits* edits = nullptr;
    FacadeReport* report = nullptr;
    // Dach des Spielers: Treppengiebel erzwingen, Dachdeckung
    bool forceStepped = false;
    RoofMaterial roofMaterial = RoofMaterial::Auto;
};

// Freier Baukörper (Block mit frei verschobenen Ecken): beliebiger Grundriss mit schrägen Wänden,
// Walmdach (bzw. Flachdach, wenn das Haus eins hat), Fenster und Fachwerk je Wand im Stil des Hauses.
struct FreeSpec {
    std::vector<glm::vec2> outline; // Grundriss (Welt x/z), einfaches Vieleck
    int floors = 2;
    float baseY = 0.0f;
    HouseSpec recipe;               // Haus, dessen Rezept gilt (Seed, recipeHalf/-Attached/-Floors, tallGround)
    glm::vec2 street{0.0f, -1.0f};  // Richtung zur Straße: Tür und Läden an Wänden, die dorthin zeigen
    bool door = false;
    bool shop = false;
    std::vector<Occluder> occluders; // andere Teile des Hauses
    int roofKind = -1;               // Dachform des Spielers (-1 = Rezept; Flat = Flachdach, sonst Walmdach)
};
// Höhen eines freien Baukörpers (für Vorschau und Verdeckung)
struct FreeMassing {
    float wallTop = 0.0f;                     // Wandoberkante über baseY
    bool flat = false;
    std::vector<std::vector<glm::vec3>> roof; // Dachflächen (Welt), leer beim Flachdach
    std::vector<glm::vec2> eave;              // Traufe (Welt x/z)
    float eaveY = 0.0f;                       // Höhe der Traufe über baseY
    bool mansard = false;                     // Mansarddach: steile Flächen unten, flacher Deckel oben
};
// Dachform und Firstrichtung, die buildHouse für diese Angaben wählt (für zusammengesetzte Häuser)
struct RoofPlan {
    RoofKind kind = RoofKind::GableEaves;
    bool alongX = true;
    float halfAcross = 1.0f; // halbe Breite quer zum First (bestimmt die Firsthöhe)
    float wallTop = 0.0f;    // Oberkante der Wände über baseY
    float ridgeY = 0.0f;     // höchster Punkt des Dachs über baseY (Flachdach: Attika)
};
RoofPlan planRoof(const HouseStyle& style, const HouseSpec& spec);
// Höhe des Dachs (über baseY) im Abstand `across` vom First, quer gemessen (für Anschlüsse an höhere Flügel)
float roofHeightAcross(const HouseStyle& style, const RoofPlan& plan, float across);

// Ein Bauteil aus dem Kit an einer Stelle der Welt, mit Farbvariante.
// Der Renderer zeichnet alle Kopien eines Bauteils in einem Aufruf (Instancing).
struct PiecePlacement {
    int piece = -1;      // Index im Kit
    glm::mat4 transform{1.0f};
    int palette = 0;     // Index in builtinPalettes()
    // Raum hinter einem Fenster (für den Fenster-Shader), im Rahmen des Fensters:
    // x = linke, y = rechte Raumgrenze entlang der Fassade (relativ zur Fenstermitte),
    // z = Raumtiefe, w = Code (0 = einfacher Einzelraum; sonst 1 + Fassade + 4 * Außenwände + 64 * Raum-Nr.)
    glm::vec4 room{0.0f};
};

// Setzt ein Haus zusammen:
//  - body: Wände, Sockel, Gesimse, Dach (im Code erzeugt, Farben aus der Palette)
//  - pieces: Fenster, Läden, Türen, Schaufenster, Markisen, Schornsteine, Blumenkästen
// Die Bauteile werden anteilig über die Wandlängen verteilt.
// Rückgabe: Höhe der Wandoberkante über baseY (bei Flachdach: Oberkante des Dachs, zum Aufsetzen
// eines weiteren Baukörpers, z. B. Turm auf Sockelbau).
float buildHouse(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, const HouseStyle& style,
                 int paletteIndex, const HouseSpec& spec);

// Freier Baukörper (siehe FreeSpec): Höhen und Dachflächen, bauen, Verdeckung anderer Teile
FreeMassing planFree(const HouseStyle& style, const FreeSpec& spec);
float buildFreeHouse(MeshData& body, std::vector<PiecePlacement>& pieces, const Kit& kit, const HouseStyle& style,
                     int paletteIndex, const FreeSpec& spec);
// Verdeckung durch diesen freien Baukörper (Grundriss samt Dachüberstand, Dachhöhe je Punkt)
Occluder freeOccluder(const HouseStyle& style, const FreeSpec& spec);

// Bauteil für ein Fenster/eine Tür dieser Art im Stil des Hauses
std::string openingPiece(const HouseStyle& style, OpeningKind kind);
// Maße dieser Art bei normaler Größe: halbe Breite, Unterkante, Oberkante (relativ zum Einsetzpunkt)
glm::vec3 openingSize(const Kit& kit, const HouseStyle& style, OpeningKind kind);

} // namespace tt
