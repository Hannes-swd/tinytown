#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace tt {

class RoadNetwork;
class LotCollection;
class NatureCollection;
class Terrain;
class Traffic;

// ===========================================================================
// Spielstände: die ganze Stadt in einer Datei (Straßen mit Spuren, Grundstücke samt allen
// Haus-Änderungen, Natur, Gelände-Änderungen und Flüsse, Kreuzungs-Einstellungen, Ansicht, Uhrzeit).
// Alles Berechnete (Häuser, Umrisse, Brücken, Fahrzeuge) entsteht beim Laden neu.
// Ablage: %APPDATA%\TinyTown\TinyTown\Spielstaende\<Name>.ttsave
// ===========================================================================

struct CityRefs {
    RoadNetwork& roads;
    LotCollection& lots;
    NatureCollection& nature;
    Terrain& terrain;
    Traffic& traffic;
};

// Was außer der Stadt noch mitgespeichert wird
struct ViewState {
    glm::vec3 target{0.0f};
    float yaw = 0.0f;
    float pitch = 0.0f;
    float distance = 0.0f;
    float hour = 12.0f;
};

struct SaveInfo {
    std::string name; // Anzeigename (= Dateiname ohne Endung)
    std::filesystem::path path;
    int64_t time = 0; // gespeichert am (Unix-Sekunden)
    uint32_t lots = 0;
    uint32_t roads = 0;
    bool valid = false; // Kopf lesbar und passende Version
};

std::filesystem::path saveDirectory();
// Ungültige Zeichen für Dateinamen entfernen; leer = "Stadt"
std::string sanitizeSaveName(const std::string& name);
std::filesystem::path savePath(const std::string& name);
// Alle Spielstände, der neueste zuerst
std::vector<SaveInfo> listSaves();
// "08.12.2026 14:05"
std::string formatSaveTime(int64_t time);

bool saveCity(const std::filesystem::path& path, const CityRefs& city, const ViewState& view, std::string& error);
// Liest erst alles; nur wenn die Datei in Ordnung ist, wird die Stadt ersetzt
bool loadCity(const std::filesystem::path& path, CityRefs& city, ViewState& view, std::string& error);
// Leere Landschaft (Gelände mit diesem Seed, ohne Straßen, Grundstücke, Natur)
void newCity(CityRefs& city, uint32_t seed);
bool deleteSave(const std::filesystem::path& path);

} // namespace tt
