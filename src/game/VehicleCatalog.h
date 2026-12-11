#pragma once

#include <cstdint>
#include <vector>

namespace tt {

// ===========================================================================
// Fahrzeug-Katalog: alle Modelle aus tools/blender/vehicle_kit.py mit Maßen, Häufigkeit und Farben.
// Je edler oder besonderer ein Fahrzeug, desto kleiner sein Gewicht (seltener). Farben werden
// über den Palettennamen (src/city/HouseStyle.cpp) gefunden, ebenfalls mit Gewicht.
// ===========================================================================

enum class VehicleKind : uint8_t { Car, Van, Bus, Truck, Service };

struct VehicleColor {
    const char* palette; // Name der Farbvariante
    float weight;
};

struct VehicleModel {
    const char* piece;  // Name des Bauteils im Kit
    const char* name;   // deutsche Bezeichnung
    VehicleKind kind;
    float length;       // Meter (muss zum Blender-Modell passen)
    float width;
    float lightHeight;  // Höhe der Scheinwerfer über der Straße
    float weight;       // Häufigkeit (relativ)
    float speed;        // Faktor auf das Tempolimit
    float accel;        // m/s²
    bool heavy;         // groß: meidet Gassen, parkt dort nicht
    float shopBias;     // Faktor auf das Gewicht, wenn das Ziel ein Laden ist (Lieferverkehr)
    std::vector<VehicleColor> colors;
};

const std::vector<VehicleModel>& vehicleModels();
// Farbe (Palettenindex) eines Modells nach Gewicht; r in [0, 1)
int pickVehiclePalette(const VehicleModel& model, float r);
// Palettenindex über den Namen, -1 = unbekannt
int vehiclePaletteIndex(const char* name);
// Modellindex über den Bauteilnamen (z. B. "truck_fire"), 0 = unbekannt
int vehicleModelIndex(const char* piece);
// Einsatzfahrzeuge (Rettungswagen, Löschfahrzeug) haben Gewicht 0: sie fahren nur zu Einsätzen

} // namespace tt
