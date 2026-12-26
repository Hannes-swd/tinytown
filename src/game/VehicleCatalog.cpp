#include "game/VehicleCatalog.h"

#include "city/HouseStyle.h"

#include <cstdio>
#include <map>
#include <string>

namespace tt {

namespace {

// Alltagsfarben: so verteilt wie auf echten Straßen (viel Weiß, Schwarz, Silber, Grau)
std::vector<VehicleColor> standardColors() {
    return {{"Auto weiß", 16}, {"Auto perlweiß", 4}, {"Auto schwarz", 13}, {"Auto silber", 11}, {"Auto grau", 10},
            {"Auto anthrazit", 8}, {"Auto dunkelblau", 7}, {"Auto blau", 4}, {"Auto hellblau", 1.5f},
            {"Auto kobalt", 1.0f}, {"Auto rot", 6}, {"Auto weinrot", 2.5f}, {"Auto dunkelgrün", 2},
            {"Auto salbei", 1.2f}, {"Auto olivgrün", 0.6f}, {"Auto petrol", 1.2f}, {"Auto mint", 0.4f},
            {"Auto beige", 1.5f}, {"Auto creme", 0.6f}, {"Auto champagner", 1.5f}, {"Auto braun", 1.2f},
            {"Auto bronze", 0.8f}, {"Auto gelb", 0.8f}, {"Auto orange", 0.7f}};
}

// Kleinwagen und Familienautos: auch zweifarbig mit abgesetztem Dach
std::vector<VehicleColor> playfulColors() {
    std::vector<VehicleColor> c = standardColors();
    c.insert(c.end(), {{"Auto rot/weiß", 1.4f}, {"Auto mint/weiß", 1.0f}, {"Auto blau/weiß", 1.2f},
                       {"Auto gelb/schwarz", 0.6f}, {"Auto grau/schwarz", 1.2f}});
    return c;
}

std::vector<VehicleColor> workColors() {
    return {{"Auto weiß", 8}, {"Auto schwarz", 5}, {"Auto silber", 5}, {"Auto grau", 4}, {"Auto anthrazit", 4},
            {"Auto dunkelblau", 3}, {"Auto rot", 3}, {"Auto dunkelgrün", 2}, {"Auto beige", 1.5f},
            {"Auto olivgrün", 1.5f}, {"Auto orange", 0.8f}, {"Auto braun", 1.0f}};
}

std::vector<VehicleColor> luxuryColors() {
    return {{"Edel tiefschwarz", 5}, {"Edel nachtblau", 3}, {"Edel britischgrün", 1.5f}, {"Edel bordeaux", 1.5f},
            {"Edel silbergrau", 3}, {"Auto perlweiß", 2}, {"Auto anthrazit", 2}};
}

std::vector<VehicleColor> sportColors() {
    return {{"Sport rennrot", 4}, {"Sport giallo", 2}, {"Sport orange", 1.5f}, {"Sport weiß", 2},
            {"Edel tiefschwarz", 2}, {"Edel silbergrau", 1.5f}, {"Auto kobalt", 1}, {"Edel britischgrün", 0.8f}};
}

std::vector<VehicleColor> classicColors() {
    return {{"Oldtimer creme/mint", 1}, {"Oldtimer rot/creme", 1}, {"Oldtimer hellblau/weiß", 1},
            {"Oldtimer schwarz/bordeaux", 1}, {"Oldtimer gelb/schwarz", 0.7f}};
}

std::vector<VehicleColor> deliveryColors() {
    return {{"Lieferwagen weiß", 6}, {"Lieferwagen Post", 2}, {"Lieferwagen grün", 1}, {"Lieferwagen rot", 1},
            {"Lieferwagen blau", 1.5f}, {"Lieferwagen silber", 2}};
}

std::vector<VehicleColor> truckColors() {
    return {{"Lkw weiß", 4}, {"Lkw rot", 1.5f}, {"Lkw blau", 1.5f}, {"Lkw grün", 1}};
}

} // namespace

const std::vector<VehicleModel>& vehicleModels() {
    // Maße und Scheinwerferhöhen wie in tools/blender/vehicle_kit.py (Ausgabe "TT_VEHICLE ...")
    static const std::vector<VehicleModel> models = {
        // Teil            Name               Art                 L     B     Licht Gewicht Tempo Beschl. schwer Laden Farben
        {"car_small", "Kleinwagen", VehicleKind::Car, 3.70f, 1.68f, 0.66f, 15.0f, 0.92f, 2.0f, false, 1.0f, playfulColors()},
        {"car_compact", "Kompaktwagen", VehicleKind::Car, 4.25f, 1.78f, 0.68f, 20.0f, 0.98f, 2.2f, false, 1.0f, playfulColors()},
        {"car_sedan", "Limousine", VehicleKind::Car, 4.70f, 1.82f, 0.68f, 14.0f, 1.0f, 2.3f, false, 1.0f, standardColors()},
        {"car_wagon", "Kombi", VehicleKind::Car, 4.75f, 1.82f, 0.68f, 12.0f, 1.0f, 2.2f, false, 1.0f, standardColors()},
        {"car_suv", "Geländewagen", VehicleKind::Car, 4.65f, 1.90f, 0.86f, 9.0f, 1.0f, 2.2f, false, 1.0f, standardColors()},
        {"van_minibus", "Kleinbus", VehicleKind::Van, 4.95f, 1.92f, 0.74f, 4.0f, 0.92f, 1.8f, false, 1.0f, playfulColors()},
        {"car_pickup", "Pick-up", VehicleKind::Car, 5.40f, 1.95f, 0.86f, 3.0f, 0.95f, 2.0f, false, 1.5f, workColors()},
        {"car_taxi", "Taxi", VehicleKind::Service, 4.70f, 1.82f, 0.68f, 3.0f, 1.05f, 2.4f, false, 1.0f, {{"Taxi", 1}}},
        {"car_police", "Polizei", VehicleKind::Service, 4.75f, 1.82f, 0.68f, 1.0f, 1.05f, 2.6f, false, 1.0f, {{"Polizei", 1}}},
        {"car_luxury", "Luxuslimousine", VehicleKind::Car, 5.20f, 1.92f, 0.70f, 1.2f, 1.0f, 2.6f, false, 1.0f, luxuryColors()},
        {"car_sports", "Sportwagen", VehicleKind::Car, 4.40f, 1.94f, 0.58f, 0.7f, 1.12f, 3.4f, false, 1.0f, sportColors()},
        {"car_classic", "Oldtimer", VehicleKind::Car, 4.40f, 1.78f, 0.72f, 0.5f, 0.8f, 1.4f, false, 1.0f, classicColors()},
        {"van_delivery", "Lieferwagen", VehicleKind::Van, 5.20f, 1.98f, 0.72f, 5.0f, 0.9f, 1.5f, false, 5.0f, deliveryColors()},
        {"van_ambulance", "Rettungswagen", VehicleKind::Service, 6.00f, 2.10f, 0.78f, 0.0f, 0.95f, 1.6f, true, 1.0f, {{"Rettungswagen", 1}}},
        {"truck_box", "Koffer-Lkw", VehicleKind::Truck, 7.60f, 2.45f, 1.08f, 2.0f, 0.8f, 1.0f, true, 4.0f, truckColors()},
        {"truck_garbage", "Müllwagen", VehicleKind::Truck, 8.40f, 2.50f, 1.08f, 0.8f, 0.7f, 0.9f, true, 1.0f, {{"Müllabfuhr", 1}}},
        {"truck_plow", "Winterdienst", VehicleKind::Truck, 8.00f, 2.50f, 1.08f, 1.2f, 0.7f, 0.9f, true, 1.0f, {{"Winterdienst", 1}}},
        {"truck_fire", "Löschfahrzeug", VehicleKind::Service, 8.20f, 2.50f, 1.08f, 0.0f, 0.85f, 1.0f, true, 1.0f, {{"Feuerwehr", 1}}},
        {"bus_city", "Stadtbus", VehicleKind::Bus, 10.0f, 2.45f, 0.85f, 4.0f, 0.8f, 1.1f, true, 1.0f,
         {{"Bus gelb", 1}, {"Bus rot", 1}, {"Bus blau-weiß", 1}}},
        // Straßenbahn (Nahverkehr): Gewicht 0, fährt nur auf Linien
        {"tram_car", "Straßenbahn", VehicleKind::Bus, 14.0f, 2.40f, 0.80f, 0.0f, 0.75f, 0.9f, true, 1.0f,
         {{"Bus rot", 1}, {"Bus gelb", 1}, {"Bus blau-weiß", 1}}},
        // Eisenbahn (nur Railway, Gewicht 0)
        {"train_loco", "Lok", VehicleKind::Bus, 12.0f, 2.80f, 1.10f, 0.0f, 1.0f, 1.0f, true, 1.0f, {{"Bus rot", 1}}},
        {"train_coach", "Personenwagen", VehicleKind::Bus, 14.0f, 2.80f, 1.10f, 0.0f, 1.0f, 1.0f, true, 1.0f, {{"Bus rot", 1}}},
    };
    return models;
}

int vehiclePaletteIndex(const char* name) {
    static std::map<std::string, int> cache;
    if (cache.empty()) {
        const auto& all = builtinPalettes();
        for (size_t i = 0; i < all.size() && i < static_cast<size_t>(kMaxPalettes); ++i) {
            cache.emplace(all[i].name, static_cast<int>(i));
        }
    }
    const auto it = cache.find(name);
    if (it == cache.end()) {
        std::fprintf(stderr, "[TinyTown] Fahrzeugfarbe fehlt: %s\n", name);
        return 0;
    }
    return it->second;
}

int pickVehiclePalette(const VehicleModel& model, float r) {
    float total = 0.0f;
    for (const VehicleColor& c : model.colors) {
        total += c.weight;
    }
    float x = r * total;
    for (const VehicleColor& c : model.colors) {
        if (x < c.weight) {
            return vehiclePaletteIndex(c.palette);
        }
        x -= c.weight;
    }
    return vehiclePaletteIndex(model.colors.back().palette);
}

} // namespace tt

namespace tt {
int vehicleModelIndex(const char* piece) {
    const auto& all = vehicleModels();
    for (size_t i = 0; i < all.size(); ++i) {
        if (std::string(all[i].piece) == piece) {
            return static_cast<int>(i);
        }
    }
    return 0;
}
} // namespace tt

namespace tt {
const VehicleAxles& vehicleAxles(int model) {
    // Vorder- und Hinterachse je Modell; große Fahrzeuge schlagen weiter, aber langsamer ein
    struct Row {
        const char* piece;
        float front;
        float rear;
    };
    static const Row rows[] = {
        {"car_small", 1.18f, 1.20f},    {"car_compact", 1.32f, 1.32f},  {"car_sedan", 1.42f, 1.42f},  {"car_wagon", 1.44f, 1.44f},
        {"car_suv", 1.40f, 1.40f},      {"van_minibus", 1.62f, 1.55f},  {"car_pickup", 1.72f, 1.62f}, {"car_taxi", 1.42f, 1.42f},
        {"car_police", 1.44f, 1.44f},   {"car_luxury", 1.62f, 1.62f},   {"car_sports", 1.25f, 1.32f}, {"car_classic", 1.30f, 1.32f},
        {"van_delivery", 1.72f, 1.55f}, {"van_ambulance", 2.12f, 1.45f}, {"truck_box", 2.68f, 2.20f},  {"truck_garbage", 3.03f, 2.43f},
        {"truck_plow", 2.15f, 2.45f},   {"truck_fire", 2.93f, 2.20f},   {"bus_city", 2.72f, 2.75f},
    };
    static const std::vector<VehicleAxles> table = [] {
        std::vector<VehicleAxles> out;
        for (const VehicleModel& m : vehicleModels()) {
            VehicleAxles a;
            const std::string piece = m.piece;
            a.rail = piece == "tram_car" || piece.rfind("train_", 0) == 0;
            a.front = m.length * 0.30f;
            a.rear = m.length * 0.29f;
            for (const Row& r : rows) {
                if (piece == r.piece) {
                    a.front = r.front;
                    a.rear = r.rear;
                }
            }
            a.wheelbase = a.front + a.rear;
            const bool big = a.wheelbase > 3.8f;
            a.maxSteer = big ? 0.82f : 0.68f; // Lkw/Bus 47 Grad, Pkw 39 Grad
            a.steerRate = big ? 0.85f : 1.05f;
            out.push_back(a);
        }
        return out;
    }();
    return table[static_cast<size_t>(model < 0 || model >= static_cast<int>(table.size()) ? 0 : model)];
}
} // namespace tt
