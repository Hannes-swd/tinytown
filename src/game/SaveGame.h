#pragma once

#include "game/Districts.h"
#include "game/Transit.h"
#include "game/Railway.h"
#include "game/Trade.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <array>
#include <map>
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
    // Stadtwerte (ab Version 8; ältere Stände: hasEconomy = false)
    bool hasEconomy = false;
    double money = 0.0;
    double earned = 0.0;
    std::map<uint64_t, float> occupancy; // (Grundstück << 32 | Haus) -> Einwohner (Version 8: Belegung 0..1)
    bool occupancyIsFraction = false;
    bool sandbox = false; // ab Version 10
    // Was je Teil bezahlt wurde (Budget.h partKey), ab Version 11; ältere Stände: hasPaid = false
    bool hasPaid = false;
    std::map<uint64_t, float> paid;
    // Haushalt, ab Version 12
    bool hasBudget = false;
    std::array<float, 3> taxes{9.0f, 9.0f, 9.0f};
    std::vector<float> loans; // je Kredit: Betrag, Rest, Rate pro Minute
    // Alter, ab Version 14: Haus -> Kinder | Senioren << 16; belegte Gräber
    std::map<uint64_t, uint32_t> ages;
    int graves = 0;
    // Stadtteile, ab Version 13
    bool hasDistricts = false;
    std::map<uint32_t, District> districts;
    // Nahverkehr, ab Version 15
    bool hasTransit = false;
    std::map<uint32_t, TransitStop> transitStops;
    std::map<uint32_t, TransitLine> transitLines;
    bool hasRail = false;
    std::map<uint32_t, RailTrack> railTracks;
    std::map<uint32_t, TrainLine> trainLines;
    bool hasTrade = false;
    std::vector<Connection> connections; // Anschlüsse an Nachbarstädte
    // Wetter, ab Version 19
    bool hasWeather = false;
    int32_t weatherMode = -1;
    int32_t weatherKind = 1;
    float weatherLeft = 3.0f; // Spielstunden bis zum nächsten Wechsel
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
// Automatisch gespeichert wird in eine eigene Datei "Name (Auto)", nie über den Spielstand des Spielers
std::string autoSaveName(const std::string& name);
bool isAutoSave(const std::string& name);
std::string withoutAuto(const std::string& name); // "Name (Auto)" -> "Name"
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
